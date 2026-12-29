// The panel, the song card and the line under the radio wheel: layout, focus and
// painting, in the look of the game's own radio wheel: narrow capitals, square
// tiles, white for what is selected. No game code here, so the preview tool can
// draw the same pictures.
#pragma once
#include <windows.h>
#include <d2d1.h>
#include <dwrite.h>
#include <math.h>
#include <string>
#include <algorithm>
#include <vector>
#include "shared.h"
#include "logo.h"

// Each service has its own colours and its own way to lay out the top of the panel.
enum Look { PLAIN, ROUND, MIRRORED };
struct Theme { const wchar_t *name, *about; uint32_t accent, head; Look look; };
static const Theme THEMES[SERVICES] = {
    {L"YouTube Music", L"Plays with or without an account", 0xFF2A3F, 0x2C1B22, PLAIN},
    {L"Spotify", L"Look around, or sign in to play. Free works", 0x1ED760, 0x15281D, ROUND},
    {L"Apple Music", L"Beta. Full songs need a subscription", 0xFF4E6B, 0x30202B, MIRRORED},
};

#ifndef PANEL_FONT
#define PANEL_FONT L"Bahnschrift" // comes with Windows
#endif

// Up and down walk through these, top to bottom; the list is where it starts.
enum Focus { ON_SERVICE, ON_VOLUME, ON_SEEK, ON_CONTROLS, ON_BOX, ON_LIST, ON_KEYS };
enum Control { C_SHUFFLE, C_PREV, C_PLAY, C_NEXT, C_REPEAT, C_LIKE, CONTROLS };
enum Hints { KEYBOARD, PLAYSTATION, XBOX };
struct Ui {
    int focus = ON_LIST, before = ON_LIST, tab = VIEW_HOME, row = 0, top = 0, key = 10, control = C_PLAY;
    // before: where the jump to the volume came from
    int service = SV_NONE, choice = 0; // the one in use, and the one the cursor is on in the header
    std::wstring query;
    int hints = KEYBOARD; // whose buttons to name
    int radio = 0;        // 0 no radio part, 1 not on our station, 2 on it
    bool operator==(const Ui &o) const { // before is not on the picture
        return focus == o.focus && tab == o.tab && row == o.row && top == o.top && key == o.key && control == o.control && service == o.service && choice == o.choice &&
            hints == o.hints && radio == o.radio && query == o.query;
    }
};
enum { KEY_COLS = 10, KEY_COUNT = 40 };
static const wchar_t KEYS[] = L"1234567890qwertyuiopasdfghjkl\'zxcvbnm-.&"; // the on-screen keyboard

static const float PANEL_W = 430, BODY_H = 750, STATUS_H = 26, PANEL_H = BODY_H + STATUS_H, CARD_W = 400, CARD_H = 92;
// Under the wheel's own text, at the middle of the screen. LINE_Y: its top on a screen 1080 high.
static const float LINE_W = 900, LINE_H = 152, LINE_Y = 200;
static const int ROWS = 8;
// A page open on top of the tab has its name above the list; the search tab itself has its box there.
static inline bool choosing(const Ui &u) { return u.service < 0; } // nothing chosen yet: the panel asks
static inline bool in_page(const Ui &u, const FmState &s) { return !choosing(u) && s.view == u.tab && s.depth > 0; }
static inline bool has_box(const Ui &u, const FmState &s) { return !choosing(u) && u.tab == VIEW_SEARCH && !in_page(u, s); }
static inline int rows_shown(const Ui &u, const FmState &s) { return ROWS - (has_box(u, s) || in_page(u, s) ? 1 : 0); }
// The library shows one "Sign in" row until an account is linked.
static inline bool sign_in_row(const Ui &u, const FmState &s) { return !choosing(u) && u.tab == VIEW_LIBRARY && !in_page(u, s) && !(s.flags & F_SIGNED_IN) && (s.flags & F_READY); }
static inline bool panel_told(const FmState &s, ULONGLONG now) { return s.told[0] && now - s.told_tick < 3000; } // a word from the player, for a moment
static inline int list_count(const Ui &u, const FmState &s) { return choosing(u) ? SERVICES : sign_in_row(u, s) ? 1 : s.view == u.tab ? s.count : 0; }

class Painter {
    ID2D1Factory *d2d = nullptr;
    IDWriteFactory *dw = nullptr;
    struct Font { float size; bool bold; IDWriteTextFormat *f; IDWriteInlineObject *dots; };
    std::vector<Font> fonts;
    ID2D1DCRenderTarget *rt = nullptr;
    ID2D1SolidColorBrush *brush = nullptr;
    ID2D1Bitmap *art = nullptr, *own = nullptr; // the cover, and our logo
    float zoom = 1;
    uint32_t accent = 0xFFFFFF;
    uint32_t art_gen = 0;
    HDC dc = nullptr;
    HBITMAP dib = nullptr;
    HGDIOBJ stock = nullptr;
    void *bits = nullptr;
    int w = 0, h = 0;

