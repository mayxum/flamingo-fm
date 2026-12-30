// SPDX-License-Identifier: GPL-3.0-or-later
// FlamingoFM.asi: the in-game half. ViceHook loads it from the mods folder.
//
// ui.h      paints the panel, the song card and the line under the radio wheel
// pad.h     sees PlayStation controllers, and keeps the panel's presses from the game
// radio.h   makes Flamingo FM a station on the game's radio; station.h gives it
//           its name, songs and logo
// Here: keys, the small window over the game, and starting the player. The music
// plays in a separate process. With the panel closed and another station on, the
// window's thread sleeps.
#include "ui.h"
#include "pad.h"
#include "radio.h"
#include "waiting.h"
#include <stdio.h>
#include <atomic>
#include <mutex>

// The parts of ViceHook this uses, looked up by name so that any build works.
typedef void (*KeyboardHandler)(DWORD, WORD, BYTE, BOOL, BOOL, BOOL, BOOL);
static struct {
    void (*scriptRegister)(HMODULE, void (*)());
    void (*scriptSetUnloadCallback)(HMODULE, void (*)());
    void (*scriptWait)(DWORD);
    void (*keyboardHandlerRegister)(KeyboardHandler);
    void (*keyboardHandlerUnregister)(KeyboardHandler);
    void (*blockGameInput)(uint32_t);
    void (*blockGameKey)(int);
    bool (*keyDownRaw)(int);
    void (*logLine)(const char *);
} hook;
static BOOL (*key_is_down)(int); // the public ViceHook's keyDownRaw
enum { BLOCK_KEYBOARD = 1, BLOCK_PAD = 2 };

static HMODULE g_self;
static std::wstring g_mods;
static int g_open_key = VK_F3;
static bool g_pad_open = true, g_card = true, g_start_early = false, g_radio = true;

static std::mutex g_lock; // guards g_ui and g_open
static Ui g_ui;
static bool g_open;
static std::wstring g_ini, g_open_name = L"F3"; // the settings, and what the open key is called
static const wchar_t *const SERVICE_NAMES[SERVICES] = {L"youtube", L"spotify", L"apple"}; // in the ini
static std::atomic<bool> g_stop{false}, g_want_player{false};
static std::atomic<bool> g_cannot_show{false}; // the panel is open, but nothing can be drawn
static std::atomic<bool> g_listening{false}, g_resume{false}, g_tune_card{false}, g_menu{false};
static std::atomic<int> g_wheel{0}; // the radio wheel: 0 closed, 1 on another station, 2 on ours
static HANDLE g_wake, g_thread;

static wchar_t g_key[48];
static FmShared *g_shared;
static HANDLE g_map, g_command_event, g_state_event, g_quit_event, g_player;
static FmState g_seen; // script thread's copy, for list sizes and volume
static LONG g_seen_seq = -1;

static void say(const char *s) { if (hook.logLine) hook.logLine((std::string("FlamingoFM: ") + s).c_str()); }

// The script thread's view of the player. A read that comes at a bad moment leaves g_seen as it was.
static bool see(FmState &to, LONG &seq, bool head_only = false) {
    static FmState spare;
    return fm_read(g_shared, to, spare, seq, head_only);
}

// What a command replaces if both still wait: pause and resume each other, a volume the one before.
static int kind_of(int type) {
    switch (type) {
        case CMD_PAUSE: case CMD_RESUME: return CMD_PAUSE;
        case CMD_VIEW: case CMD_SEARCH: return CMD_VIEW;
        case CMD_VOLUME: case CMD_DUCK: case CMD_SERVICE: case CMD_SHOW_WINDOW: return type;
    }
    return Waiting<FmCommand>::PRESS;
}
static std::mutex g_command_lock;
static Waiting<FmCommand> g_unsent; // under g_command_lock: there was no room for these
static std::atomic<bool> g_some_unsent{false};
static std::atomic<ULONGLONG> g_play_asked{0}; // when a song or the radio was last asked for

static void send_unsent() { // under g_command_lock
    while (!g_unsent.empty() && fm_push(g_shared, g_unsent.first())) g_unsent.pop();
    g_some_unsent = !g_unsent.empty();
}
static void command(int type, int arg = 0, const wchar_t *text = L"", uint32_t gen = 0) {
    if (type == CMD_NEXT || type == CMD_PREV) say(type == CMD_NEXT ? "skip: next" : "skip: previous"); // to compare with what the page did
    FmCommand c = {};
    if (type == CMD_PLAY || type == CMD_RESUME) g_play_asked = GetTickCount64();
    else if (type == CMD_PAUSE || (type == CMD_TOGGLE && (g_shared->state.flags & F_PLAYING))) g_play_asked = 0;
    c.type = type;
    c.arg = arg;
    c.gen = gen;
    wcsncpy(c.text, text, 127);
    std::lock_guard<std::mutex> l(g_command_lock);
    g_unsent.add(c, kind_of(type)); // behind those that wait already, so that the order stays
    send_unsent();
    SetEvent(g_command_event);
}
static void retry_commands() {
    if (!g_some_unsent) return;
    std::lock_guard<std::mutex> l(g_command_lock);
    send_unsent();
    SetEvent(g_command_event);
}

// ---- keys (script thread) ----

static std::atomic<bool> g_held[256]; // keys the panel took; kept from the game until let go
static std::atomic<bool> g_xpad_seen{false};
static uint32_t g_xpad;  // buttons down on a controller that ViceHook reads, as B_ bits
static ULONGLONG g_l1_at, g_left_at; // when L1 and d-pad left were last seen down
static int g_repeat;     // the action being repeated, and what holds it down
static uint32_t g_repeat_button;
static int g_repeats;    // how many times so far
static DWORD g_repeat_key;
static ULONGLONG g_repeat_at;

static void set_open(bool on) {
    std::lock_guard<std::mutex> l(g_lock);
    if (on == g_open) return;
    g_open = on;
    if (on) {
        g_want_player = true;
        if (g_ui.focus != ON_BOX) g_ui.focus = ON_LIST;
        g_ui.choice = g_ui.service;
    }
    g_repeat = 0;
    SetEvent(g_wake);
}

