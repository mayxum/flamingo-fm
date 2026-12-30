// SPDX-License-Identifier: GPL-3.0-or-later
// The player process: the official web player of YouTube Music, Spotify or Apple
// Music in Microsoft Edge WebView2, in a window that stays hidden except for the
// account. It talks to the in-game plugin through shared memory, and opens no
// network port. web/ holds the scripts that run inside the pages.
//
//   flamingo-player.exe --game <pid> --key <name> --service <n>   started by the plugin; ends with the game
//   flamingo-player.exe [--service <n>]   opens the account window, to sign in before playing
//   flamingo-player.exe --selftest --service <n>   plays one song very quietly for 40 seconds and writes selftest.txt
#include <windows.h>
#include <shellapi.h>
#include <shlobj.h>
#include <math.h>
#include <stdio.h>
#include <algorithm>
#include <atomic>
#include <functional>
#include <string>
#include <vector>
#include "WebView2.h"
#include "shared.h"
#include "sites.h"
#include "waiting.h"

// The SDK header gives these ids in a form only Microsoft's compiler reads.
__CRT_UUID_DECL(ICoreWebView2_8, 0xE9632730, 0x6E1E, 0x43AB, 0xB7, 0xB8, 0x7B, 0x2C, 0x9E, 0x62, 0xE0, 0x94)
__CRT_UUID_DECL(ICoreWebView2IsDocumentPlayingAudioChangedEventHandler, 0x5def109a, 0x2f4b, 0x49fa, 0xb7, 0xf6, 0x11, 0xc3, 0x9e, 0x51, 0x33, 0x28)
__CRT_UUID_DECL(ICoreWebView2_19, 0x6921f954, 0x79b0, 0x437f, 0xa9, 0x97, 0xc8, 0x58, 0x11, 0x89, 0x7c, 0x68)
__CRT_UUID_DECL(ICoreWebView2CreateCoreWebView2EnvironmentCompletedHandler, 0x4e8a3389, 0xc9d8, 0x4bd2, 0xb6, 0xb5, 0x12, 0x4f, 0xee, 0x6c, 0xc1, 0x4d)
__CRT_UUID_DECL(ICoreWebView2CreateCoreWebView2ControllerCompletedHandler, 0x6c4819f3, 0xc9b7, 0x4260, 0x81, 0x27, 0xc9, 0xf5, 0xbd, 0xe7, 0xf6, 0x8c)
__CRT_UUID_DECL(ICoreWebView2ProcessFailedEventHandler, 0x79e0aea4, 0x990b, 0x42d9, 0xaa, 0x1d, 0x0f, 0xcc, 0x2e, 0x5b, 0xc7, 0xf1)
__CRT_UUID_DECL(ICoreWebView2NavigationCompletedEventHandler, 0xd33a35bf, 0x1c49, 0x4f98, 0x93, 0xab, 0x00, 0x6e, 0x05, 0x33, 0xfe, 0x1c)
__CRT_UUID_DECL(ICoreWebView2NavigationStartingEventHandler, 0x9adbe429, 0xf36d, 0x432b, 0x9d, 0xdc, 0xf8, 0x88, 0x1f, 0xbd, 0x76, 0xe3)
__CRT_UUID_DECL(ICoreWebView2NewWindowRequestedEventHandler, 0xd4c185fe, 0xc81c, 0x4989, 0x97, 0xaf, 0x2d, 0x3f, 0xa7, 0xab, 0x56, 0x51)
__CRT_UUID_DECL(ICoreWebView2WebMessageReceivedEventHandler, 0x57213f19, 0x00e6, 0x49fa, 0x8e, 0x07, 0x89, 0x8e, 0xa0, 0x1e, 0xcb, 0xd2)

__CRT_UUID_DECL(ICoreWebView2_13, 0xf75f09a8, 0x667e, 0x4983, 0x88, 0xd6, 0xc8, 0x77, 0x3f, 0x31, 0x5e, 0x84)
__CRT_UUID_DECL(ICoreWebView2Profile2, 0xfa740d4b, 0x5eae, 0x4344, 0xa8, 0xad, 0x74, 0xbe, 0x31, 0x92, 0x53, 0x97)
__CRT_UUID_DECL(ICoreWebView2ClearBrowsingDataCompletedHandler, 0xe9710a06, 0x1d1d, 0x49b2, 0x82, 0x34, 0x22, 0x6f, 0x35, 0x84, 0x6a, 0xe5)
__CRT_UUID_DECL(ICoreWebView2SourceChangedEventHandler, 0x3c067f9f, 0x5388, 0x4772, 0x8b, 0x48, 0x79, 0xf7, 0xef, 0x1a, 0xb3, 0x7c)
__CRT_UUID_DECL(ICoreWebView2WindowCloseRequestedEventHandler, 0x5c19e9e0, 0x092f, 0x486b, 0xaf, 0xfa, 0xca, 0x82, 0x31, 0x91, 0x30, 0x39)
__CRT_UUID_DECL(ICoreWebView2AddScriptToExecuteOnDocumentCreatedCompletedHandler, 0xb99369f3, 0x9b11, 0x47b5, 0xbc, 0x6f, 0x8e, 0x78, 0x95, 0xfc, 0xea, 0x17)
__CRT_UUID_DECL(ICoreWebView2Settings4, 0xcb56846c, 0x4168, 0x4d53, 0xb0, 0x4f, 0x03, 0xb6, 0xd6, 0x79, 0x6f, 0xf2)

using sites::Service;
using sites::SERVICE;
using sites::host_of;
static_assert(sizeof SERVICE / sizeof *SERVICE == SERVICES, "one for each service");
static int g_service = SV_YOUTUBE;
static const Service &svc() { return SERVICE[g_service]; }
static const wchar_t FS = 0x1f, RS = 0x1e;
enum { WM_COMMANDS = WM_APP + 1, WM_GAME_GONE };

static FmShared *g_shared;
static HANDLE g_state_event;
static HWND g_window;
static ICoreWebView2Controller *g_controller;
static ICoreWebView2 *g_view;
static ICoreWebView2Environment *g_environment;
static std::wstring g_folder, g_data;
static bool g_making; // WebView2 is being started
static int g_made_for;
static HWND g_button_in, g_button_erase, g_button_close, g_list;
static std::wstring g_stopped; // a site the window did not go to
static DWORD g_game;
static std::wstring g_key;
static bool g_ready, g_signing_in, g_selftest, g_never_visible;
// Chromium holds back the first song of a page that has never been visible. So the
// page counts as visible, in a window nobody sees, until sound has come out once.
static bool g_sounded;
static FmState g_state; // the working copy; publish() copies it out
static std::wstring g_track;
static Waiting<std::wstring> g_waiting; // commands from before the page was ready
static FILE *g_log;