    void colour(uint32_t rgb, float a = 1) { brush->SetColor(D2D1::ColorF(rgb, a)); }
    void box(float x, float y, float bw, float bh, float r, uint32_t rgb, float a = 1) {
        colour(rgb, a);
        rt->FillRoundedRectangle(D2D1::RoundedRect(D2D1::RectF(x, y, x + bw, y + bh), r, r), brush);
    }
    void outline(float x, float y, float bw, float bh) {
        colour(WHITE);
        rt->DrawRectangle(D2D1::RectF(x, y, x + bw, y + bh), brush, 2.5f);
    }
    // A bar as under the wheel's tiles: grey, white as far as it goes, and a block on the end while it is selected.
    void bar(float x, float y, float bw, float part, bool on) {
        const float high = on ? 6 : 4;
        box(x, y - high / 2, bw, high, 0, WHITE, 0.25f);
        if (part > 0) box(x, y - high / 2, bw * part, high, 0, accent);
        if (on) box(x + bw * part - 5, y - 9, 10, 18, 0, WHITE);
    }
    enum { LEFT, CENTRE, RIGHT };
    // The game's own font can't be had out here; this one, narrow, is Windows' closest.
    const Font *font(float size, bool bold) {
        for (const Font &o : fonts) if (o.size == size && o.bold == bold) return &o;
        Font n = {size, bold, nullptr, nullptr};
        if (FAILED(dw->CreateTextFormat(PANEL_FONT, nullptr, bold ? DWRITE_FONT_WEIGHT_BOLD : DWRITE_FONT_WEIGHT_SEMI_BOLD, DWRITE_FONT_STYLE_NORMAL, DWRITE_FONT_STRETCH_CONDENSED, size, L"en-us", &n.f))) return nullptr;
        n.f->SetWordWrapping(DWRITE_WORD_WRAPPING_NO_WRAP);
        dw->CreateEllipsisTrimmingSign(n.f, &n.dots);
        fonts.push_back(n);
        return &fonts.back();
    }
    IDWriteTextLayout *layout(std::wstring s, float tw, float size, bool bold) { // in capitals
        const Font *f = s.empty() ? nullptr : font(size, bold);
        IDWriteTextLayout *l = nullptr;
        if (!f) return nullptr;
        CharUpperBuffW(&s[0], (DWORD)s.size());
        if (FAILED(dw->CreateTextLayout(s.c_str(), (UINT32)s.size(), f->f, tw, size * 1.5f, &l))) return nullptr;
        DWRITE_TRIMMING trim = {DWRITE_TRIMMING_GRANULARITY_CHARACTER, 0, 0};
        if (f->dots) l->SetTrimming(&trim, f->dots);
        return l;
    }
    void text(const std::wstring &s, float x, float y, float tw, float size, uint32_t rgb, float a = 1, bool bold = false, int align = LEFT, bool edge = false) {
        IDWriteTextLayout *l = layout(s, tw, size, bold);
        if (!l) return;
        l->SetTextAlignment(align == CENTRE ? DWRITE_TEXT_ALIGNMENT_CENTER : align == RIGHT ? DWRITE_TEXT_ALIGNMENT_TRAILING : DWRITE_TEXT_ALIGNMENT_LEADING);
        if (edge) { // the thin black edge of the wheel's own text
            colour(0, a * .8f);
            for (int i = 0; i < 8; i++) rt->DrawTextLayout(D2D1::Point2F(x + 1.5f * cosf(i * .7854f), y + 1.5f * sinf(i * .7854f)), l, brush, D2D1_DRAW_TEXT_OPTIONS_CLIP);
        }
        colour(rgb, a);
        rt->DrawTextLayout(D2D1::Point2F(x, y), l, brush, D2D1_DRAW_TEXT_OPTIONS_CLIP);
        l->Release();
    }
    float width(const std::wstring &s, float size, bool bold = false) {
        DWRITE_TEXT_METRICS m = {};
        if (IDWriteTextLayout *l = layout(s, 2000, size, bold)) { l->GetMetrics(&m); l->Release(); }
        return m.width;
    }
    template <class F> void shape(F draw) {
        ID2D1PathGeometry *g = nullptr;
        ID2D1GeometrySink *s = nullptr;
        if (FAILED(d2d->CreatePathGeometry(&g))) return;
        if (SUCCEEDED(g->Open(&s))) {
            draw(s);
            s->Close();
            s->Release();
            rt->FillGeometry(g, brush);
        }
        g->Release();
    }
    void triangle(float x1, float y1, float x2, float y2, float x3, float y3) {
        shape([&](ID2D1GeometrySink *s) {
            s->BeginFigure(D2D1::Point2F(x1, y1), D2D1_FIGURE_BEGIN_FILLED);
            s->AddLine(D2D1::Point2F(x2, y2));
            s->AddLine(D2D1::Point2F(x3, y3));
            s->EndFigure(D2D1_FIGURE_END_CLOSED);
        });
    }
    // The button for something, dark on white as the game draws them, or a key's name.
    enum { K_CROSS, K_CIRCLE, K_SQUARE, K_TRIANGLE, K_L1, K_R1, K_LEFT, K_RIGHT, K_OPTIONS, K_UP_DOWN, K_MENU, K_R3, K_OPEN };
    const wchar_t *button_name(int hints, int k) const {
        if (k == K_OPEN) return open_key.c_str();
        static const wchar_t *const keys[] = {L"Enter", L"Esc", L"L", L"Space", L"Shift Tab", L"Tab", L"\u2190", L"\u2192", L"Enter", L"\u2191\u2193", L"M", L"V"};
        static const wchar_t *const xbox[] = {L"A", L"B", L"X", L"Y", L"LB", L"RB", nullptr, nullptr, L"Menu", nullptr, L"Menu", L"RS"};
        static const wchar_t *const ps[] = {nullptr, nullptr, nullptr, nullptr, L"L1", L"R1", nullptr, nullptr, L"Options", nullptr, L"Options", L"R3"};
        return hints == KEYBOARD ? keys[k] : hints == XBOX ? xbox[k] : ps[k];
    }
    float button_width(int hints, int k, float r) {
        const wchar_t *name = button_name(hints, k);
        return name && name[1] ? width(name, r * 1.45f, true) + r * 1.1f : r * 2;
    }
    void key_cap(const wchar_t *name, float x, float y, float r) {
        const float wide = name[1] ? width(name, r * 1.45f, true) + r * 1.1f : r * 2;
        box(x - wide / 2, y - r, wide, r * 2, name[1] ? 4 : r, WHITE);
        text(name, x - wide / 2, y - r * .87f, wide, r * 1.45f, INK, 1, true, CENTRE);
    }
    void button(int hints, int k, float x, float y, float r = 10) { // x, y: its middle
        const wchar_t *name = button_name(hints, k);
        if (!name && (k == K_LEFT || k == K_RIGHT || k == K_UP_DOWN)) { // a d-pad with an arm or two lit
            const float t = r * .3f, e = r * .95f;
            box(x - e, y - t, e * 2, t * 2, 1.5f, WHITE, 0.4f);
            box(x - t, y - e, t * 2, e * 2, 1.5f, WHITE, 0.4f);
            if (k == K_UP_DOWN) { box(x - t, y - e, t * 2, e - t, 1, WHITE); box(x - t, y + t, t * 2, e - t, 1, WHITE); }
            else box(k == K_LEFT ? x - e : x + t, y - t, e - t, t * 2, 1, WHITE);
            return;
        }
        if (name) {
            key_cap(name, x, y, r);
            return;
        }
        colour(WHITE);
        rt->FillEllipse(D2D1::Ellipse(D2D1::Point2F(x, y), r, r), brush);
        colour(INK);
        const float a = r * .45f, w = r * .19f;
        auto line = [&](float x1, float y1, float x2, float y2) { rt->DrawLine(D2D1::Point2F(x + x1, y + y1), D2D1::Point2F(x + x2, y + y2), brush, w); };
        if (k == K_CROSS) { line(-a, -a, a, a); line(-a, a, a, -a); }
        else if (k == K_CIRCLE) rt->DrawEllipse(D2D1::Ellipse(D2D1::Point2F(x, y), a * 1.1f, a * 1.1f), brush, w);
        else if (k == K_SQUARE) rt->DrawRectangle(D2D1::RectF(x - a, y - a, x + a, y + a), brush, w);
        else { line(0, -a * 1.2f, a * 1.15f, a * .75f); line(a * 1.15f, a * .75f, -a * 1.15f, a * .75f); line(-a * 1.15f, a * .75f, 0, -a * 1.2f); }
    }
    // "[button] words" pairs, in the middle of a line
    struct Hint { int k; std::wstring what; };
    void hint_line(int hints, float cx, float y, const std::vector<Hint> &all, float r = 11, float size = 18, bool edge = false) {
        const float gap = 7;
        float between, total;
        auto measure = [&] {
            total = -(between = r * 2.2f);
            for (const Hint &h : all) total += button_width(hints, h.k, r) + gap + width(h.what, size) + between;
        };
        measure();
        for (int i = 0; i < 8 && total > 2 * cx - 24; i++) { r *= .93f; size *= .93f; measure(); } // too long for the line: smaller
        float x = cx - total / 2;
        for (const Hint &h : all) {
            const float bw = button_width(hints, h.k, r), tw = width(h.what, size);
            button(hints, h.k, x + bw / 2, y, r);
            text(h.what, x + bw + gap, y - size * .62f, tw + 4, size, WHITE, 1, false, LEFT, edge);
            x += bw + gap + tw + between;
        }
    }
    void heart(float x, float y, float r, bool full, uint32_t rgb) {
        auto path = [&](ID2D1GeometrySink *s) {
            s->BeginFigure(D2D1::Point2F(x, y + r), D2D1_FIGURE_BEGIN_FILLED);
            s->AddBezier(D2D1::BezierSegment(D2D1::Point2F(x - r * 1.7f, y - r * 0.1f), D2D1::Point2F(x - r * 0.9f, y - r * 1.5f), D2D1::Point2F(x, y - r * 0.45f)));
            s->AddBezier(D2D1::BezierSegment(D2D1::Point2F(x + r * 0.9f, y - r * 1.5f), D2D1::Point2F(x + r * 1.7f, y - r * 0.1f), D2D1::Point2F(x, y + r)));
            s->EndFigure(D2D1_FIGURE_END_CLOSED);
        };
        if (full) { colour(rgb); shape(path); return; }
        ID2D1PathGeometry *g = nullptr;
        ID2D1GeometrySink *s = nullptr;
        if (FAILED(d2d->CreatePathGeometry(&g))) return;
        if (SUCCEEDED(g->Open(&s))) { path(s); s->Close(); s->Release(); rt->DrawGeometry(g, brush, 2); }
        g->Release();
    }
    void picture(ID2D1Bitmap *b, float x, float y, float size, float r) { // r: how round its corners are
        ID2D1BitmapBrush *fill = nullptr;
        const float k = size / b->GetSize().width;
        if (FAILED(rt->CreateBitmapBrush(b, D2D1::BitmapBrushProperties(D2D1_EXTEND_MODE_CLAMP, D2D1_EXTEND_MODE_CLAMP, D2D1_BITMAP_INTERPOLATION_MODE_LINEAR), D2D1::BrushProperties(1, D2D1::Matrix3x2F(k, 0, 0, k, x, y)), &fill))) return;
        rt->FillRoundedRectangle(D2D1::RoundedRect(D2D1::RectF(x, y, x + size, y + size), r, r), fill);
        fill->Release();
    }
    ID2D1Bitmap *bitmap(const void *bgra, int side) {
        ID2D1Bitmap *b = nullptr;
        rt->CreateBitmap(D2D1::SizeU(side, side), bgra, side * 4, D2D1::BitmapProperties(D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED)), &b);
        return b;
    }
    void cover(const FmState &s, float x, float y, float size, float r = 0) {
        if (art_gen != s.art_gen || !art) {
            if (art) art->Release();
            art = nullptr;
            art_gen = s.art_gen;
            if (s.art[3]) art = bitmap(s.art, ART_SIZE);
        }
        if (art) picture(art, x, y, size, r);
        else logo(x, y, size, r);
    }
    void logo(float x, float y, float size, float r = 0) { // as on the wheel
        if (!own) {
            std::vector<uint8_t> px(::logo::SIDE * ::logo::SIDE * 4);
            ::logo::paint(px.data(), true);
            own = bitmap(px.data(), ::logo::SIDE);
        }
        if (own) picture(own, x, y, size, r);
    }
    static std::wstring clock(float t) {
        wchar_t b[16];
        int s = t > 0 && t < 360000 ? (int)t : 0;
        if (s >= 3600) swprintf(b, 16, L"%d:%02d:%02d", s / 3600, s / 60 % 60, s % 60);
        else swprintf(b, 16, L"%d:%02d", s / 60, s % 60);
        return b;
    }

    bool begin(int nw, int nh, float scale) {
        if (!d2d) {
            if (FAILED(D2D1CreateFactory(D2D1_FACTORY_TYPE_SINGLE_THREADED, &d2d))) return false;
            if (FAILED(DWriteCreateFactory(DWRITE_FACTORY_TYPE_SHARED, __uuidof(IDWriteFactory), (IUnknown **)&dw))) return false;
            // SOFTWARE: painted by the processor, so no video memory and no GPU work.
            auto p = D2D1::RenderTargetProperties(D2D1_RENDER_TARGET_TYPE_SOFTWARE, D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED), 96, 96);
            if (FAILED(d2d->CreateDCRenderTarget(&p, &rt)) || FAILED(rt->CreateSolidColorBrush(D2D1::ColorF(0), &brush))) return false;
            rt->SetTextAntialiasMode(D2D1_TEXT_ANTIALIAS_MODE_GRAYSCALE);
            dc = CreateCompatibleDC(nullptr);
        }
        if (!rt || !brush || !dc) return false;
        if (nw != w || nh != h) {
            if (dib) { SelectObject(dc, stock); DeleteObject(dib); }
            BITMAPINFO bi = {};
            bi.bmiHeader.biSize = sizeof bi.bmiHeader;
            bi.bmiHeader.biWidth = nw;
            bi.bmiHeader.biHeight = -nh;
            bi.bmiHeader.biPlanes = 1;
            bi.bmiHeader.biBitCount = 32;
            dib = CreateDIBSection(dc, &bi, DIB_RGB_COLORS, &bits, nullptr, 0);
            if (!dib) { w = h = 0; return false; }
            stock = SelectObject(dc, dib);
            w = nw;
            h = nh;
        }
        RECT r = {0, 0, w, h};
        if (FAILED(rt->BindDC(dc, &r))) return false;
        rt->BeginDraw();
        zoom = scale;
        shift(0);
        rt->Clear(D2D1::ColorF(0, 0));
        return true;
    }
    void shift(float down) { rt->SetTransform(D2D1::Matrix3x2F(zoom, 0, 0, zoom, 0, down * zoom)); }
    bool end() { bool ok = SUCCEEDED(rt->EndDraw()); GdiFlush(); return ok; }