// Another music service. Under g_lock, script thread.
static bool player_running();
static void choose(int service) {
    if (service < 0 || service >= SERVICES) return;
    g_ui.service = g_ui.choice = service;
    g_ui.tab = VIEW_HOME;
    g_ui.row = g_ui.top = 0;
    g_ui.query.clear();
    WritePrivateProfileStringW(L"FlamingoFM", L"service", SERVICE_NAMES[service], g_ini.c_str());
    if (player_running()) command(CMD_SERVICE, service);
    else g_want_player = true;
    if (g_listening) g_resume = true; // the station is on, so the new service plays
}

static void set_tab(int tab) {
    g_ui.tab = tab;
    g_ui.row = g_ui.top = 0;
    g_ui.focus = tab == VIEW_SEARCH ? ON_BOX : ON_LIST;
    command(CMD_VIEW, tab);
}

// A new list: stand where its page was left. Under g_lock, script thread.
static void new_list() {
    static uint32_t gen;
    Ui &u = g_ui;
    if (gen == g_seen.list_gen || g_seen.view != u.tab || (g_seen.flags & F_BUSY)) return;
    gen = g_seen.list_gen;
    const int n = list_count(u, g_seen), shown = rows_shown(u, g_seen);
    u.row = std::clamp((int)g_seen.row, 0, std::max(0, n - 1));
    u.top = std::clamp(u.row - shown / 2, 0, std::max(0, n - shown));
    if (u.focus == ON_BOX && g_seen.depth) u.focus = ON_LIST;
}

static void search() {
    if (g_ui.query.empty()) return;
    g_ui.row = g_ui.top = 0;
    g_ui.focus = ON_LIST;
    command(CMD_SEARCH, 0, g_ui.query.c_str());
}

static void up_down(int d) {
    Ui &u = g_ui;
    const int n = list_count(u, g_seen), shown = rows_shown(u, g_seen);
    const bool boxed = has_box(u, g_seen);
    if (choosing(u)) { u.row = std::clamp(u.row + d, 0, SERVICES - 1); return; }
    switch (u.focus) {
        case ON_KEYS: u.key = (u.key + d * KEY_COLS + KEY_COUNT) % KEY_COUNT; break;
        case ON_LIST:
            if (u.row + d < 0 || !n) {
                if (d > 0 || (g_repeats && u.row)) d = -u.row;
                else if (g_repeats) break; // held: it stops at the top
                else { u.row = u.top = 0; u.focus = boxed ? ON_BOX : ON_CONTROLS; break; }
            }
            u.row = std::clamp(u.row + d, 0, std::max(0, n - 1));
            u.top = std::clamp(u.top, std::max(0, u.row - shown + 1), u.row);
            break;
        case ON_BOX: u.focus = d < 0 ? ON_CONTROLS : ON_LIST; break;
        case ON_CONTROLS: u.focus = d < 0 ? ON_SEEK : boxed ? ON_BOX : ON_LIST; break;
        case ON_SEEK: u.focus = d < 0 ? ON_VOLUME : ON_CONTROLS; break;
        case ON_VOLUME: u.focus = d < 0 ? ON_SERVICE : ON_SEEK; u.choice = u.service; break;
        case ON_SERVICE: if (d > 0) u.focus = ON_VOLUME; break;
    }
}

// From anywhere to the volume, and back to the same place: a long list is not walked through for it.
static void to_volume() {
    Ui &u = g_ui;
    if (u.focus == ON_KEYS) return;
    if (u.focus == ON_VOLUME) { u.focus = u.before; return; }
    u.before = u.focus == ON_BOX ? ON_BOX : ON_LIST;
    u.focus = ON_VOLUME;
}

static void louder(int d) {
    if (g_seen.volume < 0 || g_seen.service != g_ui.service) return; // not known for this service yet
    const int was = g_seen.volume, step = was > 20 || (was == 20 && d > 0) ? 5 : 2; // finer where the ear hears more
    g_seen.volume = std::clamp(was + d * step, 0, 100); // here too, so that a held key keeps counting before the player answers
    command(CMD_VOLUME, g_seen.volume);
}

static void left_right(int d) {
    Ui &u = g_ui;
    if (choosing(u)) return;
    switch (u.focus) {
        case ON_SERVICE: u.choice = std::clamp(u.choice + d, 0, SERVICES - 1); break;
        case ON_KEYS: u.key = u.key / KEY_COLS * KEY_COLS + (u.key + d + KEY_COLS) % KEY_COLS; break;
        case ON_SEEK: command(CMD_SEEK_BY, d * 10); break;
        case ON_VOLUME: louder(d); break;
        case ON_CONTROLS: u.control = std::clamp(u.control + d, 0, CONTROLS - 1); break;
        default: command(d < 0 ? CMD_PREV : CMD_NEXT);
    }
}

static void select(bool by_pad) {
    Ui &u = g_ui;
    auto account = [] { AllowSetForegroundWindow(GetProcessId(g_player)); command(CMD_SHOW_WINDOW); };
    if (choosing(u)) choose(u.row);
    else if (u.focus == ON_SERVICE) { if (u.choice == u.service) account(); else choose(u.choice); }
    else if (u.focus == ON_KEYS) { if (u.query.size() < 100) u.query += KEYS[u.key]; }
    else if (u.focus == ON_BOX) { if (by_pad) u.focus = ON_KEYS; else search(); }
    else if (u.focus == ON_CONTROLS) {
        static const int does[CONTROLS] = {CMD_SHUFFLE, CMD_PREV, CMD_TOGGLE, CMD_NEXT, CMD_REPEAT, CMD_LIKE};
        command(does[u.control]);
    } else if (u.focus == ON_LIST) {
        if (sign_in_row(u, g_seen)) account();
        else if (u.row < list_count(u, g_seen)) command(CMD_PLAY, u.row, L"", g_seen.list_gen);
    }
}

static wchar_t typed(DWORD vk, BYTE scan) {
    BYTE keys[256] = {};
    if (hook.keyDownRaw(VK_SHIFT)) keys[VK_SHIFT] = 0x80;
    if (hook.keyDownRaw(VK_CONTROL)) keys[VK_CONTROL] = 0x80;
    if (hook.keyDownRaw(VK_MENU)) keys[VK_MENU] = 0x80;
    if (GetKeyState(VK_CAPITAL) & 1) keys[VK_CAPITAL] = 1;
    wchar_t out[4] = {};
    int n = ToUnicode(vk, scan, keys, out, 4, 4); // 4: leave the system's key state alone
    return n == 1 && out[0] >= 32 && out[0] != 127 ? out[0] : 0;
}

