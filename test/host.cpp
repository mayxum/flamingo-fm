// A stand-in game: it runs the plugin's script on a fiber, reads a controller
// the way VODKA does, and has just enough of the radio for the plugin to use.
#include <windows.h>
#include <stdio.h>
#include <stdint.h>
#include <string>
#include <atomic>
#include "../src/shared.h"
#include "../src/radio.h" // for its table of code checks
#ifdef RUNTIME // as LARP 0.9: this program does not import the reads itself
static HMODULE runtime() { static HMODULE m = LoadLibraryW(RUNTIME); return m; }
#define ReadFile ((BOOL(WINAPI *)(HANDLE, void *, DWORD, DWORD *, OVERLAPPED *))(void *)GetProcAddress(runtime(), "rt_read"))
#define GetOverlappedResultEx ((BOOL(WINAPI *)(HANDLE, OVERLAPPED *, DWORD *, DWORD, BOOL))(void *)GetProcAddress(runtime(), "rt_result_ex"))
#endif
typedef void (*KH)(DWORD, WORD, BYTE, BOOL, BOOL, BOOL, BOOL);
static HMODULE h; static void *fib, *me; static HWND win; static int bad;
template <class T> T *var(const char *n) { return (T *)(void *)GetProcAddress(h, n); }
static void CALLBACK run(void *) { (*var<void (*)()>("t_script"))(); }
static void ticks(int n) { for (int i = 0; i < n; i++) { memset(var<char>("t_blocked"), 0, 256); *var<unsigned>("t_input") = 0; SwitchToFiber(fib); MSG m; while (PeekMessageW(&m, 0, 0, 0, PM_REMOVE)) DispatchMessageW(&m); Sleep(10); } }
static void key(int k) { var<char>("t_down")[k] = 1; (*var<KH>("t_key"))(k, 1, MapVirtualKeyW(k, 0), 0, 0, 0, 0); ticks(4); var<char>("t_down")[k] = 0; (*var<KH>("t_key"))(k, 1, 0, 0, 0, 1, 1); ticks(4); }
static HWND panel; static BOOL CALLBACK find(HWND w, LPARAM) { wchar_t c[99]; GetClassNameW(w, c, 99); if (wcsstr(c, L"Panel-")) panel = w; return TRUE; }
static int height() { panel = 0; EnumWindows(find, 0); RECT r = {}; if (!panel || !IsWindowVisible(panel)) return 0; GetWindowRect(panel, &r); return r.bottom - r.top; }
static void ticks(int n);
static bool gone() { // what showed before may still take a moment to go; a card may not come
    for (int i = 0; i < 250; i++) { const int h = height(); if (!h) return true; if (h == 92) break; ticks(10); }
    printf("      height %d\n", height()); return false;
}
static bool opens() { for (int i = 0; i < 250 && height() != 776; i++) ticks(10); return height() == 776; } // up to half a minute: the first time the fonts are read, which is slow under Wine
static void want(bool ok, const char *what) { printf("%s  %s\n", ok ? "ok  " : "FAIL", what); fflush(stdout); bad += !ok; }

// ---- commands the player got ----
static size_t seen;
static std::string commands() { std::string s; if (FILE *f = fopen("FlamingoFM/commands.txt", "rb")) { char b[4096]; size_t n; while ((n = fread(b, 1, 4096, f))) s.append(b, n); fclose(f); } std::string r = s.substr(seen); seen = s.size(); std::string o; for (char c : r) if (c != '\r') o += c == '\n' ? ';' : c; return o; }
static bool any_list; // the list's number, third in a command, is not looked at
static void sent(const char *expect, const char *what) { ticks(6); std::string g = commands(); if (any_list) { std::string o; int f = 0; for (char c : g) { if (c == ';') f = -1; if (f != 2 || c == ' ') o += c; else if (o.back() != '#') o += '#'; if (c == ' ' || c == ';') f++; } g = o; } bool ok = g == expect; want(ok, what); if (!ok) printf("        got \"%s\", expected \"%s\"\n", g.c_str(), expect); }

// ---- the controller: VODKA's read, on a pipe ----
static HANDLE pipe_in, pipe_out; static BYTE got[128]; static DWORD got_n;
static void plug(int serial) {
    if (pipe_in) { CloseHandle(pipe_out); OVERLAPPED ov = {}; ov.hEvent = CreateEventW(0, 1, 0, 0); DWORD n; if (ReadFile(pipe_in, got, 78, NULL, &ov) || GetLastError() == ERROR_IO_PENDING) GetOverlappedResultEx(pipe_in, &ov, &n, 500, FALSE); CloseHandle(ov.hEvent); CloseHandle(pipe_in); }
    wchar_t name[64]; swprintf(name, 64, L"\\\\.\\pipe\\pad-%lu-%d", GetCurrentProcessId(), serial);
    pipe_in = CreateNamedPipeW(name, PIPE_ACCESS_INBOUND | FILE_FLAG_OVERLAPPED, PIPE_TYPE_MESSAGE | PIPE_READMODE_MESSAGE, 1, 4096, 4096, 0, 0);
    pipe_out = CreateFileW(name, GENERIC_WRITE, 0, 0, OPEN_EXISTING, 0, 0);
}
static void report(const BYTE *d, DWORD size) { // as at vodka.exe+0x1244fdd
    OVERLAPPED ov = {}; ov.hEvent = CreateEventW(0, 1, 0, 0); DWORD n = 0; memset(got, 0xEE, sizeof got); got_n = 0;
    BOOL now = ReadFile(pipe_in, got, 78, NULL, &ov);
    if (!now && GetLastError() != ERROR_IO_PENDING) { want(false, "pad read"); return; }
    static int k; if (k++ % 3 == 0) { SetLastError(0); if (!GetOverlappedResultEx(pipe_in, &ov, &n, 5, FALSE) && GetLastError() != WAIT_TIMEOUT) want(false, "a wait that runs out still says so"); }
    WriteFile(pipe_out, d, size, &n, 0);
    if (GetOverlappedResultEx(pipe_in, &ov, &n, 500, FALSE)) got_n = n;
    CloseHandle(ov.hEvent);
}
enum { UP = 0, RIGHT = 2, DOWN = 4, LEFT = 6, NONE = 8, SQ = 0x10, X_ = 0x20, O = 0x40, TR = 0x80, L1 = 0x100, R1 = 0x200, R2 = 0x800, OPT = 0x2000, R3 = 0x8000 };
static int game_sees; // the buttons left in the report
static bool told_too; // newer ViceHooks tell the plugin of a PlayStation controller's buttons as well
static void tell(int hat, int b) {
    static const int vk[16] = {0xCB, 0xCE, 0xCC, 0xCD, 0xC5, 0xC3, 0xC4, 0xC6, 0xC8, 0xC7, 0, 0, 0, 0xCF, 0, 0xD2}; // up right down left, square cross circle triangle, L1 R1, options, R3
    static const int from[9] = {1, 3, 2, 6, 4, 12, 8, 9, 0}; static int was;
    KH k = *var<KH>("t_key"); const int now = from[hat] | (b & 0xF0) | (b & 0xFF00);
    if (told_too && k) for (int i = 0; i < 16; i++) if (vk[i] && ((now ^ was) >> i & 1)) k(vk[i], 1, 0, 0, 0, !(now >> i & 1), !(now >> i & 1));
    was = now;
}
static void hold(int hat, int b = 0, int n = 4) { BYTE d[64] = {1, 10, 20, 30, 40}; for (int i = 7; i < 64; i++) d[i] = (BYTE)i; d[5] = (BYTE)(hat | (b & 0xF0)); d[6] = (BYTE)(b >> 8); report(d, 64); tell(hat, b); game_sees = got[5] | got[6] << 8; for (int i = 0; i < 64; i++) if (i != 5 && i != 6 && got[i] != d[i]) want(false, "the rest of the report is untouched"); ticks(n); }
static void other_files() { // the game reads its own files the same way, more than we keep track of
    static HANDLE file[6]; static BYTE to[64];
    for (int i = 0; i < 6; i++) {
        if (!file[i]) { wchar_t name[16]; swprintf(name, 16, L"other%d.bin", i); DWORD n; HANDLE w = CreateFileW(name, GENERIC_WRITE, 0, 0, CREATE_ALWAYS, 0, 0); WriteFile(w, got, 64, &n, 0); CloseHandle(w); file[i] = CreateFileW(name, GENERIC_READ, 0, 0, OPEN_EXISTING, FILE_FLAG_OVERLAPPED, 0); }
        OVERLAPPED ov = {}; ov.hEvent = CreateEventW(0, 1, 0, 0); DWORD n = 0;
        if (ReadFile(file[i], to, 64, NULL, &ov) || GetLastError() == ERROR_IO_PENDING) GetOverlappedResultEx(file[i], &ov, &n, 500, FALSE);
        if (n != 64) want(false, "a file of the game's is read"); CloseHandle(ov.hEvent);
    }
}
static void tap(int hat, int b = 0) { hold(hat, b); hold(NONE); }