static void say(const char *fmt, ...) {
    if (!g_log) return;
    SYSTEMTIME t;
    GetLocalTime(&t);
    fprintf(g_log, "[%02d:%02d:%02d] ", t.wHour, t.wMinute, t.wSecond);
    va_list a;
    va_start(a, fmt);
    vfprintf(g_log, fmt, a);
    va_end(a);
    fputc('\n', g_log);
    fflush(g_log);
}

static void publish() {
    if (!g_shared) return;
    fm_write(g_shared, g_state);
    SetEvent(g_state_event);
}

template <size_t N> static void put(wchar_t (&to)[N], const std::wstring &from) {
    size_t n = from.size() < N - 1 ? from.size() : N - 1;
    if (n && from[n - 1] >= 0xD800 && from[n - 1] < 0xDC00) n--; // no half of a surrogate pair
    wmemcpy(to, from.c_str(), n);
    to[n] = 0;
}

static std::vector<std::wstring> split(const std::wstring &s, wchar_t by) {
    std::vector<std::wstring> out;
    size_t at = 0;
    for (;;) {
        size_t to = s.find(by, at);
        out.push_back(s.substr(at, to == std::wstring::npos ? to : to - at));
        if (to == std::wstring::npos) return out;
        at = to + 1;
    }
}

static void set_flag(uint32_t f, bool on) { if (on) g_state.flags |= f; else g_state.flags &= ~f; }

static void go(const wchar_t *where) { if (g_view) g_view->Navigate(where); }
static void layout();
static void open_service();
static void close_popups();
static bool at_music() { LPWSTR uri = nullptr; if (g_view) g_view->get_Source(&uri); const bool is = sites::is_music(svc(), uri); CoTaskMemFree(uri); return is; }

// A page that counts as hidden runs slowly: its timers wait and Windows gives it the last turn. So it counts as
// visible for a while after each request for a list. Spotify's fills its lists only then, so for longer.
static bool g_reading;
static void set_visible() { if (g_controller) g_controller->put_IsVisible(g_signing_in || g_reading || (!g_sounded && !g_never_visible)); }
static void read_page() {
    SetTimer(g_window, 5, g_service == SV_SPOTIFY ? 30000 : 8000, nullptr);
    if (!g_reading) { g_reading = true; set_visible(); }
}

static void show_window(bool on) {
    g_signing_in = on;
    set_flag(F_WINDOW, on);
    g_stopped.clear();
    set_visible();
    layout();
    SetWindowTextW(g_window, (std::wstring(L"Flamingo FM: ") + svc().name).c_str());
    ShowWindow(g_window, on ? SW_SHOWNORMAL : SW_HIDE);
    if (on) SetForegroundWindow(g_window);
    else {
        close_popups();
        // Closed on a sign-in page: back to the music, or nothing would load any more. If the sign-in was done, this finds it.
        if (g_view && !at_music()) { say("back to the music page"); set_flag(F_BUSY, true); go(svc().home); }
    }
    publish();
}

enum { SOUND = 1, LIST, VOLUME, DUCK };
static int kind_of(const std::wstring &message) { // what replaces what, while both wait for the page
    const std::wstring name = message.substr(0, message.find(FS));
    if (name == L"pause" || name == L"resume") return SOUND;
    if (name == L"view" || name == L"search") return LIST;
    if (name == L"volume") return VOLUME;
    if (name == L"duck") return DUCK;
    return Waiting<std::wstring>::PRESS;
}
static void to_page(const std::wstring &message) {
    if (!g_ready || !g_view) { g_waiting.add(message, kind_of(message)); return; }
    g_view->PostWebMessageAsString(message.c_str());
}

static void sign_in() {
    if (svc().sign_in) go(svc().sign_in);
    else to_page(L"signin");
}

// Everything the browser part keeps for this service: the sign-in, settings, stored pages.
static void by_hand() { MessageBoxW(g_window, (L"Not everything could be erased, so you may still be signed in.\n\nTo erase it yourself, close the game and this window, then delete this folder:\n" + g_data + L"\\" + svc().id).c_str(), L"Flamingo FM", MB_ICONWARNING); }
static void on_erased(HRESULT hr) {
    say("erased: 0x%08lX", (unsigned long)hr);
    // Either way the page starts again, and says itself whether it is signed in.
    g_ready = false;
    set_flag(F_READY, false);
    if (SUCCEEDED(hr)) set_flag(F_SIGNED_IN, false);
    publish();
    go(svc().home);
    if (FAILED(hr)) by_hand();
}

static void change_service(int to) {
    if (to < 0 || to >= SERVICES || to == g_service) return;
    g_service = to;
    g_ready = g_sounded = false;
    g_waiting.clear();
    g_track.clear();
    const uint32_t tracks = g_state.track_gen, arts = g_state.art_gen, lists = g_state.list_gen, items = g_state.items_gen;
    memset(&g_state, 0, sizeof g_state);
    g_state.track_gen = tracks;
    g_state.art_gen = arts + 1;
    g_state.list_gen = lists + 1;
    g_state.items_gen = items + 1;
    g_state.volume = -1; // each service has its own, and only its page knows it
    g_state.service = to;
    g_state.flags = F_BUSY;
    publish();
    close_popups();
    if (g_controller) { g_controller->Close(); g_controller->Release(); g_controller = nullptr; }
    if (g_view) { g_view->Release(); g_view = nullptr; }
    say("service: %ls", svc().name);
    open_service();
}

static void take_commands() {
    if (!g_shared) return;
    for (FmCommand c; fm_pull(g_shared, c);) {
        c.text[127] = 0;
        std::wstring arg = std::to_wstring(c.arg);
        if (c.type == CMD_VIEW || c.type == CMD_SEARCH || c.type == CMD_PLAY || c.type == CMD_MENU || c.type == CMD_RESUME || c.type == CMD_NEXT || c.type == CMD_PREV) read_page();
        switch (c.type) {
            case CMD_TOGGLE: to_page(L"toggle"); break;
            case CMD_NEXT: to_page(L"next"); break;
            case CMD_PREV: to_page(L"prev"); break;
            case CMD_SEEK_BY: to_page(std::wstring(L"seekby") + FS + arg); break;
            case CMD_VOLUME: to_page(std::wstring(L"volume") + FS + arg); break;
            case CMD_LIKE: to_page(L"like"); break;
            case CMD_RESUME: to_page(L"resume"); break;
            case CMD_PAUSE: to_page(L"pause"); break;
            case CMD_SHUFFLE: to_page(L"shuffle"); break;
            case CMD_REPEAT: to_page(L"repeat"); break;
            case CMD_BACK: to_page(L"back"); break;
            case CMD_DUCK: to_page(std::wstring(L"duck") + FS + arg); break;
            case CMD_SEARCH: case CMD_VIEW:
                g_state.view = c.type == CMD_SEARCH ? VIEW_SEARCH : c.arg;
                g_state.count = g_state.depth = g_state.row = 0;
                g_state.note[0] = g_state.head[0] = 0;
                g_state.list_gen++;
                set_flag(F_BUSY, true);
                publish();
                if (c.type == CMD_SEARCH) to_page(std::wstring(L"search") + FS + FS + c.text);
                else to_page(std::wstring(L"view") + FS + arg);
                break;
            case CMD_PLAY: if (c.gen == g_state.list_gen) to_page(std::wstring(L"play") + FS + arg); break;
            case CMD_MENU: if (c.arg < 0 || c.gen == g_state.list_gen) to_page(std::wstring(L"menu") + FS + arg); break;
            case CMD_SHOW_WINDOW: { const bool asks = g_state.flags & F_ASKS; show_window(true); if (!asks && !(g_state.flags & F_SIGNED_IN)) sign_in(); break; } // a question of the site is answered first
            case CMD_SERVICE: change_service(c.arg); break;
            case CMD_QUIT: PostQuitMessage(0); break;
        }
    }
}

