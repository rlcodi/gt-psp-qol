#!/usr/bin/env python3
"""Build a USA v2.00 QoL ISO from an original disc image."""
import argparse
import hashlib
from pathlib import Path
import re
import shutil
import struct
import xml.etree.ElementTree as ET
import zlib

import pycdlib

STOCK_SHA256 = "b6030801c144cede6db708def8fd1842db02aa354681ef551ac52dec83dbfe51"
DEALERS = {
    "bugatti000.xml": ("veyron_16_4_09_psp", "veyron_16_4_09_sp_color"),
    "chevrolet000.xml": ("corvette_zr1_09", "corvette_zr1_09_sp_color"),
    "citroen000.xml": ("gt_by_citroen_08_psp", "gt_by_citroen_08_sp_color"),
    "ferrari000.xml": ("enzo_ferrari_02_psp", "enzo_ferrari_02_sp_color"),
    "lamborghini000.xml": ("countach_lp400_74", "countach_lp400_74_sp_color"),
    "nissan002.xml": ("gtr_specv_09", "gtr_specv_09_sp_color"),
}
ARCADE_PATH = Path("projects/gt5m/arcade/arcade.adc")
DEALER_DIR = Path("textdata/gt5m/buy_car/cardata")
ENTRY = re.compile(
    r"(.+) \([^)]*\) \| Type: File \| Offset: ([\dA-F]+) \| Compressed: (True|False)"
    r" \| ZSize: ([\dA-F]+) \| Size: ([\dA-F]+)"
)


def vol_integer(value):
    encoded = bytearray([value & 127])
    while value > 127:
        value = (value >> 7) - 1
        encoded.insert(0, (value & 127) | 128)
    return bytes(encoded)


def xor_file(data, offset, substitution):
    return bytes(byte ^ substitution[(offset + i) & 255] for i, byte in enumerate(data))


def dealer_xml(source, original, path, base, variant):
    root = ET.fromstring(source)
    matches = [i for i, car in enumerate(root) if car.tag == "car" and car.get("code") == base]
    if root.tag != "CarData" or len(matches) != 1 or any(car.get("code") == variant for car in root):
        raise ValueError(f"unexpected dealer list: {path}")
    root.insert(matches[0] + 1, ET.Element("car", {"code": variant}))
    updated = ET.tostring(root, encoding="utf-8")
    if len(vol_integer(len(updated))) != len(vol_integer(original)):
        updated = ET.tostring(root, encoding="utf-8", xml_declaration=True)
    if len(vol_integer(len(updated))) != len(vol_integer(original)) and len(updated) > original:
        updated = re.sub(rb">\s+<", b"><", ET.tostring(root, encoding="utf-8"))
    if len(vol_integer(len(updated))) < len(vol_integer(original)):
        updated += b" " * (original - len(updated))
    return updated


