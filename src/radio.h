// SPDX-License-Identifier: GPL-3.0-or-later
// Flamingo FM as a station on the game's own radio, in cars and on the
// character's headphones. Adapted from LARP-SpotifyRadio by Alex Guale Munoz
// and contributors (github.com/alexguale0508/LARP-SpotifyRadio).
//
// The game builds one more station, a silent one, and it goes on the end of the
// radio wheel while the game runs. The game's own stations, files and saves stay
// as they are. station.h gives it its name, songs and logo. Every address is
// checked against the game's code first; if one differs, this part stays off.
#pragma once
#include <windows.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <atomic>
#include "station.h"

namespace radio {
static struct {
    uint32_t (*getGameVersion)();
    void *(*getGameBase)();
    BOOL (*nativeExists)(uint64_t);
    void (*nativeInit)(uint64_t);
    void (*nativePush64)(uint64_t);
    uint64_t *(*nativeCall)();
    void (*say)(const char *);
} api;

struct Now {
    bool tuned = false;     // the player's radio is on our station, on or not
    bool listening = false; // and it can be heard: a car's radio or the headphones
    bool other = false;     // one of the game's own stations can be heard
    bool wheel = false;     // the radio wheel is open
    bool speech = false;    // someone is talking
};

static const uint32_t BUILD = 1794606036, TEMPLATE = 0xC774FDE1;
static const uint32_t MOST = 256, NO_STATION = 255, CATEGORY = 0x3C;
static const size_t RECORD = 80;
static const uint64_t N_INDEX = 0x3F95236C1750883B, N_RETUNING = 0xB5DEB19A5EAE58C6,
    N_PLAYER = 0x6471F11FF69D8A77, N_SEATED = 0x124601077D955A79, N_VEHICLE = 0xE5D157829F6B52FE, N_HAS_RADIO = 0x0045375EEF69681D, N_SPEECH = 0x0FE6A1905D353621;

static uintptr_t base;
static bool usable, installed;
static std::atomic<bool> native_text{false}; // the wheel itself shows our name and songs

static bool read(uintptr_t at, void *to, size_t n) {
    SIZE_T got = 0;
    return at && ReadProcessMemory(GetCurrentProcess(), (const void *)at, to, n, &got) && got == n;
}
template <class T> static bool read(uintptr_t at, T &to) { return read(at, &to, sizeof to); }

struct Check { uint32_t at; const char *code; size_t n; };
#define CODE(at, s) {at, s, sizeof(s) - 1}
static const Check checks[] = {
    CODE(0x4C08390, "\x48\x8b\x05\x61\x4a\xf5\x05\x8b\x80\x64\x09\x00\x00\xc3"),
    CODE(0x5335960, "\x39\x91\x40\x08\x00\x00\x76\x08\x89\xd0\x48\x8b\x44\xc1\x40\xc3\x31\xc0\xc3"),
    CODE(0x4F97130, "\xba\x10\x00\x00\x00\xe9\x36\x50\xe0\xff"),
    CODE(0x1984410, "\x41\x56\x56\x57\x53\x48\x83\xec\x38\xc5\xf8\x29\x74\x24\x20\x48\x89\xd7\x48\x89\xce\xe8"),
    CODE(0x242ECB0, "\x41\x57\x41\x56\x41\x54\x56\x57\x55\x53\x48\x81\xec\x80\x00\x00\x00\xc5\xf9\x7f\x7c\x24\x70\xc5"),
    CODE(0x19843C9, "\x48\x63\x87\x40\x08\x00\x00\x8d\x48\x01\x89\x8f\x40\x08\x00\x00\x4c\x89\x64\xc7\x40"),
    CODE(0x4B40, "\x41\x57\x41\x56\x56\x57\x55\x53\x48\x83\xec\x28\x8b\x69\x1c\x48"),
    CODE(0x4D9DAB0, "\x48\x8b\x01\xff\x49\x10\x75\x2a\x49\xb8\x00\x00\x00\x00\xff\xff"),
    CODE(0x4C083B0, "\x48\x83\xec\x28\x48\x8b\x05\x3d\x4a\xf5\x05"),
    CODE(0x4C083CD, "\x48\x85\xc0\x74\x08\x8a\x80\xd7\x03\x00\x00"),
    CODE(0x350170, "\x56\x48\x83\xec\x20\xe8\x56\x71\x0e\x00"),
    CODE(0x1BE5130, "\x0f\xb6\x41\x30\x49\x89\xc8\x83\xf8\x02\x75\x08"),
    CODE(0x51235F0, "\x56\x57\x48\x83\xec\x28\x48\x85\xc9\x74\x3f"),
    CODE(0x5123651, "\x8b\x80\x00\x02\x00\x00\x85\xc0\x0f\x45\xf8"),
    // which station a radio is on
    CODE(0x643E10, "\x48\x83\xec\x28\x48\x85\xc9\x75\x07\x31\xc0\x48\x83\xc4\x28\xc3\xf6\xc2\x01"),
    CODE(0x4C0BC3A, "\x48\x8b\x88\xc0\x01\x00\x00"),
    CODE(0x55CC180, "\x48\x8b\x05\x31\x20\x67\x04\x49\xb8\x00\x00\x00\x00\xff\xff\xff\xff"),
    // the radio wheel
    CODE(0x12AC20, "\x48\x8b\x05\xb1\xff\x86\x09\x0f\xb7\x50\x28\x41\xb8\x9c\x0e\x79\x2c\x48\x8b\x48\x20\xe9\x76\xdb\xfb\xff"),
    CODE(0xE87B0, "\x56\x66\x85\xd2\x74\x57\x0f\xb7\xd2"),
    CODE(0x5229600, "\x80\xf9\x02\x0f\x94\xc0\xc3"),
    // the map and the pause menu
    CODE(0x6E640, "\x56\x66\x85\xd2\x74\x57\x0f\xb7\xd2"),
    CODE(0x4EC8B50, "\x48\x8b\x05\x81\x20\xad\x04\xc3"),
    CODE(0x4DF8430, "\x48\x8d\x41\x18\xc3"),
    CODE(0x119A790, "\x0f\xb7\x50\x28\x48\x8b\x48\x20\x41\xb8\x88\xb4\x46\x86"),
    CODE(0x119A7B6, "\x0f\xb7\x50\x28\x48\x8b\x48\x20\x41\xb8\xd2\x6a\xc4\x01"),
};
#undef CODE

static bool start() {
    base = (uintptr_t)api.getGameBase();
    if (!base || api.getGameVersion() != BUILD) { api.say("radio: off, this is another game version"); return false; }
    for (const Check &c : checks) {
        char now[40];
        if (!read(base + c.at, now, c.n)) now[0] = 0;
        // LARP puts its own faster copy of the game's lock there. We only call it, so that is fine.
        const bool same = !memcmp(now, c.code, c.n) || (c.at == 0x4B40 && ((uint8_t)now[0] == 0xE9 || !memcmp(now, "\xff\x25", 2)));
        if (!same) {
            char s[96];
            snprintf(s, sizeof s, "radio: off, the game's code differs at 0x%X", c.at);
            api.say(s);
            return false;
        }
    }
    for (uint64_t id : {N_INDEX, N_RETUNING, N_PLAYER, N_SEATED, N_VEHICLE, N_HAS_RADIO})
        if (!api.nativeExists(id)) { api.say("radio: off, a script call is missing"); return false; }
    station::base = base;
    station::say = api.say;
    return usable = true;
}

struct Entity { uint64_t a, b; };
template <class R, class... A> static R call(uint64_t id, A... args) {
    api.nativeInit(id);
    (api.nativePush64(args), ...);
    R r;
    memcpy(&r, api.nativeCall(), sizeof r);
    return r;
}
static bool yes(uint32_t v) { return v & 0xFF; }

struct GameLock { // the one the game's own radio calls take
    GameLock() { ((void (*)(void *))(base + 0x4B40))((void *)(base + 0xAAD44E0)); }
    ~GameLock() { ((void (*)(void *))(base + 0x4D9DAB0))((void *)(base + 0xAAD44E0)); }
};

struct Header { uint32_t flags, key, order; };
static bool header(uintptr_t station, uintptr_t &record, Header &h) {
    uint8_t kind = 0;
    return read(station + 0x360, record) && read(record, kind) && kind == 0x10 && read(record + 1, h.flags) && read(record + 8, h.key) && read(record + 12, h.order);
}

static uint32_t place; // where ours is in the game's list

static bool find_ours(uintptr_t manager) {
    uint32_t total = 0;
    uintptr_t there = 0, list[MOST];
    if (!station::kept->station) return false;
    if (read(manager + 0x40 + place * 8, there) && there == station::kept->station) return true;
    if (!read(manager + 0x840, total) || total > MOST || !read(manager + 0x40, list, sizeof list)) return false;
    for (uint32_t i = 0; i < total; i++) if (list[i] == station::kept->station) { place = i; return true; }
    return false;
}

// 1 done, 0 not yet, -1 never
static int install() {
    uintptr_t manager = 0, list[MOST];
    uint32_t total = 0, wheel = 0;
    if (!read(base + 0xAB5CDF8, manager) || !manager || !read(manager + 0x840, total) || total < 100 || total > MOST - 2) return 0;
    if (!station::open_kept()) return -1;
    if (find_ours(manager)) return 1;

    GameLock l;
    uintptr_t again = 0;
    if (!read(base + 0xAB5CDF8, again) || again != manager || !read(manager + 0x840, total) || total < 100 || total > MOST - 2 ||
        !read(manager + 0x964, wheel) || wheel < 20 || wheel > 24 || !read(manager + 0x40, list, sizeof list)) return 0;
    void *made = (void *)station::kept->station; // the game may have made its list anew
    if (!made) {
        uint8_t record[RECORD];
        bool found = false;
        uint32_t order = 0, flags;
        for (uint32_t i = 0; i < total; i++) {
            uintptr_t data = 0;
            Header h;
            if (!list[i] || !header(list[i], data, h) || h.key == station::OURS || (i < wheel && (h.flags & CATEGORY))) { api.say("radio: off, the station table is not as expected"); return -1; }
            if (i < wheel && h.order > order) order = h.order;
            uint32_t tracks = 1;
            if (h.key == TEMPLATE && (h.flags & CATEGORY) == 0x10 && read(data + 0x3C, tracks) && !tracks && read(data, record, RECORD)) found = true;
        }
        if (!found) { api.say("radio: off, no silent station to copy"); return -1; }
        memcpy(&flags, record + 1, 4);
        flags &= ~CATEGORY; // an ordinary station, like the others on the wheel
        order++;            // and the last of them
        memcpy(record + 1, &flags, 4);
        memcpy(record + 8, &station::OURS, 4);
        memcpy(record + 12, &order, 4);
        // Both stay until the game closes: the game may point at them.
        void *mine = VirtualAlloc(nullptr, RECORD, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
        if (!mine) return -1;
        memcpy(mine, record, RECORD);
        made = ((void *(*)(size_t))(base + 0x4F97130))(0x660);
        if (!made) { VirtualFree(mine, 0, MEM_RELEASE); return -1; }
        ((void *(*)(void *, const void *))(base + 0x1984410))(made, mine);
        ((void (*)(void *))(base + 0x242ECB0))(made);
        station::kept->station = (uintptr_t)made;
    }
    // The wheel shows the first stations of the list. Ours goes right after them; the one that was there goes to the end.
    uintptr_t *slots = (uintptr_t *)(manager + 0x40);
    slots[total] = slots[wheel];
    *(uint32_t *)(manager + 0x840) = total + 1;
    slots[wheel] = (uintptr_t)made;
    *(uint32_t *)(manager + 0x964) = wheel + 1;
    station::refresh(manager);
    place = wheel;
    return 1;
}

static bool car_on(const Entity &ped) {
    if (!yes(call<uint32_t>(N_HAS_RADIO))) return false;
    const Entity car = call<Entity>(N_VEHICLE, ped.a, ped.b, (uint64_t)0);
    if (!car.a && !car.b) return false;
    GameLock l;
    const uintptr_t body = ((uintptr_t(*)(const Entity *))(base + 0x350170))(&car);
    if (!body || !((uint8_t(*)(uintptr_t))(base + 0x51235F0))(body)) return false; // the game's own "can its radio play"
    const uintptr_t receiver = ((uintptr_t(*)(uintptr_t))(base + 0x1BE5130))(body);
    uint8_t on = 0;
    return receiver && read(receiver + 0x3D7, on) && on == 1;
}

// True only while the character's own radio, the headphones, is switched on.
static bool headphones_on() {
    GameLock l;
    return ((uint8_t(*)())(base + 0x4C083B0))() == 1;
}

static bool wheel_open() {
    uintptr_t apps = 0, list = 0;
    uint16_t n = 0;
    if (!read(base + 0x999ABD8, apps) || !read(apps + 0x20, list) || !list || !read(apps + 0x28, n) || !n || n > 1024) return false;
    return ((bool (*)())(base + 0x12AC20))();
}

// Script thread, some 20 times a second.
static bool want_logo = true;
static Now look(bool playing) { // playing: music of ours that was started from the panel counts as well
    static int tries, dressed; // dressed: 0 not yet, 1 name and songs, -1 no more to try
    static bool gave_up;
    Now now;
    if (!usable || gave_up) return now;
    uintptr_t manager = 0;
    if (!installed || !read(base + 0xAB5CDF8, manager) || !manager || !find_ours(manager)) {
        if (tries++ % 5) return now;
        const int r = install();
        if (r < 0) gave_up = true;
        if (r <= 0) {
            if (tries == 6001) api.say("radio: still waiting for the game's stations"); // five minutes
            return now;
        }
        char s[80];
        snprintf(s, sizeof s, "radio: Flamingo FM is station %u on the wheel", place + 1);
        api.say(s);
        installed = true;
        read(base + 0xAB5CDF8, manager);
    }
    static int beat;
    if (++beat % 10 == 0) {
        if (!dressed && (dressed = station::show_text(manager)) > 0) native_text = true;
        if (dressed && want_logo && station::kept->hooked[station::ROWS]) station::show_logo(manager);
    }
    const uint32_t index = call<uint32_t>(N_INDEX);
    const bool retuning = yes(call<uint32_t>(N_RETUNING));
    const Entity ped = call<Entity>(N_PLAYER);
    const bool someone = ped.a || ped.b;
    const bool seated = someone && yes(call<uint32_t>(N_SEATED, ped.a, ped.b));
    const bool phones = someone && headphones_on();
    const bool car = seated && !phones && index != NO_STATION && car_on(ped);
    now.wheel = wheel_open();
    now.tuned = index == place && (phones || seated);
    // Getting into a car, the game can retune for a few seconds with our station already on: that is no reason to pause.
    static bool heard;
    heard = now.listening = index == place && (!retuning || heard) && (phones || car);
    now.other = index < MOST - 1 && index != place && !retuning && (phones || car);

    static uint32_t was = ~0u;
    const uint32_t is = index | seated << 8 | phones << 9 | car << 10 | now.wheel << 11 | retuning << 12;
    if (is != was) { // short, and only on a change: it tells what the game reports if something is off
        was = is;
        char s[120];
        snprintf(s, sizeof s, "radio: station %u, seated %d, headphones %d, car radio %d, wheel %d, retuning %d", index, seated, phones, car, now.wheel, retuning);
        api.say(s);
    }
    static const bool can_hear = api.nativeExists(N_SPEECH);
    now.speech = (now.listening || playing) && can_hear && yes(call<uint32_t>(N_SPEECH, (uint64_t)0));
    return now;
}

// Any thread: 2 while the map or pause menu is up, 1 while playing, 0 unknown. Reads only.
static int one_app(uintptr_t list, uint16_t n, uint32_t key) {
    struct { uint32_t key; uintptr_t app; } e;
    uint16_t lo = 0, hi = n;
    while (lo < hi) {
        const uint16_t mid = (uint16_t)(lo + (hi - lo) / 2);
        if (!read(list + mid * 16, e)) return 0;
        if (e.key < key) lo = (uint16_t)(mid + 1); else hi = mid;
    }
    if (lo == n) return 1;
    if (!read(list + lo * 16, e)) return 0;
    if (e.key != key || !e.app) return 1;
    uintptr_t table = 0, getter = 0;
    uint8_t state = 0;
    if (!read(e.app, table) || !read(table + 0x28, getter) || getter != base + 0x4DF8430 || !read(e.app + 0x3A, state)) return 0;
    return state >= 2 ? 2 : 1;
}
static int menu() {
    uintptr_t apps = 0, list = 0;
    uint16_t n = 0;
    if (!usable || !read(base + 0x999ABD8, apps) || !read(apps + 0x20, list) || !list || !read(apps + 0x28, n) || !n || n > 1024) return 0;
    const int map = one_app(list, n, 0x8646B488), pause = one_app(list, n, 0x01C46AD2);
    return map == 2 || pause == 2 ? 2 : map == 1 && pause == 1 ? 1 : 0;
}
}