enum { A_NONE, A_UP, A_DOWN, A_LEFT, A_RIGHT, A_SELECT, A_BACK, A_PAUSE, A_LIKE, A_TAB_LEFT, A_TAB_RIGHT, A_SEARCH, A_MENU, A_SHUFFLE, A_REPEAT, A_VOLUME };

// g_ui is changed under g_lock; the panel is open.
static void act(int a, int hints) {
    bool close = false;
    {
        std::lock_guard<std::mutex> l(g_lock);
        Ui &u = g_ui;
        const bool keys = u.focus == ON_KEYS;
        u.hints = hints;
        if (choosing(u) && a != A_UP && a != A_DOWN && a != A_SELECT && a != A_BACK) a = A_NONE;
        switch (a) {
            case A_UP: up_down(-1); break;
            case A_DOWN: up_down(1); break;
            case A_LEFT: left_right(-1); break;
            case A_RIGHT: left_right(1); break;
            case A_SELECT: select(hints != KEYBOARD); break;
            case A_BACK: if (keys) u.focus = ON_BOX; else if (g_seen.depth && g_seen.view == u.tab) { command(CMD_BACK); u.focus = ON_LIST; } else close = true; break;
            case A_PAUSE: if (!keys) command(CMD_TOGGLE); else if (!u.query.empty() && u.query.size() < 100) u.query += L' '; break;
            case A_LIKE: if (!keys) command(CMD_LIKE); else if (!u.query.empty()) u.query.pop_back(); break;
            case A_TAB_LEFT: set_tab((u.tab + VIEW_COUNT - 1) % VIEW_COUNT); break;
            case A_TAB_RIGHT: set_tab((u.tab + 1) % VIEW_COUNT); break;
            case A_SEARCH: search(); break;
            case A_MENU: // of the row, or else of the song that plays
                if (u.focus == ON_LIST && u.row < list_count(u, g_seen) && (g_seen.items[u.row].flags & IT_MENU)) command(CMD_MENU, u.row, L"", g_seen.list_gen);
                else if (u.focus != ON_LIST && u.focus != ON_BOX) { command(CMD_MENU, -1); u.focus = ON_LIST; }
                break;
            case A_SHUFFLE: command(CMD_SHUFFLE); break;
            case A_REPEAT: command(CMD_REPEAT); break;
            case A_VOLUME: to_volume(); break;
        }
    }
    if (close) set_open(false);
    SetEvent(g_wake);
}
// What goes on while it is held. Left and right in the list skip songs: that is once a press.
static bool repeats(int a) {
    const int f = g_ui.focus;
    return a == A_UP || a == A_DOWN || ((a == A_LEFT || a == A_RIGHT) && f != ON_LIST && f != ON_BOX);
}

static HWND game_window() { // the foreground window, if it is the game's
    HWND w = GetForegroundWindow();
    DWORD pid = 0;
    if (w) GetWindowThreadProcessId(w, &pid);
    return pid == GetCurrentProcessId() ? w : nullptr;
}

// One press on a controller. held: everything that is down.
static void pad_press(uint32_t b, uint32_t held, int hints) {
    if (!g_pad_open || !game_window()) return;
    if (b == B_DOWN && (held & B_R1)) { set_open(!g_open); return; }
    if (!g_open) {
        if ((held & B_R1) && (b & pad::with_r1)) { command(b == B_LEFT ? CMD_PREV : CMD_NEXT); return; } // down is done above
        if (g_wheel != 2) return; // on the game's stations the wheel is all the game's
        if (b == B_TRIANGLE) { { std::lock_guard<std::mutex> l(g_lock); g_ui.hints = hints; } set_open(true); }
        else if (b == B_SQUARE) command(CMD_PREV);
        else if (b == B_CIRCLE) command(CMD_NEXT);
        else if (b == B_UP || b == B_DOWN) {
            see(g_seen, g_seen_seq);
            louder(b == B_UP ? 1 : -1);
            g_repeat = b == B_UP ? A_UP : A_DOWN; g_repeat_button = b; g_repeat_key = 0; g_repeats = 0; g_repeat_at = GetTickCount64() + 400;
        }
        return;
    }
    int a = A_NONE;
    switch (b) {
        case B_UP: a = A_UP; break;
        case B_DOWN: a = A_DOWN; break;
        case B_LEFT: a = A_LEFT; break;
        case B_RIGHT: a = A_RIGHT; break;
        case B_CROSS: a = A_SELECT; break;
        case B_CIRCLE: a = A_BACK; break;
        case B_TRIANGLE: a = A_PAUSE; break;
        case B_SQUARE: a = A_LIKE; break;
        case B_L1: a = A_TAB_LEFT; break;
        case B_R1: a = A_TAB_RIGHT; break;
        case B_R3: a = A_VOLUME; break;
        case B_OPTIONS: a = g_ui.focus == ON_KEYS ? A_SEARCH : A_MENU; break;
    }
    if (!a) return;
    act(a, hints);
    if (repeats(a) || (a == A_LIKE && g_ui.focus == ON_KEYS)) { g_repeat = a; g_repeat_button = b; g_repeat_key = 0; g_repeats = 0; g_repeat_at = GetTickCount64() + 400; }
}

static uint32_t xbox_button(DWORD vk) {
    switch (vk) {
        case VK_GAMEPAD_DPAD_UP: return B_UP;
        case VK_GAMEPAD_DPAD_DOWN: return B_DOWN;
        case VK_GAMEPAD_DPAD_LEFT: return B_LEFT;
        case VK_GAMEPAD_DPAD_RIGHT: return B_RIGHT;
        case VK_GAMEPAD_A: return B_CROSS;
        case VK_GAMEPAD_B: return B_CIRCLE;
        case VK_GAMEPAD_X: return B_SQUARE;
        case VK_GAMEPAD_Y: return B_TRIANGLE;
        case VK_GAMEPAD_LEFT_SHOULDER: return B_L1;
        case VK_GAMEPAD_RIGHT_SHOULDER: return B_R1;
        case VK_GAMEPAD_MENU: return B_OPTIONS;
        case VK_GAMEPAD_RIGHT_THUMBSTICK_BUTTON: return B_R3;
    }
    return 0;
}

// Keys the open panel uses; they are kept from the game.
static const int panel_keys[] = {VK_UP, VK_DOWN, VK_LEFT, VK_RIGHT, VK_RETURN, VK_ESCAPE, VK_TAB, VK_SPACE, VK_BACK, 'L', 'M', 'R', 'U', 'V'}; // not W, A, S and D: they drive