// ---- the radio ----
static uint8_t *base; static int g_index = 255, g_seated, g_phones, g_car_on, g_wheel, g_speech, g_retune, locks, made; static uint8_t receiver[0x400];
static uint64_t manager[0x200], apps[8]; static struct { uint32_t key; void *app; } list[2]; static uint8_t menu_app[0x40]; static void *menu_table[8]; static uint8_t *stations[141];
static uint64_t native(uint64_t id, uint64_t *a, int, uint64_t *out) {
    using namespace radio;
    if (id == N_INDEX) out[0] = g_index; else if (id == N_RETUNING) out[0] = g_retune; else if (id == N_PLAYER) out[0] = 7, out[1] = 8; else if (id == N_SEATED) out[0] = g_seated && a[0] == 7 && a[1] == 8; else if (id == N_VEHICLE) out[0] = 9;
    else if (id == N_HAS_RADIO) out[0] = 1; else if (id == N_SPEECH) out[0] = g_speech;
    return 0;
}
static void f_lock(void *) { locks++; } static void f_unlock(void *) { locks--; } static void *f_alloc(size_t n) { return calloc(1, n); }
static void *f_build(void *s, const void *r) { *(const void **)((char *)s + 0x360) = r; return s; } static void f_init(void *) { made++; }
static uint8_t *f_entity(const uint64_t *e) { return e[0] == 9 ? receiver : nullptr; } static uint8_t f_can(uint8_t *) { return (uint8_t)g_car_on; } static uint8_t *f_receiver(uint8_t *r) { return r; }
static uint8_t f_phones() { return (uint8_t)g_phones; } static bool f_wheel() { return g_wheel; }
static void hook_at(uint32_t at, void *to) { uint8_t j[12] = {0x48, 0xB8}; memcpy(j + 2, &to, 8); j[10] = 0xFF; j[11] = 0xE0; memcpy(base + at, j, 12); }
static uint32_t &count_now();
static uint8_t *f_emitter(uint8_t *, uint32_t, uint32_t); static void f_slot(uint64_t *);
static bool g_larp; // LARP has put its own copy of the game's lock there before the plugin starts
static void larp_lock() {
    if (!g_larp) return;
    hook_at(0x5000, (void *)f_lock);
    const uint8_t j[5] = {0xE9, 0xBB, 0x04, 0, 0};
    memcpy(base + 0x4B40, j, 5);
}
static void make_game() {
    base = (uint8_t *)VirtualAlloc(0, 0xB06D000, MEM_RESERVE | MEM_COMMIT, PAGE_EXECUTE_READWRITE);
    for (auto &c : radio::checks) memcpy(base + c.at, c.code, c.n);
    larp_lock();
    *(void **)(base + 0xAB5CDF8) = manager; *(void **)(base + 0x999ABD8) = apps;
    for (int i = 0; i < 141; i++) {
        uint8_t *r = (uint8_t *)calloc(1, 0x200); stations[i] = (uint8_t *)calloc(1, 0x660); *(void **)(stations[i] + 0x360) = r;
        uint32_t key = i == 21 ? station::MODEL : i == 100 ? radio::TEMPLATE : 0x1000 + i, flags = i < 22 ? 0 : 0x10, order = i, tracks = i == 100 ? 0 : 3;
        r[0] = 0x10; memcpy(r + 1, &flags, 4); memcpy(r + 8, &key, 4); memcpy(r + 12, &order, 4); memcpy(r + 0x3C, &tracks, 4);
        ((uint8_t **)((char *)manager + 0x40))[i] = stations[i];
    }
    *(uint32_t *)((char *)manager + 0x964) = 22; receiver[0x3D7] = 1;
    menu_table[5] = base + 0x4DF8430; *(void **)menu_app = menu_table; list[0].key = 0x01C46AD2; list[0].app = menu_app; list[1].key = 0x8646B488; list[1].app = nullptr;
    *(void **)((char *)apps + 0x20) = list; *(uint16_t *)((char *)apps + 0x28) = 2;
}
static void game_ready(uint32_t count = 141) { // after the plugin has compared the code
    if (!g_larp) hook_at(0x4B40, (void *)f_lock);
    hook_at(0x4D9DAB0, (void *)f_unlock); hook_at(0x4F97130, (void *)f_alloc); hook_at(0x1984410, (void *)f_build); hook_at(0x242ECB0, (void *)f_init);
    hook_at(0x350170, (void *)f_entity); hook_at(0x51235F0, (void *)f_can); hook_at(0x1BE5130, (void *)f_receiver); hook_at(0x4C083B0, (void *)f_phones); hook_at(0x12AC20, (void *)f_wheel);
    hook_at(0x643E10, (void *)f_emitter); hook_at(0x55CC180, (void *)f_slot);
    count_now() = count;
}

