#!/usr/bin/env python3
import struct
from pathlib import Path
from PIL import Image


def main() -> int:
    root = Path(__file__).resolve().parent.parent
    manifest = root / "icons" / "manifest.tsv"
    if not manifest.is_file():
        raise FileNotFoundError(f"Missing {manifest}")

    entries = []
    with manifest.open("r", encoding="utf-8") as f:
        for line in f:
            line = line.strip()
            if not line:
                continue
            parts = line.split("\t")
            if len(parts) < 4:
                continue
            cat, item_id, name, rel_path = parts[0], parts[1], parts[2], parts[3]
            png_path = root / rel_path
            if not png_path.is_file():
                continue
            im = Image.open(png_path).convert("RGBA").resize((32, 32), Image.Resampling.BICUBIC)
            r, g, b, a = im.split()
            bgra = Image.merge("RGBA", (b, g, r, a)).tobytes()
            entries.append((cat.encode("utf-8"), item_id.encode("utf-8"), name.encode("utf-8"), bgra))

    out_path = root / "assets" / "icons_pack.bin"
    out_path.parent.mkdir(parents=True, exist_ok=True)
    with out_path.open("wb") as out:
        out.write(b"POE2ICN1")
        out.write(struct.pack("<I", len(entries)))
        for cat_b, id_b, name_b, bgra in entries:
            out.write(struct.pack("<H", len(cat_b)))
            out.write(cat_b)
            out.write(struct.pack("<H", len(id_b)))
            out.write(id_b)
            out.write(struct.pack("<H", len(name_b)))
            out.write(name_b)
            out.write(bgra)

    print(f"Packed {len(entries)} icons into {out_path} ({out_path.stat().st_size / (1024 * 1024):.2f} MB)")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