static void on_key(DWORD vk, WORD, BYTE scan, BOOL, BOOL alt, BOOL again, BOOL up) { // again: Windows repeats a key that is held
    if (vk > 255) return;
    if (const uint32_t b = xbox_button(vk)) {
        if (up) { g_xpad &= ~b; return; }
        if (g_xpad & b) return;
        // Newer ViceHooks tell of a PlayStation controller's buttons as well. pad.h has those already, and a press counts once.
        if (GetTickCount64() - pad::last < 500) return;
        g_xpad |= b;
        g_xpad_seen = true;
        const bool was = g_open;
        pad_press(b, g_xpad, XBOX);
        if (was || g_open) g_held[vk] = true;
        return;
    }
    if (up) { if (g_repeat_key == vk) g_repeat = 0; return; }
    const bool typing = g_open && (g_ui.focus == ON_BOX || g_ui.focus == ON_KEYS);
    if ((int)vk == g_open_key && !alt && !(typing && MapVirtualKeyW(vk, MAPVK_VK_TO_CHAR))) { // a letter as the open key can still be typed
        g_held[vk] = true;
        if (!again) set_open(!g_open); // only this thread opens and closes
        return;
    }
    if (!g_open || alt) return;
    int a = A_NONE;
    switch (vk) {
        case VK_UP: a = A_UP; break;
        case VK_DOWN: a = A_DOWN; break;
        case VK_LEFT: a = A_LEFT; break;
        case VK_RIGHT: a = A_RIGHT; break;
        case VK_RETURN: a = g_ui.focus == ON_KEYS ? A_SEARCH : A_SELECT; break;
        case VK_ESCAPE: a = A_BACK; break;
        case VK_TAB: a = hook.keyDownRaw(VK_SHIFT) ? A_TAB_LEFT : A_TAB_RIGHT; break;
        case VK_SPACE: if (!typing) a = A_PAUSE; break;
        case 'L': if (!typing) a = A_LIKE; break;
        case 'M': if (!typing) a = A_MENU; break;
        case 'R': if (!typing) a = A_REPEAT; break;
        case 'U': if (!typing) a = A_SHUFFLE; break;
        case 'V': if (!typing) a = A_VOLUME; break;
        case VK_BACK: if (!typing) a = A_BACK; break;
    }
    if (again && (a || vk == VK_BACK)) return; // the script repeats what should be, at its own pace
    if (a) act(a, KEYBOARD);
    else if (typing) {
        std::lock_guard<std::mutex> l(g_lock);
        g_ui.hints = KEYBOARD;
        g_ui.focus = ON_BOX;
        if (vk == VK_BACK) { if (!g_ui.query.empty()) g_ui.query.pop_back(); }
        else { wchar_t c = typed(vk, scan); if (c && g_ui.query.size() < 100) g_ui.query += c; }
        SetEvent(g_wake);
    } else return;
    g_held[vk] = true;
    if (repeats(a) || (typing && vk == VK_BACK)) { g_repeat = a ? a : A_LIKE; g_repeat_button = 0; g_repeat_key = vk; g_repeats = 0; g_repeat_at = GetTickCount64() + 400; }
}

// ---- the radio (script thread) ----

static uint32_t held_now(ULONGLONG now) { return (now - pad::last < 500 ? (uint32_t)pad::down : 0) | g_xpad; }

// The game says "open" for the radio wheel (d-pad left) and for the one with weapons and items (L1) alike.
// In the second, Square heals and Triangle is adrenaline, so nothing there may be ours. L1 inside the radio
// wheel only changes the station: what counts is the button that opened it.
static bool radio_wheel(bool open) {
    static bool was, items, told;
    if (open && !was) {
        items = g_l1_at > g_left_at && GetTickCount64() - g_l1_at < 1000;
        if (items && !told) { told = true; say("the weapon wheel is open: its buttons stay the game's"); }
    }
    was = open;
    return open && !items;
}

static void radio_tick() {
    static bool started, was_listening, was_other, was_tuned, resume, ducked;
    static ULONGLONG speech_at;
    static int sure; // a station counts once it has been the same for a moment
    if (!started) { started = true; g_radio = radio::start(); }
    if (!g_radio) return;
    const bool playing = g_shared->state.flags & F_PLAYING;
    const radio::Now now = radio::look(playing);
    if (!radio::installed) return;

    const int wheel = !radio_wheel(now.wheel) ? 0 : now.tuned ? 2 : 1;
    if (g_wheel.exchange(wheel) != wheel) SetEvent(g_wake);
    {
        std::lock_guard<std::mutex> l(g_lock);
        const int r = was_listening ? 2 : 1;
        if (g_ui.radio != r) { g_ui.radio = r; if (g_open) SetEvent(g_wake); }
    }
    if (now.tuned && !was_tuned) { g_want_player = true; SetEvent(g_wake); }
    was_tuned = now.tuned;

    sure = now.listening == was_listening ? 0 : sure + 1;
    if (sure >= (now.listening ? 2 : 3)) {
        sure = 0;
        was_listening = g_listening = now.listening;
        if (now.listening) { resume = true; g_want_player = g_tune_card = true; }
        else { resume = false; command(CMD_PAUSE); }
        SetEvent(g_wake);
    }
    if (g_resume.exchange(false) && was_listening) { resume = false; command(CMD_RESUME); } // after the change of service, which goes first
    if (resume && !g_menu && (g_shared->state.flags & F_READY)) { resume = false; command(CMD_RESUME); }
    // Music started from the panel makes way when one of the game's stations comes on.
    if (now.other && !was_other && !was_listening && playing) command(CMD_PAUSE);
    was_other = now.other;

    const ULONGLONG t = GetTickCount64();
    if (now.speech) speech_at = t;
    const bool duck = (now.listening || playing) && speech_at && t - speech_at < 700;
    if (duck != ducked) { ducked = duck; command(CMD_DUCK, duck); }
}

static void let_go(ULONGLONG now) {
    if (g_repeat_button && !(held_now(now) & g_repeat_button)) g_repeat = 0;
}

// The wheel shows the song itself; it gets the names here.
static void song_names() {
    static FmState s; // only its head is filled
    static LONG seq = -1;
    static uint32_t gen;
    static bool had;
    if (seq == g_shared->seq || !see(s, seq, true)) return;
    const bool has = (s.flags & F_HAS_TRACK) && s.title[0];
    if (has == had && (!has || s.track_gen == gen)) return;
    had = has;
    gen = s.track_gen;
    station::set_song(has ? s.title : nullptr, s.artist);
}

