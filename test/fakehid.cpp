// Answers for a controller that host.cpp plays on a pipe.
#include <windows.h>
extern "C" __declspec(dllexport) USHORT t_product = 0x05C4;
extern "C" __declspec(dllexport) BOOLEAN WINAPI HidD_GetAttributes(HANDLE, void *p) { USHORT *a = (USHORT *)p; a[2] = 0x054C; a[3] = t_product; return TRUE; }
