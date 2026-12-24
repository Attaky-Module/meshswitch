"""Collect the five flash parts, check them against the partition rules and write flash_args."""
import argparse
import hashlib
import shutil
import struct
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
APP, DATA = 0, 1
FROZEN = ROOT / "partitions.sha256"   # the released partition table
CHOOSER_LIMIT = 400 * 1024
APPS = [("Meshtastic", 0x10), ("WadaMesh", 0x11), ("chooser", 0x20)]


def parse_table(raw):
    rows = []
    for i in range(0, len(raw), 32):
        magic, kind, sub, offset, size, label, _ = struct.unpack("<HBBII16sI", raw[i:i + 32])
        if magic != 0x50AA:
            break
        rows.append((label.rstrip(b"\0").decode(), kind, sub, offset, size))
    return rows


def check_table(rows):
    errors = []
    if len([r for r in rows if r[1] == DATA and r[2] == 0x82]) != 1:
        errors.append("exactly one partition may have data subtype 0x82 (WadaMesh takes the first)")
    if len([r for r in rows if r[1] == DATA and r[0] == "spiffs"]) != 1:
        errors.append("exactly one data partition may be named spiffs (Meshtastic looks it up by name)")
    if [r[0] for r in rows if r[1] == DATA and r[2] == 0x02] != ["nvs", "wadanvs"]:
        errors.append("the settings partitions must be listed as nvs (Meshtastic), then wadanvs (WadaMesh)")
    if sorted((r[0], r[2]) for r in rows if r[1] == APP) != APPS:
        errors.append("app partitions must be exactly Meshtastic=ota_0, WadaMesh=ota_1, chooser=test")
    slots = {r[2]: r for r in rows if r[1] == APP and r[2] in (0x10, 0x11)}
    if len(slots) != 2 or slots[0x11][4] <= slots[0x10][4]:
        errors.append("the WadaMesh slot must be larger than the Meshtastic slot")
    end = 0x9000
    for name, _, _, offset, size in sorted(rows, key=lambda r: r[3]):
        if offset < end:
            errors.append(f"{name} overlaps the partition before it")
        end = offset + size
    if end > 0x1000000:
        errors.append("the table runs past 16 MB")
    return errors


def check_image(name, raw, limit):
    errors = []
    if len(raw) > limit:
        errors.append(f"{name} is {len(raw)} bytes, limit {limit}")
    if raw[:1] != b"\xe9" or struct.unpack_from("<H", raw, 12)[0] != 9:
        errors.append(f"{name} is not an ESP32-S3 image")
    elif raw[2] != 2 or raw[3] != 0x4F:
        errors.append(f"{name} is not built for DIO, 80 MHz, 16 MB flash")
    if str(Path.home()).encode() in raw:
        errors.append(f"{name} contains a path of this computer")
    return errors


def main():
    p = argparse.ArgumentParser()
    p.add_argument("--bootloader", type=Path, default=ROOT / "bootloader/build/bootloader/bootloader.bin")
    p.add_argument("--table", type=Path, default=ROOT / "bootloader/build/partition_table/partition-table.bin")
    p.add_argument("--chooser", type=Path, default=ROOT / "chooser/build/meshswitch_chooser.bin")
    p.add_argument("--meshtastic", type=Path, required=True)
    p.add_argument("--wadamesh", type=Path, required=True)
    p.add_argument("--meshtastic-sha256")
    p.add_argument("--wadamesh-sha256")
    p.add_argument("--out", type=Path, required=True)
    a = p.parse_args()

    table = a.table.read_bytes()
    rows = parse_table(table)
    errors = check_table(rows)
    digest = hashlib.sha256(table).hexdigest()
    if FROZEN.read_text().strip() != digest:
        errors.append("the partition table differs from the released one")

    at = {r[0]: r for r in rows}
    parts = [("bootloader.bin", 0x0, a.bootloader, 0x8000), ("partition-table.bin", 0x8000, a.table, 0x1000)]
    for name, label, path in (("chooser.bin", "chooser", a.chooser), ("meshtastic.bin", "Meshtastic", a.meshtastic),
                              ("wadamesh.bin", "WadaMesh", a.wadamesh)):
        parts.append((name, at[label][3], path, CHOOSER_LIMIT if label == "chooser" else at[label][4]))
    for name, _, path, limit in parts:
        if name != "partition-table.bin":
            errors += check_image(name, path.read_bytes(), limit)
    for path, want in ((a.meshtastic, a.meshtastic_sha256), (a.wadamesh, a.wadamesh_sha256)):
        if want and hashlib.sha256(path.read_bytes()).hexdigest() != want.lower():
            errors.append(f"{path.name} is not the expected build")
    if errors:
        sys.exit("\n".join("ERROR: " + e for e in errors))

    a.out.mkdir(parents=True, exist_ok=True)
    args = ["--flash_mode dio --flash_freq 80m --flash_size 16MB"]
    for name, offset, path, _ in parts:
        shutil.copyfile(path, a.out / name)
        args.append(f"0x{offset:x} {name}")
        print(f"0x{offset:06x} {path.stat().st_size:8d} {name}")
    (a.out / "flash_args").write_text("\n".join(args) + "\n")
    print("table sha256", digest)


if __name__ == "__main__":
    main()
