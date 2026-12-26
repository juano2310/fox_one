#!/usr/bin/env python3
"""Turns the two ESP-IDF builds into the files a release holds.

    python firmware/scripts/pack_release.py <version> <S3 build folder> <H2 build folder> <output folder>

Writes the main processor's firmware in parts (fox-one-bootloader.bin, -partitions.bin, -app.bin) with
manifest.json, which the web installer reads, fox-one-full.bin (all of it, for address 0), and
fox-one-radio.bin (all of the ESP32-H2's, for address 0). The parts leave out the settings between them,
so writing them keeps the pairing code and the paired phones; writing fox-one-full.bin clears both.
"""
import hashlib
import json
import pathlib
import sys

NAMES = {"bootloader": ("fox-one-bootloader.bin", "Bootloader"),
         "partition-table": ("fox-one-partitions.bin", "Partition table"),
         "app": ("fox-one-app.bin", "Firmware")}


def read(build, chip, version):
    """[(name, offset, bytes)] of one build, in the order they lie in flash."""
    info = json.loads((build / "flasher_args.json").read_text())
    if info["extra_esptool_args"]["chip"] != chip:
        sys.exit(f"{build} is a build for {info['extra_esptool_args']['chip']}, not {chip}")
    parts = [(name, int(info[name]["offset"], 0), (build / info[name]["file"]).read_bytes()) for name in NAMES]
    if version.encode() not in parts[-1][2]:
        sys.exit(f"{build} does not say it is version {version}")
    flash = info["flash_settings"]["flash_size"]
    return sorted(parts, key=lambda part: part[1]), int(flash.removesuffix("MB")) * 1024 * 1024


def joined(parts):
    image = bytearray()
    for name, offset, data in parts:
        if offset < len(image):
            sys.exit(f"{name} overlaps what is before it")
        image += b"\xff" * (offset - len(image)) + data
    return bytes(image)


def main():
    if len(sys.argv) != 5:
        sys.exit(__doc__)
    version, out = sys.argv[1], pathlib.Path(sys.argv[4])
    s3, flash = read(pathlib.Path(sys.argv[2]), "esp32s3", version)
    h2, _ = read(pathlib.Path(sys.argv[3]), "esp32h2", version)
    out.mkdir(parents=True, exist_ok=True)
    manifest = {"version": version, "chip": "ESP32-S3", "flash": flash, "parts": []}
    for name, offset, data in s3:
        file, title = NAMES[name]
        (out / file).write_bytes(data)
        manifest["parts"].append({"file": file, "title": title, "offset": offset, "size": len(data),
                                  "sha256": hashlib.sha256(data).hexdigest()})
    (out / "manifest.json").write_text(json.dumps(manifest, indent=2) + "\n")
    (out / "fox-one-full.bin").write_bytes(joined(s3))
    (out / "fox-one-radio.bin").write_bytes(joined(h2))
    for path in sorted(out.iterdir()):
        print(f"{path.stat().st_size:>9}  {path.name}")


if __name__ == "__main__":
    main()
