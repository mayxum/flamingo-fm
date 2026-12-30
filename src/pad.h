// PlayStation controllers. VODKA, LARP, Tequila and Darner read them themselves, so ViceHook never
// sees their buttons. This looks at each report as they receive it: it notes the
// buttons, and clears the ones the panel is using before they look. It opens
// no device and adds no thread. DS4Windows' virtual controller works the same.
//
// It changes three entries of an import table, in memory only: the program's own, or
// that of larp_runtime.dll (LARP since 0.9), tequila_native.dll (Tequila) or darner_native.dll
// (Darner), which do the reading there.
#pragma once
#include <windows.h>
#include <stdint.h>
#include <string.h>
#include <atomic>
#include <mutex>
#include "quiet.h"

enum : uint32_t {
    B_UP = 1, B_RIGHT = 2, B_DOWN = 4, B_LEFT = 8,
    B_SQUARE = 0x10, B_CROSS = 0x20, B_CIRCLE = 0x40, B_TRIANGLE = 0x80,
    B_L1 = 0x100, B_R1 = 0x200, B_OPTIONS = 0x2000, B_R3 = 0x8000,
    B_DPAD = 0xF, B_FACE = 0xF0,
};

namespace pad {
// Set by the plugin:
static std::atomic<uint32_t> hide{0};         // buttons the panel is using
static std::atomic<uint32_t> with_r1{0};      // d-pad buttons that mean something of ours while R1 is held
static std::atomic<ULONGLONG> script_tick{0}; // if the script stops, nothing is hidden
// Set here:
static std::atomic<uint32_t> down{0}, pressed{0};
static std::atomic<uint32_t> pressed_with_r1{0}; // of those pressed, the ones that came while R1 was down
static std::atomic<ULONGLONG> last{0}; // when the last report came

typedef BOOL(WINAPI *ReadFn)(HANDLE, void *, DWORD, DWORD *, OVERLAPPED *);
typedef BOOL(WINAPI *ResultFn)(HANDLE, OVERLAPPED *, DWORD *, BOOL);
typedef BOOL(WINAPI *ResultExFn)(HANDLE, OVERLAPPED *, DWORD *, DWORD, BOOL);
static ReadFn real_read;
static ResultFn real_result;
static ResultExFn real_result_ex;
static void **slot_read, **slot_result, **slot_result_ex;

enum Kind { UNKNOWN, OTHER, DS4, DUALSENSE };
struct Read { HANDLE file; Kind kind; uint8_t *data; DWORD size; OVERLAPPED *ov; uint32_t seen, taken; };
static Read reads[4];
static std::mutex lock;

static Kind kind_of(HANDLE file) {
    struct { ULONG size; USHORT vendor, product, version; } a = {sizeof a, 0, 0, 0};
    static auto get = (BOOLEAN(WINAPI *)(HANDLE, void *))(void *)GetProcAddress(LoadLibraryW(L"hid.dll"), "HidD_GetAttributes");
    if (GetFileType(file) == FILE_TYPE_DISK || !get || !get(file, &a) || a.vendor != 0x054C) return OTHER;
    switch (a.product) {
        case 0x05C4: case 0x09CC: case 0x0BA0: return DS4;
        case 0x0CE6: case 0x0DF2: return DUALSENSE;
    }
    return OTHER;
}

// Where the button bytes are, or 0. Layouts as in Linux's hid-playstation.c.
static DWORD buttons_at(Kind kind, const uint8_t *d, DWORD n, bool &crc) {
    crc = false;
    if (n < 10) return 0;
    if (kind == DS4) {
        if (d[0] == 0x01) return 5;
        if (d[0] == 0x11 && n >= 78) { crc = true; return 7; }
    } else if (kind == DUALSENSE) {
        if (d[0] == 0x01) return n == 64 ? 8 : 5;
        if (d[0] == 0x31 && n >= 78) { crc = true; return 9; }
    }
    return 0;
}

static void write_crc(uint8_t *d) { // Bluetooth reports: 74 bytes, then their CRC-32
    uint32_t c = 0xFFFFFFFF;
    for (int i = -1; i < 74; i++) {
        c ^= i < 0 ? 0xA1 : d[i];
        for (int k = 0; k < 8; k++) c = c >> 1 ^ (c & 1 ? 0xEDB88320 : 0);
    }
    c = ~c;
    memcpy(d + 74, &c, 4);
}

static void take(Read &r, uint8_t *d, DWORD n) {
    bool crc;
    const DWORD at = buttons_at(r.kind, d, n, crc);
    if (!at) return;
    static const uint8_t from_hat[16] = {1, 3, 2, 6, 4, 12, 8, 9, 0, 0, 0, 0, 0, 0, 0, 0};
    const uint32_t now = from_hat[d[at] & 15] | (d[at] & 0xF0) | (uint32_t)d[at + 1] << 8;
    const ULONGLONG t = GetTickCount64();
    const uint32_t fresh = now & ~r.seen;
    r.seen = now;
    down = now;
    if (fresh && (now & B_R1)) pressed_with_r1 |= fresh; // before the next line: who sees the press sees this too
    if (fresh) pressed |= fresh;
    last = t;

    uint32_t using_now = 0;
    if (t - script_tick < 500) {
        using_now = hide;
        if (now & B_R1) using_now |= fresh & with_r1;
    }
    // A press the panel took stays with it until it is let go.
    r.taken = (r.taken | using_now) & now;
    if (!r.taken) return;
    const uint32_t left = now & ~r.taken;
    uint8_t hat = 8;
    for (uint8_t i = 0; i < 8; i++) if (from_hat[i] == (left & B_DPAD)) hat = i;
    d[at] = (uint8_t)(hat | (left & 0xF0));
    d[at + 1] = (uint8_t)(left >> 8);
    if (crc) write_crc(d);
}

static void finished(HANDLE file, OVERLAPPED *ov, DWORD *got, BOOL ok) {
    const DWORD error = GetLastError();
    {
        std::lock_guard<std::mutex> l(lock);
        for (Read &r : reads) {
            if (!r.kind || r.file != file || r.ov != ov) continue;
            if (ok) {
                if (r.kind != OTHER && got && *got <= r.size) take(r, r.data, *got);
                r.ov = nullptr; // each report once
            } else if (error != WAIT_TIMEOUT && error != ERROR_IO_INCOMPLETE && error != WAIT_IO_COMPLETION && error != ERROR_OPERATION_ABORTED) {
                if (r.kind != OTHER) down = 0;
                r = Read(); // unplugged; the same number may be another device next time
            }
            break;
        }
    }
    SetLastError(error);
}
static BOOL WINAPI my_read(HANDLE file, void *data, DWORD size, DWORD *got, OVERLAPPED *ov) {
    const quiet::Inside counted;
    if (ov && data && size >= 10 && size <= 1024) {
        std::lock_guard<std::mutex> l(lock);
        Read *r = nullptr;
        for (Read &e : reads) if (e.file == file && e.kind) r = &e;
        for (Read &e : reads) if (!r && !e.kind) r = &e;
        // Full: another file makes way, never a controller. A controller that is looked at anew while a button is held
        // seems to press it again, and the game reads many files.
        static unsigned turn;
        for (int i = 0; i < 4 && !r; i++) { Read &e = reads[++turn % 4]; if (e.kind == OTHER) r = &e; }
        if (!r) r = &reads[0];
        const bool other_now = r->kind > OTHER && GetFileType(file) == FILE_TYPE_DISK; // the controller's old number, given to a file
        if (r->file != file || !r->kind || other_now) { *r = Read(); r->file = file; r->kind = kind_of(file); }
        r->data = (uint8_t *)data;
        r->size = size;
        r->ov = ov;
    }
    BOOL ok = real_read(file, data, size, got, ov);
    if (!ok && ov && GetLastError() != ERROR_IO_PENDING) finished(file, ov, nullptr, FALSE);
    return ok;
}

static BOOL WINAPI my_result(HANDLE file, OVERLAPPED *ov, DWORD *got, BOOL wait) {
    const quiet::Inside counted;
    BOOL ok = real_result(file, ov, got, wait);
    finished(file, ov, got, ok);
    return ok;
}
static BOOL WINAPI my_result_ex(HANDLE file, OVERLAPPED *ov, DWORD *got, DWORD ms, BOOL alertable) {
    const quiet::Inside counted;
    BOOL ok = real_result_ex(file, ov, got, ms, alertable);
    finished(file, ov, got, ok);
    return ok;
}

static void **import_slot(HMODULE module, const char *name) {
    uint8_t *base = (uint8_t *)module;
    auto *nt = (IMAGE_NT_HEADERS64 *)(base + ((IMAGE_DOS_HEADER *)base)->e_lfanew);
    const IMAGE_DATA_DIRECTORY dir = nt->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_IMPORT];
    if (!dir.VirtualAddress) return nullptr;
    for (auto *i = (IMAGE_IMPORT_DESCRIPTOR *)(base + dir.VirtualAddress); i->Name; i++) {
        if (_stricmp((const char *)base + i->Name, "kernel32.dll") || !i->OriginalFirstThunk) continue;
        auto *names = (IMAGE_THUNK_DATA64 *)(base + i->OriginalFirstThunk);
        auto *slots = (IMAGE_THUNK_DATA64 *)(base + i->FirstThunk);
        for (; names->u1.AddressOfData; names++, slots++) {
            if (IMAGE_SNAP_BY_ORDINAL64(names->u1.Ordinal)) continue;
            if (!strcmp(((IMAGE_IMPORT_BY_NAME *)(base + names->u1.AddressOfData))->Name, name)) return (void **)&slots->u1.Function;
        }
    }
    return nullptr;
}
static bool swap(void **slot, void *from, void *to) {
    DWORD old;
    if (!VirtualProtect(slot, sizeof *slot, PAGE_READWRITE, &old)) return false;
    const bool ok = InterlockedCompareExchangePointer(slot, to, from) == from;
    VirtualProtect(slot, sizeof *slot, old, &old);
    return ok;
}

