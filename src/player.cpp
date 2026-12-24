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
#include <string>
#include <vector>
#include "WebView2.h"
#include "shared.h"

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
__CRT_UUID_DECL(ICoreWebView2Settings4, 0xcb56846c, 0x4168, 0x4d53, 0xb0, 0x4f, 0x03, 0xb6, 0xd6, 0x79, 0x6f, 0xf2)

// hosts: where the window may go. "accounts.google." is any country's Google sign-in.
struct Service { const wchar_t *id, *name, *home, *sign_in; std::vector<std::wstring> hosts; };
static const Service SERVICE[SERVICES] = {
    {L"youtube", L"YouTube Music", L"https://music.youtube.com/", L"https://accounts.google.com/ServiceLogin?service=youtube&continue=https%3A%2F%2Fwww.youtube.com%2Fsignin%3Faction_handle_signin%3Dtrue%26app%3Ddesktop%26next%3Dhttps%253A%252F%252Fmusic.youtube.com%252F",
        {L".youtube.com", L".google.com", L"accounts.google."}},
    {L"spotify", L"Spotify", L"https://open.spotify.com/", L"https://accounts.spotify.com/login?continue=https%3A%2F%2Fopen.spotify.com%2F",
        {L".spotify.com", L"accounts.google.", L"accounts.youtube.com", L"appleid.apple.com", L".facebook.com"}}, // Spotify's own other ways to sign in. Google's goes past accounts.youtube.com
    {L"apple", L"Apple Music", L"https://music.apple.com/", nullptr, {L".apple.com"}}, // signs in on its own page
};
static int g_service = SV_YOUTUBE;
static const Service &svc() { return SERVICE[g_service]; }
static const wchar_t FS = 0x1f, RS = 0x1e;
enum { WM_COMMANDS = WM_APP + 1, WM_GAME_GONE };

static FmShared *g_shared;
static HANDLE g_state_event;
static HWND g_window;
static ICoreWebView2Controller *g_controller;
static ICoreWebView2 *g_view;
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
static std::vector<std::wstring> g_waiting; // commands from before the page was ready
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
    InterlockedIncrement(&g_shared->seq);
    MemoryBarrier();
    memcpy(&g_shared->state, &g_state, sizeof g_state);
    MemoryBarrier();
    InterlockedIncrement(&g_shared->seq);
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
    publish();
}

static void to_page(const std::wstring &message) {
    if (!g_ready) { if (g_waiting.size() < 16) g_waiting.push_back(message); return; }
    if (g_view) g_view->PostWebMessageAsString(message.c_str());
}

static void sign_in() {
    if (svc().sign_in) go(svc().sign_in);
    else to_page(L"signin");
}

// Everything the browser part keeps for this service: the sign-in, settings, stored pages.
static HRESULT on_erased(HRESULT hr) {
    say("erased: 0x%08lX", (unsigned long)hr);
    g_ready = false;
    set_flag(F_SIGNED_IN | F_READY, false);
    publish();
    go(svc().home);
    return S_OK;
}

static void change_service(int to) {
    if (to < 0 || to >= SERVICES || to == g_service) return;
    g_service = to;
    g_ready = g_sounded = false;
    g_waiting.clear();
    g_track.clear();
    const uint32_t tracks = g_state.track_gen, arts = g_state.art_gen, lists = g_state.list_gen;
    memset(&g_state, 0, sizeof g_state);
    g_state.track_gen = tracks;
    g_state.art_gen = arts + 1;
    g_state.list_gen = lists + 1;
    g_state.service = to;
    g_state.flags = F_BUSY;
    publish();
    if (g_controller) { g_controller->Close(); g_controller->Release(); g_controller = nullptr; }
    if (g_view) { g_view->Release(); g_view = nullptr; }
    say("service: %ls", svc().name);
    open_service();
}

static void take_commands() {
    if (!g_shared) return;
    while (g_shared->cmd_tail != g_shared->cmd_head) {
        FmCommand c = g_shared->cmd[(uint32_t)g_shared->cmd_tail % 32];
        c.text[127] = 0;
        InterlockedIncrement(&g_shared->cmd_tail);
        std::wstring arg = std::to_wstring(c.arg);
        if (c.type == CMD_VIEW || c.type == CMD_SEARCH || c.type == CMD_PLAY || c.type == CMD_MENU || c.type == CMD_RESUME) read_page();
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
            case CMD_SHOW_WINDOW: show_window(true); if (!(g_state.flags & F_SIGNED_IN)) sign_in(); break;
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
        set_flag(F_LOAD_FAILED, false);
        bool was = (g_state.flags & F_SIGNED_IN) != 0;
        set_flag(F_SIGNED_IN, in);
        say("page ready, signed in: %s", in ? "yes" : "no");
        std::vector<std::wstring> w;
        w.swap(g_waiting);
        if (w.empty() && !g_selftest) w.push_back(std::wstring(L"view") + FS + std::to_wstring(g_state.view)); // fill the open tab
        for (auto &s : w) to_page(s);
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
    HRESULT (*run)(A...);
    explicit Handler(HRESULT (*f)(A...)) : run(f) {}
    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID id, void **out) override {
        if (IsEqualIID(id, IID_IUnknown) || IsEqualIID(id, __uuidof(I))) { *out = this; AddRef(); return S_OK; }
        *out = nullptr;
        return E_NOINTERFACE;
    }
    ULONG STDMETHODCALLTYPE AddRef() override { return ++refs; }
    ULONG STDMETHODCALLTYPE Release() override { ULONG n = --refs; if (!n) delete this; return n; }
    HRESULT STDMETHODCALLTYPE Invoke(A... a) override { return run(a...); }
};