public:
    static const uint32_t WHITE = 0xFFFFFF, INK = 0x0D0C11, HEAD = 0x25242F;
    std::wstring open_key = L"F3"; // what the key that opens the panel is called
    HDC hdc() const { return dc; }
    const void *pixels() const { return bits; }

    bool panel(const Ui &u, const FmState &s, float scale, ULONGLONG now) {
        if (!begin((int)lroundf(PANEL_W * scale), (int)lroundf(PANEL_H * scale), scale)) return false;
        const bool ready = s.flags & F_READY, playing = s.flags & F_PLAYING, has = s.flags & F_HAS_TRACK, ad = s.flags & F_AD;
        const float L = 24, W = PANEL_W - 2 * L;
        const Theme *const t = choosing(u) ? nullptr : &THEMES[u.service];
        accent = t ? t->accent : WHITE;
        box(0, 0, PANEL_W, PANEL_H, 0, INK, 0.80f);
        box(0, 0, PANEL_W, 46, 0, t ? t->head : HEAD, 0.90f);
        if (!t) return chooser(u, L, W);

        // The services, side by side. On the one in use, select opens its account window.
        {
            float x = L, all = 24 * (SERVICES - 1), size = 20;
            for (const Theme &o : THEMES) all += width(o.name, size) + 4;
            if (all > W) size *= W / all; // another font, wider
            for (int i = 0; i < SERVICES; i++) {
                const float tw = width(THEMES[i].name, size) + 4;
                const bool on = u.focus == ON_SERVICE && u.choice == i, used = u.service == i;
                if (on) { box(x - 9, 6, tw + 18, 34, 0, WHITE, 0.12f); outline(x - 9, 6, tw + 18, 34); }
                text(THEMES[i].name, x, 10 + (20 - size) * .6f, tw + 4, size, WHITE, used || on ? 1 : 0.45f);
                if (used) box(x, 43, tw - 4, 3, 0, accent);
                x += tw + 24;
            }
        }
        shift(STATUS_H);
        const bool told = panel_told(s, now);
        const wchar_t *const status = told ? s.told : u.focus == ON_SERVICE ? (u.choice == u.service ? L"Your account" : L"Switch to this service") : s.flags & F_NO_RUNTIME ? L"Not available" : s.flags & F_BROKEN ? L"The website has changed" : s.flags & F_ASKS ? L"One more step" : !ready ? L"Starting" :
            has && (s.flags & F_PREVIEW) ? (s.flags & F_SIGNED_IN ? L"Preview. A subscription plays it all" : L"Preview. Sign in for full songs") : u.radio == 2 ? L"On your radio" : u.radio == 1 ? L"Radio is on another station" : s.flags & F_SIGNED_IN ? L"Account linked" : L"Not signed in";
        text(status, L, 29, W, 16, WHITE, told ? 1 : 0.6f, false, t->look == MIRRORED ? LEFT : RIGHT);

        const bool mirrored = t->look == MIRRORED;
        cover(s, mirrored ? L + W - 100 : L, 56, 106 - 6 * mirrored, t->look == PLAIN ? 0 : t->look == ROUND ? 5 : 12);
        const float tx = mirrored ? L : L + 120, tw = W - 120;
        std::wstring title = has ? s.title : ready ? L"Nothing playing" : L"One moment";
        std::wstring sub = has ? s.artist : ready ? L"Pick something below" : std::wstring(L"Opening ") + t->name;
        if (s.flags & F_NO_RUNTIME) { title = L"Can't start"; sub = L"Microsoft Edge WebView2 is missing"; }
        else if (s.flags & F_BROKEN) { title = L"Not working today"; sub = L"Look for a newer version"; }
        else if (s.flags & F_ASKS) { title = L"The website has a question"; sub = L"Go up to the service's name and select it"; }
        else if (s.flags & F_LOAD_FAILED) { title = L"No connection"; sub = L"Trying again soon"; }
        text(title, tx, 58, tw, 25, WHITE);
        text(ad ? L"Ad" : sub, tx, 89, tw, 20, mirrored && has && !ad ? accent : WHITE, mirrored ? 1 : 0.7f);
        bool f = u.focus == ON_VOLUME;
        text(L"Volume", tx, 134, 60, 17, WHITE, f ? 1 : 0.6f);
        bar(tx + 58, 146, tw - 58 - 36, std::clamp(s.volume, 0, 100) / 100.f, f);
        text(s.volume < 0 ? L"" : std::to_wstring(s.volume), tx + tw - 34, 134, 34, 17, WHITE, f ? 1 : 0.6f, false, RIGHT);

        // Position
        float at = s.pos;
        if (playing && s.pos_tick && now > s.pos_tick) at += std::min((now - s.pos_tick) / 1000.f, 4.f); // a report comes every 3 seconds while it really plays
        if (s.dur > 0) at = std::min(at, s.dur);
        bar(L, 184, W, s.dur > 0 ? at / s.dur : 0, u.focus == ON_SEEK);
        text(clock(at), L, 193, 80, 16, WHITE, 0.6f);
        text(clock(s.dur), L + W - 80, 193, 80, 16, WHITE, 0.6f, false, RIGHT);

        // The buttons. Under each the one that does it from anywhere, or the name of the selected one.
        const float y = 231, cx = PANEL_W / 2, apart = W / CONTROLS;
        const bool here = u.focus == ON_CONTROLS;
        static const int does[CONTROLS] = {-1, K_LEFT, K_TRIANGLE, K_RIGHT, -1, K_SQUARE};
        const wchar_t *const names[CONTROLS] = {s.shuffle ? L"Shuffle on" : L"Shuffle off", L"Previous", playing ? L"Pause" : L"Play", L"Next",
            s.repeat == REPEAT_ONE ? L"Repeat song" : s.repeat ? L"Repeat all" : L"Repeat off", s.liked && has ? L"Liked" : L"Like"};
        for (int i = 0; i < CONTROLS; i++) {
            const float x = L + apart * (i + .5f);
            const bool on = here && u.control == i;
            if (on) { box(x - 24, y - 20, 48, 40, 0, WHITE, 0.12f); outline(x - 24, y - 20, 48, 40); }
            const bool lit = i == C_SHUFFLE ? s.shuffle : i == C_REPEAT ? s.repeat != REPEAT_OFF : has || i == C_PLAY;
            const bool set = (i == C_SHUFFLE || i == C_REPEAT || i == C_LIKE) && lit && (i != C_LIKE || s.liked);
            colour(set ? accent : WHITE, lit ? 1 : 0.4f);
            switch (i) {
                case C_SHUFFLE: shuffle_sign(x, y); break;
                case C_REPEAT: repeat_sign(x, y); if (s.repeat == REPEAT_ONE) { box(x + 7, y - 19, 14, 14, 7, WHITE); text(L"1", x + 4, y - 19, 20, 12, INK, 1, true, CENTRE); } break;
                case C_LIKE: heart(x, y, 10, s.liked && has, accent); break;
                case C_PLAY:
                    if (t->look == ROUND) { // dark on a white disc
                        rt->FillEllipse(D2D1::Ellipse(D2D1::Point2F(x, y), 19, 19), brush);
                        colour(INK);
                        if (playing) { rt->FillRectangle(D2D1::RectF(x - 7, y - 8, x - 2, y + 8), brush); rt->FillRectangle(D2D1::RectF(x + 2, y - 8, x + 7, y + 8), brush); }
                        else triangle(x - 5, y - 9, x - 5, y + 9, x + 10, y);
                        break;
                    }
                    if (playing) { rt->FillRectangle(D2D1::RectF(x - 10, y - 13, x - 3, y + 13), brush); rt->FillRectangle(D2D1::RectF(x + 3, y - 13, x + 10, y + 13), brush); }
                    else triangle(x - 9, y - 14, x - 9, y + 14, x + 14, y);
                    break;
                default: {
                    const float d = i == C_PREV ? -1.f : 1.f;
                    triangle(x - 8 * d, y - 10, x - 8 * d, y + 10, x + 7 * d, y);
                    rt->FillRectangle(D2D1::RectF(x + 7 * d - 1.5f, y - 10, x + 7 * d + 1.5f, y + 10), brush);
                }
            }
            if (here) { if (on) text(names[i], x - 60, y + 23, 120, 16, WHITE, 1, false, CENTRE); }
            else if (u.focus != ON_KEYS && does[i] >= 0 && !((i == C_PREV || i == C_NEXT) && u.focus != ON_LIST && u.focus != ON_BOX)) button(u.hints, does[i], x, y + 33, 9);
            else if (u.focus != ON_KEYS && u.hints == KEYBOARD && does[i] < 0) key_cap(i == C_SHUFFLE ? L"U" : L"R", x, y + 33, 9);
        }
        box(L, 281, W, 1, 0, WHITE, 0.2f);

        // Tabs: underlined, as pills, or as one bar with a lit part
        static const wchar_t *const tabs[VIEW_COUNT] = {L"Home", L"Library", L"Queue", L"Search"};
        const float side = 34, one = (W - 2 * side) / VIEW_COUNT;
        if (t->look == MIRRORED) box(L + side, 287, one * VIEW_COUNT, 29, 7, WHITE, 0.10f);
        for (int i = 0; i < VIEW_COUNT; i++) {
            const float x = L + side + i * one;
            const bool on = u.tab == i;
            if (t->look == ROUND) box(x + 3, 287, one - 6, 28, 14, on ? accent : WHITE, on ? 1 : 0.10f);
            else if (t->look == MIRRORED && on) box(x + 2, 289, one - 4, 25, 6, accent, 0.9f);
            else if (on) box(x + 16, 315, one - 32, 3, 0, accent);
            text(tabs[i], x, 288, one, 20, on && t->look == ROUND ? INK : WHITE, on ? 1 : t->look == PLAIN ? 0.5f : 0.75f, false, CENTRE);
        }
        if (u.hints != KEYBOARD) button(u.hints, K_L1, L + 14, 300, 11);
        button(u.hints, K_R1, L + W - 14, 300, 11);
        float top = 330;
        if (has_box(u, s)) {
            box(L, top, W, 38, 0, WHITE, 0.10f);
            f = u.focus == ON_BOX || u.focus == ON_KEYS;
            if (f) outline(L, top, W, 38);
            if (u.query.empty() && !f) text(L"Search songs, artists, playlists", L + 12, top + 7, W - 24, 19, WHITE, 0.5f);
            else {
                std::wstring q = u.query; // keep the end in view
                if (q.size() > 38) q = L"\u2026" + q.substr(q.size() - 37);
                text(q + (f ? L"|" : L""), L + 12, top + 7, W - 24, 19, WHITE);
            }
            top += 46;
        } else if (in_page(u, s)) { // the page's name, with the way back
            colour(WHITE, 0.6f);
            rt->DrawLine(D2D1::Point2F(L + 9, top + 10), D2D1::Point2F(L + 2, top + 18), brush, 2.5f);
            rt->DrawLine(D2D1::Point2F(L + 2, top + 18), D2D1::Point2F(L + 9, top + 26), brush, 2.5f);
            const std::wstring count = s.count > rows_shown(u, s) && !(s.items[0].flags & IT_TEXT) ? std::to_wstring(std::min(u.row + 1, (int)s.count)) + L" / " + std::to_wstring(s.count) : L"";
            text(s.head[0] ? s.head : L"One moment", L + 20, top + 5, W - 100, 21, WHITE);
            text(count, L + W - 76, top + 8, 76, 17, WHITE, 0.6f, false, RIGHT);
            box(L, top + 40, W, 1, 0, WHITE, 0.2f);
            top += 46;
        }

        if (u.focus == ON_KEYS) {
            const float one = W / KEY_COLS;
            for (int i = 0; i < KEY_COUNT; i++) {
                const float x = L + i % KEY_COLS * one, ky = top + 14 + i / KEY_COLS * 48;
                const bool on = i == u.key;
                box(x + 2, ky, one - 4, 42, 0, WHITE, on ? 1 : 0.10f);
                text(std::wstring(1, KEYS[i]), x, ky + 7, one, 23, on ? INK : WHITE, 1, false, CENTRE);
            }
            hint_line(u.hints, cx, BODY_H - 56, {{K_CROSS, L"Type"}, {K_SQUARE, L"Delete"}, {K_TRIANGLE, L"Space"}});
            hint_line(u.hints, cx, BODY_H - 25, {{K_OPTIONS, L"Search"}, {K_CIRCLE, L"Back"}});
            return end();
        }

        // List
        const int n = list_count(u, s), shown = rows_shown(u, s);
        const bool busy = (s.flags & F_BUSY) || !ready || s.view != u.tab;
        if (sign_in_row(u, s)) row(L, top, W, std::wstring(L"Sign in to ") + t->name, L"Opens its own sign-in page in a window", u.focus == ON_LIST, 0);
        else if (!n) {
            const wchar_t *note = s.flags & F_NO_RUNTIME ? L"" : busy ? L"Loading" : s.note;
            text(note, L, top + 90, W, 20, WHITE, 0.6f, false, CENTRE);
        } else {
            for (int i = 0; i < shown && u.top + i < n; i++) {
                const FmItem &it = s.items[u.top + i];
                if (i && !(it.flags & IT_TEXT)) box(L, top + i * 46 - 2, W, 1, 0, WHITE, 0.14f);
                row(L, top + i * 46, W, it.title, it.sub, u.focus == ON_LIST && u.row == u.top + i, it.flags);
            }
            if (n > shown) {
                float all = shown * 46 - 6, part = std::max(24.f, all * shown / n);
                box(PANEL_W - 10, top + (all - part) * u.top / (n - shown), 3, part, 0, WHITE, 0.5f);
            }
        }
        const float hy = BODY_H - 25;
        const wchar_t *const away = in_page(u, s) ? L"Back" : L"Close";
        const int at_row = u.focus == ON_LIST && u.row < n && !sign_in_row(u, s) ? s.items[u.row].flags : 0;
        std::vector<Hint> hints;
        if (u.focus == ON_BOX) hints.push_back({K_CROSS, u.hints == KEYBOARD ? L"Search" : L"Type"});
        else if (u.focus == ON_LIST) { if (n && !(at_row & IT_TEXT)) hints.push_back({K_CROSS, at_row & IT_OPENS ? L"Open" : sign_in_row(u, s) ? L"Sign in" : L"Play"}); if (at_row & IT_MENU) hints.push_back({K_MENU, L"More"}); }
        else if (u.focus == ON_SERVICE) hints.push_back({K_CROSS, u.choice == u.service ? L"Account" : L"Switch"});
        else if (here) { hints.push_back({K_CROSS, L"Select"}); hints.push_back({K_MENU, L"More"}); }
        else { hints.push_back({K_LEFT, u.focus == ON_SEEK ? L"Back 10 s" : L"Quieter"}); hints.push_back({K_RIGHT, u.focus == ON_SEEK ? L"Ahead 10 s" : L"Louder"}); }
        if (u.focus == ON_LIST) hints.push_back({K_R3, L"Volume"});
        else if (u.focus == ON_VOLUME) hints.push_back({K_R3, L"Return"});
        hints.push_back({K_CIRCLE, away});
        hint_line(u.hints, cx, hy, hints);
        return end();
    }

    // A new song.
    bool card(const FmState &s, int hints, float scale, bool chosen = true) {
        if (!begin((int)lroundf(CARD_W * scale), (int)lroundf(CARD_H * scale), scale)) return false;
        box(0, 0, CARD_W, CARD_H, 0, INK, 0.78f);
        const bool has = s.flags & F_HAS_TRACK;
        const float tw = CARD_W - CARD_H - 28;
        if (has) cover(s, 0, 0, CARD_H);
        else logo(0, 0, CARD_H);
        text(L"Flamingo FM", CARD_H + 14, 9, tw, 16, WHITE, 0.6f);
        text(has ? s.title : chosen ? L"Starting" : L"Pick your music", CARD_H + 14, 29, tw, 23, WHITE);
        text(has ? std::wstring(s.artist) : chosen ? L"Your music is on its way" : L"Press " + (hints == KEYBOARD ? open_key : hints == XBOX ? L"RB + d-pad down" : L"R1 + d-pad down") + L" to choose", CARD_H + 14, 58, tw, 18, WHITE, 0.75f);
        return end();
    }

    // Under the open radio wheel, on our station: the buttons, on the picture itself like the wheel's own.
    // named: the wheel already shows the station and the song.
    bool wheel_line(const FmState &s, int hints, bool named, float scale, bool chosen = true) {
        if (!begin((int)lroundf(LINE_W * scale), (int)lroundf(LINE_H * scale), scale)) return false;
        const float cx = LINE_W / 2;
        const bool failed = s.flags & (F_NO_RUNTIME | F_LOAD_FAILED | F_BROKEN), has = s.flags & F_HAS_TRACK;
        if (!named) text(L"Flamingo FM", 0, 3, LINE_W, 27, WHITE, 1, false, CENTRE, true);
        if (!named && has) {
            text(s.title, 0, 40, LINE_W, 22, WHITE, 1, false, CENTRE, true);
            text(s.artist, 0, 68, LINE_W, 22, WHITE, 1, false, CENTRE, true);
        } else if (!has) text(!chosen ? L"Browse to pick your music service" : failed ? L"Not available right now" : s.flags & F_ASKS ? L"One more step: press Browse" : L"Starting your music", 0, 40, LINE_W, 22, WHITE, 1, false, CENTRE, true);
        if (hints == KEYBOARD) { hint_line(hints, cx, 124, {{K_OPEN, L"Browse"}}, 13, 21, true); return end(); }
        hint_line(hints, cx, 124, {{K_SQUARE, L"Previous"}, {K_CIRCLE, L"Next"}, {K_UP_DOWN, s.volume < 0 ? L"Volume" : L"Volume " + std::to_wstring(s.volume)}, {K_TRIANGLE, L"Browse"}}, 13, 21, true);
        return end();
    }

    ~Painter() {
        if (art) art->Release();
        if (own) own->Release();
        if (brush) brush->Release();
        if (rt) rt->Release();
        for (Font &f : fonts) { if (f.dots) f.dots->Release(); f.f->Release(); }
        if (dw) dw->Release();
        if (d2d) d2d->Release();
        if (dc) { if (dib) { SelectObject(dc, stock); DeleteObject(dib); } DeleteDC(dc); }
    }