static int b64(wchar_t c) {
    if (c >= 'A' && c <= 'Z') return c - 'A';
    if (c >= 'a' && c <= 'z') return c - 'a' + 26;
    if (c >= '0' && c <= '9') return c - '0' + 52;
    return c == '+' ? 62 : c == '/' ? 63 : -1;
}

static void take_art(const std::wstring &s) {
    const size_t pixels = ART_SIZE * ART_SIZE;
    if (s.size() == pixels * 4) { // 3 bytes a pixel, so 4 characters a pixel
        for (size_t i = 0; i < pixels; i++) {
            int v = 0;
            for (int k = 0; k < 4; k++) v = v << 6 | (b64(s[i * 4 + k]) & 63);
            uint8_t *p = g_state.art + i * 4;
            p[0] = (uint8_t)(v >> 16); p[1] = (uint8_t)(v >> 8); p[2] = (uint8_t)v; p[3] = 255;
        }
    } else memset(g_state.art, 0, sizeof g_state.art);
    g_state.art_gen++;
    publish();
}

static void from_page(const std::wstring &m) {
    std::vector<std::wstring> f = split(m, FS);
    if (f[0] == L"state" && f.size() >= 15) {
        set_flag(F_PLAYING, f[1] == L"1");
        set_flag(F_AD, f[2] == L"1");
        g_state.pos = (float)_wtof(f[3].c_str());
        g_state.dur = (float)_wtof(f[4].c_str());
        g_state.pos_tick = GetTickCount64();
        g_state.volume = _wtoi(f[5].c_str());
        g_state.liked = f[6] == L"1";
        set_flag(F_SIGNED_IN, f[7] == L"1");
        set_flag(F_HAS_TRACK, !f[8].empty());
        put(g_state.title, f[9]);
        put(g_state.artist, f[10]);
        g_state.shuffle = f[11] == L"1";
        g_state.repeat = _wtoi(f[12].c_str());
        if (g_state.repeat < 0 || g_state.repeat > REPEAT_ONE) g_state.repeat = REPEAT_OFF;
        set_flag(F_PREVIEW, f[13] == L"1");
        set_flag(F_COMING, f.size() > 15 && f[15] == L"1");
        if (f[8] != g_track) { g_track = f[8]; g_state.track_gen++; }
        publish();
        // No titles in the log, only what helps to find a fault.
        static std::wstring was;
        const std::wstring is = f[1] + f[2] + f[5] + f[8] + f[13];
        if (is != was || g_selftest) say("playing %ls, ad %ls, volume %ls, preview %ls, %ls", f[1].c_str(), f[2].c_str(), f[5].c_str(), f[13].c_str(), f[14].c_str());
        was = is;
    } else if (f[0] == L"list" && f.size() >= 8) {
        g_state.view = _wtoi(f[1].c_str());
        const bool same = f[2] == L"1"; // the same page with new marks or more rows: the place in it stays
        g_state.depth = _wtoi(f[4].c_str());
        g_state.row = _wtoi(f[5].c_str());
        put(g_state.head, f[6]);
        put(g_state.note, f[7]);
        g_state.count = 0;
        for (size_t i = 8; i < f.size() && g_state.count < MAX_ITEMS; i++) {
            std::vector<std::wstring> p = split(f[i], RS);
            if (p.size() < 3) continue;
            FmItem &it = g_state.items[g_state.count++];
            put(it.title, p[0]);
            put(it.sub, p[1]);
            it.flags = _wtoi(p[2].c_str());
        }
        if (!same) g_state.list_gen++;
        g_state.items_gen++;
        set_flag(F_BUSY, f[3] == L"1");
        publish();
        if (g_selftest) { say("list: view %d, %d items", g_state.view, g_state.count); if (g_state.view == VIEW_SEARCH && g_state.count && !same && f[3] != L"1") to_page(std::wstring(L"play") + FS + L"0"); }
    } else if (f[0] == L"told" && f.size() >= 2) {
        put(g_state.told, f[1]);
        g_state.told_tick = GetTickCount64();
        publish();
    } else if (f[0] == L"art" && f.size() >= 2) {
        take_art(f[1]);
        if (g_selftest) say("art: %d characters", (int)f[1].size());
    } else if (f[0] == L"ready" && f.size() >= 2) {
        bool in = f[1] == L"1";
        g_ready = true;
        set_flag(F_READY, true);
        set_flag(F_LOAD_FAILED | F_BROKEN | F_ASKS, false);
        bool was = (g_state.flags & F_SIGNED_IN) != 0;
        set_flag(F_SIGNED_IN, in);
        say("page ready, signed in: %s", in ? "yes" : "no");
        if (!g_selftest && !g_waiting.has(LIST)) to_page(std::wstring(L"view") + FS + std::to_wstring(g_state.view)); // fill the open tab
        for (; !g_waiting.empty(); g_waiting.pop()) to_page(g_waiting.first());
        if (in && !was && g_signing_in && g_game) { // signed in: back to the game
            show_window(false);
            to_page(std::wstring(L"view") + FS + L"1");
        }
        publish();
        layout();
        if (g_selftest) { to_page(std::wstring(L"volume") + FS + L"1"); to_page(std::wstring(L"search") + FS + FS + L"lofi beats"); }
    } else if (f[0] == L"broken") {
        say("the page is not as expected");
        set_flag(F_BROKEN, true);
        publish();
    } else if (f[0] == L"log" && f.size() >= 2) say("page: %ls", f[1].c_str());
}

// ---- WebView2 ----

template <class I, class... A> struct Handler final : I {
    std::atomic<ULONG> refs{1};
    std::function<HRESULT(A...)> run;
    explicit Handler(std::function<HRESULT(A...)> f) : run(std::move(f)) {}
    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID id, void **out) override {
        if (IsEqualIID(id, IID_IUnknown) || IsEqualIID(id, __uuidof(I))) { *out = this; AddRef(); return S_OK; }
        *out = nullptr;
        return E_NOINTERFACE;
    }
    ULONG STDMETHODCALLTYPE AddRef() override { return ++refs; }
    ULONG STDMETHODCALLTYPE Release() override { ULONG n = --refs; if (!n) delete this; return n; }
    HRESULT STDMETHODCALLTYPE Invoke(A... a) override { return run(a...); }
};

