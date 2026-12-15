#!/usr/bin/env python3
from pathlib import Path
import numpy as np
from PIL import Image, ImageChops, ImageDraw, ImageFilter


def find_tile_bounds(arr: np.ndarray):
    # Scan middle row and column to find the bright thin rim of the rounded-square tile
    h, w, _ = arr.shape
    lum = 0.299 * arr[:, :, 0] + 0.587 * arr[:, :, 1] + 0.114 * arr[:, :, 2]

    mid_row = lum[h // 2, :]
    mid_col = lum[:, w // 2]

    # Outer background is ~15-20; rim peaks around 45-65
    left = next((x for x in range(40, w // 3) if mid_row[x] > 38), 168)
    right = next((x for x in range(w - 40, 2 * w // 3, -1) if mid_row[x] > 38), w - 168)
    top = next((y for y in range(40, h // 3) if mid_col[y] > 38), 168)
    bottom = next((y for y in range(h - 40, 2 * h // 3, -1) if mid_col[y] > 38), h - 168)

    # Make it a centered square
    side = max(right - left, bottom - top)
    cx = (left + right) // 2
    cy = (top + bottom) // 2
    half = side // 2
    return (cx - half, cy - half, cx + half, cy + half)


def main() -> int:
    root = Path(__file__).resolve().parent.parent
    src_path = root / "assets" / "variants" / "v2_rhombus.png"
    if not src_path.is_file():
        raise FileNotFoundError(f"Missing {src_path}")

    src = Image.open(src_path).convert("RGBA")
    arr = np.array(src, dtype=np.float32)
    box = find_tile_bounds(arr)
    print(f"Detected tile bounds: {box}")

    cropped = src.crop(box)

    canvas_size = 256
    tile_size = 244
    margin = (canvas_size - tile_size) // 2

    tile = cropped.resize((tile_size, tile_size), Image.Resampling.LANCZOS)

    # Add subtle warm golden glow inside the tile
    glow = Image.new("RGBA", (tile_size, tile_size), (0, 0, 0, 0))
    gdraw = ImageDraw.Draw(glow)
    gdraw.ellipse((42, 34, tile_size - 42, tile_size - 34), fill=(220, 170, 65, 24))
    glow = glow.filter(ImageFilter.GaussianBlur(radius=34))
    tile = Image.alpha_composite(tile, glow)

    # Antialiased 4x supersampled rounded-square mask
    ss = 4
    mask_ss = Image.new("L", (tile_size * ss, tile_size * ss), 0)
    mdraw = ImageDraw.Draw(mask_ss)
    radius = 52
    mdraw.rounded_rectangle((0, 0, tile_size * ss - 1, tile_size * ss - 1),
                            radius=radius * ss, fill=255)
    mask = mask_ss.resize((tile_size, tile_size), Image.Resampling.LANCZOS)

    canvas = Image.new("RGBA", (canvas_size, canvas_size), (0, 0, 0, 0))
    canvas.paste(tile, (margin, margin), mask)

    out_preview = root / "assets" / "app_preview.png"
    canvas.save(out_preview, format="PNG")

    out_ico = root / "assets" / "app.ico"
    sizes = [(16, 16), (24, 24), (32, 32), (48, 48), (64, 64), (128, 128), (256, 256)]
    canvas.save(out_ico, format="ICO", sizes=sizes)
    print(f"Generated {out_ico} ({out_ico.stat().st_size} bytes) and {out_preview}")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
