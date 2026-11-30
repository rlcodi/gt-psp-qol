#!/usr/bin/env python3
"""Load the standalone Auto Grid PRX before the retail USA v2.00 game starts.

Adapted from Memetrix's Gran Turismo PSP Career 1.1.1 loader (GPL-3.0).
The wrapper extends the data segment and preserves the original thread entry.
"""

import argparse
import hashlib
import json
from pathlib import Path
import struct

ELF_HEADER = struct.Struct("<16sHHIIIIIHHHHHH")
PROGRAM_HEADER = struct.Struct("<8I")
SECTION_HEADER = struct.Struct("<10I")
USA2_ELF_SHA256 = "be0ed97b3711a67dbeac31d809b7e6f6d5f28643130fa72bf1da951fb36210f8"
USA2_ENCRYPTED_SHA256 = "5ecd05564d0709c7a350808064020f82276c08a557338eeabfa7ed81be2b70fa"
KNOWN_BASES = {USA2_ELF_SHA256: USA2_ENCRYPTED_SHA256}
# Upper case like every stock file record (LIBFONT.PRX, GT.VOL) and like the ISO record plan_controls_iso writes:
# PPSSPP matches disc names exactly, and a PSP Go never found the lower-case pair (06.10.2026).
PRX_PATH = b"disc0:/PSP_GAME/USRDIR/GTPSPQOL_GRID.PRX\0"
# The wrapper's own report: the 16-byte status block (GTCA, LoadModule, StartModule, module_start status) written on
# both storage devices, so a console that never runs the module still says why. PSP/ exists on every formatted card.
MAIN_ENTRY = 0x220  # crt0 _main, the game's main thread entry
MAIN_PAIR = (0x1D4, 0x1D8)  # module_start: lui s1,%hi(_main) / addiu a1,s1,%lo(_main)
LOG_PATHS = (b"ms0:/PSP/GTPSPQOL_LOADER.BIN\0", b"ef0:/PSP/GTPSPQOL_LOADER.BIN\0")


def sha(data):
    return hashlib.sha256(data).hexdigest()


class Elf:
    def __init__(self, data):
        self.data = data
        self.header = list(ELF_HEADER.unpack_from(data))
        h = self.header
        if h[0][:7] != b"\x7fELF\x01\x01\x01" or h[1:3] != [0xFFA0, 8]:
            raise ValueError("only little-endian PSP/MIPS PRX ELF is accepted")
        if h[8] != 52 or h[9] != 32 or h[11] != 40:
            raise ValueError("unexpected ELF structure sizes")
        self.programs = [list(PROGRAM_HEADER.unpack_from(data, h[5] + i * 32)) for i in range(h[10])]
        self.sections = [list(SECTION_HEADER.unpack_from(data, h[6] + i * 40)) for i in range(h[12])]
        s = self.sections[h[13]]
        self.names = data[s[4] : s[4] + s[5]]
        self.named = {self.string(self.names, s[0]): s for s in self.sections}

    @staticmethod
    def string(data, at):
        end = data.find(b"\0", at)
        if at < 0 or end < 0:
            raise ValueError("unterminated ELF string")
        return data[at:end].decode("ascii")

    def offset(self, address, size=1):
        for p in self.programs:
            if p[0] == 1 and p[2] <= address and address + size <= p[2] + p[4]:
                return p[1] + address - p[2]
        raise ValueError(f"unmapped ELF address {address:#x}")

    def imports(self):
        s = self.named[".lib.stub"]
        out = {}
        at = s[4]
        while at < s[4] + s[5]:
            name, _, _, words, nvar, nfunc, nids, stubs = struct.unpack_from("<IHHBBHII", self.data, at)
            if words != 5 or nvar:
                raise ValueError("unsupported import layout")
            library = self.string(self.data, self.offset(name))
            for i in range(nfunc):
                nid = struct.unpack_from("<I", self.data, self.offset(nids + 4 * i, 4))[0]
                out[library, nid] = stubs + 8 * i
            at += words * 4
        return out

    def start_export(self):
        s = self.named[".lib.ent"]
        if s[5] != 16:
            raise ValueError("expected one syslib export")
        name, _, flags, words, nvar, nfunc, table = struct.unpack_from("<IHHBBHI", self.data, s[4])
        if name or flags != 0x8000 or words != 4:
            raise ValueError("unexpected syslib identity")
        count = nvar + nfunc
        for i in range(count):
            nid = struct.unpack_from("<I", self.data, self.offset(table + 4 * i, 4))[0]
            if nid == 0xD632ACDB:
                at = self.offset(table + 4 * (count + i), 4)
                return at, struct.unpack_from("<I", self.data, at)[0]
        raise ValueError("module_start export missing")