static bool allowed(LPCWSTR uri) { return sites::allowed(svc(), host_of(uri)); }

static HRESULT on_message(ICoreWebView2 *, ICoreWebView2WebMessageReceivedEventArgs *args) {
    LPWSTR uri = nullptr, text = nullptr;
    if (SUCCEEDED(args->get_Source(&uri)) && sites::is_music(svc(), uri) && SUCCEEDED(args->TryGetWebMessageAsString(&text)) && text) from_page(text);
    CoTaskMemFree(uri);
    CoTaskMemFree(text);
    return S_OK;
}
static std::wstring stopped(LPCWSTR uri) { // what to show for an address the window did not go to
    std::wstring h = host_of(uri);
    if (h.empty()) h = L"an address that is not secure";
    say("did not go to %ls", h.c_str());
    return h;
}
static void went(const char *what, LPCWSTR uri) { if (!sites::is_music(svc(), uri)) say("%s %ls", what, host_of(uri).c_str()); } // never the whole address: it can hold secrets
static HRESULT on_new_window(ICoreWebView2 *, ICoreWebView2NewWindowRequestedEventArgs *args);
static HRESULT on_starting(ICoreWebView2 *, ICoreWebView2NavigationStartingEventArgs *args) {
    LPWSTR uri = nullptr;
    if (SUCCEEDED(args->get_Uri(&uri)) && uri && wcscmp(uri, L"about:blank") && !allowed(uri)) { args->put_Cancel(TRUE); g_stopped = stopped(uri); }
    else { g_ready = false; g_stopped.clear(); went("page:", uri); if (g_state.flags & F_READY) { set_flag(F_READY, false); publish(); } }
    InvalidateRect(g_window, nullptr, TRUE);
    CoTaskMemFree(uri);
    return S_OK;
}
static HRESULT on_source(ICoreWebView2 *, ICoreWebView2SourceChangedEventArgs *) { if (g_button_in) SetWindowTextW(g_button_in, at_music() ? L"Sign in" : L"Start over"); InvalidateRect(g_window, nullptr, TRUE); return S_OK; }
static HRESULT on_completed(ICoreWebView2 *view, ICoreWebView2NavigationCompletedEventArgs *args) {
    BOOL ok = FALSE;
    COREWEBVIEW2_WEB_ERROR_STATUS why;
    args->get_IsSuccess(&ok);
    args->get_WebErrorStatus(&why);
    if (!ok && why != COREWEBVIEW2_WEB_ERROR_STATUS_OPERATION_CANCELED) {
        say("page did not load, error %d", (int)why);
        set_flag(F_LOAD_FAILED, true);
        publish();
        SetTimer(g_window, 2, 15000, nullptr);
    }
    LPWSTR uri = nullptr;
    if (ok && SUCCEEDED(view->get_Source(&uri))) {
        if (sites::after_sign_in(svc(), uri)) { say("signed in there, so on to the music page"); go(svc().home); }
        // Sent somewhere else instead of to the music: in Europe YouTube first asks about cookies. Only the user can answer that.
        else if (!g_signing_in && !sites::is_music(svc(), uri) && !host_of(uri).empty()) { say("the site asks something first"); set_flag(F_ASKS, true); publish(); }
    }
    CoTaskMemFree(uri);
    return S_OK;
}
static std::wstring read_utf8(const std::wstring &path);
static std::wstring script_for(const Service &s) {
    const std::wstring core = read_utf8(g_folder + L"\\web\\core.js"), own = read_utf8(g_folder + L"\\web\\" + s.id + L".js");
    if (core.empty() || own.empty()) { say("the web folder is incomplete"); return L""; }
    return L"(() => {\n'use strict';\nif (window.top !== window || !window.chrome?.webview) return;\n" + core + L"\n" + own + L"\n})();";
}
static HRESULT on_failed(ICoreWebView2 *view, ICoreWebView2ProcessFailedEventArgs *args) {
    COREWEBVIEW2_PROCESS_FAILED_KIND kind;
    args->get_ProcessFailedKind(&kind);
    say("a browser process failed, kind %d", (int)kind);
    if (kind == COREWEBVIEW2_PROCESS_FAILED_KIND_RENDER_PROCESS_EXITED) { 
        const bool played = g_state.flags & (F_PLAYING | F_COMING);
        g_ready = false; g_sounded = false;
        set_flag(F_READY | F_PLAYING | F_COMING, false);
        publish();
        if (played) to_page(L"resume"); // waits for the new page, and a pause that comes meanwhile replaces it
        set_visible();
        static ULONGLONG last;
        const ULONGLONG t = GetTickCount64();
        if (last && t - last < 10000) SetTimer(g_window, 2, 15000, nullptr); // again so soon: not in a tight circle
        else if (g_signing_in) view->Reload();
        else go(svc().home); // not the same address again: a song's own page starts to play by itself, also when it was paused
        last = t;
    }
    else if (kind == COREWEBVIEW2_PROCESS_FAILED_KIND_BROWSER_PROCESS_EXITED) PostQuitMessage(1);
    return S_OK;
}

static HRESULT on_sound(ICoreWebView2 *view, IUnknown *) {
    ICoreWebView2_8 *v8 = nullptr;
    BOOL on = FALSE;
    if (SUCCEEDED(view->QueryInterface(__uuidof(ICoreWebView2_8), (void **)&v8)) && v8) { v8->get_IsDocumentPlayingAudio(&on); v8->Release(); }
    say("sound: %s", on ? "on" : "off");
    if (on && !g_sounded) SetTimer(g_window, 4, 3000, nullptr);
    return S_OK;
}

static void no_runtime(HRESULT hr) {
    say("WebView2 did not start: 0x%08lX", (unsigned long)hr);
    set_flag(F_NO_RUNTIME, true);
    publish();
    if (!g_game && !g_selftest) MessageBoxW(nullptr, L"Microsoft Edge WebView2 did not start, so Flamingo FM can't open. It comes with Windows 11, and Microsoft offers it as a free download.", L"Flamingo FM", MB_ICONWARNING);
    if (g_selftest) PostQuitMessage(1);
}

static void set_up_page(ICoreWebView2 *view) { // the music page and the windows it opens
    ICoreWebView2Settings *s = nullptr;
    if (FAILED(view->get_Settings(&s)) || !s) return;
    s->put_AreDevToolsEnabled(FALSE);
    s->put_AreHostObjectsAllowed(FALSE);
    s->put_IsStatusBarEnabled(FALSE);
    ICoreWebView2Settings4 *s4 = nullptr; // it neither offers to keep passwords nor fills in forms
    if (SUCCEEDED(s->QueryInterface(__uuidof(ICoreWebView2Settings4), (void **)&s4)) && s4) { s4->put_IsPasswordAutosaveEnabled(FALSE); s4->put_IsGeneralAutofillEnabled(FALSE); s4->Release(); }
    s->Release();
}

