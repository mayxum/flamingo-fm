// Stands in for larp_runtime.dll, and under its other names for tequila_native.dll and darner_native.dll: since LARP 0.9, and in Tequila and Darner, the controller is read from there, not from the program.
#include <windows.h>
#define OUT extern "C" __declspec(dllexport)
OUT BOOL WINAPI rt_read(HANDLE f, void *d, DWORD n, DWORD *got, OVERLAPPED *ov) { return ReadFile(f, d, n, got, ov); }
OUT BOOL WINAPI rt_result(HANDLE f, OVERLAPPED *ov, DWORD *got, BOOL wait) { return GetOverlappedResult(f, ov, got, wait); }
OUT BOOL WINAPI rt_result_ex(HANDLE f, OVERLAPPED *ov, DWORD *got, DWORD ms, BOOL alertable) { return GetOverlappedResultEx(f, ov, got, ms, alertable); }
