// SPDX-License-Identifier: GPL-3.0-or-later
// What makes the station look like one of the game's own: its name, its logo
// and the playing song, all shown by the game's radio wheel itself.
//
// The method and the addresses come from GTA-VI-Spotify-Radio by c4k3ss and
// contributors (github.com/c4k3ss/GTA-VI-Spotify-Radio, MIT, Copyright (c) 2026
// c4k3ss; see THIRD-PARTY.txt), written again here in C++.
//
// Six of the game's functions get a jump to ours, in memory. Each jump goes by
// way of a page that stays until the game closes, and that page only names where
// to go next. So when this plugin is unloaded the page points back at the game's
// own code, and a new copy of the plugin can point it at itself.
#pragma once
#include "quiet.h"
#include <windows.h>
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <initializer_list>
#include "logo.h"

namespace station {
static const uint32_t OURS = 0x23DB6166, NAME = 0xA6FA87DD; // the game's hash of "flamingo_fm" and "..._name"
static const uint32_t TITLES = 0x5B1D1E40, ARTISTS = 0x5B1D1F40, TURNS = 8; // text keys: a new one for each song
static const uint32_t MODEL = 0xA7E557A1; // VCRR: a station whose name and row are there from the start
static const uint32_t NO_TEXT = 0xA4CB4487;
static const uint64_t LOGO = 0xB7C41E0D9A5264F2; // a picture key that no pack of the game has
static const size_t SIDE = logo::SIDE, PIXELS = SIDE * SIDE * 4;

struct Row { uint32_t key, text; uint64_t picture; uint32_t a, b; };
struct Text { uintptr_t table; const char *text; };
enum { ROWS, TEXT, TITLE, ARTIST, PICTURE, LOADED, HOOKS };

// Everything the game may hold on to. Never freed; a later copy of the plugin finds it again.
struct Kept {
    uint32_t size;
    uintptr_t station;
    uint8_t *code; // the page of jumps
    bool hooked[HOOKS];
    Row row;
    uint32_t model_name;
    volatile uint32_t turn, has_song;
    Text name, title[TURNS], artist[TURNS];
    char name_text[32];
    char titles[TURNS][400], artists[TURNS][400];
    uint64_t entry;           // what the game's picture list would hold for our logo
    uintptr_t slot, texture;
    volatile uint32_t picture; // 0 not yet, 1 shown, 2 given up
};
static Kept *kept;
static uintptr_t base;
static void (*say)(const char *);

template <class T> static T &at(uintptr_t a) { return *(T *)a; }
static bool get(uintptr_t from, void *to, size_t n) {
    SIZE_T got = 0;
    return from && ReadProcessMemory(GetCurrentProcess(), (const void *)from, to, n, &got) && got == n;
}
template <class T> static T get(uintptr_t from) { T v{}; get(from, &v, sizeof v); return v; }

static bool open_kept() {
    if (kept) return true;
    static const wchar_t name[] = L"FLAMINGO_FM_KEPT";
    wchar_t s[32];
    const DWORD n = GetEnvironmentVariableW(name, s, 32);
    if (n && n < 32) {
        Kept *k = (Kept *)(uintptr_t)wcstoull(s, nullptr, 16);
        if (get<uint32_t>((uintptr_t)k) == sizeof(Kept)) { kept = k; return true; }
    }
    Kept *k = (Kept *)VirtualAlloc(nullptr, sizeof(Kept), MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
    if (!k) return false;
    k->size = sizeof(Kept);
    swprintf(s, 32, L"%llx", (unsigned long long)(uintptr_t)k);
    SetEnvironmentVariableW(name, s);
    kept = k;
    return true;
}

// ---- jumps ----

static void *&target(int i) { return ((void **)kept->code)[i]; }
static void *original(int i) { return kept->code + 0x100 + i * 0x80; }
template <class F> static F call_original(int i) { return (F)original(i); }

static uint8_t *page_near(uintptr_t image) { // within reach of a 5-byte jump: after the image, or else before it
    const uintptr_t reach = 0x70000000, low = image > reach + 0x10000 ? image - reach : 0x10000;
    MEMORY_BASIC_INFORMATION m;
    for (uintptr_t from : {image, low})
        for (uintptr_t a = from; a < from + reach && VirtualQuery((void *)a, &m, sizeof m); a = (uintptr_t)m.BaseAddress + m.RegionSize) {
            if (m.State != MEM_FREE || m.RegionSize < 0x20000) continue;
            void *p = VirtualAlloc((void *)((a + 0xFFFF) & ~(uintptr_t)0xFFFF), 0x1000, MEM_COMMIT | MEM_RESERVE, PAGE_EXECUTE_READWRITE);
            if (p) return (uint8_t *)p;
        }
    return nullptr;
}

static bool replace5(uintptr_t site, const uint8_t *now, const uint8_t *with) { // in one go: other threads run this code
    DWORD old;
    if ((site & 7) > 3 || !VirtualProtect((void *)site, 5, PAGE_EXECUTE_READWRITE, &old)) return false;
    volatile LONG64 *word = (volatile LONG64 *)(site & ~(uintptr_t)7);
    bool done = false;
    for (int i = 0; i < 100 && !done; i++) {
        const LONG64 was = *word;
        LONG64 is = was;
        uint8_t *b = (uint8_t *)&is + (site & 7);
        if (memcmp(b, now, 5)) break;
        memcpy(b, with, 5);
        done = InterlockedCompareExchange64(word, is, was) == was;
    }
    VirtualProtect((void *)site, 5, old, &old);
    FlushInstructionCache(GetCurrentProcess(), (void *)site, 5);
    return done;
}

// starts: the function's first whole instructions. all: the function is short, so all of it is copied.
static bool hook(int i, uint32_t offset, const char *starts, size_t n, bool all, bool wants_caller, void *ours) {
    const uintptr_t site = base + offset;
    if (kept->hooked[i]) { InterlockedExchangePointer(&target(i), ours); return true; }
    if (!kept->code && !(kept->code = page_near(base))) return false;
    uint8_t now[64], *o = (uint8_t *)original(i);
    if (!get(site, now, sizeof now)) return false;
    size_t w = 0;
    auto put = [&](const void *p, size_t k) { memcpy(o + w, p, k); w += k; };
    auto far_jump = [&](uint64_t to) { put("\xff\x25\0\0\0\0", 6); put(&to, 8); };
    int32_t rel;
    memcpy(&rel, now + 1, 4);
    if (!memcmp(now, starts, n)) {
        put(now, n);
        if (!all) far_jump(site + n);
    } else if (all) return false;
    // Another mod was here first (VISE does this): go on to where it goes.
    else if (now[0] == 0xE9) far_jump(site + 5 + rel);
    else if (now[0] == 0xFF && now[1] == 0x25) { // jmp [slot]: read the slot each time, it may change
        memcpy(&rel, now + 2, 4);
        const uint64_t slot = site + 6 + rel;
        put("\x48\xb8", 2); put(&slot, 8); put("\xff\x20", 2);
    } else if (now[0] == 0x48 && now[1] == 0xB8 && now[10] == 0xFF && now[11] == 0xE0) put(now, 12);
    else if (now[0] == 0x49 && now[1] == 0xBB && now[10] == 0x41 && now[11] == 0xFF && now[12] == 0xE3) put(now, 13);
    else return false;

    uint8_t *entry = o + 0x50;
    int32_t to_slot;
    w = 0x50;
    if (wants_caller) put("\x4c\x8b\x04\x24", 4); // mov r8, [rsp]
    to_slot = (int32_t)((uint8_t *)&target(i) - (o + w + 6));
    put("\xff\x25", 2); put(&to_slot, 4);
    target(i) = ours;
    uint8_t jump[5] = {0xE9};
    rel = (int32_t)((intptr_t)entry - (intptr_t)(site + 5));
    memcpy(jump + 1, &rel, 4);
    return kept->hooked[i] = replace5(site, now, jump);
}

// The plugin goes away: from here on every call goes to the game's own code. quiet.h waits for those under way.
// find_row, find_picture and is_loaded end in a jump to the game, not a call, so they don't have to be counted.
static void stop() {
    if (!kept || !kept->code) return;
    for (int i = 0; i < HOOKS; i++) if (kept->hooked[i]) InterlockedExchangePointer(&target(i), original(i));
}

// ---- name and song: the game's own text ----

// Is this radio, or else the player's, on our station? Read as the game's own song text does.
static bool tuned(uintptr_t who) {
    const uintptr_t body = ((uintptr_t(*)(uintptr_t))(base + 0x350170))(who);
    const uintptr_t receiver = body ? ((uintptr_t(*)(uintptr_t))(base + 0x1BE5130))(body) : 0;
    if (receiver && kept->station && at<uintptr_t>(receiver + 0x1C0) == kept->station) return true;
    const uintptr_t r = at<uintptr_t>(base + 0xAB5CDF8);
    if (!r || !kept->station) return false;
    const uintptr_t vehicle = at<uintptr_t>(r + 0xF90);
    const uintptr_t emitter = vehicle ? ((uintptr_t(*)(uintptr_t, uint32_t, uint32_t))(base + 0x643E10))(vehicle, 1, 0) : 0;
    return at<uintptr_t>(emitter ? emitter + 0x1C0 : r + 0xF60) == kept->station;
}
static uint32_t title_key(uintptr_t who) {
    const quiet::Inside counted;
    const uint32_t k = call_original<uint32_t (*)(uintptr_t)>(TITLE)(who);
    return !tuned(who) ? k : kept->has_song ? TITLES + kept->turn : 0;
}
static uint32_t artist_key(uintptr_t who) {
    const quiet::Inside counted;
    const uint32_t k = call_original<uint32_t (*)(uintptr_t)>(ARTIST)(who);
    return !tuned(who) ? k : kept->has_song ? ARTISTS + kept->turn : 0;
}

typedef uintptr_t (*Find)(uint64_t *, uint32_t, uintptr_t, uint64_t *);
static uintptr_t find_text(uint64_t *where, uint32_t key, uintptr_t flag, uint64_t *block) {
    const Find game = call_original<Find>(TEXT);
    if (key - TITLES < TURNS) return (uintptr_t)&kept->title[key - TITLES];
    if (key - ARTISTS < TURNS) return (uintptr_t)&kept->artist[key - ARTISTS];
    if (key != NAME) return game(where, key, flag, block); // a jump as well
    const quiet::Inside counted;
    // The wheel shows a name only while the text block it came from is loaded, and ours is in none.
    // So it gets the block of a name the game does have.
    if (block && kept->model_name && !game(where, kept->model_name, flag, block)) {
        uint64_t any = 0;
        game(&any, kept->model_name, flag, block);
    }
    return (uintptr_t)&kept->name;
}

static void find_row(const Row *rows, uint16_t n, uint32_t key, Row *to) {
    if (key != OURS) { call_original<void (*)(const Row *, uint16_t, uint32_t, Row *)>(ROWS)(rows, n, key, to); return; }
    memcpy(to, &kept->row, 0x14); // the game copies this much too
}

static void copy(char *to, size_t room, const wchar_t *from) { // UTF-8, cut at a whole letter
    int n = (int)wcslen(from), w = 0;
    while (n > 0 && !(w = WideCharToMultiByte(CP_UTF8, 0, from, n, to, (int)room - 1, nullptr, nullptr))) {
        n--;
        if (n && (from[n] & 0xFC00) == 0xDC00) n--;
    }
    to[n > 0 ? w : 0] = 0;
}
// Script thread. Texts still on screen stay as they are: each song takes the next place.
static void set_song(const wchar_t *title, const wchar_t *artist) {
    if (!kept) return;
    if (!title) { kept->has_song = 0; return; }
    const uint32_t t = (kept->turn + 1) % TURNS;
    copy(kept->titles[t], sizeof kept->titles[t], title);
    copy(kept->artists[t], sizeof kept->artists[t], artist);
    MemoryBarrier();
    kept->turn = t;
    kept->has_song = 1;
}

static void refresh(uintptr_t radio) { at<uint32_t>(radio + 0x978) = 0x00010001; } // the wheel reads its rows again

// 1 done, 0 not yet, -1 never
static int show_text(uintptr_t radio) {
    const uintptr_t rows = get<uintptr_t>(radio + 8);
    const uint16_t n = get<uint16_t>(radio + 0x10);
    Row model = {};
    for (int i = 0; rows && i < n && model.key != MODEL; i++) model = get<Row>(rows + i * sizeof(Row));
    if (model.key != MODEL) return 0;
    uint8_t scan[57];
    uint64_t sum = 0xCBF29CE484222325;
    if (!kept->hooked[ROWS]) {
        if (!get(base + 0x2462970, scan, sizeof scan)) return -1;
        for (uint8_t b : scan) sum = (sum ^ b) * 0x100000001B3;
        if (sum != 0xD9AB89DADC1CAFFC) { say("radio: no name on the wheel, the game's code differs"); return -1; }
        if (get<uintptr_t>(base + 0x6501A20) != base + 0x3756740) { say("radio: no name on the wheel, the game's text differs"); return -1; }
        kept->row = {OURS, NAME, LOGO, model.a, model.b};
        kept->model_name = model.text;
        const uintptr_t table = base + 0x6501A20;
        strcpy(kept->name_text, "Flamingo FM");
        kept->name = {table, kept->name_text};
        for (uint32_t i = 0; i < TURNS; i++) { kept->title[i] = {table, kept->titles[i]}; kept->artist[i] = {table, kept->artists[i]}; }
    }
    // The text first: our keys must be known before anything hands them out.
    if (!hook(TEXT, 0x37580D0, "\x41\x57\x41\x56\x41\x55", 6, false, false, (void *)find_text) ||
        !hook(ROWS, 0x2462970, (const char *)scan, sizeof scan, true, false, (void *)find_row)) { say("radio: no name on the wheel, the game's code can't be reached"); return -1; }
    const bool songs = hook(TITLE, 0x4C0BBD0, "\x56\x48\x83\xec\x50", 5, false, false, (void *)title_key) &&
                       hook(ARTIST, 0x4C0BD00, "\x56\x48\x83\xec\x50", 5, false, false, (void *)artist_key);
    refresh(radio);
    say(songs ? "radio: the wheel shows our name and songs" : "radio: the wheel shows our name, but not the songs");
    return songs ? 1 : -1;
}

// ---- logo ----

// The game looks pictures up all the time, so these two do one comparison and go on.
static uint64_t find_picture(uint64_t key, uint64_t b, uintptr_t caller) {
    if (key == LOGO && kept->picture == 1 && (caller == base + 0x15BE97C || caller == base + 0x4037A2D)) return (uint64_t)&kept->entry; // only the wheel's two
    return call_original<uint64_t (*)(uint64_t, uint64_t)>(PICTURE)(key, b);
}
static uint64_t is_loaded(uint64_t *what, uint64_t b, uintptr_t caller) {
    if (kept->picture == 1 && (caller == base + 0x13B88DC || caller == base + 0x22CAD08 || caller == base + 0x15BE7A6) && what[1] == LOGO) return 1;
    return call_original<uint64_t (*)(uint64_t *, uint64_t)>(LOADED)(what, b);
}

static bool game_logos_loaded(uintptr_t radio) {
    const uintptr_t rows = get<uintptr_t>(radio + 8), slots = get<uintptr_t>(base + 0x9C3E108);
    const uint16_t n = get<uint16_t>(radio + 0x10);
    if (!rows || !slots) return false;
    for (int i = 0; i < n && i < 64; i++) {
        const Row row = get<Row>(rows + i * sizeof(Row));
        if (!row.picture || row.picture == LOGO) continue;
        const uint64_t e = call_original<uint64_t (*)(uint64_t, uint64_t)>(PICTURE)(row.picture, 0);
        const uint16_t slot = get<uint16_t>(e ? e + 6 : 0);
        if (!slot) continue;
        struct { uintptr_t texture; uint16_t refs, next; uint8_t in[4]; } s = {};
        if (get(slots + slot * 16, &s, sizeof s) && s.texture && s.in[0] && s.in[2]) return true;
    }
    return false;
}

static uintptr_t thread_data() {
    uintptr_t v;
    __asm__("movq %%gs:0x58, %0" : "=r"(v));
    return v;
}

static const char *make_logo() { // nullptr, or what went wrong
    // This thread's block of the game's thread data, made if it isn't there yet.
    const uint32_t index = get<uint32_t>(base + 0x6E08B2C);
    const uintptr_t block = get<uintptr_t>(thread_data() + 8 * (uintptr_t)index);
    if (!block || !get<uint8_t>(block + 8)) ((void (*)())(base + 0x55DB994))();

    // Rows of plain RGBA. Every buffer the game gets has room to spare: it writes past what it needs.
    alignas(16) uint8_t desc[256] = {0, 1, 0, 1, 1, 0, 1, 0x1C, 0, 0, 1, 0, 0x40}, place[256] = {}, clear[256] = {};
    alignas(16) uint32_t d3d[64] = {};
    ((uint64_t(*)(void *, void *, uint64_t, uint64_t))(base + 0xC4B010))(d3d, desc, 8, 1);
    if (d3d[11] != 0x100) return "the picture format differs";
    const uint16_t *size = (const uint16_t *)(base + 0x9C3E1D0 + 0x10 * 0x38 + 8);
    if (get<uint16_t>((uintptr_t)size) != SIDE || get<uint16_t>((uintptr_t)(size + 1)) != SIDE) return "the size differs";
    const uint32_t slots = get<uint32_t>(base + 0x92A7F4C), used = get<uint32_t>(base + 0x9C3E118);
    if (used > slots || slots - used < 256) return "no room for a picture"; // the game stops if it runs out
    uint8_t *px = (uint8_t *)VirtualAlloc(nullptr, PIXELS, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
    if (!px) return "no memory";
    memcpy(px, logo::wheel, PIXELS);
    const uint64_t where[2] = {(uint64_t)px, PIXELS};
    memcpy(place + 0x10, where, 16);
    typedef uintptr_t (*Create)(uint64_t, void *, uint64_t, uint64_t, void *, uint64_t, uint64_t, void *, uint64_t, uint64_t);
    const uintptr_t t = ((Create)(base + 0x5204E60))(LOGO, desc, 1, 2, place, 8, 0, clear, 0, 0);
    const uintptr_t view = get<uintptr_t>(t ? t + 0x28 : 0);
    if (!view || !get<uintptr_t>(view + 0x18)) return "the picture wasn't made";
    kept->entry = 0x10; // the kind of picture the station logos are
    ((void (*)(uint64_t *))(base + 0x55CC180))(&kept->entry); // the game's own way to take a slot: its number goes into the entry
    const uint16_t slot = (uint16_t)(kept->entry >> 48);
    if (!slot) return "no slot";
    const uintptr_t s = get<uintptr_t>(base + 0x9C3E108) + slot * 16;
    at<uintptr_t>(s) = t;
    at<uint32_t>(s + 8) = 1; // held once, by us, for good
    at<uint32_t>(s + 12) = 0x00010101; // all of it is in memory
    kept->texture = t;
    kept->slot = s;
    MemoryBarrier();
    return nullptr;
}

// Script thread, now and then: makes the logo once the game's own are there, then sees that it stays.
static void show_logo(uintptr_t radio) {
    if (kept->picture == 2) return;
    auto give_up = [&](const char *why) {
        kept->picture = 2;
        char s[96];
        snprintf(s, sizeof s, "radio: no logo, %s", why);
        say(s);
        refresh(radio);
    };
    static bool in;
    if (!in) {
        if (!kept->hooked[PICTURE] && ((uint64_t(*)(uint64_t, uint64_t))(base + 0x4F66960))(LOGO, 0)) return give_up("its key is taken");
        if (!hook(PICTURE, 0x4F66960, "\x56\x48\x83\xec\x20", 5, false, true, (void *)find_picture) ||
            !hook(LOADED, 0x13B8A20, "\x41\x57\x41\x56\x41\x55", 6, false, true, (void *)is_loaded)) return give_up("the game's code can't be reached");
        in = true;
    }
    if (kept->picture == 1) {
        if (get<uintptr_t>(kept->slot) != kept->texture || get<uint32_t>(kept->slot + 8) != 1) give_up("its slot was taken back");
        return;
    }
    if (!logo::painted || !game_logos_loaded(radio)) return;
    if (const char *why = make_logo()) return give_up(why);
    kept->picture = 1;
    refresh(radio);
    say("radio: the wheel shows our logo");
}
}