// The host of an https address, in small letters, or nothing. What stands before an @ is not the host.
static std::wstring host_of(LPCWSTR uri) {
    if (!uri || wcsncmp(uri, L"https://", 8)) return L"";
    std::wstring h = uri + 8;
    h.resize(std::min(h.size(), h.find_first_of(L"/?#\\")));
    const size_t at = h.rfind(L'@');
    if (at != std::wstring::npos) h.erase(0, at + 1);
    h.resize(std::min(h.size(), h.find(L':')));
    CharLowerBuffW(&h[0], (DWORD)h.size());
    return h;
}
static bool allowed(const std::wstring &host) {
    for (const std::wstring &a : svc().hosts) {
        if (a[0] == L'.') { // the site and everything under it
            if (host == a.substr(1) || (host.size() > a.size() && !host.compare(host.size() - a.size(), a.size(), a))) return true;
        } else if (a.back() == L'.') { // a country's ending: com, de, co.uk, com.br
            if (host.compare(0, a.size(), a)) continue;
            const std::wstring end = host.substr(a.size());
            const size_t dot = end.find(L'.');
            if (end == L"com" || (end.size() == 2 && dot == std::wstring::npos) || (dot != std::wstring::npos && end.size() == dot + 3 && (end.substr(0, dot) == L"co" || end.substr(0, dot) == L"com"))) return true;
        } else if (host == a) return true;
    }
    return false;
}
static bool from_music(LPCWSTR uri) { return uri && !wcsncmp(uri, svc().home, wcslen(svc().home)); }