// ---- what the wheel shows: rows, texts, songs and pictures ----
static uint8_t **stations_now() { return (uint8_t **)((char *)manager + 0x40); }
static uint32_t &count_now() { return *(uint32_t *)((char *)manager + 0x840); }
static uint32_t &on_wheel() { return *(uint32_t *)((char *)manager + 0x964); }
static station::Row rows[2]; static station::Text model_text, song_text; static int blocks, starts_tls; static bool g_failed;
static uintptr_t f_text(uint64_t *where, uint32_t key, uintptr_t, uint64_t *block) { if (key == 0x4444) { if (block) *block = 0xB10C, blocks++; *where = 1; return (uintptr_t)&model_text; } return key == 0x7777 ? (uintptr_t)&song_text : 0; }
static HANDLE g_hold; static std::atomic<bool> g_in_title{false}; static uint32_t f_title(uintptr_t) { if (g_hold) { g_in_title = true; WaitForSingleObject(g_hold, INFINITE); } return 0x7777; } static uint32_t f_artist(uintptr_t) { return 0x7778; }
static uint64_t game_picture = 0x0003000000000010; // slot 3
static uint64_t f_picture(uint64_t key, uint64_t) { return key == 0x5555 ? (uint64_t)&game_picture : 0; }
static uint64_t f_loaded(uint64_t *what, uint64_t) { return what[1] == 0x5555; }
static uint8_t *f_emitter(uint8_t *v, uint32_t, uint32_t) { return v; }
static void f_tls() { starts_tls++; }
static uint64_t f_d3d(uint32_t *to, uint8_t *, uint64_t, uint64_t) { to[11] = 0x100; return 0; }
static uint64_t view[4] = {0, 0, 0, 1}, texture[8]; static int textures; static uint32_t middle, corner;
static void *f_create(uint64_t, uint8_t *d, uint64_t, uint64_t, uint64_t *place, uint64_t, uint64_t, uint8_t *, uint64_t, uint64_t) { textures++; texture[5] = (uint64_t)view; const uint32_t *px = (const uint32_t *)place[2]; corner = px[0]; middle = px[128 * 256 + 128]; if (place[3] != 256 * 256 * 4 || d[0] || d[1] != 1) g_failed = true; return texture; }
static void f_slot(uint64_t *entry) { *entry |= 9ull << 48; }
static uint8_t slots[64 * 16];
static void starts_with(uint32_t at, const char *code, size_t n, const char *undo, size_t un, void *to) { memcpy(base + at, code, n); memcpy(base + at + n, undo, un); hook_at(at + (uint32_t)(n + un), to); }
static uintptr_t from(uint32_t returns, uint32_t to) { // code of the game that calls `to` and comes back at `returns`
    uint8_t *p = base + returns - 9; int32_t rel = (int32_t)(to - returns); memcpy(p, "\x48\x83\xec\x28\xe8", 5); memcpy(p + 5, &rel, 4); memcpy(p + 9, "\x48\x83\xc4\x28\xc3", 5); return (uintptr_t)p;
}
static void make_wheel(bool other_mod_first) {
    static const char scan[] = "\x66\x85\xd2\x74\x11\x0f\xb7\xc2\x44\x39\x01\x74\x12\x48\x83\xc1\x18\x48\xff\xc8\x75\xf2\x41\xc7\x41\x04\x87\x44\xcb\xa4\xc3\x45\x89\x01\x8b\x41\x04\x41\x89\x41\x04\x48\x8b\x41\x08\x49\x89\x41\x08\x8b\x41\x10\x41\x89\x41\x10\xc3";
    memcpy(base + 0x2462970, scan, 57);
    *(void **)(base + 0x6501A20) = base + 0x3756740;
    const uint32_t text_at = other_mod_first ? 0x37582D0 : 0x37580D0;
    starts_with(text_at, "\x41\x57\x41\x56\x41\x55", 6, "\x41\x5d\x41\x5e\x41\x5f", 6, (void *)f_text);
    if (other_mod_first) memcpy(base + 0x37580D0, "\xe9\xfb\x01\0\0", 5);
    starts_with(0x4C0BBD0, "\x56\x48\x83\xec\x50", 5, "\x48\x83\xc4\x50\x5e", 5, (void *)f_title);
    starts_with(0x4C0BD00, "\x56\x48\x83\xec\x50", 5, "\x48\x83\xc4\x50\x5e", 5, (void *)f_artist);
    starts_with(0x4F66960, "\x56\x48\x83\xec\x20", 5, "\x48\x83\xc4\x20\x5e", 5, (void *)f_picture);
    starts_with(0x13B8A20, "\x41\x57\x41\x56\x41\x55", 6, "\x41\x5d\x41\x5e\x41\x5f", 6, (void *)f_loaded);
    model_text = {(uintptr_t)base + 0x6501A20, "VCRR"}; song_text = {(uintptr_t)base + 0x6501A20, "A game song"};
    rows[0] = {0x1000, 0x4443, 0x5555, 1, 2}; rows[1] = {station::MODEL, 0x4444, 0x5556, 3, 4};
    *(void **)((char *)manager + 8) = rows; *(uint16_t *)((char *)manager + 0x10) = 2;
    hook_at(0x55DB994, (void *)f_tls); hook_at(0xC4B010, (void *)f_d3d); hook_at(0x5204E60, (void *)f_create);
    uint16_t *size = (uint16_t *)(base + 0x9C3E1D0 + 0x10 * 0x38 + 8); size[0] = size[1] = 256;
    *(void **)(base + 0x9C3E108) = slots; *(uint32_t *)(base + 0x92A7F4C) = 4096; *(uint32_t *)(base + 0x9C3E118) = 100;
}
static void game_logos() { *(uint64_t *)(slots + 3 * 16) = 1; *(uint32_t *)(slots + 3 * 16 + 12) = 0x00010101; }
static std::string text_of(uint32_t key) { uint64_t where = 0; station::Text *t = ((station::Text * (*)(uint64_t *, uint32_t, uintptr_t, uint64_t *))(base + 0x37580D0))(&where, key, 0, nullptr); return !t ? "(none)" : t->table != (uintptr_t)base + 0x6501A20 ? "(broken)" : t->text; }
static station::Row row_of(uint32_t key) { station::Row to = {}; ((void (*)(const station::Row *, uint16_t, uint32_t, station::Row *))(base + 0x2462970))(rows, 2, key, &to); return to; }
static std::string song() { uint64_t car[2] = {9, 0}; const uint32_t t = ((uint32_t(*)(void *))(base + 0x4C0BBD0))(car), a = ((uint32_t(*)(void *))(base + 0x4C0BD00))(car); return (t ? text_of(t) : "-") + "/" + (a ? text_of(a) : "-"); }
static uint64_t picture(uint32_t returns, uint64_t key) { return ((uint64_t(*)(uint64_t, uint64_t))from(returns, 0x4F66960))(key, 0); }
static bool loaded(uint32_t returns, uint64_t key) { uint64_t what[2] = {0, key}; return ((uint64_t(*)(uint64_t *, uint64_t))from(returns, 0x13B8A20))(what, 0) & 0xFF; }
static void tune_car(bool ours) { *(void **)(receiver + 0x1C0) = ours ? stations_now()[22] : stations[5]; }
static void slow(int ms) { ticks(ms / 10); }