// Runs once a script tick. With the panel closed it only looks at a few flags,
// and at the radio 20 times a second.
static void script() {
    // The YouTube Music mod this one grew out of uses the same keys and the same places in the game.
    if (GetModuleHandleW(L"YouTubeMusic.asi")) { say("off: YouTubeMusic.asi is still in the mods folder. Remove it, then start the game again"); for (;;) hook.scriptWait(1000); }
    say("ready");
    if (g_pad_open) say(pad::start() ? "watching for PlayStation controllers" : "PlayStation controllers can't be read here");
    bool any_held = false;
    ULONGLONG radio_at = 0;
    for (;;) {
        const ULONGLONG now = GetTickCount64();
        pad::script_tick = now;
        retry_commands();
        if (g_cannot_show.exchange(false) && g_open) { set_open(false); say("the panel can't be drawn here, so it closed again"); } // open and unseen, it would keep the keys from the game
        if (uint32_t fresh = pad::pressed.exchange(0)) {
            static bool first = true;
            if (first) { first = false; say("PlayStation controller seen"); }
            const uint32_t held = pad::down | fresh, with_r1 = pad::pressed_with_r1.exchange(0);
            // The shoulder button first, so that R1 and d-pad down in one report still count.
            for (uint32_t b = 1; b <= B_R3; b <<= 1) if ((fresh & b) && !(b == B_R1 && (fresh & B_DOWN))) {
                // A tick can be long. D-pad left that opens the radio wheel is no skip because R1 came a moment after it.
                const bool alone = (b & (B_LEFT | B_RIGHT)) && !(with_r1 & b);
                pad_press(b, alone ? held & ~B_R1 : held, PLAYSTATION);
            }
        }
        const uint32_t down = held_now(now);
        if (down & B_L1) g_l1_at = now;
        if (down & B_LEFT) g_left_at = now;
        if (g_radio && now >= radio_at) { radio_at = now + 50; radio_tick(); song_names(); }

        uint32_t hide = 0;
        if (g_open) hide = B_DPAD | B_FACE | B_L1 | B_R1 | B_R3 | B_OPTIONS;
        else if (g_wheel == 2) hide = B_SQUARE | B_CIRCLE | B_TRIANGLE | B_UP | B_DOWN;
        pad::hide = hide;
        pad::with_r1 = !g_pad_open ? 0 : !g_open && g_listening ? B_DOWN | B_LEFT | B_RIGHT : B_DOWN;

        if (g_open) {
            if (g_seen_seq != g_shared->seq && see(g_seen, g_seen_seq)) { std::lock_guard<std::mutex> l(g_lock); new_list(); SetEvent(g_wake); }
            if (g_ui.focus == ON_BOX || g_ui.focus == ON_KEYS) hook.blockGameInput(BLOCK_KEYBOARD);
            for (int k : panel_keys) hook.blockGameKey(k);
            hook.blockGameKey(g_open_key);
            hook.blockGameInput(BLOCK_PAD);
            let_go(now);
            if (g_repeat && g_repeat_key != VK_BACK && (g_repeat == A_LIKE ? g_ui.focus != ON_KEYS : !repeats(g_repeat))) g_repeat = 0; // never turn a held key into a skip or a like
            if (g_repeat && now >= g_repeat_at) {
                g_repeat_at = now + 90;
                if (g_repeat_key == VK_BACK) { std::lock_guard<std::mutex> l(g_lock); if (!g_ui.query.empty()) g_ui.query.pop_back(); SetEvent(g_wake); }
                else { g_repeats++; const int times = g_ui.focus != ON_LIST || g_repeats < 15 ? 1 : g_repeats < 40 ? 3 : 8; for (int i = 0; i < times; i++) act(g_repeat, g_ui.hints); } // faster the longer it is held
            }
            any_held = true;
        } else if (g_repeat) { // the volume, held on the radio wheel
            let_go(now);
            if (g_wheel != 2) g_repeat = 0;
            if (g_repeat && now >= g_repeat_at) { g_repeat_at = now + 90; louder(g_repeat == A_UP ? 1 : -1); }
        }
        if (!g_open && any_held) {
            // The key that closed the panel must not reach the game: Esc would open the pause menu.
            any_held = false;
            for (int k = 1; k < 256; k++) {
                if (!g_held[k]) continue;
                static ULONGLONG pad_until;
                if (k >= VK_GAMEPAD_A && k <= VK_GAMEPAD_RIGHT_THUMBSTICK_LEFT) {
                    if (!pad_until) pad_until = now + 250;
                    if (now < pad_until) { hook.blockGameInput(BLOCK_PAD); any_held = true; }
                    else { pad_until = 0; g_held[k] = false; }
                } else if (hook.keyDownRaw(k)) { hook.blockGameKey(k); any_held = true; }
                else g_held[k] = false;
            }
        }
        hook.scriptWait(0);
    }
}

// ---- window (its own thread) ----

static bool player_running() { return g_player && WaitForSingleObject(g_player, 0) == WAIT_TIMEOUT; }

static void start_player() {
    int service;
    { // a new player starts on Home
        std::lock_guard<std::mutex> l(g_lock);
        const int hints = g_ui.hints, radio = g_ui.radio;
        service = g_ui.service;
        g_ui = Ui();
        g_ui.hints = hints;
        g_ui.radio = radio;
        g_ui.service = g_ui.choice = service;
    }
    if (g_player) { // the one before has ended, and presses from since then are old. Only whether music should play still counts
        std::lock_guard<std::mutex> l(g_command_lock);
        FmCommand sound = {};
        auto keep = [&](const FmCommand &c) { if (kind_of(c.type) == CMD_PAUSE) sound = c; };
        for (FmCommand c; fm_pull(g_shared, c);) keep(c);
        for (; !g_unsent.empty(); g_unsent.pop()) keep(g_unsent.first());
        g_some_unsent = false;
        if (sound.type) fm_push(g_shared, sound);
        CloseHandle(g_player);
        g_player = nullptr;
    }
    fm_begin(g_shared); // nobody else writes now: the player before this one has ended
    memset(&g_shared->state, 0, sizeof g_shared->state);
    g_shared->state.volume = -1;
    fm_end(g_shared);
    std::wstring dir = g_mods + L"\\FlamingoFM", exe = dir + L"\\flamingo-player.exe";
    std::wstring line = L"\"" + exe + L"\" --game " + std::to_wstring(GetCurrentProcessId()) + L" --key " + g_key + L" --service " + std::to_wstring(service);
    STARTUPINFOW si = {};
    si.cb = sizeof si;
    PROCESS_INFORMATION pi = {};
    if (!CreateProcessW(exe.c_str(), &line[0], nullptr, nullptr, FALSE, BELOW_NORMAL_PRIORITY_CLASS, nullptr, dir.c_str(), &si, &pi)) {
        say(("the player did not start, Windows error " + std::to_string(GetLastError())).c_str());
        return;
    }
    CloseHandle(pi.hThread);
    g_player = pi.hProcess;
    say("player started");
}

