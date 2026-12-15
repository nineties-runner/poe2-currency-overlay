# PoE2 Currency Overlay

A lightweight, **100% passive** Windows click-through overlay for **Path of Exile 2** that highlights Currency and stackable categories in your `12×5` inventory so you can quickly `Ctrl+Click` them into your Guild Stash or Personal Stash.

- **No memory reading, no DLL injection, no game file modification.**
- **No macros, no auto-clicking, no global mouse/keyboard hooks.**
- **Zero-stutter architecture:** runs on a background thread, sizes the overlay strictly to your inventory grid, and hides completely during gameplay.
- **Adaptive multi-monitor & multi-resolution support:** automatically detects when your Inventory / Guild Stash is open on 1080p, 1440p, 4K, or ultrawide.

## Quick Start

1. Download the latest release zip from **Releases** and extract it anywhere.
2. Run `poe2-currency-overlay.exe` (appears in the Windows system tray).
3. Open your Inventory or Guild Stash in Path of Exile 2 — Currency items highlight automatically with smooth fade-in/fade-out transitions.

## Controls & Settings

Right-click the tray icon for **Settings** or **Exit**, or press the **Settings** hotkey (`Ctrl+Shift+O` by default) to open the PoE2-styled Settings window.

Default hotkeys (all customizable in Settings or `config.ini`, set to `none` to disable):
- `Ctrl+Shift+O` — Open **Settings** (opacity, categories, hotkeys, grid mode, debug HUD)
- `F6` — Pause / Resume auto-highlighting
- `F9` — Toggle **Debug HUD** (shows window geometry, grid lock, per-cell scores, timings)
- `F10` — Freeze overlay (makes it visible to screenshot tools like Flameshot)
- Manual Calibrate / Add Custom Icon — disabled (`none`) by default; can be bound in Settings

## Updating Icons

To refresh icons from the official PoE2 static trade API:
```bash
python scripts/fetch_icons.py
```

## Building from Source (MSYS2 / MinGW-w64)

```bash
windres src/app.rc -O coff -o app.res
g++ -O3 -std=c++17 -Wall -Wextra -DUNICODE -D_UNICODE -mwindows -municode \
    src/main.cpp src/overlay.cpp src/settings_ui.cpp src/matcher.cpp src/detector.cpp src/config.cpp app.res \
    -o poe2-currency-overlay.exe -lgdiplus -lgdi32 -luser32 -lshell32 -lcomctl32 -ldwmapi \
    -static -static-libgcc -static-libstdc++
```
