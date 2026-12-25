// What the in-game plugin and the player process share: one block of memory and
// three events (command, state, quit), named after the game's process id and its start.
#pragma once
#include <windows.h>
#include <stddef.h>
#include <string.h>
#include <stdint.h>
#include <wchar.h>

#define FM_MAGIC 0x314D4C46u
#define FM_VERSION 5u
#define ART_SIZE 160
#define MAX_ITEMS 500

enum { F_READY = 1, F_SIGNED_IN = 2, F_PLAYING = 4, F_AD = 8, F_HAS_TRACK = 16, F_NO_RUNTIME = 32, F_WINDOW = 64, F_BUSY = 128, F_LOAD_FAILED = 256, F_PREVIEW = 512, F_BROKEN = 1024, F_COMING = 2048 }; // PREVIEW: only a part of the song; BROKEN: the site is not as expected; COMING: the song is known and about to play
enum { SV_NONE = -1, SV_YOUTUBE, SV_SPOTIFY, SV_APPLE, SERVICES };
enum { VIEW_HOME = 0, VIEW_LIBRARY = 1, VIEW_QUEUE = 2, VIEW_SEARCH = 3, VIEW_COUNT = 4 };
enum { CMD_TOGGLE = 1, CMD_NEXT, CMD_PREV, CMD_SEEK_BY, CMD_VOLUME, CMD_LIKE, CMD_SEARCH, CMD_VIEW, CMD_PLAY, CMD_SHOW_WINDOW, CMD_QUIT, CMD_RESUME, CMD_PAUSE, CMD_DUCK, CMD_SHUFFLE, CMD_REPEAT, CMD_MENU, CMD_BACK, CMD_SERVICE };
enum { REPEAT_OFF, REPEAT_ALL, REPEAT_ONE };
enum { IT_NOW = 1, IT_OPENS = 2, IT_MENU = 4, IT_TEXT = 8 }; // plays now; opens a page; has a menu; only a line to read

typedef struct { wchar_t title[96], sub[96]; int32_t flags; } FmItem;
typedef struct {
    uint32_t flags, track_gen, art_gen, list_gen;
    float pos, dur;
    uint64_t pos_tick; // GetTickCount64 when pos was read
    uint64_t told_tick; // when 'told' was said
    int32_t volume, liked, view, count;
    int32_t shuffle, repeat;
    int32_t service;
    int32_t depth, row; // pages open on top of the tab's own; where to stand in a new list
    wchar_t title[160], artist[160], note[160], head[96], told[64]; // head: the open page's name
    FmItem items[MAX_ITEMS];
    uint8_t art[ART_SIZE * ART_SIZE * 4]; // premultiplied BGRA
} FmState;
typedef struct { int32_t type, arg; uint32_t gen; wchar_t text[128]; } FmCommand;
typedef struct {
    uint32_t magic, version;
    volatile LONG seq;                // odd while the player writes state
    volatile LONG cmd_head, cmd_tail; // plugin writes head, player writes tail
    FmCommand cmd[32];
    FmState state;
} FmShared;

static inline void fm_name(wchar_t *out, size_t n, const wchar_t *key, const wchar_t *what) {
    swprintf(out, n, L"Local\\FlamingoFM-%ls-%ls", key, what);
}

// ---- state: the player writes, the plugin reads ----

// Starts and ends a change. A player that died halfway leaves seq odd; fm_begin starts from there as well.
static inline void fm_begin(FmShared *s) { InterlockedExchange(&s->seq, (s->seq + 1) | 1); MemoryBarrier(); }
static inline void fm_end(FmShared *s) { MemoryBarrier(); InterlockedIncrement(&s->seq); }

// A whole copy of the state into `to`, or false if it was being written; `to` is then as it was.
// spare: where the copy is made first. head_only: without the list and the cover, which are most of it.
static inline bool fm_read(const FmShared *s, FmState &to, FmState &spare, LONG &seq, bool head_only = false) {
    const size_t n = head_only ? offsetof(FmState, items) : sizeof(FmState);
    const LONG a = s->seq;
    if (a & 1) return false;
    if (a == seq) return true;
    MemoryBarrier();
    memcpy(&spare, &s->state, n);
    MemoryBarrier();
    if (s->seq != a) return false;
    memcpy(&to, &spare, n);
    seq = a;
    return true;
}

// ---- commands: the plugin writes, the player reads ----

static inline bool fm_push(FmShared *s, const FmCommand &c) { // false: no room
    const LONG at = s->cmd_head;
    if ((uint32_t)(at - s->cmd_tail) >= 32) return false;
    s->cmd[(uint32_t)at % 32] = c;
    MemoryBarrier();
    InterlockedIncrement(&s->cmd_head);
    return true;
}
static inline bool fm_pull(FmShared *s, FmCommand &c) {
    const LONG at = s->cmd_tail;
    if (at == s->cmd_head) return false;
    MemoryBarrier();
    c = s->cmd[(uint32_t)at % 32];
    MemoryBarrier();
    InterlockedIncrement(&s->cmd_tail);
    return true;
}