static LRESULT CALLBACK window_proc(HWND w, UINT m, WPARAM wp, LPARAM lp) {
    if (m == WM_MOUSEACTIVATE) return MA_NOACTIVATE;
    return DefWindowProcW(w, m, wp, lp);
}

static int card_hints() { return !g_pad_open ? KEYBOARD : pad::last ? PLAYSTATION : g_xpad_seen ? XBOX : KEYBOARD; }

static DWORD WINAPI window_thread(void *) {
    SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_BELOW_NORMAL);
    if (radio::want_logo) logo::prepare();
    SetThreadDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    wchar_t cls[80];
    swprintf(cls, 80, L"FlamingoFMPanel-%ls", g_key);
    WNDCLASSW wc = {};
    wc.lpfnWndProc = window_proc;
    wc.hInstance = g_self;
    wc.lpszClassName = cls;
    RegisterClassW(&wc);
    HWND window = nullptr;
    FmState *s = new FmState(), *spare = new FmState();
    {
        Painter paint;
        paint.open_key = g_open_name;
        // What the window shows now. The same again is not painted again.
        struct { int kind = 0, hints = 0; LONG seq = 0; float scale = 0; bool told = false, chosen = false, named = false; Ui ui; } drawn;
        POINT drawn_at = {};
        BYTE drawn_alpha = 0;
        LONG seq = -1;
        uint32_t carded = 0;
        bool early = false, after_ad = false; // the card came before the song; an ad came in between
        ULONGLONG card_from = 0, asked = 0, unseen = 0; // unseen: since when the open panel could not be drawn
        bool shown = false, first = true, menu_paused = false, menu_station = false; // menu_station: it was the station that was paused
        int menu_was = 0;
        const HANDLE waits[2] = {g_wake, g_state_event};
        // The player ended by itself: it, or the browser in it, crashed or was closed for memory. While it is needed
        // another one starts, each time after a longer wait if they don't last.
        bool lost = false;
        ULONGLONG again_at = 0;
        int short_lived = 0;
        auto ended = [] { return g_player && !player_running(); };
        auto needed = [] { return g_listening || g_open; };
        auto on_its_way = [] { const ULONGLONG t = g_play_asked; return t && GetTickCount64() - t < 10000; }; // a song that was asked for and may not play yet
        // Is there music, or will there be after the menu? If not, nobody looks at the menu.
        auto music = [&] { return g_listening || menu_paused || (g_shared->state.flags & F_PLAYING) || on_its_way(); };
        // The game's radio goes quiet in the map and the pause menu; so does this, on the station or started from the panel.
        auto look_for_menu = [&] {
            if (menu_paused && menu_station && !g_listening) menu_paused = false; // the station went off meanwhile
            if (!music()) { g_menu = false; menu_was = 0; return; }
            const int m = radio::menu();
            if (m && m == menu_was && (m == 2) != g_menu) { // seen twice
                g_menu = m == 2;
                if (g_menu) { // also a song that is only on its way: it would start in the menu
                    menu_paused = (g_shared->state.flags & F_PLAYING) || on_its_way();
                    menu_station = g_listening;
                    if (menu_paused) { say("the map or pause menu is open: the music waits"); command(CMD_PAUSE); }
                }
                else if (menu_paused) { say("the menu is closed: the music goes on"); menu_paused = false; command(CMD_RESUME); }
            }
            menu_was = m;
        };
        while (!g_stop) {
            if (ended()) {
                const ULONGLONG t = GetTickCount64();
                if (!lost) {
                    lost = true;
                    say("the player ended by itself");
                    short_lived = t - asked < 60000 ? std::min(short_lived + 1, 7) : 1;
                    again_at = t + (1500ull << short_lived); // 3 seconds, up to 3 minutes
                    g_play_asked = 0;
                    fm_begin(g_shared); // it can't say any more that nothing plays
                    g_shared->state.flags = 0;
                    fm_end(g_shared);
                }
                if (needed() && t >= again_at) g_want_player = true;
            }
            bool chosen;
            { std::lock_guard<std::mutex> l(g_lock); chosen = !choosing(g_ui); }
            if (chosen && g_want_player.exchange(false) && !player_running() && GetTickCount64() - asked > 3000) {
                asked = GetTickCount64();
                start_player();
                if (lost && g_listening) { if (g_menu) menu_paused = menu_station = true; else g_resume = true; }
                lost = false;
                seq = -1;
                carded = 0;
            }
            for (int i = 0; i < 50 && !fm_read(g_shared, *s, *spare, seq); i++) Sleep(1);
            Ui u;
            bool open;
            { std::lock_guard<std::mutex> l(g_lock); u = g_ui; open = g_open; }
            const ULONGLONG now = GetTickCount64();
            const bool wheel = !open && g_wheel == 2;
            const bool song = (s->flags & F_PLAYING) && s->dur > 0;
            if (early && song) { // an ad came first: once more, with the song itself
                early = false;
                if (s->flags & F_AD) { carded = 0; after_ad = true; }
            }
            if (s->track_gen != carded && s->title[0] && !(s->flags & F_AD) && (song || (!after_ad && (s->flags & F_COMING)))) {
                // As soon as its name is known, while it still loads. The card repaints when its cover comes.
                carded = s->track_gen;
                early = !song;
                after_ad = false;
                if (g_card && !open) card_from = now;
            }
            if (g_tune_card.exchange(false) && g_card && !open && !radio::native_text) card_from = now; // the game shows its own
            if (open || wheel) card_from = 0;
            if (card_from && now - card_from > 4300) card_from = 0;

            HWND game = open || wheel || card_from ? game_window() : nullptr;
            DWORD wait = INFINITE;
            if (game) {
                RECT r;
                POINT o = {0, 0};
                GetClientRect(game, &r);
                ClientToScreen(game, &o);
                const float scale = std::clamp(r.bottom / 1080.f, 0.6f, 3.f);
                BYTE alpha = 255;
                if (card_from) {
                    const ULONGLONG t = now - card_from;
                    alpha = (BYTE)(t < 200 ? 55 + t : t > 4000 ? (t < 4300 ? 255 - (t - 4000) * 255 / 300 : 0) : 255);
                }
                if (!window) window = CreateWindowExW(WS_EX_LAYERED | WS_EX_TRANSPARENT | WS_EX_NOACTIVATE | WS_EX_TOOLWINDOW | WS_EX_TOPMOST, cls, L"", WS_POPUP, 0, 0, 1, 1, nullptr, nullptr, g_self, nullptr);
                const int kind = open ? 1 : wheel ? 2 : 3, hints = card_hints();
                const bool told = panel_told(*s, now), named = radio::native_text;
                const bool same = shown && drawn.kind == kind && drawn.seq == seq && drawn.scale == scale && drawn.chosen == chosen &&
                    (open ? !(s->flags & F_PLAYING) && drawn.told == told && drawn.ui == u : drawn.hints == hints && drawn.named == named); // while a song plays the panel's clock moves
                const bool painted = same || (r.bottom > 0 && window && (open ? paint.panel(u, *s, scale, now) : wheel ? paint.wheel_line(*s, hints, named, scale, chosen) : paint.card(*s, hints, scale, chosen)));
                if (!same) drawn.kind = 0;
                if (painted) {
                    if (!same) { drawn.kind = kind; drawn.hints = hints; drawn.seq = seq; drawn.scale = scale; drawn.told = told; drawn.chosen = chosen; drawn.named = named; drawn.ui = u; }
                    const float pw = open ? PANEL_W : wheel ? LINE_W : CARD_W, ph = open ? PANEL_H : wheel ? LINE_H : CARD_H;
                    SIZE size = {(LONG)lroundf(pw * scale), (LONG)lroundf(ph * scale)};
                    POINT at = {o.x + r.right - size.cx - (LONG)(36 * scale), o.y + (open ? (r.bottom - size.cy) / 2 : (LONG)(48 * scale))};
                    if (wheel) at = {o.x + (r.right - size.cx) / 2, o.y + (LONG)(LINE_Y * scale)};
                    POINT from = {0, 0};
                    BLENDFUNCTION b = {AC_SRC_OVER, 0, alpha, AC_SRC_ALPHA};
                    if (!same || alpha != drawn_alpha || at.x != drawn_at.x || at.y != drawn_at.y) UpdateLayeredWindow(window, nullptr, &at, &size, paint.hdc(), &from, 0, &b, ULW_ALPHA);
                    drawn_at = at;
                    drawn_alpha = alpha;
                    if (!shown) { ShowWindow(window, SW_SHOWNOACTIVATE); shown = true; }
                    if (first) { first = false; say("window shown"); }
                }
                // Moving time needs a repaint a second; the card fades in and out in short steps.
                if (painted || !open) unseen = 0;
                else if (!unseen) unseen = now;
                else if (now - unseen > 2000) { unseen = 0; g_cannot_show = true; }
                wait = card_from ? (now - card_from < 200 || now - card_from >= 3980 ? 33 : (DWORD)(4000 - (now - card_from))) : (s->flags & F_PLAYING) ? 1000 : 500;
            } else {
                if (shown) { ShowWindow(window, SW_HIDE); shown = false; }
                if (open || wheel || card_from) wait = 250; // the game is behind another window
            }
            MSG m;
            while (PeekMessageW(&m, nullptr, 0, 0, PM_REMOVE)) DispatchMessageW(&m);
            const ULONGLONG until = wait == INFINITE ? ~0ull : GetTickCount64() + wait;
            for (;;) { // while there is music, a glance at the menu ten times a second
                look_for_menu();
                const ULONGLONG t = GetTickCount64();
                if (t >= until) break;
                if (ended() && (!lost || (needed() && t >= again_at))) break;
                const DWORD left = until == ~0ull ? INFINITE : (DWORD)(until - t);
                if (MsgWaitForMultipleObjects(2, waits, FALSE, music() ? std::min(left, (DWORD)100) : left, QS_ALLINPUT) != WAIT_TIMEOUT) break;
            }
        }
    }
    if (window) DestroyWindow(window);
    UnregisterClassW(cls, g_self);
    delete s;
    delete spare;
    return 0;
}

