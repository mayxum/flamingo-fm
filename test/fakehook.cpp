#include <cstdint>
#include <windows.h>
#include <stdio.h>
#include <string.h>
#define X extern "C" __declspec(dllexport)
typedef void (*KH)(DWORD, WORD, BYTE, BOOL, BOOL, BOOL, BOOL);
X void (*t_script)() = nullptr; X void (*t_unload)() = nullptr; X KH t_key = nullptr;
X LONG t_ticks = 0; X unsigned char t_blocked[256] = {}; X unsigned t_input = 0; X unsigned char t_down[256] = {}; X HANDLE t_tick = nullptr;
X void scriptRegister(HMODULE, void (*m)()) { t_script = m; }
#ifdef PUBLIC_HOOK // the public ViceHook, which Kerosene brings, has other names for these two
X void unloadHandlerRegister(HMODULE, void (*c)()) { t_unload = c; }
X BOOL keyIsDown(int k) { return t_down[k] ? 0x100 : 0; }
#else
X void scriptSetUnloadCallback(HMODULE, void (*c)()) { t_unload = c; }
X bool keyDownRaw(int k) { return t_down[k]; }
#endif
static void *mainf;
X void t_main(void *f) { mainf = f; }
X void scriptWait(DWORD) { t_ticks++; SwitchToFiber(mainf); }
X void keyboardHandlerRegister(KH k) { t_key = k; }
X void keyboardHandlerUnregister(KH) { t_key = nullptr; }
X void blockGameInput(uint32_t w) { t_input |= w; }
X void blockGameKey(int k) { t_blocked[k] = 1; }
X void logLine(const char *s) { printf("  log: %s\n", s); fflush(stdout); }

// Script calls and the game image, answered by host.cpp.
X uint64_t (*t_native)(uint64_t, uint64_t *, int, uint64_t *) = nullptr; X void *t_base = nullptr;
static uint64_t id, args[16], out[4]; static int n;
X uint32_t getGameVersion() { return 1794606036; }
X void *getGameBase() { return t_base; }
X BOOL nativeExists(uint64_t) { return TRUE; }
X void nativeInit(uint64_t i) { id = i; n = 0; }
X void nativePush64(uint64_t v) { args[n++] = v; }
X uint64_t *nativeCall() { memset(out, 0, sizeof out); t_native(id, args, n, out); return out; }
