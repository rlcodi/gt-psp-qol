#!/usr/bin/env python3
"""Package a private USA v2.00 Auto Grid development ISO."""
import argparse
import hashlib
import io
import json
import shutil
from pathlib import Path
import struct

import pycdlib

from inject_loader import PRX_PATH, USA2_ENCRYPTED_SHA256, rollback

STOCK_SHA256 = "b6030801c144cede6db708def8fd1842db02aa354681ef551ac52dec83dbfe51"
SFO_PATH = "/PSP_GAME/PARAM.SFO"
EBOOT_PATH = "/PSP_GAME/SYSDIR/EBOOT.BIN"
VOLUME_PATH = "/PSP_GAME/USRDIR/GT.VOL"


def enable_extended_memory(sfo, test_title=True):
    magic, version, keys, data, count = struct.unpack_from("<5I", sfo)
    if (magic, version) != (0x46535000, 0x101):
        raise ValueError("unexpected PARAM.SFO version")
    rows = {}
    for index in range(count):
        key_offset, fmt, length, capacity, offset = struct.unpack_from(
            "<HHIII", sfo, 20 + 16 * index,
        )
        key = sfo[keys + key_offset:].split(b"\0", 1)[0]
        rows[key] = (fmt, sfo[data + offset:data + offset + length], capacity)
    if b"MEMSIZE" in rows or b"TITLE" not in rows:
        raise ValueError("unexpected stock PARAM.SFO fields")
    if test_title:
        title_format, _, capacity = rows[b"TITLE"]
        title = b"Gran Turismo - Auto Grid Test\0"
        if len(title) > capacity:
            raise ValueError("test title exceeds the stock field capacity")
        rows[b"TITLE"] = (title_format, title, capacity)
    rows[b"MEMSIZE"] = (0x404, struct.pack("<I", 1), 4)

    key_table = bytearray()
    data_table = bytearray()
    entries = bytearray()
    for key, (fmt, value, capacity) in sorted(rows.items()):
        data_table.extend(bytes(-len(data_table) % 4))
        entries.extend(struct.pack("<HHIII", len(key_table), fmt, len(value), capacity, len(data_table)))
        key_table.extend(key + b"\0")
        data_table.extend(value.ljust(capacity, b"\0"))
    key_start = 20 + len(entries)
    data_start = (key_start + len(key_table) + 3) & ~3
    header = struct.pack("<5I", magic, version, key_start, data_start, len(rows))
    return (header + entries + key_table).ljust(data_start, b"\0") + data_table


SECTOR = 2048


def write_both32(data, offset, value):
    struct.pack_into("<I", data, offset, value)
    struct.pack_into(">I", data, offset + 4, value)


def sector_after(offset):
    return (offset + SECTOR - 1) // SECTOR


def record_offset(record):
    return (record.parent.extent_location() * SECTOR + record.offset_to_here
            - record.directory_record_length())