// ---- start and stop ----

static HANDLE g_only; // held by the one copy that runs

// VISE loads what is in mods too, from a copy of its own, so ViceHook's and VISE's would both run: two panels, two players.
static bool only_one() {
    wchar_t name[64];
    swprintf(name, 64, L"Local\\FlamingoFM-only-%lu", GetCurrentProcessId());
    g_only = CreateMutexW(nullptr, FALSE, name);
    return g_only && GetLastError() != ERROR_ALREADY_EXISTS;
}
static void let_another() { if (g_only) CloseHandle(g_only); g_only = nullptr; }

static void stop() { // ViceHook calls this before it unloads the plugin
    let_another();
    // First every way in: keys, controller, radio.
    hook.keyboardHandlerUnregister(on_key);
    const bool closed = !g_pad_open || pad::stop();
    station::stop();
    g_stop = true;
    SetEvent(g_wake);
    // An event of its own, so that it gets through whatever else is waiting.
    if (g_quit_event) SetEvent(g_quit_event);
    // A thread that has not ended still uses all of the below, so then all of it stays.
    if (g_thread && WaitForSingleObject(g_thread, 5000) != WAIT_OBJECT_0) { quiet::stay(); say("the window's thread did not end, so the plugin stays in memory"); return; }
    if (g_thread) CloseHandle(g_thread);
    if (g_player) {
        if (WaitForSingleObject(g_player, 3000) != WAIT_OBJECT_0) { say("the player did not end by itself"); TerminateProcess(g_player, 1); }
        CloseHandle(g_player);
    }
    if (!closed) quiet::stay();
    else if (!quiet::leave()) say("the game is still using the plugin, so it stays in memory");
    if (g_shared) UnmapViewOfFile(g_shared);
    for (HANDLE h : {g_map, g_command_event, g_state_event, g_quit_event, g_wake}) if (h) CloseHandle(h);
}

