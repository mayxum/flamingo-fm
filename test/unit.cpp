// The parts of the plugin and the player that can be checked by themselves.
#include <windows.h>
#include <stdio.h>
#include <atomic>
#include <string>
#include "../src/shared.h"
#include "../src/sites.h"
#include "../src/waiting.h"
static int bad;
static void want(bool ok, const char *what) { printf("%s  %s\n", ok ? "ok  " : "FAIL", what); bad += !ok; }
static bool may(int s, const wchar_t *uri) { return sites::allowed(sites::SERVICE[s], sites::host_of(uri)); }

static FmShared shared;
static std::atomic<bool> stop{false};
static DWORD WINAPI writer(void *) { // every field says the same number, so that a torn copy shows
    static FmState s;
    for (uint32_t n = 1; !stop; n++) {
        s.track_gen = s.art_gen = s.items_gen = n; s.count = (int32_t)n; memset(s.art, (int)(n & 0xFF), sizeof s.art);
        fm_write(&shared, s);
        if (n % 8 == 0) Sleep(0);
    }
    return 0;
}
static bool whole(const FmState &s) { return s.count == (int32_t)s.track_gen && s.art[0] == (uint8_t)s.track_gen && s.art[sizeof s.art - 1] == (uint8_t)s.track_gen; }