static HRESULT on_message(ICoreWebView2 *, ICoreWebView2WebMessageReceivedEventArgs *args) {
    LPWSTR uri = nullptr, text = nullptr;
    if (SUCCEEDED(args->get_Source(&uri)) && from_music(uri) && SUCCEEDED(args->TryGetWebMessageAsString(&text)) && text) from_page(text);
    CoTaskMemFree(uri);
    CoTaskMemFree(text);
    return S_OK;
}
static void stopped(LPCWSTR uri) {
    const std::wstring h = host_of(uri);
    g_stopped = h.empty() ? L"an address that is not secure" : h;
    say("did not go to %ls", g_stopped.c_str());
    InvalidateRect(g_window, nullptr, TRUE);
}
static HRESULT on_new_window(ICoreWebView2 *, ICoreWebView2NewWindowRequestedEventArgs *args) {
    LPWSTR uri = nullptr;
    args->get_Uri(&uri);
    // A sign-in may need a window of its own. WebView2 makes it, with the address at its top.
    if (!g_signing_in || !allowed(host_of(uri))) { args->put_Handled(TRUE); if (g_signing_in) stopped(uri); }
    CoTaskMemFree(uri);
    return S_OK;
}
static HRESULT on_starting(ICoreWebView2 *, ICoreWebView2NavigationStartingEventArgs *args) {
    LPWSTR uri = nullptr;
    if (SUCCEEDED(args->get_Uri(&uri)) && uri && wcscmp(uri, L"about:blank") && !allowed(host_of(uri))) { args->put_Cancel(TRUE); stopped(uri); }
    else { g_ready = false; g_stopped.clear(); }
    CoTaskMemFree(uri);
    return S_OK;
}
static HRESULT on_source(ICoreWebView2 *, ICoreWebView2SourceChangedEventArgs *) { InvalidateRect(g_window, nullptr, TRUE); return S_OK; }
static HRESULT on_completed(ICoreWebView2 *, ICoreWebView2NavigationCompletedEventArgs *args) {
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
    if (kind == COREWEBVIEW2_PROCESS_FAILED_KIND_RENDER_PROCESS_EXITED) { g_ready = false; g_sounded = false; set_visible(); view->Reload(); }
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

static HRESULT on_controller(HRESULT hr, ICoreWebView2Controller *c) {
    g_making = false;
    if (FAILED(hr) || !c) { no_runtime(hr); return S_OK; }
    if (g_made_for != g_service) { c->Close(); open_service(); return S_OK; } // changed meanwhile
    g_controller = c;
    c->AddRef();
    c->get_CoreWebView2(&g_view);
    layout();
    ICoreWebView2Settings *s = nullptr;
    if (SUCCEEDED(g_view->get_Settings(&s)) && s) {
        s->put_AreDevToolsEnabled(FALSE);
        s->put_AreHostObjectsAllowed(FALSE);
        s->put_IsStatusBarEnabled(FALSE);
        ICoreWebView2Settings4 *s4 = nullptr; // it neither offers to keep passwords nor fills in forms
        if (SUCCEEDED(s->QueryInterface(__uuidof(ICoreWebView2Settings4), (void **)&s4)) && s4) { s4->put_IsPasswordAutosaveEnabled(FALSE); s4->put_IsGeneralAutofillEnabled(FALSE); s4->Release(); }
        s->Release();
    }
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
    g_view->AddScriptToExecuteOnDocumentCreated(script_for(svc()).c_str(), nullptr);
    go(svc().home);
    return S_OK;
}
static HRESULT on_environment(HRESULT hr, ICoreWebView2Environment *env) {
    if (FAILED(hr) || !env) { g_making = false; no_runtime(hr); return S_OK; }
    LPWSTR v = nullptr;
    if (SUCCEEDED(env->get_BrowserVersionString(&v)) && v) say("WebView2 %ls", v);
    CoTaskMemFree(v);
    hr = env->CreateCoreWebView2Controller(g_window, new Handler<ICoreWebView2CreateCoreWebView2ControllerCompletedHandler, HRESULT, ICoreWebView2Controller *>(on_controller));
    if (FAILED(hr)) { g_making = false; no_runtime(hr); }
    return S_OK;
}

static void erase() {
    ICoreWebView2_13 *v = nullptr;
    ICoreWebView2Profile *p = nullptr;
    ICoreWebView2Profile2 *p2 = nullptr;
    if (g_view && SUCCEEDED(g_view->QueryInterface(__uuidof(ICoreWebView2_13), (void **)&v)) && v && SUCCEEDED(v->get_Profile(&p)) && p && SUCCEEDED(p->QueryInterface(__uuidof(ICoreWebView2Profile2), (void **)&p2)) && p2)
        p2->ClearBrowsingDataAll(new Handler<ICoreWebView2ClearBrowsingDataCompletedHandler, HRESULT>(on_erased));
    else MessageBoxW(g_window, (L"Close the game, then delete this folder:\n" + g_data + L"\\" + svc().id).c_str(), L"Flamingo FM", MB_ICONINFORMATION);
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
static void paint_strip(HDC dc) {
    LPWSTR uri = nullptr;
    if (g_view) g_view->get_Source(&uri);
    const std::wstring host = host_of(uri);
    CoTaskMemFree(uri);
    RECT r;
    GetClientRect(g_window, &r);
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
    line(host.empty() ? L"Opening " + std::wstring(svc().name) : L"https://" + host, 12, 18, true, RGB(255, 255, 255), 714);
    line(g_stopped.empty() ? L"This is the website itself, shown by Microsoft Edge WebView2. Flamingo FM does not read or keep what you type here." : L"Stopped: the page tried to open " + g_stopped + L", which is not part of " + svc().name + L".",
        50, 13, false, g_stopped.empty() ? RGB(200, 198, 206) : RGB(255, 170, 90), 18);
    line(L"Signing in is optional. The browser part keeps you signed in on this PC only, and \u201cSign out and erase\u201d removes it all.", 73, 13, false, RGB(200, 198, 206), 18);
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
        case WM_PAINT: { PAINTSTRUCT p; paint_strip(BeginPaint(w, &p)); EndPaint(w, &p); return 0; }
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

struct Watch { HANDLE game, command; };
static DWORD WINAPI watch(void *p) {
    Watch *w = (Watch *)p;
    HANDLE h[2] = {w->game, w->command};
    while (WaitForMultipleObjects(2, h, FALSE, INFINITE) == WAIT_OBJECT_0 + 1) PostMessageW(g_window, WM_COMMANDS, 0, 0);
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
    say("Flamingo FM player 2.0, %ls%s", svc().name, g_selftest ? " self-test" : "");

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
        fm_name(name, 96, g_key.c_str(), L"state");
        g_state_event = OpenEventW(EVENT_MODIFY_STATE, FALSE, name);
        if (!g_shared || g_shared->magic != FM_MAGIC || g_shared->version != FM_VERSION || !watching.game || !watching.command || !g_state_event) { say("no game to connect to"); return 1; }
        CloseHandle(CreateThread(nullptr, 0, watch, &watching, 0, nullptr));
        g_state.volume = 50;
        publish();
        PostMessageW(g_window, WM_COMMANDS, 0, 0); // what was asked for before this process was up
    } else if (!g_selftest) show_window(true);
    else { SetTimer(g_window, 1, 40000, nullptr); SetTimer(g_window, 3, 3000, nullptr); }

    open_service();

    MSG m;
    while (GetMessageW(&m, nullptr, 0, 0) > 0) { TranslateMessage(&m); DispatchMessageW(&m); }
    if (g_controller) g_controller->Close();
    say("closed");
    return 0;
}