private:
    bool chooser(const Ui &u, float L, float W) {
        text(L"Flamingo FM", L, 10, W, 21, WHITE);
        logo(PANEL_W / 2 - 70, 80, 140, 14);
        text(L"Pick your music", L, 244, W, 30, WHITE, 1, false, CENTRE);
        text(L"You can switch at the top of this panel", L, 284, W, 18, WHITE, 0.6f, false, CENTRE);
        for (int i = 0; i < SERVICES; i++) {
            const float y = 344 + i * 78;
            const bool on = u.row == i;
            box(L, y, W, 66, 0, WHITE, on ? 0.14f : 0.06f);
            box(L, y, 5, 66, 0, THEMES[i].accent);
            if (on) outline(L, y, W, 66);
            text(THEMES[i].name, L + 22, y + 7, W - 30, 24, WHITE);
            text(THEMES[i].about, L + 22, y + 38, W - 30, 16, WHITE, 0.65f);
        }
        hint_line(u.hints, PANEL_W / 2, PANEL_H - 25, {{K_CROSS, L"Choose"}, {K_CIRCLE, L"Close"}});
        return end();
    }
    void row(float x, float y, float rw, const std::wstring &title, const std::wstring &sub, bool on, int flags) {
        if (flags & IT_TEXT) { text(title, x + 2, y + 9, rw, 21, WHITE, on ? 1 : 0.75f); return; }
        if (on) { box(x - 8, y, rw + 16, 43, 0, WHITE, 0.12f); outline(x - 8, y, rw + 16, 43); }
        colour(WHITE, flags & IT_NOW ? 1 : 0.6f);
        if (flags & IT_NOW) triangle(x + rw - 12, y + 14, x + rw - 12, y + 30, x + rw + 1, y + 22);
        else if (flags & IT_OPENS) {
            rt->DrawLine(D2D1::Point2F(x + rw - 8, y + 14), D2D1::Point2F(x + rw - 1, y + 22), brush, 2.5f);
            rt->DrawLine(D2D1::Point2F(x + rw - 1, y + 22), D2D1::Point2F(x + rw - 8, y + 30), brush, 2.5f);
        }
        const float tw = rw - 4 - (flags & (IT_NOW | IT_OPENS) ? 20 : 0);
        if (sub.empty()) { text(title, x + 2, y + 9, tw, 20, WHITE); return; }
        text(title, x + 2, y + 1, tw, 20, WHITE);
        text(sub, x + 2, y + 23, tw, 15, WHITE, 0.6f);
    }
    void stroke(float x1, float y1, float x2, float y2) { rt->DrawLine(D2D1::Point2F(x1, y1), D2D1::Point2F(x2, y2), brush, 2.5f); }
    void shuffle_sign(float x, float y) { // two crossing ways
        for (float d : {-1.f, 1.f}) {
            stroke(x - 13, y - 6 * d, x - 7, y - 6 * d);
            stroke(x - 7, y - 6 * d, x + 4, y + 6 * d);
            stroke(x + 4, y + 6 * d, x + 9, y + 6 * d);
            triangle(x + 8, y + 6 * d - 5, x + 8, y + 6 * d + 5, x + 14, y + 6 * d);
        }
    }
    void repeat_sign(float x, float y) { // round and round
        stroke(x - 12, y + 2, x - 12, y - 6); stroke(x - 13, y - 6, x + 5, y - 6);
        triangle(x + 4, y - 11, x + 4, y - 1, x + 10, y - 6);
        stroke(x + 12, y - 2, x + 12, y + 6); stroke(x + 13, y + 6, x - 5, y + 6);
        triangle(x - 4, y + 1, x - 4, y + 11, x - 10, y + 6);
    }
};