def make_edits(iso, volume, extracted, substitution, arcade=None, dlc=True):
    listing = {}
    for line in (extracted / "files.txt").read_text().splitlines():
        match = ENTRY.fullmatch(line)
        if match:
            path, offset, compressed, packed, original = match.groups()
            listing[path] = int(offset, 16), compressed == "True", int(packed, 16), int(original, 16)
    offsets = sorted({entry[0] for entry in listing.values()})

    iso.seek(volume)
    if iso.read(4) != bytes.fromhex("f319d371"):
        raise ValueError("unexpected GT.VOL signature")
    fields = iso.read(32).translate(substitution)
    toc_blocks, data_blocks, _, toc_size = struct.unpack_from("<4I", fields, 12)
    toc_start = (1 + toc_blocks) * 2048
    data_start = toc_start + data_blocks * 2048
    iso.seek(volume + toc_start)
    toc = bytearray(iso.read(toc_size).translate(substitution))
    edits = []

    replacements = {}
    if dlc:
        for filename, (base, variant) in DEALERS.items():
            path = DEALER_DIR / filename
            if not (extracted / "car/thumbnail" / (variant + ".00")).is_file():
                raise ValueError(f"missing stock variant: {variant}")
            source = (extracted / path).read_bytes()
            replacements[path] = dealer_xml(source, len(source), path, base, variant)
    if arcade is not None:
        replacements[ARCADE_PATH] = arcade.read_bytes()
        stock_script = (extracted / ARCADE_PATH).read_bytes()
        if replacements[ARCADE_PATH][:8] != stock_script[:8]:
            raise ValueError("compiled Arcade project has an unexpected bytecode signature")

    for path, updated in replacements.items():
        offset, compressed, packed, original = listing[path.as_posix()]
        if not compressed:
            raise ValueError(f"expected compressed file: {path}")
        source = (extracted / path).read_bytes()
        iso.seek(volume + data_start + offset)
        body = xor_file(iso.read(packed), data_start + offset, substitution)
        if (body[:8] != struct.pack("<Ii", 0xFFF7EEC5, -original) or
                zlib.decompress(body[8:], -15) != source):
            raise ValueError(f"unpacked data does not match the ISO: {path}")
        compressor = zlib.compressobj(level=9, wbits=-15)
        data = struct.pack("<Ii", 0xFFF7EEC5, -len(updated)) + compressor.compress(updated) + compressor.flush()
        if len(vol_integer(len(data))) < len(vol_integer(packed)):
            data += b"\0" * (packed - len(data))
        capacity = offsets[offsets.index(offset) + 1] - offset
        if len(data) > capacity:
            raise ValueError(f"replacement exceeds existing allocation: {path}")

        name = path.name.encode("ascii")
        key = b"\x02" + vol_integer(len(name)) + name + vol_integer(offset // 64)
        old_entry = key + vol_integer(packed) + vol_integer(original)
        new_entry = key + vol_integer(len(data)) + vol_integer(len(updated))
        if toc.count(old_entry) != 1 or len(old_entry) != len(new_entry):
            raise ValueError(f"cannot update volume index in place: {path} ({toc.count(old_entry)=}, {len(old_entry)=}, {len(new_entry)=}, {len(data)=}, {len(updated)=})")
        start = toc.index(old_entry)
        toc[start:start + len(old_entry)] = new_entry
        edits.append((volume + data_start + offset, xor_file(data, data_start + offset, substitution)))
    inverse = bytes(sorted(range(256), key=substitution.__getitem__))
    edits.append((volume + toc_start, bytes(toc).translate(inverse)))
    return edits


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("iso", type=Path)
    parser.add_argument("extracted", type=Path, help="GT.VOL extracted with GTPSPVolTools")
    parser.add_argument("crypto_source", type=Path, help="GTPSPVolTools/VolumeCrypto.cs")
    parser.add_argument("output", type=Path)
    parser.add_argument("--arcade-adc", type=Path, help="compiled Arcade project")
    parser.add_argument("--without-dlc", action="store_true", help="omit official DLC colors")
    args = parser.parse_args()
    if args.without_dlc and args.arcade_adc is None:
        parser.error("--without-dlc requires --arcade-adc")
    if args.output.exists():
        parser.error("output must be a new file")
    with args.iso.open("rb") as source:
        if hashlib.file_digest(source, "sha256").hexdigest() != STOCK_SHA256:
            parser.error("unsupported original ISO fingerprint")
        table = args.crypto_source.read_text().split("SBOX_DECRYPT =", 1)[1].split("];", 1)[0]
        substitution = bytes(int(value, 16) for value in re.findall(r"0x[0-9A-Fa-f]+", table))
        if len(set(substitution)) != 256:
            parser.error("invalid volume substitution table")

        image = pycdlib.PyCdlib()
        image.open(str(args.iso))
        try:
            volume = image.get_record(iso_path="/PSP_GAME/USRDIR/GT.VOL").extent_location() * 2048
        finally:
            image.close()
        edits = make_edits(
            source, volume, args.extracted, substitution, args.arcade_adc, not args.without_dlc,
        )
        source.seek(0)
        with args.output.open("xb") as output:
            shutil.copyfileobj(source, output, 1024 * 1024)
            for offset, data in edits:
                output.seek(offset)
                output.write(data)


if __name__ == "__main__":
    main()
