// The real player with the real WebView2 and the real sites, signed out, on Windows. It stands
// in for the plugin. It depends on three websites, so it is not part of the build's own tests.
//   real.exe <folder with flamingo-player.exe> <service>     0 YouTube Music, 1 Spotify, 2 Apple Music
#include <windows.h>
#include <stdio.h>
#include <string>
#include "../src/shared.h"
static int bad;
static void want(bool ok, const char *what) { printf("%s  %s\n", ok ? "ok  " : "FAIL", what); fflush(stdout); bad += !ok; }
static FmShared *s;
static HANDLE command_event;
static void command(int type, int arg = 0, const wchar_t *text = L"") { FmCommand c = {}; c.type = type; c.arg = arg; c.gen = s->state.list_gen; wcsncpy(c.text, text, 127); fm_push(s, c); SetEvent(command_event); }
template <class F> static bool until(int seconds, F f) { for (int i = 0; i < seconds * 10; i++) { if (f()) return true; Sleep(100); } return false; }
static std::wstring folder;
static std::string log_text() { std::string t; if (FILE *f = _wfsopen((folder + L"\\player.log").c_str(), L"rb", 0x40)) { char b[4096]; size_t n; while ((n = fread(b, 1, sizeof b, f))) t.append(b, n); fclose(f); } return t; }
static bool logged(const char *what) { return log_text().find(what) != std::string::npos; }

int wmain(int, wchar_t **a) {
    folder = a[1];
    const int service = _wtoi(a[2]);
    const wchar_t *key = L"real-test";
    wchar_t name[96];
    fm_name(name, 96, key, L"memory"); HANDLE map = CreateFileMappingW(INVALID_HANDLE_VALUE, nullptr, PAGE_READWRITE, 0, sizeof(FmShared), name);
    s = (FmShared *)MapViewOfFile(map, FILE_MAP_ALL_ACCESS, 0, 0, sizeof(FmShared)); s->magic = FM_MAGIC; s->version = FM_VERSION;
    fm_name(name, 96, key, L"command"); command_event = CreateEventW(nullptr, FALSE, FALSE, name);
    fm_name(name, 96, key, L"state"); CreateEventW(nullptr, FALSE, FALSE, name);
    fm_name(name, 96, key, L"quit"); HANDLE quit = CreateEventW(nullptr, TRUE, FALSE, name);
    std::wstring line = L"\"" + folder + L"\\flamingo-player.exe\" --game " + std::to_wstring(GetCurrentProcessId()) + L" --key " + key + L" --service " + a[2];
    STARTUPINFOW si = {}; si.cb = sizeof si; PROCESS_INFORMATION pi = {};
    if (!CreateProcessW(nullptr, &line[0], nullptr, nullptr, FALSE, 0, nullptr, folder.c_str(), &si, &pi)) { printf("no player: %lu\n", GetLastError()); return 1; }

    auto flag = [](uint32_t f) { return (s->state.flags & f) != 0; };
    auto home = [&] { return flag(F_READY) && !flag(F_BUSY) && s->state.view == VIEW_HOME && s->state.count > 0; };
    want(until(60, [&] { return flag(F_READY); }) && !flag(F_SIGNED_IN), "the page is ready, signed out");
    want(until(30, home), "Home has something in it");
    command(CMD_SHOW_WINDOW);
    want(until(15, [&] { return flag(F_WINDOW); }), "the account window opens");
    if (service != SV_APPLE) {
        want(until(30, [&] { return logged(service == SV_SPOTIFY ? "page: accounts.spotify.com" : "page: accounts.google."); }), "on the site's own sign-in page");
        Sleep(4000);
        want(!logged("did not go to"), "which goes nowhere it may not");
    } else Sleep(3000);
    HWND w = FindWindowW(L"FlamingoFMPlayer", nullptr);
    s->state.count = 0;
    PostMessageW(w, WM_CLOSE, 0, 0);
    want(until(10, [&] { return !flag(F_WINDOW); }), "it closes");
    if (service != SV_APPLE) want(until(60, home), "and Home loads again after a sign-in that was given up");
    if (service == SV_YOUTUBE) { // it plays without an account, so its buttons can be tried
        command(CMD_SEARCH, 0, L"abba");
        want(until(30, [&] { return s->state.view == VIEW_SEARCH && !flag(F_BUSY) && s->state.count > 5; }), "search");
        command(CMD_PLAY, 1);
        // YouTube answers "Sign in to confirm you're not a bot" to GitHub's machines (seen in December 2026), so sound can only be tried elsewhere.
        const bool sound = until(40, [&] { return flag(F_PLAYING); });
        printf(sound ? "ok    a song plays, or the advert before it\n" : "NOT TRIED  playing, pausing and going on: YouTube plays nothing on this machine\n");
        Sleep(3000);
        command(CMD_SHUFFLE); want(until(10, [&] { return s->state.shuffle == 1; }), "shuffle on");
        command(CMD_SHUFFLE); want(until(10, [&] { return s->state.shuffle == 0; }), "and off");
        command(CMD_REPEAT); want(until(10, [&] { return s->state.repeat == REPEAT_ALL; }), "repeat all");
        command(CMD_REPEAT); want(until(10, [&] { return s->state.repeat == REPEAT_ONE; }), "repeat one");
        command(CMD_REPEAT); want(until(10, [&] { return s->state.repeat == REPEAT_OFF; }), "repeat off");
        if (sound) {
            command(CMD_PLAY, 2); Sleep(150); command(CMD_PAUSE); Sleep(8000);
            want(!flag(F_PLAYING), "a pause right after choosing a song holds");
            command(CMD_RESUME); want(until(20, [&] { return flag(F_PLAYING); }), "and it goes on after it");
        }
    }
    SetEvent(quit);
    want(WaitForSingleObject(pi.hProcess, 10000) == WAIT_OBJECT_0, "it ends when it is told to");
    if (WaitForSingleObject(pi.hProcess, 0) != WAIT_OBJECT_0) TerminateProcess(pi.hProcess, 1);
    printf("-- its log\n%s%d wrong\n", log_text().c_str(), bad);
    return bad != 0;
}