def align(value, boundary=128):
    return (value + boundary - 1) & -boundary


def bootstrap(entry, original, load_stub, start_stub, io=None, delay=None):
    """Small original position-independent PSP EABI wrapper; no relocation entries."""
    w, labels, branches = [], {}, []
    reg = {
        "zero": 0,
        "v0": 2,
        "a0": 4,
        "a1": 5,
        "a2": 6,
        "a3": 7,
        "t0": 8,
        "s0": 16,
        "s1": 17,
        "t9": 25,
        "gp": 28,
        "sp": 29,
        "ra": 31,
    }

    def ins(code):
        w.append(code)

    def imm(op, rs, rt, value):
        ins(op << 26 | reg[rs] << 21 | reg[rt] << 16 | (value & 65535))

    def op(rs, rt, rd, function):
        ins(reg[rs] << 21 | reg[rt] << 16 | reg[rd] << 11 | function)

    def constant(rt, value):
        imm(15, "zero", rt, value >> 16)
        imm(13, rt, rt, value)

    def address(rt, value):
        constant(rt, value)
        op("s0", rt, rt, 0x21)

    def label(name):
        labels[name] = len(w)

    def branch(rs, target):
        branches.append((len(w), target))
        imm(1, rs, "zero", 0)

    def bne(rs, rt, target):
        branches.append((len(w), target))
        imm(5, rs, rt, 0)

    def bgtz(rs, target):
        branches.append((len(w), target))
        imm(7, rs, "zero", 0)

    imm(9, "sp", "sp", -64)
    for r, at in (("a0", 32), ("a1", 36), ("s0", 40), ("s1", 44), ("gp", 48), ("ra", 60)):
        imm(43, "sp", r, at)
    # bal next; the resulting RA establishes the image base, independently of load address.
    ins(0x04110001)
    ins(0)
    pc = entry + len(w) * 4
    constant("t0", pc)
    op("ra", "t0", "s0", 0x23)
    status_address = len(w)
    address("s1", 0)  # patched after layout is final
    if delay is not None:
        # The module manager refuses a load while it is still starting the game (0x80020143 MODULE_MGR_BUSY, a PSP
        # Go 06.10.2026): from the game's main thread it is free once module_start has returned. Retry for 2 s.
        constant("t0", 200)
        imm(43, "sp", "t0", 56)
        label("retry")
    path_address = len(w)
    address("a0", 0)
    op("zero", "zero", "a1", 0x21)
    op("zero", "zero", "a2", 0x21)
    address("t9", load_stub)
    op("t9", "zero", "ra", 9)
    ins(0)
    imm(43, "s1", "v0", 4)
    if delay is not None:
        constant("t0", 0x80020143)
        bne("v0", "t0", "loaded")
        ins(0)
        constant("a0", 10000)
        address("t9", delay)
        op("t9", "zero", "ra", 9)
        ins(0)
        imm(35, "sp", "t0", 56)
        imm(9, "t0", "t0", -1)
        imm(43, "sp", "t0", 56)
        bgtz("t0", "retry")
        ins(0)
        label("loaded")
        imm(35, "s1", "v0", 4)
    branch("v0", "finish")
    ins(0)
    op("v0", "zero", "a0", 0x21)
    op("zero", "zero", "a1", 0x21)
    op("zero", "zero", "a2", 0x21)
    # PSP EABI passes the fifth argument in t0. StartModule's options must be
    # NULL, not the temporary PC constant used above for image-base discovery.
    imm(9, "s1", "a3", 12)
    op("zero", "zero", "t0", 0x21)
    address("t9", start_stub)
    op("t9", "zero", "ra", 9)
    ins(0)
    imm(43, "s1", "v0", 8)
    label("finish")
    log_addresses = []
    if io is not None:
        open_stub, write_stub, close_stub = io
        for n in range(len(LOG_PATHS)):
            log_addresses.append(len(w))
            address("a0", 0)  # patched after layout
            constant("a1", 0x0602)
            constant("a2", 0x1FF)  # PSP_O_WRONLY | PSP_O_CREAT | PSP_O_TRUNC, 0777
            address("t9", open_stub)
            op("t9", "zero", "ra", 9)
            ins(0)
            imm(43, "sp", "v0", 52)
            branch("v0", "skip%d" % n)
            ins(0)
            op("v0", "zero", "a0", 0x21)
            op("s1", "zero", "a1", 0x21)
            constant("a2", 16)
            address("t9", write_stub)
            op("t9", "zero", "ra", 9)
            ins(0)
            imm(35, "sp", "a0", 52)
            address("t9", close_stub)
            op("t9", "zero", "ra", 9)
            ins(0)
            label("skip%d" % n)
    address("t9", original)
    for r, at in (("a0", 32), ("a1", 36), ("s0", 40), ("s1", 44), ("gp", 48), ("ra", 60)):
        imm(35, "sp", r, at)
    op("t9", "zero", "zero", 8)
    imm(9, "sp", "sp", 64)
    for at, target in branches:
        w[at] |= (labels[target] - at - 1) & 65535
    path = entry + len(w) * 4
    logs = []
    at_data = path + len(PRX_PATH)
    if io is not None:
        for name in LOG_PATHS:
            logs.append(at_data)
            at_data += len(name)
    status = align(at_data, 16)
    patches = [(status_address, "s1", status), (path_address, "a0", path)] + [
        (log_addresses[n], "a0", logs[n]) for n in range(len(logs))
    ]
    for at, r, value in patches:
        w[at] = 15 << 26 | reg[r] << 16 | value >> 16
        w[at + 1] = 13 << 26 | reg[r] << 21 | reg[r] << 16 | value & 65535
    code = struct.pack("<" + "I" * len(w), *w) + PRX_PATH + (b"".join(LOG_PATHS) if io is not None else b"")
    code += b"\0" * (status - entry - len(code))
    code += struct.pack("<4I", 0x47544341, 0xDEADC0DE, 0xDEADC0DE, 0xDEADC0DE)
    return code, status


