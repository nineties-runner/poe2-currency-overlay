#!/usr/bin/env python3
import concurrent.futures
import json
import os
import re
import sys
import time
import urllib.request
from pathlib import Path

API_URL = "https://www.pathofexile.com/api/trade2/data/static"
CDN_BASE = "https://web.poecdn.com"
USER_AGENT = "poe2-currency-overlay/1.0"

TARGET_CATEGORIES = [
    "Currency",
    "Fragments",
    "Forgemarks",
    "Verisium",
    "Runes",
    "Expedition",
    "Vaal",
    "Delirium",
    "Breach",
    "Ritual",
    "Abyss",
    "Essences",
    "UncutGems",
    "Waystones",
]

PNG_SIG = b"\x89PNG\r\n\x1a\n"


def safe_filename(item_id: str) -> str:
    s = re.sub(r"[^a-zA-Z0-9._-]+", "_", item_id.strip())
    return s.strip("_") or "item"


def is_valid_png(path: Path) -> bool:
    try:
        if not path.is_file() or path.stat().st_size < 32:
            return False
        with path.open("rb") as f:
            return f.read(8) == PNG_SIG
    except OSError:
        return False


def download_one(task):
    category, item_id, name, image_path, out_path, rel_path = task
    if is_valid_png(out_path):
        return (category, item_id, name, rel_path, "skipped")

    url = image_path if image_path.startswith("http") else (CDN_BASE + image_path)
    out_path.parent.mkdir(parents=True, exist_ok=True)

    last_err = None
    for attempt in range(3):
        try:
            req = urllib.request.Request(url, headers={"User-Agent": USER_AGENT})
            with urllib.request.urlopen(req, timeout=15) as resp:
                data = resp.read()
            if not data.startswith(PNG_SIG):
                raise ValueError(f"Not a PNG from {url}")
            tmp_path = out_path.with_suffix(".png.tmp")
            tmp_path.write_bytes(data)
            tmp_path.replace(out_path)
            return (category, item_id, name, rel_path, "downloaded")
        except Exception as e:
            last_err = e
            time.sleep(0.4 * (attempt + 1))

    return (category, item_id, name, rel_path, f"error: {last_err}")


def main() -> int:
    root = Path(__file__).resolve().parent.parent
    icons_dir = root / "icons"
    icons_dir.mkdir(parents=True, exist_ok=True)
    (icons_dir / "Custom").mkdir(parents=True, exist_ok=True)

    print(f"Fetching PoE2 static data from {API_URL}...")
    req = urllib.request.Request(API_URL, headers={"User-Agent": USER_AGENT})
    with urllib.request.urlopen(req, timeout=20) as resp:
        payload = json.loads(resp.read().decode("utf-8"))

    groups = {g["id"]: g for g in payload.get("result", []) if "id" in g}

    tasks = []
    seen_urls = set()

    for cat in TARGET_CATEGORIES:
        group = groups.get(cat)
        if not group:
            print(f"Warning: category '{cat}' not found in API response")
            continue
        for entry in group.get("entries", []):
            item_id = str(entry.get("id", "")).strip()
            name = str(entry.get("text", item_id)).replace("\t", " ").strip()
            image_path = str(entry.get("image", "")).strip()
            if not item_id or not image_path:
                continue
            # Deduplicate identical icon URLs globally (keep first category/name)
            if image_path in seen_urls:
                continue
            seen_urls.add(image_path)

            fname = f"{safe_filename(item_id)}.png"
            out_path = icons_dir / cat / fname
            rel_path = f"icons/{cat}/{fname}"
            tasks.append((cat, item_id, name, image_path, out_path, rel_path))

    print(f"Prepared {len(tasks)} unique icons across {len(TARGET_CATEGORIES)} categories.")

    results = []
    with concurrent.futures.ThreadPoolExecutor(max_workers=8) as pool:
        for res in pool.map(download_one, tasks):
            results.append(res)

    downloaded = sum(1 for r in results if r[4] == "downloaded")
    skipped = sum(1 for r in results if r[4] == "skipped")
    errors = [r for r in results if r[4].startswith("error:")]

    manifest_lines = []
    for cat, item_id, name, rel_path, status in results:
        if status in ("downloaded", "skipped"):
            manifest_lines.append(f"{cat}\t{item_id}\t{name}\t{rel_path}\n")

    manifest_path = icons_dir / "manifest.tsv"
    with manifest_path.open("w", encoding="utf-8", newline="\n") as f:
        f.writelines(manifest_lines)

    print(f"Done: {downloaded} downloaded, {skipped} cached, {len(errors)} errors.")
    print(f"Manifest written to {manifest_path} ({len(manifest_lines)} entries).")
    if errors:
        for err in errors[:10]:
            print(f"  ERROR [{err[0]}/{err[1]}]: {err[4]}", file=sys.stderr)
        return 1 if len(manifest_lines) == 0 else 0
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