static HRESULT on_controller(HRESULT hr, ICoreWebView2Controller *c) {
    g_making = false;
    if (FAILED(hr) || !c) { no_runtime(hr); return S_OK; }
    if (g_made_for != g_service) { c->Close(); open_service(); return S_OK; } // changed meanwhile
    g_controller = c;
    c->AddRef();
    c->get_CoreWebView2(&g_view);
    layout();
    set_up_page(g_view);
    EventRegistrationToken t;
    g_view->add_WebMessageReceived(new Handler<ICoreWebView2WebMessageReceivedEventHandler, ICoreWebView2 *, ICoreWebView2WebMessageReceivedEventArgs *>(on_message), &t);
    g_view->add_NewWindowRequested(new Handler<ICoreWebView2NewWindowRequestedEventHandler, ICoreWebView2 *, ICoreWebView2NewWindowRequestedEventArgs *>(on_new_window), &t);
    g_view->add_NavigationStarting(new Handler<ICoreWebView2NavigationStartingEventHandler, ICoreWebView2 *, ICoreWebView2NavigationStartingEventArgs *>(on_starting), &t);
    g_view->add_NavigationCompleted(new Handler<ICoreWebView2NavigationCompletedEventHandler, ICoreWebView2 *, ICoreWebView2NavigationCompletedEventArgs *>(on_completed), &t);
    g_view->add_SourceChanged(new Handler<ICoreWebView2SourceChangedEventHandler, ICoreWebView2 *, ICoreWebView2SourceChangedEventArgs *>(on_source), &t);
    g_view->add_ProcessFailed(new Handler<ICoreWebView2ProcessFailedEventHandler, ICoreWebView2 *, ICoreWebView2ProcessFailedEventArgs *>(on_failed), &t);
    ICoreWebView2_19 *v19 = nullptr;
    if (SUCCEEDED(g_view->QueryInterface(__uuidof(ICoreWebView2_19), (void **)&v19)) && v19) {
        v19->put_MemoryUsageTargetLevel(COREWEBVIEW2_MEMORY_USAGE_TARGET_LEVEL_LOW);
        v19->Release();
    }
    set_visible();
    ICoreWebView2_8 *v8 = nullptr;
    if (SUCCEEDED(g_view->QueryInterface(__uuidof(ICoreWebView2_8), (void **)&v8)) && v8) {
        v8->add_IsDocumentPlayingAudioChanged(new Handler<ICoreWebView2IsDocumentPlayingAudioChangedEventHandler, ICoreWebView2 *, IUnknown *>(on_sound), &t);
        v8->Release();
    }
    // The first page may only open once the script is sure to be in it.
    const std::wstring script = script_for(svc());
    ICoreWebView2 *const view = g_view;
    auto open = [view](HRESULT done) {
        if (view != g_view) return S_OK; // another service meanwhile
        if (FAILED(done)) { say("the page script was not taken: 0x%08lX", (unsigned long)done); set_flag(F_BROKEN, true); publish(); }
        go(svc().home);
        return S_OK;
    };
    hr = script.empty() ? E_FAIL : g_view->AddScriptToExecuteOnDocumentCreated(script.c_str(), new Handler<ICoreWebView2AddScriptToExecuteOnDocumentCreatedCompletedHandler, HRESULT, LPCWSTR>([open](HRESULT done, LPCWSTR) { return open(done); }));
    if (FAILED(hr)) open(hr);
    return S_OK;
}
static HRESULT on_environment(HRESULT hr, ICoreWebView2Environment *env) {
    if (FAILED(hr) || !env) { g_making = false; no_runtime(hr); return S_OK; }
    LPWSTR v = nullptr;
    if (SUCCEEDED(env->get_BrowserVersionString(&v)) && v) say("WebView2 %ls", v);
    CoTaskMemFree(v);
    if (g_environment) g_environment->Release();
    g_environment = env; // for the windows a sign-in opens
    env->AddRef();
    hr = env->CreateCoreWebView2Controller(g_window, new Handler<ICoreWebView2CreateCoreWebView2ControllerCompletedHandler, HRESULT, ICoreWebView2Controller *>(on_controller));
    if (FAILED(hr)) { g_making = false; no_runtime(hr); }
    return S_OK;
}

static void erase() {
    close_popups();
    ICoreWebView2_13 *v = nullptr;
    ICoreWebView2Profile *p = nullptr;
    ICoreWebView2Profile2 *p2 = nullptr;
    if (g_view && SUCCEEDED(g_view->QueryInterface(__uuidof(ICoreWebView2_13), (void **)&v)) && v && SUCCEEDED(v->get_Profile(&p)) && p && SUCCEEDED(p->QueryInterface(__uuidof(ICoreWebView2Profile2), (void **)&p2)) && p2)
    {
        const int service = g_service;
        const HRESULT hr = p2->ClearBrowsingDataAll(new Handler<ICoreWebView2ClearBrowsingDataCompletedHandler, HRESULT>([service](HRESULT done) { if (service == g_service) on_erased(done); return S_OK; }));
        if (FAILED(hr)) on_erased(hr); // it did not even start
    } else { say("erase: this WebView2 can't"); by_hand(); }
    if (p2) p2->Release();
    if (p) p->Release();
    if (v) v->Release();
}

// ---- the account window: whose page it is, what is kept, and the page itself below ----