def inject(data):
    """The wrapper goes in the tail of the data segment (PT_LOAD 1), which grows over its bss; no program header is
    added. A PSP Go (06.10.2026) refused the first layout, a 4th PT_LOAD after the relocation header, before any
    logo, and also with it moved before the relocations and its bytes ahead of them; this one boots there
    (scripts/loader_variants.py v3). The bss is written out as zeros, so the segment's memory is unchanged up to the
    old end; the relocation data and the section table move behind the wrapper."""
    if sha(data) not in KNOWN_BASES:
        raise ValueError("unrecognized ELF hash; no offsets are guessed")
    elf = Elf(data)
    h = elf.header
    if h[10] != 3:
        raise ValueError("unexpected program headers")
    export_at, original = elf.start_export()
    if h[4] != original or original != 0x10C:
        raise ValueError("module_start differs from exact known entry")
    imports = elf.imports()
    load = imports["ModuleMgrForUser", 0x977DE386]
    start = imports["ModuleMgrForUser", 0x50F0C1EC]
    if load != 0x476900 or start != 0x4768E8:
        raise ValueError("native loader import identity changed")
    loads = [p for p in elf.programs if p[0] == 1]
    if len(loads) != 2 or loads[1][4] >= loads[1][5]:
        raise ValueError("expected a text segment and a data segment with bss")
    seg = loads[1]
    entry = align(seg[2] + seg[5])
    io = (
        imports["IoFileMgrForUser", 0x109F50BC],
        imports["IoFileMgrForUser", 0x42EC03AC],
        imports["IoFileMgrForUser", 0x810C4BC3],
    )
    delay = imports["ThreadManForUser", 0xCEADEB47]
    # The stub runs as the game's main thread entry, not inside module_start: a console's module manager is busy
    # until module_start returns and refused the load there (0x80020143). The crt0 module_start creates the thread
    # with `lui s1,%hi(_main)` / `addiu a1,s1,%lo(_main)` at 0x1D4/0x1D8, a HI16/LO16 relocation pair the loader
    # rebases together, so pointing that pair at the stub keeps it relocated. The stub tail-calls _main (0x220).
    if (
        struct.unpack_from("<I", data, elf.offset(MAIN_PAIR[0]))[0] != 0x3C110000
        or struct.unpack_from("<I", data, elf.offset(MAIN_PAIR[1]))[0] != 0x24000000 | 17 << 21 | 5 << 16 | MAIN_ENTRY
    ):
        raise ValueError("the main-thread entry pair differs from crt0")
    code, status = bootstrap(entry, MAIN_ENTRY, load, start, io, delay)
    inserted_at = seg[1] + seg[4]
    body = bytearray(data[:inserted_at])
    body += b"\0" * (seg[1] + (entry - seg[2]) - len(body)) + code
    body += b"\0" * (align(len(body), 16) - len(body))
    delta = len(body) - inserted_at
    out = bytearray(body) + data[inserted_at:]
    for i, p in enumerate(elf.programs):
        p = list(p)
        if p[0] == 1 and p[2] == seg[2]:
            p[4] = p[5] = entry + len(code) - seg[2]
            p[6] = 7
        elif p[1] >= inserted_at:
            p[1] += delta
        PROGRAM_HEADER.pack_into(out, h[5] + i * 32, *p)
    shoff = h[6] + (delta if h[6] >= inserted_at else 0)
    struct.pack_into("<I", out, 32, shoff)
    for i, s in enumerate(elf.sections):
        s = list(s)
        if s[4] >= inserted_at and s[1] != 8:
            s[4] += delta
        SECTION_HEADER.pack_into(out, shoff + i * 40, *s)
    struct.pack_into("<I", out, elf.offset(MAIN_PAIR[0]), 0x3C110000 | ((entry + 0x8000) >> 16))
    struct.pack_into("<I", out, elf.offset(MAIN_PAIR[1]), 0x24000000 | 17 << 21 | 5 << 16 | (entry & 0xFFFF))
    # Every changed field, in the coordinates of the input once the inserted bytes are taken out again.
    stripped = bytes(out[:inserted_at]) + bytes(out[inserted_at + delta :])
    changed = []
    i = 0
    while i < len(data):
        if stripped[i] != data[i]:
            j = i
            while j < len(data) and stripped[j] != data[j]:
                j += 1
            changed.append(dict(offset=i, before=data[i:j].hex(), after=stripped[i:j].hex()))
            i = j
        else:
            i += 1
    out = bytes(out)
    proof = dict(
        schema=2,
        kind="gtpspqol-auto-grid-loader-proof",
        experiment=True,
        layout="data-segment-tail",
        base_encrypted_sha256=KNOWN_BASES[sha(data)],
        input_elf_sha256=sha(data),
        output_elf_sha256=sha(out),
        input_size=len(data),
        output_size=len(out),
        wrapper_rva=entry,
        original_module_start_rva=original,
        autoload_status_rva=status,
        added_module_bytes=len(code),
        load_module_stub_rva=load,
        start_module_stub_rva=start,
        prx_path=PRX_PATH[:-1].decode(),
        inserted=dict(offset=inserted_at, size=delta),
        changed_bytes=changed,
        production_accepted=False,
        runtime_accepted=False,
        hardware_accepted=False,
    )
    if rollback(out, proof) != data:
        raise ValueError("rollback mismatch")
    return out, proof