static int key_from(const wchar_t *s) {
    if ((s[0] == L'F' || s[0] == L'f') && s[1]) { int n = _wtoi(s + 1); if (n >= 1 && n <= 24) return VK_F1 + n - 1; }
    if (!wcsncmp(s, L"0x", 2)) { int n = (int)wcstol(s, nullptr, 16); if (n > 0 && n < 255) return n; }
    if (s[0] && !s[1] && iswalnum(s[0]) && s[0] < 128) return towupper(s[0]);
    return VK_F3;
}

static std::wstring name_of_key(int vk) {
    if (vk >= VK_F1 && vk <= VK_F24) return L"F" + std::to_wstring(vk - VK_F1 + 1);
    if (vk < 128 && iswalnum((wchar_t)vk)) return std::wstring(1, (wchar_t)vk);
    wchar_t s[32] = {};
    const UINT scan = MapVirtualKeyW(vk, MAPVK_VK_TO_VSC_EX);
    if (scan && GetKeyNameTextW((LONG)((scan & 0xFF) << 16 | ((scan & 0xFF00) || (vk >= VK_PRIOR && vk <= VK_DELETE) ? 1 << 24 : 0)), s, 32)) return s;
    swprintf(s, 32, L"0x%02X", vk);
    return s;
}

static bool set_up() {
    HMODULE h = GetModuleHandleW(L"ViceHook.dll");
    if (!h) return false;
#define FIND(name) if (!(hook.name = (decltype(hook.name))(void *)GetProcAddress(h, #name))) return false
    // There are two lines of ViceHook: ViceMenu's, and the public one that Kerosene brings. Two functions have other names there.
    if (!(hook.scriptSetUnloadCallback = (decltype(hook.scriptSetUnloadCallback))(void *)GetProcAddress(h, "scriptSetUnloadCallback")) &&
        !(hook.scriptSetUnloadCallback = (decltype(hook.scriptSetUnloadCallback))(void *)GetProcAddress(h, "unloadHandlerRegister"))) return false;
    if (!(hook.keyDownRaw = (decltype(hook.keyDownRaw))(void *)GetProcAddress(h, "keyDownRaw"))) {
        if (!(key_is_down = (decltype(key_is_down))(void *)GetProcAddress(h, "keyIsDown"))) return false;
        hook.keyDownRaw = [](int vk) { return key_is_down(vk) != FALSE; };
    }
    FIND(logLine); FIND(scriptRegister); FIND(scriptWait); FIND(keyboardHandlerRegister);
    FIND(keyboardHandlerUnregister); FIND(blockGameInput); FIND(blockGameKey);
#undef FIND
#define FIND(name) radio::api.name = (decltype(radio::api.name))(void *)GetProcAddress(h, #name); if (!radio::api.name) g_radio = false
    FIND(getGameVersion); FIND(getGameBase); FIND(nativeExists); FIND(nativeInit); FIND(nativePush64); FIND(nativeCall);
#undef FIND
    if (!only_one()) { say("already running, so this second copy stays off"); return false; }
    radio::api.say = say;
    wchar_t path[MAX_PATH];
    DWORD n = GetModuleFileNameW(h, path, MAX_PATH);
    if (!n || n >= MAX_PATH) return false;
    g_mods = path;
    g_mods.resize(g_mods.rfind(L'\\'));
    const std::wstring &ini = g_ini = g_mods + L"\\FlamingoFM.ini";
    wchar_t v[32];
    auto on = [&](const wchar_t *key, const wchar_t *normal) { GetPrivateProfileStringW(L"FlamingoFM", key, normal, v, 32, ini.c_str()); return !_wcsicmp(v, L"on"); };
    if (!on(L"enabled", L"on")) { say("enabled = off"); return false; }
    g_pad_open = on(L"controller", L"on");
    g_card = on(L"song_card", L"on");
    if (!on(L"radio", L"on")) g_radio = false;
    radio::want_logo = on(L"station_logo", L"on");
    g_start_early = on(L"start_with_game", L"off");
    GetPrivateProfileStringW(L"FlamingoFM", L"open_key", L"F3", v, 32, ini.c_str());
    g_open_key = key_from(v);
    g_open_name = name_of_key(g_open_key);
    GetPrivateProfileStringW(L"FlamingoFM", L"service", L"", v, 32, ini.c_str());
    for (int i = 0; i < SERVICES; i++) if (!_wcsicmp(v, SERVICE_NAMES[i])) g_ui.service = g_ui.choice = i;

    swprintf(g_key, 48, L"%lu-%llx", GetCurrentProcessId(), (unsigned long long)GetTickCount64());
    wchar_t name[96];
    fm_name(name, 96, g_key, L"memory");
    g_map = CreateFileMappingW(INVALID_HANDLE_VALUE, nullptr, PAGE_READWRITE, 0, sizeof(FmShared), name);
    g_shared = g_map ? (FmShared *)MapViewOfFile(g_map, FILE_MAP_ALL_ACCESS, 0, 0, sizeof(FmShared)) : nullptr;
    fm_name(name, 96, g_key, L"command");
    g_command_event = CreateEventW(nullptr, FALSE, FALSE, name);
    fm_name(name, 96, g_key, L"state");
    g_state_event = CreateEventW(nullptr, FALSE, FALSE, name);
    fm_name(name, 96, g_key, L"quit");
    g_quit_event = CreateEventW(nullptr, TRUE, FALSE, name);
    g_wake = CreateEventW(nullptr, FALSE, FALSE, nullptr);
    if (!g_shared || !g_quit_event || !g_command_event || !g_state_event || !g_wake) return false;
    g_shared->magic = FM_MAGIC;
    g_shared->version = FM_VERSION;
    g_shared->state.volume = g_seen.volume = -1;
    g_want_player = g_start_early;
    return true;
}

BOOL WINAPI DllMain(HINSTANCE self, DWORD reason, void *) {
    if (reason != DLL_PROCESS_ATTACH) return TRUE;
    g_self = self;
    DisableThreadLibraryCalls(self);
    if (!set_up()) { let_another(); return TRUE; }
    g_thread = CreateThread(nullptr, 0, window_thread, nullptr, 0, nullptr);
    hook.scriptSetUnloadCallback(self, stop);
    hook.keyboardHandlerRegister(on_key);
    hook.scriptRegister(self, script);
    return TRUE;
}