enum { ID_IN = 100, ID_ERASE, ID_CLOSE, ID_LIST, STRIP = 104 };
static int px(int n) { return MulDiv(n, GetDpiForWindow(g_window), 96); }
static HFONT face(int size, bool bold) { return CreateFontW(-px(size), 0, 0, 0, bold ? FW_SEMIBOLD : FW_NORMAL, 0, 0, 0, DEFAULT_CHARSET, 0, 0, CLEARTYPE_QUALITY, 0, L"Segoe UI"); }
static void layout() {
    if (!g_window) return;
    RECT r;
    GetClientRect(g_window, &r);
    const bool in = g_state.flags & F_SIGNED_IN;
    ShowWindow(g_button_in, in ? SW_HIDE : SW_SHOW);
    SetWindowTextW(g_button_in, at_music() ? L"Sign in" : L"Start over");
    SetWindowTextW(g_button_close, g_game ? L"Back to the game" : L"Close");
    int x = r.right;
    for (HWND b : {g_button_close, g_button_erase, g_button_in}) { x -= px(174); MoveWindow(b, x, px(12), px(162), px(32), TRUE); }
    ShowWindow(g_list, g_game ? SW_HIDE : SW_SHOW); // in the game the panel is where you switch
    SendMessageW(g_list, CB_SETCURSEL, g_service, 0);
    MoveWindow(g_list, x - px(174), px(14), px(162), px(200), TRUE);
    RECT page = {0, px(STRIP), r.right, r.bottom};
    // Unseen, the page is tall, so that more of a long list is there at once.
    if (!g_signing_in && g_service == SV_SPOTIFY) page.bottom = page.top + px(2400);
    if (g_controller && r.bottom > page.top) g_controller->put_Bounds(page);
    InvalidateRect(g_window, nullptr, TRUE);
}
// The top of a window: the real address of the page below it, and two lines about it.
static void paint_strip(HWND w, HDC dc, ICoreWebView2 *view, const std::wstring &not_gone_to, int buttons) {
    LPWSTR uri = nullptr;
    if (view) view->get_Source(&uri);
    const std::wstring host = host_of(uri);
    CoTaskMemFree(uri);
    RECT r;
    GetClientRect(w, &r);
    r.bottom = px(STRIP);
    HBRUSH back = CreateSolidBrush(RGB(24, 22, 28));
    FillRect(dc, &r, back);
    DeleteObject(back);
    SetBkMode(dc, TRANSPARENT);
    auto line = [&](const std::wstring &s, int y, int size, bool bold, COLORREF c, int right) {
        HFONT f = face(size, bold);
        HGDIOBJ was = SelectObject(dc, f);
        SetTextColor(dc, c);
        RECT at = {px(18), px(y), r.right - px(right), px(y + size * 3 / 2 + 4)};
        DrawTextW(dc, s.c_str(), -1, &at, DT_SINGLELINE | DT_END_ELLIPSIS | DT_NOPREFIX);
        SelectObject(dc, was);
        DeleteObject(f);
    };
    const bool google = g_service == SV_SPOTIFY && !host.compare(0, 16, L"accounts.google.");
    line(host.empty() ? L"Opening " + std::wstring(svc().name) : L"https://" + host, 12, 18, true, RGB(255, 255, 255), buttons);
    if (!not_gone_to.empty()) line(L"Stopped: the page tried to open " + not_gone_to + L", which is not part of " + svc().name + L".", 50, 13, false, RGB(255, 170, 90), 18);
    else if (google) line(L"Google doesn\u2019t accept you here? Press \u201cStart over\u201d and type your Google email address on Spotify\u2019s own page instead of choosing Google.", 50, 13, false, RGB(255, 214, 150), 18);
    else line(L"This is the website itself, shown by Microsoft Edge WebView2. Flamingo FM does not read or keep what you type here.", 50, 13, false, RGB(200, 198, 206), 18);
    line(L"Signing in is optional. The browser part keeps you signed in on this PC only, and \u201cSign out and erase\u201d removes it all.", 73, 13, false, RGB(200, 198, 206), 18);
}

// ---- windows that a sign-in opens ----
// WebView2 would make a bare one by itself. These are ours, so the same rules hold in them: only the service's
// own sites and sign-ins, the real address at the top, and no window out of a window.

struct Popup { HWND window; ICoreWebView2Controller *controller; ICoreWebView2 *view; std::wstring stopped; };
static std::vector<Popup *> g_popups;
static void close_popups() { while (!g_popups.empty()) DestroyWindow(g_popups.back()->window); }

static LRESULT CALLBACK popup_proc(HWND w, UINT m, WPARAM wp, LPARAM lp) {
    Popup *p = (Popup *)GetWindowLongPtrW(w, GWLP_USERDATA);
    switch (m) {
        case WM_SIZE:
            if (p && p->controller && wp != SIZE_MINIMIZED) { RECT r; GetClientRect(w, &r); r.top = px(STRIP); if (r.bottom > r.top) p->controller->put_Bounds(r); }
            InvalidateRect(w, nullptr, TRUE);
            return 0;
        case WM_PAINT: { PAINTSTRUCT s; HDC dc = BeginPaint(w, &s); paint_strip(w, dc, p ? p->view : nullptr, p ? p->stopped : L"", 18); EndPaint(w, &s); return 0; }
        case WM_CLOSE: DestroyWindow(w); return 0;
        case WM_NCDESTROY:
            if (p) {
                g_popups.erase(std::remove(g_popups.begin(), g_popups.end(), p), g_popups.end());
                if (p->controller) { p->controller->Close(); p->controller->Release(); }
                if (p->view) p->view->Release();
                delete p;
            }
            SetWindowLongPtrW(w, GWLP_USERDATA, 0);
            return 0;
    }
    return DefWindowProcW(w, m, wp, lp);
}

