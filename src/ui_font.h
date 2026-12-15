#pragma once

#include <windows.h>
#include <gdiplus.h>

class UiFonts {
public:
    static void init(HINSTANCE hInst);
    static void shutdown();

    static const Gdiplus::FontFamily* smallcaps();
    static const Gdiplus::FontFamily* regular();
};

void draw_poe_string(Gdiplus::Graphics& g,
                     const wchar_t* text,
                     const Gdiplus::Font& font,
                     const Gdiplus::RectF& rc,
                     const Gdiplus::StringFormat& fmt,
                     Gdiplus::Color color,
                     float shadow_offset = 1.2f,
                     Gdiplus::Color shadow_color = Gdiplus::Color(175, 0, 0, 0));