static HMODULE load() { HMODULE a = LoadLibraryW(L"FlamingoFM.asi"); if (!a) { printf("no asi %lu\n", GetLastError()); exit(1); } fib = CreateFiber(1 << 20, run, 0);
    // VISE loads a copy of what is in mods as well
    void *const script = *var<void *>("t_script"), *const keys = *var<void *>("t_key"); CopyFileW(L"FlamingoFM.asi", L"again.asi", FALSE);
    want(LoadLibraryW(L"again.asi") && *var<void *>("t_script") == script && *var<void *>("t_key") == keys, "a second copy stays off");
    return a; }
int main(int, char **argv) {
    const std::string part = !argv[1] ? "" : !strcmp(argv[1], "runtime") || !strcmp(argv[1], "tequila") || !strcmp(argv[1], "darner") ? "pad" : argv[1];
    DeleteFileW(L"FlamingoFM/commands.txt"); DeleteFileW(L"FlamingoFM.ini");
    if (part != "first") { FILE *f = fopen("FlamingoFM.ini", "w"); fputs("[FlamingoFM]\nservice = youtube\n", f); fclose(f); } setvbuf(stdout, 0, _IONBF, 0);
    LoadLibraryW(L"hid.dll");
#ifdef RUNTIME
    runtime(); // there before any mod
#endif
    h = LoadLibraryW(L"ViceHook.dll"); me = ConvertThreadToFiber(0); ((void (*)(void *))(void *)GetProcAddress(h, "t_main"))(me);
    g_larp = part == "larp";
    make_game(); make_wheel(part == "radio" || part == "larp"); *var<void *>("t_base") = base; *var<void *>("t_native") = (void *)native;
    win = CreateWindowExW(0, L"STATIC", L"game", WS_POPUP | WS_VISIBLE, 0, 0, 1920, 1080, 0, 0, 0, 0); SetForegroundWindow(win);
    plug(1);
    HMODULE a = load(); ticks(20); game_ready(); hold(NONE); hold(DOWN, X_); want(game_sees == (DOWN | X_), "closed: the game gets every button"); hold(NONE); slow(400);
    want(made == 1 && !locks && count_now() == 142 && on_wheel() == 23, "one more station, on the wheel, lock given back");
    { bool same = true; for (int i = 0; i < 22; i++) same = same && stations_now()[i] == stations[i]; want(same && stations_now()[141] == stations[22], "the game's own stations are all still there"); }
    { const uint8_t *d = *(uint8_t **)(stations_now()[22] + 0x360); uint32_t key, order; memcpy(&key, d + 8, 4); memcpy(&order, d + 12, 4); want(key == station::OURS && order == 22, "ours is the last on the wheel"); }
    want(!height(), "nothing shown, nothing started"); sent("", "no commands");

    if (part == "pad") {
    told_too = true;
    puts("-- controller");
    hold(NONE, R1); want(game_sees == (NONE | R1), "R1 alone reaches the game"); hold(DOWN, R1); want(game_sees == (NONE | R1), "R1 + d-pad down: the game doesn't get the d-pad"); want(opens(), "the panel is open");
    hold(DOWN, R1); want(game_sees == NONE, "held buttons stay hidden"); hold(NONE); commands();
    hold(DOWN); want(game_sees == NONE, "d-pad hidden"); hold(NONE); tap(DOWN); hold(NONE, X_); want(game_sees == NONE, "cross hidden"); hold(NONE); sent("9 2 5 ;", "down, down, cross plays the third item");
    hold(NONE, R2); want(game_sees == (NONE | R2), "R2 still drives"); hold(NONE);
    tap(NONE, TR); sent("1 0 0 ;", "triangle: play or pause"); tap(NONE, SQ); sent("6 0 0 ;", "square: like");
    tap(RIGHT); tap(LEFT); sent("2 0 0 ;3 0 0 ;", "right, left: next, previous");
    hold(RIGHT); for (int i = 0; i < 100; i++) hold(RIGHT, 0, 1); hold(NONE); sent("2 0 0 ;", "right, held in the list: one song, not a row of them");
    tap(UP); tap(UP); tap(UP); tap(NONE, X_); tap(RIGHT); tap(NONE, X_); tap(RIGHT); tap(NONE, X_); tap(RIGHT); tap(RIGHT); tap(NONE, X_); sent("1 0 0 ;2 0 0 ;16 0 0 ;6 0 0 ;", "up from the top, the buttons: play, skip, repeat, like");
    for (int i = 0; i < 6; i++) tap(LEFT); tap(NONE, X_); tap(RIGHT); tap(NONE, X_); sent("15 0 0 ;3 0 0 ;", "at the left: shuffle, back");
    tap(UP); tap(LEFT); sent("4 -10 0 ;", "up again: back 10 seconds"); tap(UP); tap(RIGHT); sent("5 55 0 ;", "up again: volume, right is louder"); tap(DOWN); tap(DOWN); tap(DOWN);
    puts("-- pages"); any_list = true;
    tap(NONE, R1); ticks(5); tap(DOWN); tap(DOWN); tap(DOWN); tap(NONE, X_); ticks(10); sent("8 1 # ;9 3 # ;", "a playlist opens"); hold(NONE, OPT); want(game_sees == NONE, "options hidden"); hold(NONE); tap(NONE, O); ticks(5); sent("17 0 # ;18 0 # ;", "options: the first song's menu; circle: back");
    tap(DOWN); tap(NONE, X_); tap(NONE, OPT); ticks(10); tap(NONE, O); ticks(10); tap(NONE, X_); sent("9 1 # ;17 1 # ;18 0 # ;9 1 # ;", "back stands on the same song"); want(height() == 776, "still open");
    hold(DOWN); for (int i = 0; i < 40; i++) hold(DOWN, 0, 9); hold(NONE); commands(); tap(NONE, X_); { ticks(5); std::string g = commands(); const int row = atoi(g.c_str() + 2); want(row > 60 && row < 400, "a long list: faster the longer it is held"); }
    hold(UP); for (int i = 0; i < 70; i++) hold(UP, 0, 9); hold(NONE); commands(); tap(NONE, X_); sent("9 0 # ;", "held up: it stops at the first");
    for (int i = 0; i < 12; i++) tap(DOWN); hold(NONE, R3); want(game_sees == NONE, "R3 hidden"); hold(NONE); commands(); tap(RIGHT); tap(LEFT); sent("5 60 # ;5 55 # ;", "R3 deep in a list: straight to the volume");
    tap(NONE, R3); tap(NONE, X_); sent("9 12 # ;", "R3 again: back on the same song"); tap(NONE, R3); for (int i = 0; i < 3; i++) tap(DOWN); tap(NONE, X_); sent("9 12 # ;", "and so with d-pad down"); tap(NONE, R3); tap(DOWN); tap(DOWN); tap(NONE, R3); tap(RIGHT); sent("5 60 # ;", "from the buttons to the volume"); tap(NONE, R3); hold(UP); for (int i = 0; i < 20; i++) hold(UP, 0, 9); hold(NONE); commands();
    tap(NONE, O); ticks(10); commands(); tap(NONE, X_); sent("9 3 # ;", "back at the playlists, on the one that was open"); ticks(5); tap(NONE, O); ticks(10); commands(); any_list = false; tap(NONE, L1); commands();
    tap(NONE, R1); tap(NONE, L1); tap(NONE, L1); ticks(5); sent("8 1 0 ;8 0 0 ;8 3 0 ;", "R1, L1, L1: tabs, wrapping round to Search");
    tap(NONE, X_); tap(NONE, X_); tap(RIGHT); tap(NONE, X_); tap(NONE, TR); tap(UP); tap(NONE, X_); tap(NONE, X_); tap(NONE, SQ); hold(NONE, OPT); want(game_sees == NONE, "options hidden while typing"); hold(NONE);
    sent("7 0 0 qw 2;", "on-screen keyboard: q w space 2, options searches");
    hold(DOWN); for (int i = 0; i < 12; i++) hold(DOWN, 0, 8); hold(NONE); commands(); tap(NONE, X_); { ticks(5); std::string g = commands(); int row = atoi(g.c_str() + 2); want(row >= 4 && row <= 11, "holding down keeps moving"); }
    hold(NONE, O); want(game_sees == NONE, "circle hidden"); ticks(20); want(!height(), "circle closes"); hold(NONE, O); want(game_sees == NONE, "and stays hidden while held"); hold(NONE); hold(NONE, O); want(game_sees == (NONE | O), "then it is the game's again"); hold(NONE);
    }

    if (part == "radio" || part == "larp") {
    key(VK_F3); opens(); key(VK_SPACE); key(VK_ESCAPE); ticks(20);
    puts("-- what the wheel shows");
    slow(1200); { const station::Row o = row_of(station::OURS), g = row_of(station::MODEL), no = row_of(5); want(text_of(o.text) == "Flamingo FM" && o.a == 3, "our row and name"); want(g.text == 0x4444 && g.picture == 0x5556 && g.a == 3 && text_of(g.text) == "VCRR" && no.text == station::NO_TEXT, "the game's own rows and names are as before");
      uint64_t where = 0, block = 0; blocks = 0; ((uintptr_t(*)(uint64_t *, uint32_t, uintptr_t, uint64_t *))(base + 0x37580D0))(&where, station::NAME, 0, &block); want(block == 0xB10C && blocks == 1, "our name holds a text block of the game"); }
    tune_car(false); want(song() == "A game song/(none)", "another station: the game's song"); tune_car(true); want(song() == "Test/Band", "ours: our song and artist");
    want(!textures && !picture(0x15BE97C, station::LOGO), "no logo before the game's own are loaded"); game_logos(); slow(1200);
    want(textures == 1 && !g_failed && corner == 0xFF161214 && middle == 0xFFFFFFFF, "the logo is made once"); { const uint64_t e = picture(0x15BE97C, station::LOGO); want(e && *(uint64_t *)e == 0x0009000000000010 && picture(0x4037A2D, station::LOGO) == e, "the wheel finds it"); }
    want(!picture(0x1000000, station::LOGO) && picture(0x15BE97C, 0x5555) == (uint64_t)&game_picture, "nothing else does, and other pictures are the game's"); want(loaded(0x13B88DC, station::LOGO) && !loaded(0x1000000, station::LOGO) && loaded(0x13B88DC, 0x5555) && !loaded(0x13B88DC, 1), "and it counts as loaded");
    puts("-- music started from the panel"); commands();
    menu_app[0x3A] = 2; slow(500); sent("13 0 0 ;", "pause menu: pauses"); menu_app[0x3A] = 0; slow(500); sent("12 0 0 ;", "back in the game: plays");
    g_speech = 1; slow(150); g_speech = 0; sent("14 1 0 ;", "quieter while someone talks"); slow(900); sent("14 0 0 ;", "and back");
    key(VK_F3); opens(); key(VK_SPACE); key(VK_ESCAPE); slow(300); commands(); menu_app[0x3A] = 2; slow(500); menu_app[0x3A] = 0; slow(500); sent("", "paused by hand: the menu changes nothing"); key(VK_F3); opens(); key(VK_SPACE); key(VK_ESCAPE); slow(300);
    puts("-- radio, in a car"); commands();
    for (int i = 0; i < 100 && height(); i++) slow(100); // on a slow machine the panel closes before it has seen the song start, and then its card is right
    g_seated = 1; g_car_on = 1; g_index = 5; slow(300); sent("13 0 0 ;", "another station: started-by-hand music makes way");
    g_index = 22; g_retune = 1; slow(200); sent("", "retuning: not yet"); g_retune = 0; slow(300); sent("12 0 0 ;", "our station: plays"); want(gone(), "a song that was on already: no card"); g_retune = 1; slow(600); g_retune = 0; slow(300); sent("", "retuning with our station on already: plays on");
    g_speech = 1; slow(150); g_speech = 0; sent("14 1 0 ;", "quieter while someone talks"); slow(900); sent("14 0 0 ;", "and back"); slow(200); want(height() == 92, "the next song: a card");
    menu_app[0x3A] = 2; slow(500); sent("13 0 0 ;", "pause menu: pauses"); menu_app[0x3A] = 0; slow(500); sent("12 0 0 ;", "back in the game: plays");
    { FILE *f = fopen("FlamingoFM/loading", "w"); fclose(f); } menu_app[0x3A] = 2; slow(500); menu_app[0x3A] = 0; slow(500); sent("13 0 0 ;12 0 0 ;", "again, but the song takes a while"); menu_app[0x3A] = 2; slow(500); sent("13 0 0 ;", "pause menu before the song has started: it does not start in there"); DeleteFileW(L"FlamingoFM/loading"); menu_app[0x3A] = 0; slow(500); sent("12 0 0 ;", "and plays after it");
    hold(NONE, R1); hold(RIGHT, R1); want(game_sees == (NONE | R1), "R1 + d-pad right: the game keeps R1 only"); hold(NONE, R1); hold(LEFT, R1); hold(NONE); sent("2 0 0 ;3 0 0 ;", "it skips, and left goes back"); hold(LEFT, 0, 0); hold(LEFT, R1); hold(NONE); sent("", "d-pad left a moment before R1, in the same tick: no skip"); hold(RIGHT, R1); hold(NONE); sent("2 0 0 ;", "both in one report: a skip"); { bool ours = true; hold(NONE, R1); for (int i = 0; i < 8; i++) { other_files(); hold(RIGHT, R1); ours &= game_sees == (NONE | R1); } hold(NONE); sent("2 0 0 ;", "held while the game reads many files: one skip"); want(ours, "and the game never gets that press"); } want(!height() || height() == 92, "no panel");
    slow(4500); want(!height(), "the card is gone"); g_index = 5; slow(300); g_index = 22; slow(400); want(!height(), "tuning in again shows no card: the game shows the song itself"); sent("13 0 0 ;12 0 0 ;", "pauses and plays");
    { FILE *f = fopen("FlamingoFM/slow", "w"); fclose(f); } hold(NONE, R1); hold(RIGHT, R1); hold(NONE); slow(300); want(height() == 92, "a skip: the card is there while the song still loads"); slow(4600); want(!height(), "and goes, though it still loads");
    g_speech = 1; slow(300); want(!height(), "an ad comes first: no card for it"); g_speech = 0; slow(1100); want(height() == 92, "the song after it: its card"); slow(4600); want(!height(), "gone"); DeleteFileW(L"FlamingoFM/slow"); hold(NONE, R1); hold(LEFT, R1); hold(NONE); commands();
    puts("-- the wheel with weapons and items: the game says it is open too");
    hold(NONE, L1); hold(NONE, L1); g_wheel = 1; hold(NONE, L1, 20); want(!height(), "L1's wheel: nothing of ours"); hold(NONE, L1 | SQ); want(game_sees == (NONE | L1 | SQ), "square heals"); hold(NONE, L1); hold(NONE, L1 | TR); want(game_sees == (NONE | L1 | TR), "triangle is the game's"); hold(NONE, L1); hold(UP, L1 | O); want(game_sees == (UP | L1 | O), "circle and the d-pad too"); hold(NONE, L1); sent("", "and the music goes on as it was"); want(!height(), "no panel either");
    hold(NONE, 0, 20); hold(NONE, SQ); want(game_sees == (NONE | SQ), "still so while that wheel closes"); hold(NONE); g_wheel = 0; slow(300); sent("", "nothing for the music");
    hold(NONE, L1); hold(NONE); hold(LEFT, 0, 20); g_wheel = 1; hold(LEFT, 0, 20); hold(LEFT, L1, 20); want(height() == 152, "L1 inside the radio wheel changes the station: our buttons stay"); hold(LEFT, SQ); hold(LEFT); sent("3 0 0 ;", "and work"); g_wheel = 0; hold(NONE); slow(300);
    g_wheel = 1; slow(300); want(height() == 152, "radio wheel: our buttons under it"); hold(LEFT, SQ); want(game_sees == LEFT, "square hidden, d-pad left stays"); hold(LEFT); hold(LEFT, O); hold(LEFT); sent("3 0 0 ;2 0 0 ;", "square, circle: previous, next"); slow(200); want(song() == "Song 8/Band", "the next song's name");
    hold(7); want(game_sees == LEFT, "d-pad up hidden, left stays"); hold(LEFT); hold(5); want(game_sees == LEFT, "down too"); hold(LEFT); sent("5 55 0 ;5 50 0 ;", "up, down: volume");
    for (int i = 0; i < 9; i++) hold(5, 0, 8); hold(LEFT); { ticks(6); std::string g = commands(); want(g.find("5 45 0 ;5 40 0 ;5 35 0 ;") == 0, "held: it keeps going"); if (bad) printf("        got %s\n", g.c_str()); } slow(300); sent("", "and stops");
    hold(LEFT, TR); want(game_sees == LEFT, "triangle hidden"); ticks(10); want(height() == 776, "triangle opens the panel"); hold(LEFT); want(game_sees == NONE, "the game sees the wheel's button let go"); g_wheel = 0; hold(NONE); sent("", "nothing else happened"); tap(NONE, O); ticks(20); want(!height(), "closed");
    g_index = 255; g_seated = 0; slow(400); sent("13 0 0 ;", "out of the car: pauses"); hold(RIGHT, R1); want(game_sees == (RIGHT | R1), "then R1 + d-pad right is the game's"); hold(NONE); sent("", "and does nothing");
    puts("-- radio, headphones"); g_phones = 1; g_index = 22; slow(400); sent("12 0 0 ;", "headphones on our station: plays"); g_index = 5; slow(400); sent("13 0 0 ;", "another station: pauses"); g_index = 22; slow(400); g_phones = 0; g_index = 255; slow(400); sent("12 0 0 ;13 0 0 ;", "on, and switched off");
    g_wheel = 1; slow(300); want(!height(), "wheel on another station: nothing of ours"); hold(UP, SQ | O | TR); want(game_sees == (UP | SQ | O | TR), "and every button is the game's"); hold(NONE); g_wheel = 0; hold(NONE); slow(200);
    }

    if (part == "first") {
    auto ini = [] { wchar_t v[32], p[MAX_PATH]; GetFullPathNameW(L"FlamingoFM.ini", MAX_PATH, p, nullptr); GetPrivateProfileStringW(L"FlamingoFM", L"service", L"none", v, 32, p); return std::wstring(v); };
    puts("-- the first time"); hold(DOWN, R1); hold(NONE); want(opens(), "the panel asks which service"); slow(400); sent("", "nothing is started before the choice"); tap(NONE, TR); tap(NONE, R1); tap(RIGHT); want(ini() == L"none", "other buttons do nothing yet");
    tap(DOWN); tap(NONE, X_); slow(4000); want(ini() == L"spotify", "down, cross: Spotify, and it is remembered"); { std::string g = commands(); want(g.empty(), "the player starts on it, no further command"); if (!g.empty()) puts(g.c_str()); }
    { std::string a; if (FILE *f = fopen("FlamingoFM/started.txt", "rb")) { char b[64] = {}; fread(b, 1, 63, f); a = b; fclose(f); } want(a.find("1") == 0, "started with Spotify"); }
    puts("-- another service"); for (int i = 0; i < 5; i++) tap(UP); tap(RIGHT); tap(NONE, X_); slow(200); sent("19 2 0 ;", "up to the names, right, cross: Apple Music"); want(ini() == L"apple", "remembered");
    for (int i = 0; i < 5; i++) tap(UP); tap(NONE, X_); slow(100); sent("10 0 0 ;", "cross on the one in use: its account window");
    tap(NONE, O); ticks(20); want(!height(), "closed");
    puts("-- while it plays"); g_seated = g_car_on = 1; g_index = 22; slow(500); sent("12 0 0 ;", "our station plays"); hold(DOWN, R1); hold(NONE); ticks(20); for (int i = 0; i < 5; i++) tap(UP); tap(LEFT); tap(NONE, X_); slow(300); sent("19 1 0 ;12 0 0 ;", "a change of service goes on playing"); tap(NONE, O);
    }

    if (part == "keys") {
    puts("-- keyboard"); commands();
    key(VK_F3); want(opens(), "F3 opens"); commands(); key(VK_TAB); key(VK_SPACE); key(VK_RIGHT); sent("8 1 0 ;1 0 0 ;2 0 0 ;", "tab, space, right"); key('S'); sent("", "S brakes, and does nothing here"); want(!var<unsigned char>("t_blocked")['S'], "and the game gets it"); key('U'); key('R'); key('M'); sent("15 0 0 ;16 0 0 ;", "U, R: shuffle, repeat; M: no menu on a playlist here"); key('V'); key(VK_RIGHT); key('V'); key(VK_RIGHT); sent("5 55 0 ;2 0 0 ;", "V: the volume, and back"); key(VK_TAB); key(VK_TAB); key('L'); key('V'); key(VK_BACK); key('O'); key(VK_SPACE); key('X'); key(VK_BACK); key('A'); key(VK_RETURN); sent("8 2 0 ;8 3 0 ;7 0 0 lo a;", "typing in the search box"); key(VK_ESCAPE); ticks(20); want(!height(), "esc closes");

    puts("-- a volume that is not known yet"); { FILE *f = fopen("FlamingoFM/unknown", "w"); fclose(f); } key(VK_F3); opens(); key(VK_SPACE); key(VK_SPACE); slow(200); commands(); key('V'); key(VK_RIGHT); key(VK_LEFT); sent("", "nothing is guessed"); DeleteFileW(L"FlamingoFM/unknown"); key(VK_SPACE); slow(200); commands(); key(VK_RIGHT); sent("5 55 0 ;", "known again: it changes"); key(VK_LEFT); key('V'); key(VK_SPACE); key(VK_ESCAPE); ticks(20); commands();
    puts("-- held keys"); { KH k = *var<KH>("t_key"); k(VK_F3, 1, 0, 0, 0, 0, 0); for (int i = 0; i < 5; i++) { k(VK_F3, 1, 0, 0, 0, 1, 0); ticks(2); } k(VK_F3, 1, 0, 0, 0, 1, 1); want(opens(), "F3 held: it opens once"); commands(); k(VK_SPACE, 1, 0, 0, 0, 0, 0); for (int i = 0; i < 5; i++) { k(VK_SPACE, 1, 0, 0, 0, 1, 0); ticks(2); } k(VK_SPACE, 1, 0, 0, 0, 1, 1); sent("1 0 0 ;", "space held: once"); key(VK_ESCAPE); ticks(20); }

    puts("-- another controller: DualSense over Bluetooth");
    *(USHORT *)(void *)GetProcAddress(GetModuleHandleW(L"hid.dll"), "t_product") = 0x0CE6; plug(2);
    { BYTE d[78] = {0x31, 2}; d[9] = DOWN; d[10] = R1 >> 8; auto crc = [](BYTE *b) { DWORD c = ~0u; for (int i = -1; i < 74; i++) { c ^= i < 0 ? 0xA1 : b[i]; for (int k = 0; k < 8; k++) c = c >> 1 ^ (c & 1 ? 0xEDB88320 : 0); } return ~c; };
      DWORD c = crc(d); memcpy(d + 74, &c, 4); report(d, 78); want(got_n == 78 && got[9] == NONE && got[10] == R1 >> 8, "buttons found and hidden"); c = crc(got); want(!memcmp(got + 74, &c, 4), "its checksum is right again"); ticks(100); want(height() == 776, "opens"); d[9] = NONE; d[10] = 0; report(d, 78); ticks(5); d[9] = NONE | O; report(d, 78); ticks(20); want(!height(), "closes"); d[9] = NONE; report(d, 78); ticks(3); }

    puts("-- cost and unloading"); game_logos(); slow(1200); want(textures == 1, "a logo"); tune_car(true);
    LARGE_INTEGER x, y, f; QueryPerformanceFrequency(&f); QueryPerformanceCounter(&x); long n = 0; do { SwitchToFiber(fib); n++; QueryPerformanceCounter(&y); } while (y.QuadPart - x.QuadPart < f.QuadPart * 2);
    printf("      closed: %.3f microseconds a script tick on average (Wine, %ld ticks)\n", 2e6 / n, n);
    auto time_of = [&](int k) { QueryPerformanceCounter(&x); double most = 0; for (int i = 0; i < k; i++) { Sleep(52); LARGE_INTEGER p, q; QueryPerformanceCounter(&p); SwitchToFiber(fib); QueryPerformanceCounter(&q); most += (q.QuadPart - p.QuadPart) * 1e6 / f.QuadPart; } return most / k; };
    printf("      a tick that looks at the radio: %.1f microseconds, 20 times a second\n", time_of(40));
    void *mine = (void *)stations_now()[22];
    (*var<void (*)()>("t_unload"))(); DeleteFiber(fib); FreeLibrary(a); want(!GetModuleHandleW(L"FlamingoFM.asi"), "unloaded"); Sleep(300); want(!height(), "no window left"); { BYTE d[78] = {0x31, 2}; d[9] = DOWN; d[10] = R1 >> 8; report(d, 78); want(got[9] == DOWN, "the controller reads normally without it"); }
    for (auto &c : radio::checks) memcpy(base + c.at, c.code, c.n);
    larp_lock();
    want(row_of(station::OURS).text == station::NO_TEXT && text_of(station::NAME) == "(none)" && text_of(0x4444) == "VCRR" && !picture(0x15BE97C, station::LOGO) && song() == "A game song/(none)", "without it the wheel is the game's own again");
    count_now() = 0; a = load(); ticks(10); game_ready(142); g_index = 255; slow(500); want(made == 1 && mine == (void *)stations_now()[22], "loaded again: it finds its station, and makes no second one"); slow(1200); want(text_of(row_of(station::OURS).text) == "Flamingo FM" && textures == 1 && picture(0x15BE97C, station::LOGO), "with its name and the logo it made before"); g_index = 22; g_phones = 1; slow(900); commands(); g_phones = 0; g_index = 255; sent("", "-"); slow(300); sent("13 0 0 ;", "and it still works");
    (*var<void (*)()>("t_unload"))(); DeleteFiber(fib); FreeLibrary(a); Sleep(300);
    }
    if (part == "crash") {
    auto die = [] { FILE *f = fopen("FlamingoFM/die", "w"); fclose(f); };
    puts("-- a player that crashes"); g_seated = g_car_on = 1; g_index = 22; slow(1500); sent("12 0 0 ;", "our station plays");
    die(); hold(NONE, R1); hold(RIGHT, R1); hold(NONE); slow(300); sent("2 0 0 ;", "it crashes at a skip");
    for (int i = 0; i < 5; i++) { hold(NONE, R1); hold(RIGHT, R1); hold(NONE); }
    // Wine can take longer to finish the old process and start the new one under load.
    // Collect every command through recovery, rather than sampling at a fixed time.
    const ULONGLONG deadline = GetTickCount64() + 12000;
    std::string recovered;
    do { slow(100); recovered += commands(); }
    while (recovered.find("12 0 0 ;") == std::string::npos && GetTickCount64() < deadline);
    slow(500); recovered += commands();
    want(recovered == "12 0 0 ;", "a new one plays on, without the presses from in between");
    if (recovered != "12 0 0 ;") printf("        got \"%s\", expected \"12 0 0 ;\"\n", recovered.c_str());
    die(); hold(NONE, R1); hold(RIGHT, R1); hold(NONE); slow(300); commands(); g_seated = g_car_on = 0; g_index = 255; slow(8000); sent("", "it crashes and the station goes off: no new one");
    key(VK_F3); want(opens(), "the panel opens all the same"); slow(3500); key(VK_SPACE); { const std::string g = commands(); want(g.find("1 0 0 ;") != std::string::npos, "and with it a new one"); } key(VK_ESCAPE); ticks(20);
    puts("-- a panel that can't be drawn"); SetWindowPos(win, 0, 0, 0, 0, 0, SWP_NOZORDER); commands(); hold(DOWN, R1); hold(NONE); hold(NONE, X_); want(game_sees == NONE, "open, though nothing shows"); hold(NONE); slow(4500);
    hold(NONE, X_); want(game_sees == X_ + NONE, "it closes by itself, and the game has its buttons back"); hold(NONE); SetWindowPos(win, 0, 0, 0, 1920, 1080, SWP_NOZORDER); key(VK_F3); want(opens(), "later it opens as usual"); key(VK_ESCAPE);
    }

    if (part == "robust") {
    puts("-- a player that does not answer"); key(VK_F3); want(opens(), "open"); slow(300); commands();
    { FILE *f = fopen("FlamingoFM/busy", "w"); fclose(f); } key(VK_RIGHT); slow(200);
    for (int i = 0; i < 60; i++) key(VK_RIGHT); g_seated = g_car_on = 1; g_index = 22; slow(500); g_index = 255; g_seated = 0; slow(500);
    DeleteFileW(L"FlamingoFM/busy"); key(VK_ESCAPE); slow(500); { const std::string g = commands(); want(g.size() > 8 && g.substr(g.size() - 8) == "13 0 0 ;" && g.find("12 0 0 ;") == std::string::npos, "sixty presses later, the last pause still arrives, without the resume it replaced"); }
    g_seated = g_car_on = 1; g_index = 22; slow(500); sent("12 0 0 ;", "and then it goes on as usual");

    puts("-- unloading while the game is inside"); tune_car(true);
    static uint32_t title; static DWORD pad_error; static HANDLE soon; soon = CreateEventW(0, 1, 0, 0); g_hold = CreateEventW(0, 1, 0, 0);
    auto ask = [](void *) -> DWORD { uint64_t car[2] = {9, 0}; title = ((uint32_t(*)(void *))(base + 0x4C0BBD0))(car); return 0; };
    auto pads = [](void *) -> DWORD { OVERLAPPED ov = {}; ov.hEvent = CreateEventW(0, 1, 0, 0); static BYTE b[128]; DWORD n; ReadFile(pipe_in, b, 78, NULL, &ov); SetEvent(soon); SetLastError(0); GetOverlappedResultEx(pipe_in, &ov, &n, 900, FALSE); pad_error = GetLastError(); CancelIoEx(pipe_in, &ov); WaitForSingleObject(ov.hEvent, 1000); return 0; };
    auto free_it = [](void *) -> DWORD { Sleep(700); SetEvent(g_hold); return 0; };
    HANDLE t1 = CreateThread(0, 0, ask, 0, 0, 0), t2 = CreateThread(0, 0, pads, 0, 0, 0); WaitForSingleObject(soon, 3000); while (!g_in_title) Sleep(1);
    CreateThread(0, 0, free_it, 0, 0, 0); ULONGLONG at = GetTickCount64(); (*var<void (*)()>("t_unload"))(); at = GetTickCount64() - at;
    want(at >= 650 && WaitForSingleObject(t1, 0) == WAIT_OBJECT_0, "it waits for a call under way"); printf("      %d ms\n", (int)at);
    DeleteFiber(fib); FreeLibrary(a); want(!GetModuleHandleW(L"FlamingoFM.asi"), "then it goes"); WaitForSingleObject(t2, 3000); want(title >= station::TITLES && title < station::TITLES + station::TURNS && pad_error == WAIT_TIMEOUT, "both calls came back right");
    want(commands() == "quit;", "the player was told to end, and did");
    count_now() = 0; for (auto &c : radio::checks) memcpy(base + c.at, c.code, c.n); a = load(); ticks(10); game_ready(142); slow(1500);
    g_in_title = false; ResetEvent(g_hold); t1 = CreateThread(0, 0, ask, 0, 0, 0); while (!g_in_title) Sleep(1);
    (*var<void (*)()>("t_unload"))(); DeleteFiber(fib); FreeLibrary(a); want(GetModuleHandleW(L"FlamingoFM.asi") != nullptr, "a call that does not end: the code stays in memory");
    SetEvent(g_hold); want(WaitForSingleObject(t1, 3000) == WAIT_OBJECT_0, "and the call can end later");
    }
    printf("%d wrong\n", bad); return bad != 0;
}
