#include "ui_font.h"

#include <memory>
#include <vector>

namespace {

struct FontStore {
    std::unique_ptr<Gdiplus::PrivateFontCollection> sc_coll;
    std::unique_ptr<Gdiplus::PrivateFontCollection> reg_coll;
    std::unique_ptr<Gdiplus::FontFamily> sc_family;
    std::unique_ptr<Gdiplus::FontFamily> reg_family;
    std::unique_ptr<Gdiplus::FontFamily> fallback_serif;
    std::unique_ptr<Gdiplus::FontFamily> fallback_sans;
};

FontStore g_fonts;

std::unique_ptr<Gdiplus::FontFamily> load_mem_font(
    HINSTANCE hInst, int res_id, std::unique_ptr<Gdiplus::PrivateFontCollection>& coll) {
    HRSRC hRes = FindResourceW(hInst, MAKEINTRESOURCEW(res_id), RT_RCDATA);
    if (!hRes) return nullptr;
    HGLOBAL hMem = LoadResource(hInst, hRes);
    if (!hMem) return nullptr;
    void* data = LockResource(hMem);
    DWORD size = SizeofResource(hInst, hRes);
    if (!data || size == 0) return nullptr;

    coll = std::make_unique<Gdiplus::PrivateFontCollection>();
    if (coll->AddMemoryFont(data, static_cast<INT>(size)) != Gdiplus::Ok) {
        coll.reset();
        return nullptr;
    }

    INT count = coll->GetFamilyCount();
    if (count <= 0) {
        coll.reset();
        return nullptr;
    }

    std::vector<Gdiplus::FontFamily> fams(static_cast<size_t>(count));
    INT found = 0;
    if (coll->GetFamilies(count, fams.data(), &found) != Gdiplus::Ok || found <= 0) {
        coll.reset();
        return nullptr;
    }
    return std::unique_ptr<Gdiplus::FontFamily>(fams[0].Clone());
}

}  // namespace

void UiFonts::init(HINSTANCE hInst) {
    g_fonts.fallback_serif = std::make_unique<Gdiplus::FontFamily>(L"Georgia");
    g_fonts.fallback_sans = std::make_unique<Gdiplus::FontFamily>(L"Segoe UI");
    g_fonts.sc_family = load_mem_font(hInst, 201, g_fonts.sc_coll);
    g_fonts.reg_family = load_mem_font(hInst, 202, g_fonts.reg_coll);
}

void UiFonts::shutdown() {
    g_fonts.sc_family.reset();
    g_fonts.reg_family.reset();
    g_fonts.sc_coll.reset();
    g_fonts.reg_coll.reset();
    g_fonts.fallback_serif.reset();
    g_fonts.fallback_sans.reset();
}

const Gdiplus::FontFamily* UiFonts::smallcaps() {
    return g_fonts.sc_family ? g_fonts.sc_family.get() : g_fonts.fallback_serif.get();
}

const Gdiplus::FontFamily* UiFonts::regular() {
    return g_fonts.reg_family ? g_fonts.reg_family.get() : g_fonts.fallback_sans.get();
}

void draw_poe_string(Gdiplus::Graphics& g,
                     const wchar_t* text,
                     const Gdiplus::Font& font,
                     const Gdiplus::RectF& rc,
                     const Gdiplus::StringFormat& fmt,
                     Gdiplus::Color color,
                     float shadow_offset,
                     Gdiplus::Color shadow_color) {
    g.SetTextRenderingHint(Gdiplus::TextRenderingHintAntiAlias);
    if (shadow_offset != 0.0f) {
        Gdiplus::SolidBrush sh(shadow_color);
        Gdiplus::RectF sh_rc(rc.X + shadow_offset, rc.Y + shadow_offset, rc.Width, rc.Height);
        g.DrawString(text, -1, &font, sh_rc, &fmt, &sh);
    }
    Gdiplus::SolidBrush fg(color);
    g.DrawString(text, -1, &font, rc, &fmt, &fg);
}
