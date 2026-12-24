// Before the plugin's code goes out of memory: is any of the game's threads still in it?
// Other code reaches the plugin through a few places that are put back first, so nobody new
// comes in. Two things then tell whether somebody is left:
//   inside       counts the calls under way, also those that wait on a fiber of the game
//   thread_in    looks at a thread's registers and stack for an address in this module,
//                which finds the few instructions before and after the counting
// Only when both are clean twice in a row is the module let go. Otherwise it stays in memory
// until the game closes, which costs a few hundred kilobytes and can't crash.
#pragma once
#include <windows.h>
#include <tlhelp32.h>
#include <stdint.h>
#include <atomic>

namespace quiet {
static std::atomic<int> inside{0};
struct Inside { Inside() { inside++; } ~Inside() { inside--; } Inside(const Inside &) = delete; };

static HMODULE me() { HMODULE m = nullptr; GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT, (LPCWSTR)(void *)&inside, &m); return m; }
static void stay() { HMODULE m; GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_PIN, (LPCWSTR)(void *)&inside, &m); }

// 1 yes, 0 no, -1 can't tell. While the thread stands still nothing here may take a lock, so it only makes system calls.
static int thread_in(DWORD id, uintptr_t from, uintptr_t to) {
    HANDLE t = OpenThread(THREAD_SUSPEND_RESUME | THREAD_GET_CONTEXT | THREAD_QUERY_INFORMATION | SYNCHRONIZE, FALSE, id);
    if (!t) return GetLastError() == ERROR_INVALID_PARAMETER ? 0 : -1; // it has ended meanwhile
    static uintptr_t part[512];
    int found = -1;
    if (SuspendThread(t) != (DWORD)-1) {
        alignas(16) CONTEXT c = {};
        c.ContextFlags = CONTEXT_CONTROL | CONTEXT_INTEGER;
        auto ours = [&](uintptr_t v) { return v >= from && v < to; };
        MEMORY_BASIC_INFORMATION m;
        if (GetThreadContext(t, &c) && VirtualQuery((void *)c.Rsp, &m, sizeof m)) {
            found = ours(c.Rip);
            for (DWORD64 v : {c.Rax, c.Rcx, c.Rdx, c.Rbx, c.Rbp, c.Rsi, c.Rdi, c.R8, c.R9, c.R10, c.R11, c.R12, c.R13, c.R14, c.R15}) if (ours(v)) found = 1;
            const uintptr_t end = (uintptr_t)m.BaseAddress + m.RegionSize;
            for (uintptr_t at = c.Rsp & ~(uintptr_t)7; !found && at < end;) {
                SIZE_T got = 0;
                const SIZE_T n = end - at < sizeof part ? end - at : sizeof part;
                if (!ReadProcessMemory(GetCurrentProcess(), (void *)at, part, n, &got) || !got) { found = -1; break; }
                for (SIZE_T i = 0; i < got / 8; i++) if (ours(part[i])) { found = 1; break; }
                at += got;
            }
        }
        ResumeThread(t);
    } else if (WaitForSingleObject(t, 0) == WAIT_OBJECT_0) found = 0;
    CloseHandle(t);
    return found;
}

static bool nobody() {
    if (inside) return false;
    const uintptr_t base = (uintptr_t)me(), from = base + 0x1000; // the address of the module itself is no code: the loader's own lists have it
    const uintptr_t to = base + ((IMAGE_NT_HEADERS64 *)(base + ((IMAGE_DOS_HEADER *)base)->e_lfanew))->OptionalHeader.SizeOfImage;
    HANDLE all = CreateToolhelp32Snapshot(TH32CS_SNAPTHREAD, 0);
    if (all == INVALID_HANDLE_VALUE) return false;
    bool clean = true;
    THREADENTRY32 e;
    e.dwSize = sizeof e;
    for (BOOL more = Thread32First(all, &e); more && clean; more = Thread32Next(all, &e))
        if (e.th32OwnerProcessID == GetCurrentProcessId() && e.th32ThreadID != GetCurrentThreadId()) clean = !thread_in(e.th32ThreadID, from, to);
    CloseHandle(all);
    return clean && !inside;
}

// Every way in is closed. True: the module may go. False: it stays.
static bool leave(DWORD patience = 3000) {
    const ULONGLONG until = GetTickCount64() + patience;
    for (int clean = 0;;) {
        clean = nobody() ? clean + 1 : 0;
        if (clean == 2) return true;
        if (GetTickCount64() >= until) break;
        if (!clean) Sleep(5); // give way; how long is no promise of anything, the look decides
    }
    stay();
    return false;
}
}