static HRESULT on_new_window(ICoreWebView2 *, ICoreWebView2NewWindowRequestedEventArgs *args) {
    args->put_Handled(TRUE); // never one of WebView2's own
    LPWSTR uri = nullptr;
    args->get_Uri(&uri);
    const bool blank = !uri || !*uri || !wcscmp(uri, L"about:blank"); // some open it empty, and send it on later
    const bool may = g_signing_in && g_environment && g_popups.size() < 3 && (blank || allowed(uri));
    if (!may) { if (g_signing_in && !blank) { g_stopped = stopped(uri); InvalidateRect(g_window, nullptr, TRUE); } CoTaskMemFree(uri); return S_OK; }
    went("window:", uri);
    CoTaskMemFree(uri);

    ICoreWebView2Deferral *later = nullptr;
    if (FAILED(args->GetDeferral(&later)) || !later) return S_OK;
    RECT r;
    GetWindowRect(g_window, &r);
    const HWND w = CreateWindowExW(WS_EX_TOPMOST, L"FlamingoFMPopup", (std::wstring(L"Flamingo FM: ") + svc().name).c_str(), WS_OVERLAPPEDWINDOW | WS_CLIPCHILDREN, r.left + px(60), r.top + px(60), px(960), px(760), g_window, nullptr, GetModuleHandleW(nullptr), nullptr);
    if (!w) { later->Complete(); later->Release(); return S_OK; }
    Popup *p = new Popup{w, nullptr, nullptr, L""};
    SetWindowLongPtrW(w, GWLP_USERDATA, (LONG_PTR)p);
    g_popups.push_back(p);
    args->AddRef();
    auto made = [w, args, later](HRESULT hr, ICoreWebView2Controller *c) {
        auto here = std::find_if(g_popups.begin(), g_popups.end(), [&](Popup *q) { return q->window == w; });
        ICoreWebView2 *view = nullptr;
        if (here == g_popups.end()) { if (c) c->Close(); } // closed meanwhile
        else if (FAILED(hr) || !c || FAILED(c->get_CoreWebView2(&view)) || !view) { say("a sign-in window did not open: 0x%08lX", (unsigned long)hr); DestroyWindow(w); }
        else {
            Popup *q = *here;
            q->controller = c;
            c->AddRef();
            q->view = view;
            set_up_page(view);
            EventRegistrationToken t;
            view->add_NavigationStarting(new Handler<ICoreWebView2NavigationStartingEventHandler, ICoreWebView2 *, ICoreWebView2NavigationStartingEventArgs *>([q](ICoreWebView2 *, ICoreWebView2NavigationStartingEventArgs *a) {
                LPWSTR to = nullptr;
                if (SUCCEEDED(a->get_Uri(&to)) && to && wcscmp(to, L"about:blank") && !allowed(to)) { a->put_Cancel(TRUE); q->stopped = stopped(to); }
                else { q->stopped.clear(); went("window:", to); }
                CoTaskMemFree(to);
                InvalidateRect(q->window, nullptr, TRUE);
                return S_OK;
            }), &t);
            view->add_NewWindowRequested(new Handler<ICoreWebView2NewWindowRequestedEventHandler, ICoreWebView2 *, ICoreWebView2NewWindowRequestedEventArgs *>([q](ICoreWebView2 *, ICoreWebView2NewWindowRequestedEventArgs *a) {
                LPWSTR to = nullptr;
                a->put_Handled(TRUE);
                a->get_Uri(&to);
                say("no window out of a sign-in window");
                CoTaskMemFree(to);
                return S_OK;
            }), &t);
            view->add_SourceChanged(new Handler<ICoreWebView2SourceChangedEventHandler, ICoreWebView2 *, ICoreWebView2SourceChangedEventArgs *>([q](ICoreWebView2 *, ICoreWebView2SourceChangedEventArgs *) { InvalidateRect(q->window, nullptr, TRUE); return S_OK; }), &t);
            view->add_WindowCloseRequested(new Handler<ICoreWebView2WindowCloseRequestedEventHandler, ICoreWebView2 *, IUnknown *>([w](ICoreWebView2 *, IUnknown *) { PostMessageW(w, WM_CLOSE, 0, 0); return S_OK; }), &t);
            args->put_NewWindow(view);
            ShowWindow(w, SW_SHOWNORMAL);
            SendMessageW(w, WM_SIZE, SIZE_RESTORED, 0);
            SetForegroundWindow(w);
        }
        later->Complete();
        later->Release();
        args->Release();
        return S_OK;
    };
    const HRESULT hr = g_environment->CreateCoreWebView2Controller(w, new Handler<ICoreWebView2CreateCoreWebView2ControllerCompletedHandler, HRESULT, ICoreWebView2Controller *>(made));
    if (FAILED(hr)) made(hr, nullptr);
    return S_OK;
}

static LRESULT CALLBACK window_proc(HWND w, UINT m, WPARAM wp, LPARAM lp) {
    switch (m) {
        case WM_COMMANDS: take_commands(); return 0;
        case WM_GAME_GONE: PostQuitMessage(0); return 0;
        case WM_SIZE:
            if (wp != SIZE_MINIMIZED) layout();
            return 0;
        case WM_DPICHANGED: {
            const RECT *r = (const RECT *)lp;
            SetWindowPos(w, nullptr, r->left, r->top, r->right - r->left, r->bottom - r->top, SWP_NOZORDER | SWP_NOACTIVATE);
            layout();
            return 0;
        }
        case WM_PAINT: { PAINTSTRUCT p; { HDC dc = BeginPaint(w, &p); paint_strip(w, dc, g_view, g_stopped, 714); } EndPaint(w, &p); return 0; }
        case WM_COMMAND:
            if (LOWORD(wp) == ID_IN) sign_in();
            else if (LOWORD(wp) == ID_LIST && HIWORD(wp) == CBN_SELCHANGE) { change_service((int)SendMessageW(g_list, CB_GETCURSEL, 0, 0)); layout(); }
            else if (LOWORD(wp) == ID_CLOSE) SendMessageW(w, WM_CLOSE, 0, 0);
            else if (LOWORD(wp) == ID_ERASE && MessageBoxW(w, (std::wstring(L"Sign out of ") + svc().name + L" and erase everything Flamingo FM keeps for it on this PC?").c_str(), L"Flamingo FM", MB_YESNO | MB_ICONQUESTION) == IDYES) erase();
            return 0;
        case WM_TIMER:
            if (wp == 3) { to_page(L"report"); return 0; } // self-test
            KillTimer(w, wp);
            if (wp == 5) { g_reading = false; set_visible(); }
            if (wp == 4) { g_sounded = true; set_visible(); say("sound works, page hidden"); }
            if (wp == 1) PostQuitMessage(0);
            if (wp == 2 && g_view && !g_ready) go(svc().home);
            return 0;
        case WM_CLOSE:
            if (g_game) show_window(false); else PostQuitMessage(0);
            return 0;
    }
    return DefWindowProcW(w, m, wp, lp);
}

struct Watch { HANDLE game, quit, command; }; // the game, or the plugin, says it is over; or there is a command
static DWORD WINAPI watch(void *p) {
    Watch *w = (Watch *)p;
    HANDLE h[3] = {w->game, w->quit, w->command};
    while (WaitForMultipleObjects(3, h, FALSE, INFINITE) == WAIT_OBJECT_0 + 2) PostMessageW(g_window, WM_COMMANDS, 0, 0);
    PostMessageW(g_window, WM_GAME_GONE, 0, 0);
    return 0;
}

static std::wstring read_utf8(const std::wstring &path) {
    std::string raw;
    if (FILE *f = _wfopen(path.c_str(), L"rb")) {
        char b[4096];
        size_t n;
        while ((n = fread(b, 1, sizeof b, f))) raw.append(b, n);
        fclose(f);
    }
    int n = MultiByteToWideChar(CP_UTF8, 0, raw.data(), (int)raw.size(), nullptr, 0);
    std::wstring out(n, 0);
    MultiByteToWideChar(CP_UTF8, 0, raw.data(), (int)raw.size(), &out[0], n);
    return out;
}

static void open_service() {
    if (g_making) return; // on_controller sees that another one is wanted
    static HMODULE loader = LoadLibraryW((g_folder + L"\\WebView2Loader.bin").c_str());
    static auto create = loader ? (HRESULT(STDAPICALLTYPE *)(PCWSTR, PCWSTR, ICoreWebView2EnvironmentOptions *, ICoreWebView2CreateCoreWebView2EnvironmentCompletedHandler *))(void *)GetProcAddress(loader, "CreateCoreWebView2EnvironmentWithOptions") : nullptr;
    g_made_for = g_service;
    g_making = true;
    // Each service has a folder of its own, so that none sees another's sign-in.
    HRESULT hr = create && !script_for(svc()).empty() ? create(nullptr, (g_data + L"\\" + svc().id).c_str(), nullptr, new Handler<ICoreWebView2CreateCoreWebView2EnvironmentCompletedHandler, HRESULT, ICoreWebView2Environment *>(on_environment)) : E_FAIL;
    if (FAILED(hr)) { g_making = false; no_runtime(hr); }
}

