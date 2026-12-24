// Development only: paints the panel's states to raw files.
#include "ui.h"
#include <stdio.h>
static FmState s;
static void save(const char *n, Painter &p, int w, int h) { FILE *f = fopen(n, "wb"); int d[2] = {w, h}; fwrite(d, 4, 2, f); fwrite(p.pixels(), 4, w * h, f); fclose(f); }
int main() {
    Painter p; const float k = 1440 / 1080.f; const int w = lroundf(PANEL_W * k), h = lroundf(PANEL_H * k);
    Ui u; u.hints = PLAYSTATION; u.radio = 2; u.row = 1;
    auto panel = [&](const char *n) { p.panel(u, s, k, 0); save(n, p, w, h); };
    panel("p0.raw"); // the first time: which service?
    s.flags = F_READY | F_HAS_TRACK | F_PLAYING | F_SIGNED_IN; s.pos = 72; s.dur = 262; s.volume = 60; s.liked = 1; s.view = VIEW_HOME; s.count = 20; s.art_gen = 1;
    wcscpy(s.title, L"A Sample Song With a Rather Long Title"); wcscpy(s.artist, L"The Placeholders");
    for (int i = 0; i < 160 * 160; i++) { s.art[i * 4] = i % 160; s.art[i * 4 + 1] = 60; s.art[i * 4 + 2] = i / 160; s.art[i * 4 + 3] = 255; }
    for (int i = 0; i < 20; i++) { swprintf(s.items[i].title, 96, L"Playlist number %d", i + 1); wcscpy(s.items[i].sub, L"Playlist \u2022 50 songs"); s.items[i].flags = IT_OPENS | IT_MENU; }
    s.items[2].flags = IT_NOW; u.row = 4; u.top = 1; s.shuffle = 1;
    u.service = u.choice = SV_YOUTUBE; panel("p1.raw");
    u.service = u.choice = SV_SPOTIFY; panel("p2.raw");
    u.service = u.choice = SV_APPLE; s.flags = (s.flags & ~F_SIGNED_IN) | F_PREVIEW; panel("p3.raw");
    s.flags &= ~F_PREVIEW;
    u.service = SV_SPOTIFY; u.choice = SV_APPLE; u.focus = ON_SERVICE; panel("p4.raw");
    u.choice = u.service; u.tab = s.view = VIEW_LIBRARY; u.focus = ON_LIST; u.row = u.top = 0; panel("p5.raw"); // signed out
    s.flags |= F_SIGNED_IN; u.tab = s.view = VIEW_SEARCH; u.focus = ON_KEYS; u.query = L"lofi bea"; u.key = 14; panel("p6.raw");
    u.service = SV_APPLE; u.tab = s.view = VIEW_HOME; u.focus = ON_CONTROLS; u.control = C_NEXT; s.repeat = REPEAT_ONE; s.depth = 1; wcscpy(s.head, L"Late Night Drive"); panel("p7.raw");
    p.card(s, k); save("c0.raw", p, lroundf(CARD_W * k), lroundf(CARD_H * k));
    s.flags = 0; p.card(s, k, false); save("c1.raw", p, lroundf(CARD_W * k), lroundf(CARD_H * k));
    LARGE_INTEGER a, b, f; QueryPerformanceFrequency(&f); QueryPerformanceCounter(&a);
    for (int i = 0; i < 100; i++) p.panel(u, s, k, 0);
    QueryPerformanceCounter(&b); printf("one repaint %.2f ms\n", (b.QuadPart - a.QuadPart) * 10.0 / f.QuadPart);
}