def rollback(data, proof):
    if sha(data) != proof["output_elf_sha256"]:
        raise ValueError("candidate hash differs from proof")
    inserted = proof.get("inserted")
    if inserted:
        out = bytearray(data[: inserted["offset"]] + data[inserted["offset"] + inserted["size"] :])
    else:
        out = bytearray(data)
    for entry in proof["changed_bytes"]:
        at = entry["offset"]
        after = bytes.fromhex(entry["after"])
        before = bytes.fromhex(entry["before"])
        if bytes(out[at : at + len(after)]) != after:
            raise ValueError("changed field differs from proof")
        out[at : at + len(after)] = before
    out = bytes(out[: proof["input_size"]])
    if sha(out) != proof["input_elf_sha256"]:
        raise ValueError("rollback did not recover exact input")
    return out


def main():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument("elf", type=Path)
    p.add_argument("--out", type=Path, help="new private output; default prints dry-run proof only")
    p.add_argument("--rollback", type=Path, help="proof.json used to recover the exact original ELF")
    a = p.parse_args()
    data = a.elf.read_bytes()
    if a.rollback:
        proof = json.loads(a.rollback.read_text())
        out = rollback(data, proof)
    else:
        out, proof = inject(data)
    if a.out:
        if a.out.exists() or a.out.resolve() == a.elf.resolve():
            raise SystemExit("refusing to overwrite a path")
        a.out.parent.mkdir(parents=True, exist_ok=True)
        with a.out.open("xb") as f:
            f.write(out)
        if not a.rollback:
            path = a.out.with_suffix(a.out.suffix + ".proof.json")
            with path.open("x") as f:
                json.dump(proof, f, indent=2)
                f.write("\n")
    print(json.dumps(proof if not a.rollback else dict(rollback_sha256=sha(out), size=len(out)), indent=2))


if __name__ == "__main__":
    main()