int WINAPI wWinMain(HINSTANCE self, HINSTANCE, PWSTR, int) {
    int argc = 0;
    PWSTR *argv = CommandLineToArgvW(GetCommandLineW(), &argc);
    bool asked = false;
    for (int i = 1; i < argc; i++) {
        if (!wcscmp(argv[i], L"--game") && i + 1 < argc) g_game = wcstoul(argv[++i], nullptr, 10);
        else if (!wcscmp(argv[i], L"--key") && i + 1 < argc) g_key = argv[++i];
        else if (!wcscmp(argv[i], L"--service") && i + 1 < argc) { const int n = _wtoi(argv[++i]); if (n >= 0 && n < SERVICES) { g_service = n; asked = true; } }
        else if (!wcscmp(argv[i], L"--selftest")) g_selftest = true;
        else if (!wcscmp(argv[i], L"--hidden")) g_never_visible = true;
    }
    wchar_t path[MAX_PATH];
    GetModuleFileNameW(nullptr, path, MAX_PATH);
    g_folder = path;
    g_folder.resize(g_folder.rfind(L'\\'));
    if (!asked) { // opened by hand: the service last used in the game
        wchar_t v[32];
        GetPrivateProfileStringW(L"FlamingoFM", L"service", L"", v, 32, (g_folder + L"\\..\\FlamingoFM.ini").c_str());
        for (int i = 0; i < SERVICES; i++) if (!_wcsicmp(v, SERVICE[i].id)) g_service = i;
    }
    PWSTR local = nullptr;
    if (FAILED(SHGetKnownFolderPath(FOLDERID_LocalAppData, 0, nullptr, &local))) return 1;
    g_data = std::wstring(local) + (g_selftest ? (g_never_visible ? L"\\FlamingoFM-selftest-hidden" : L"\\FlamingoFM-selftest") : L"\\FlamingoFM");
    CoTaskMemFree(local);
    CreateDirectoryW(g_data.c_str(), nullptr);
    g_log = _wfopen((g_selftest ? g_folder + (g_never_visible ? L"\\selftest-hidden.txt" : L"\\selftest.txt") : g_folder + L"\\player.log").c_str(), L"w");
    say("Flamingo FM player 0.2.1, %ls%s", svc().name, g_selftest ? " self-test" : "");

    // Behind the game in every queue, and off the graphics card.
    SetPriorityClass(GetCurrentProcess(), BELOW_NORMAL_PRIORITY_CLASS);
    SetEnvironmentVariableW(L"WEBVIEW2_ADDITIONAL_BROWSER_ARGUMENTS",
        L"--disable-gpu --autoplay-policy=no-user-gesture-required --disable-features=IntensiveWakeUpThrottling,CalculateNativeWinOcclusion");
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);

    WNDCLASSW wc = {};
    wc.lpfnWndProc = window_proc;
    wc.hInstance = self;
    wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    wc.hbrBackground = (HBRUSH)GetStockObject(BLACK_BRUSH);
    wc.lpszClassName = L"FlamingoFMPlayer";
    RegisterClassW(&wc);
    wc.lpfnWndProc = popup_proc;
    wc.lpszClassName = L"FlamingoFMPopup";
    RegisterClassW(&wc);
    wc.lpszClassName = L"FlamingoFMPlayer";
    int sw = GetSystemMetrics(SM_CXSCREEN), sh = GetSystemMetrics(SM_CYSCREEN), w = sw < 1280 ? sw - 80 : 1200, h = sh < 980 ? sh - 120 : 860;
    g_window = CreateWindowExW(WS_EX_TOPMOST, wc.lpszClassName, L"Flamingo FM", WS_OVERLAPPEDWINDOW | WS_CLIPCHILDREN, (sw - w) / 2, (sh - h) / 2, w, h, nullptr, nullptr, self, nullptr);
    if (!g_window) return 1;
    auto button = [&](const wchar_t *text, int id) { HWND b = CreateWindowExW(0, L"BUTTON", text, WS_CHILD | WS_VISIBLE | WS_TABSTOP, 0, 0, 10, 10, g_window, (HMENU)(INT_PTR)id, self, nullptr); SendMessageW(b, WM_SETFONT, (WPARAM)face(13, false), TRUE); return b; };
    g_button_in = button(L"Sign in", ID_IN);
    g_button_erase = button(L"Sign out and erase", ID_ERASE);
    g_button_close = button(L"Close", ID_CLOSE);
    g_list = CreateWindowExW(0, L"COMBOBOX", L"", WS_CHILD | WS_TABSTOP | CBS_DROPDOWNLIST, 0, 0, 10, 10, g_window, (HMENU)(INT_PTR)ID_LIST, self, nullptr);
    SendMessageW(g_list, WM_SETFONT, (WPARAM)face(13, false), TRUE);
    for (const Service &s : SERVICE) SendMessageW(g_list, CB_ADDSTRING, 0, (LPARAM)s.name);
    g_state.service = g_service;

    if (g_game) {
        wchar_t name[96];
        fm_name(name, 96, g_key.c_str(), L"memory");
        HANDLE map = OpenFileMappingW(FILE_MAP_ALL_ACCESS, FALSE, name);
        if (map) g_shared = (FmShared *)MapViewOfFile(map, FILE_MAP_ALL_ACCESS, 0, 0, sizeof(FmShared));
        static Watch watching;
        watching.game = OpenProcess(SYNCHRONIZE, FALSE, g_game);
        fm_name(name, 96, g_key.c_str(), L"command");
        watching.command = OpenEventW(SYNCHRONIZE, FALSE, name);
        fm_name(name, 96, g_key.c_str(), L"quit");
        watching.quit = OpenEventW(SYNCHRONIZE, FALSE, name);
        fm_name(name, 96, g_key.c_str(), L"state");
        g_state_event = OpenEventW(EVENT_MODIFY_STATE, FALSE, name);
        if (!g_shared || g_shared->magic != FM_MAGIC || g_shared->version != FM_VERSION || !watching.game || !watching.command || !watching.quit || !g_state_event) { say("no game to connect to"); return 1; }
        CloseHandle(CreateThread(nullptr, 0, watch, &watching, 0, nullptr));
        g_state.volume = -1;
        // Not from 0 again: the plugin may still have a list or a cover with that number, of the player before this one.
        g_state.track_gen = g_state.art_gen = g_state.list_gen = g_state.items_gen = (uint32_t)GetTickCount64() | 1;
        publish();
        PostMessageW(g_window, WM_COMMANDS, 0, 0); // what was asked for before this process was up
    } else if (!g_selftest) show_window(true);
    else { SetTimer(g_window, 1, 40000, nullptr); SetTimer(g_window, 3, 3000, nullptr); }

    open_service();

    MSG m;
    while (GetMessageW(&m, nullptr, 0, 0) > 0) { TranslateMessage(&m); DispatchMessageW(&m); }
    close_popups();
    if (g_controller) g_controller->Close();
    say("closed");
    return 0;
}
