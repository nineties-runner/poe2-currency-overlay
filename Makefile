CXX := C:/msys64/mingw64/bin/g++.exe
WINDRES := C:/msys64/mingw64/bin/windres.exe
CXXFLAGS := -O3 -std=c++17 -Wall -Wextra -DUNICODE -D_UNICODE
LDFLAGS := -lgdiplus -lgdi32 -luser32 -lshell32 -lcomctl32 -ldwmapi -lwinhttp -static -static-libgcc -static-libstdc++

all: poe2-currency-overlay.exe test_matcher.exe

assets/icons_pack.bin: icons/manifest.tsv scripts/pack_icons.py
	python scripts/pack_icons.py

app.res: src/app.rc assets/app.ico assets/fonts/Fontin-SmallCaps.ttf assets/fonts/Fontin-Regular.ttf assets/icons_pack.bin
	$(WINDRES) src/app.rc -O coff -o $@

poe2-currency-overlay.exe: src/main.cpp src/overlay.cpp src/settings_ui.cpp src/ui_font.cpp src/updater.cpp src/matcher.cpp src/detector.cpp src/config.cpp app.res
	$(CXX) $(CXXFLAGS) -mwindows -municode $^ -o $@ $(LDFLAGS)

test_matcher.exe: src/test_matcher.cpp src/updater.cpp src/matcher.cpp src/detector.cpp src/config.cpp
	$(CXX) $(CXXFLAGS) -mconsole $^ -o $@ $(LDFLAGS)

clean:
	rm -f poe2-currency-overlay.exe test_matcher.exe app.res
