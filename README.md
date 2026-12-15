# PoE2 Currency Overlay

A lightweight, **100% passive** single-file Windows click-through overlay for **Path of Exile 2** that highlights Currency and stackable categories in your `12×5` inventory so you can quickly `Ctrl+Click` them into your Guild Stash or Personal Stash.

- **Single portable `.exe`:** all 583+ currency icons and PoE2 Fontin fonts are embedded directly into `poe2-currency-overlay.exe` — no installer, no zip extraction, no clutter next to the executable.
- **No memory reading, no DLL injection, no game file modification.**
- **No macros, no auto-clicking, no global mouse/keyboard hooks.**
- **Zero-stutter architecture:** runs on a background thread, sizes the overlay strictly to your inventory grid, and hides completely during gameplay.
- **Adaptive multi-monitor & multi-resolution support:** automatically detects when your Inventory / Guild Stash is open on 1080p, 1440p, 4K, or ultrawide.
- **Built-in OTA Updates:** automatically syncs new PoE2 league currencies/icons from the official PoE2 Trade API and checks GitHub Releases for 1-click self-updates.

## Quick Start

1. Download **`poe2-currency-overlay.exe`** from the latest **Releases** page and place it anywhere.
2. Run `poe2-currency-overlay.exe` (appears in the Windows system tray).
3. Open your Inventory or Guild Stash in Path of Exile 2 — Currency items highlight automatically with smooth fade-in/fade-out transitions.

Settings and synced icons are stored cleanly in `%LOCALAPPDATA%\PoE2CurrencyOverlay\` (accessible via **Options → Debug → Open Folder**).

## Controls & Options

Right-click the tray icon for **Settings** or **Exit**, or press `Ctrl+Shift+O` to open the PoE2-styled **Options** window (`General` | `Hotkeys` | `Categories` | `Debug`). All changes apply live in real time.

Default hotkeys (all customizable in **Options → Hotkeys**, set to `none` to disable):
- `Ctrl+Shift+O` — Open **Options**
- `F6` — Pause / Resume auto-highlighting
- `F9` — Toggle **Debug HUD** (shows window geometry, grid lock, per-cell scores, timings)
- `F10` — Freeze overlay (makes it visible to screenshot tools like Flameshot)
- Manual Calibrate / Add Custom Icon — disabled (`none`) by default; can be bound in **Hotkeys** or triggered from **Debug**

## Building from Source (MSYS2 / MinGW-w64)

```bash
python scripts/pack_icons.py
windres src/app.rc -O coff -o app.res
g++ -O3 -std=c++17 -Wall -Wextra -DUNICODE -D_UNICODE -mwindows -municode \
    src/main.cpp src/overlay.cpp src/settings_ui.cpp src/ui_font.cpp src/updater.cpp \
    src/matcher.cpp src/detector.cpp src/config.cpp app.res \
    -o poe2-currency-overlay.exe -lgdiplus -lgdi32 -luser32 -lshell32 -lcomctl32 -ldwmapi -lwinhttp \
    -static -static-libgcc -static-libstdc++
```