static bool start() {
    for (HMODULE m : {GetModuleHandleW(nullptr), GetModuleHandleW(L"larp_runtime.dll"), GetModuleHandleW(L"tequila_native.dll"), GetModuleHandleW(L"darner_native.dll")}) {
        if (!m) continue;
        slot_read = import_slot(m, "ReadFile");
        slot_result = import_slot(m, "GetOverlappedResult");
        slot_result_ex = import_slot(m, "GetOverlappedResultEx");
        if (slot_read && slot_result_ex) break;
    }
    if (!slot_read || !slot_result_ex) return false;
    real_read = (ReadFn)*slot_read;
    real_result_ex = (ResultExFn)*slot_result_ex;
    if (slot_result) real_result = (ResultFn)*slot_result;
    if (!swap(slot_result_ex, (void *)real_result_ex, (void *)my_result_ex)) return false;
    if (slot_result) swap(slot_result, (void *)real_result, (void *)my_result);
    return swap(slot_read, (void *)real_read, (void *)my_read);
}

// False: somebody still holds our address, so this module's memory must never go.
static bool stop() {
    bool back = true;
    if (slot_read && real_read) back &= swap(slot_read, (void *)my_read, (void *)real_read);
    if (slot_result && real_result) back &= swap(slot_result, (void *)my_result, (void *)real_result);
    if (slot_result_ex && real_result_ex) back &= swap(slot_result_ex, (void *)my_result_ex, (void *)real_result_ex);
    return back;
}
}