def write_iso(stock, output, packed_volume, elf, prx, prx_path, iso, patched_sfo):
    volume = iso.get_record(iso_path=VOLUME_PATH)
    eboot = iso.get_record(iso_path=EBOOT_PATH)
    sfo = iso.get_record(iso_path=SFO_PATH)
    volume_start = volume.extent_location() * SECTOR
    with stock.open("rb") as stream:
        prefix = bytearray(stream.read(volume_start))
        stream.seek(volume_start + volume.data_length)
        tail = stream.read()
        if len(tail) >= 32768 or any(tail):
            raise ValueError("unexpected data after the stock GT.VOL")
    if sector_after(len(patched_sfo)) > sector_after(sfo.data_length):
        raise ValueError("updated PARAM.SFO exceeds its stock allocation")
    sfo_start = sfo.extent_location() * SECTOR
    prefix[sfo_start:sfo_start + max(sfo.data_length, len(patched_sfo))] = patched_sfo.ljust(
        max(sfo.data_length, len(patched_sfo)), b"\0",
    )
    write_both32(prefix, record_offset(sfo) + 10, len(patched_sfo))

    volume_length = packed_volume.stat().st_size
    eboot_lba = sector_after(volume_start + volume_length)
    prx_lba = sector_after(eboot_lba * SECTOR + len(elf))
    sectors = sector_after(prx_lba * SECTOR + len(prx))
    write_both32(prefix, record_offset(volume) + 10, volume_length)
    write_both32(prefix, record_offset(eboot) + 2, eboot_lba)
    write_both32(prefix, record_offset(eboot) + 10, len(elf))

    directory = volume.parent
    if directory.data_length != SECTOR:
        raise ValueError("unexpected USRDIR directory size")
    start = directory.extent_location() * SECTOR
    rows = []
    at = start
    while at < start + SECTOR and prefix[at]:
        size = prefix[at]
        rows.append(bytes(prefix[at:at + size]))
        at += size
    if any(prefix[at:start + SECTOR]):
        raise ValueError("USRDIR directory tail is not empty")
    template = next(row for row in rows if row[33:33 + row[32]] == b"GT.VOL")
    identifier = prx_path.rsplit("/", 1)[-1].encode("ascii")
    if any(row[33:33 + row[32]] == identifier for row in rows):
        raise ValueError("duplicate grid module directory entry")
    suffix_at = (33 + template[32] + 1) & ~1
    module = bytearray(template[:33] + identifier + bytes((len(identifier) + 1) % 2)
                       + template[suffix_at:])
    module[0], module[32] = len(module), len(identifier)
    write_both32(module, 2, prx_lba)
    write_both32(module, 10, len(prx))
    rows.append(bytes(module))
    data = b"".join(rows[:2] + sorted(rows[2:], key=lambda row: row[33:33 + row[32]]))
    if len(data) > SECTOR:
        raise ValueError("grid module does not fit the USRDIR directory")
    prefix[start:start + SECTOR] = data.ljust(SECTOR, b"\0")

    for lba in range(16, 32):
        offset = lba * SECTOR
        if prefix[offset + 1:offset + 6] != b"CD001":
            raise ValueError("unexpected ISO volume descriptor")
        if prefix[offset] == 255:
            break
        if prefix[offset] != 1:
            raise ValueError("unexpected supplementary ISO volume descriptor")
        write_both32(prefix, offset + 80, sectors)
    else:
        raise ValueError("missing ISO volume descriptor terminator")

    with output.open("xb") as out, packed_volume.open("rb") as stream:
        out.write(prefix)
        shutil.copyfileobj(stream, out, 4 * 1024 * 1024)
        for offset, content in ((eboot_lba * SECTOR, elf), (prx_lba * SECTOR, prx),
                                (sectors * SECTOR, b"")):
            out.write(bytes(offset - out.tell()))
            out.write(content)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("stock", type=Path)
    parser.add_argument("volume", type=Path, help="repacked GT.VOL with the compiled grid projects")
    parser.add_argument("wrapped_elf", type=Path, help="output of inject_loader.py")
    parser.add_argument("prx", type=Path, help="built GTPSPQOL_GRID.PRX")
    parser.add_argument("output", type=Path)
    parser.add_argument("--keep-title", action="store_true", help="preserve the original game title")
    args = parser.parse_args()
    if args.output.exists():
        parser.error("output must be a new file")
    with args.stock.open("rb") as stream:
        if hashlib.file_digest(stream, "sha256").hexdigest() != STOCK_SHA256:
            parser.error("unsupported original ISO fingerprint")

    wrapped = args.wrapped_elf.read_bytes()
    proof_path = args.wrapped_elf.with_suffix(args.wrapped_elf.suffix + ".proof.json")
    proof = json.loads(proof_path.read_text())
    rollback(wrapped, proof)
    prx_path = PRX_PATH.decode().removeprefix("disc0:").rstrip("\0")
    if proof["prx_path"] != "disc0:" + prx_path:
        parser.error("loader proof has an unexpected PRX path")

    iso = pycdlib.PyCdlib()
    iso.open(str(args.stock))
    try:
        sfo, encrypted = io.BytesIO(), io.BytesIO()
        iso.get_file_from_iso_fp(sfo, iso_path=SFO_PATH)
        iso.get_file_from_iso_fp(encrypted, iso_path=EBOOT_PATH)
        if hashlib.sha256(encrypted.getvalue()).hexdigest() != USA2_ENCRYPTED_SHA256:
            parser.error("unsupported encrypted executable")
        patched_sfo = enable_extended_memory(sfo.getvalue(), test_title=not args.keep_title)
        write_iso(args.stock, args.output, args.volume, wrapped, args.prx.read_bytes(),
                  prx_path, iso, patched_sfo)
    finally:
        iso.close()


if __name__ == "__main__":
    main()