int main() {
    puts("-- where a window may go");
    want(may(SV_SPOTIFY, L"https://accounts.spotify.com/login") && may(SV_SPOTIFY, L"https://challenge.spotify.com/c/1") && may(SV_SPOTIFY, L"https://accounts.google.com/o/oauth2/v2/auth?x=1") && may(SV_SPOTIFY, L"https://accounts.google.co.uk/x") && may(SV_SPOTIFY, L"https://accounts.youtube.com/accounts/SetSID") && may(SV_SPOTIFY, L"https://appleid.apple.com/auth") && may(SV_SPOTIFY, L"https://www.facebook.com/login"), "Spotify, and the ways it offers to sign in");
    want(may(SV_YOUTUBE, L"https://music.youtube.com/") && may(SV_YOUTUBE, L"https://accounts.google.de/") && may(SV_APPLE, L"https://idmsa.apple.com/appleauth"), "YouTube Music and Apple Music");
    const wchar_t *no[] = {L"http://open.spotify.com/", L"https://open.spotify.com.evil.com/", L"https://evilspotify.com/", L"https://open.spotify.com@evil.com/", L"https://evil.com/?https://open.spotify.com/", L"https://evil.com#.spotify.com", L"https://evil.com\\.spotify.com/", L"https://accounts.google.evil.com/", L"https://accounts.google.com.evil.com/", L"https://accounts.google./", L"https://www.google.com/", L"https://music.youtube.com/", L"file:///C:/x", L"javascript:alert(1)", L"data:text/html,x", L"spotify:track:1", L"about:blank", L"https://", L"", nullptr};
    for (const wchar_t *u : no) { char s[120]; snprintf(s, sizeof s, "not %ls", u ? u : L"(nothing)"); want(!may(SV_SPOTIFY, u), s); }
    want(sites::host_of(L"https://Open.Spotify.COM:443/x") == L"open.spotify.com" && sites::path_of(L"https://a.com/b/c?secret=1#d") == L"/b/c", "the host, and a path without what can be secret");
    const sites::Service &sp = sites::SERVICE[SV_SPOTIFY], &yt = sites::SERVICE[SV_YOUTUBE];
    want(sites::is_music(sp, L"https://open.spotify.com/search/x") && !sites::is_music(sp, L"https://accounts.spotify.com/login") && !sites::is_music(sp, L"https://open.spotify.com.evil.com/"), "the music page itself");
    want(sites::after_sign_in(sp, L"https://accounts.spotify.com/en-GB/status?x=1") && sites::after_sign_in(sp, L"https://www.spotify.com/us/account/overview/") && sites::after_sign_in(yt, L"https://myaccount.google.com/"), "a sign-in that ends on an account page");
    want(!sites::after_sign_in(sp, L"https://accounts.spotify.com/en/login") && !sites::after_sign_in(sp, L"https://www.spotify.com/us/signup") && !sites::after_sign_in(sp, L"https://accounts.google.com/status") && !sites::after_sign_in(sp, L"https://open.spotify.com/"), "but not one that is under way");

    puts("-- what waits");
    { Waiting<std::wstring> w; enum { SOUND = 1, LIST };
      w.add(L"resume", SOUND); for (int i = 0; i < 100; i++) w.add(L"next", w.PRESS); w.add(L"view", LIST); w.add(L"pause", SOUND); w.add(L"search", LIST);
      std::wstring all; const size_t n = w.size(); bool has = w.has(SOUND) && w.has(LIST) && !w.has(9); for (; !w.empty(); w.pop()) if (w.first() != L"next") all += w.first() + L" ";
      want(all == L"pause search " && n == w.MOST + 2 && has, "the last pause and the last list stay, whatever else came"); }
    { int sent = 0; FmCommand c = {}; for (int i = 0; i < 40; i++) { c.arg = i; sent += fm_push(&shared, c); } int next = 0; bool order = true; for (; fm_pull(&shared, c); next++) order &= c.arg == next; want(sent == 32 && next == 32 && order && fm_push(&shared, c) && fm_pull(&shared, c), "a full line says so, and keeps its order"); }
    { shared.cmd_head = shared.cmd_tail = 0x7FFFFFFE; FmCommand c = {}; bool ok = true; for (int i = 0; i < 100; i++) { c.arg = i; ok &= fm_push(&shared, c) && fm_pull(&shared, c) && c.arg == i; } want(ok, "also after two thousand million commands"); }

    puts("-- only what has changed is copied");
    { static FmState from, a, b; LONG at = -1; memset(&shared.state, 0, sizeof shared.state); shared.seq = 0;
      from.items_gen = from.art_gen = 1; from.count = 3; from.items[2].flags = 7; from.art[5] = 9; fm_write(&shared, from);
      want(fm_read(&shared, a, b, at) && a.items[2].flags == 7 && a.art[5] == 9, "the first time all of it");
      from.volume = 33; from.items[2].flags = 8; from.art[5] = 10; fm_write(&shared, from); want(fm_read(&shared, a, b, at) && a.volume == 33 && a.items[2].flags == 7 && a.art[5] == 9, "the rows and the cover stay when their numbers do");
      from.items_gen++; fm_write(&shared, from); want(fm_read(&shared, a, b, at) && a.items[2].flags == 8 && a.art[5] == 9, "new rows"); from.art_gen++; fm_write(&shared, from); want(fm_read(&shared, a, b, at) && a.art[5] == 10, "a new cover");
      from.count = 0; fm_write(&shared, from); from.count = 9999; from.items_gen++; fm_write(&shared, from); want(fm_read(&shared, a, b, at), "a count that is too high reads no further than the end"); }

    puts("-- reading while the player writes");
    static FmState to, spare, was;
    shared.seq = 0; LONG seq = -1;
    shared.state.volume = 42; want(fm_read(&shared, to, spare, seq) && to.volume == 42 && seq == 0, "a copy");
    fm_begin(&shared); shared.state.volume = 7; const LONG kept = seq; want(!fm_read(&shared, to, spare, seq) && to.volume == 42 && seq == kept, "none while it writes: the last one stays");
    fm_begin(&shared); shared.state.volume = 8; fm_end(&shared); want(!(shared.seq & 1) && fm_read(&shared, to, spare, seq) && to.volume == 8, "a player that died while writing does not block the next one");
    memset(&shared.state, 0, sizeof shared.state); InterlockedAdd(&shared.seq, 2); fm_read(&shared, to, spare, seq);
    HANDLE t = CreateThread(nullptr, 0, writer, nullptr, 0, nullptr);
    int good = 0, failed = 0; bool torn = false, changed = false;
    for (const ULONGLONG until = GetTickCount64() + 3000; GetTickCount64() < until;) {
        memcpy(&was, &to, sizeof to); const LONG s = seq;
        if (fm_read(&shared, to, spare, seq)) { good++; torn |= !whole(to); } else { failed++; changed |= seq != s || memcmp(&was, &to, sizeof to); }
    }
    stop = true; WaitForSingleObject(t, INFINITE);
    printf("      %d copies, %d at a bad moment\n", good, failed);
    want(good && failed && !torn, "every copy is whole"); want(!changed, "a failed one changes nothing");
    printf("%d wrong\n", bad);
    return bad != 0;
}
