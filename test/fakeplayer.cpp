#include "../src/shared.h"
#include <stdio.h>
int wmain(int, wchar_t **a) {
    if (FILE *f = fopen("started.txt", "w")) { fprintf(f, "%ls", a[6]); fclose(f); }
    wchar_t n[96]; fm_name(n, 96, a[4], L"memory");
    FmShared *s = (FmShared *)MapViewOfFile(OpenFileMappingW(FILE_MAP_ALL_ACCESS, 0, n), FILE_MAP_ALL_ACCESS, 0, 0, sizeof *s);
    fm_name(n, 96, a[4], L"command"); HANDLE c = OpenEventW(SYNCHRONIZE, 0, n);
    fm_name(n, 96, a[4], L"state"); HANDLE e = OpenEventW(EVENT_MODIFY_STATE, 0, n);
    fm_name(n, 96, a[4], L"quit"); HANDLE waits[2] = {OpenEventW(SYNCHRONIZE, 0, n), c};
    static FmState t; t.flags = F_READY | F_SIGNED_IN | F_HAS_TRACK; t.service = _wtoi(a[6]); t.volume = 50; t.dur = 200; t.track_gen = 1; t.list_gen = 5; t.count = 12; wcscpy(t.title, L"Test"); wcscpy(t.artist, L"Band");
    for (int i = 0; i < 12; i++) swprintf(t.items[i].title, 96, L"Item %d", i);
    FILE *f = fopen("commands.txt", "a");
    auto pub = [&] { t.pos_tick = GetTickCount64(); t.items_gen++; fm_write(s, t); SetEvent(e); };
    pub();
    for (;;) {
        if (WaitForMultipleObjects(2, waits, FALSE, INFINITE) == WAIT_OBJECT_0) { fprintf(f, "quit\n"); return 0; }
        while (GetFileAttributesW(L"busy") != INVALID_FILE_ATTRIBUTES) if (WaitForSingleObject(waits[0], 20) == WAIT_OBJECT_0) { fprintf(f, "quit\n"); return 0; } // busy with something, as far as the plugin can tell
        for (FmCommand k; fm_pull(s, k);) {
            fprintf(f, "%d %d %u %ls\n", k.type, k.arg, k.gen, k.text); fflush(f);
            if (DeleteFileW(L"die")) return 3; // as if it crashed
            static int rows[9];
            auto page = [&](int depth, int row) { t.depth = depth; t.row = row; t.list_gen++; for (int i = 0; i < 500; i++) t.items[i].flags = depth ? IT_MENU : t.view == 1 ? IT_OPENS : 0; swprintf(t.head, 96, L"Page %d", depth); };
            if (k.type == CMD_VIEW) { t.view = k.arg; t.count = k.arg == 3 ? 0 : 12; page(0, 0); }
            if (k.type == CMD_SEARCH) { t.view = 3; t.count = 12; page(0, 0); }
            if ((k.type == CMD_PLAY && t.items[k.arg].flags & IT_OPENS) || k.type == CMD_MENU) { rows[t.depth] = k.arg; t.count = 500; page(t.depth + 1, 0); }
            if (k.type == CMD_BACK) page(t.depth - 1, rows[t.depth - 1]);
            if (k.type == CMD_SHUFFLE) t.shuffle ^= 1;
            if (k.type == CMD_REPEAT) t.repeat = (t.repeat + 1) % 3;
            if (k.type == CMD_SERVICE) t.service = k.arg;
            if (GetFileAttributesW(L"unknown") != INVALID_FILE_ATTRIBUTES) t.volume = -1; else if (t.volume < 0) t.volume = 50; // the page has not said its volume
            if (k.type == CMD_VOLUME) t.volume = k.arg;
            if (GetFileAttributesW(L"slow") != INVALID_FILE_ATTRIBUTES && (k.type == CMD_NEXT || k.type == CMD_DUCK)) { // a skip: its name is known, the song still loads. Speech starts: an ad plays. Speech ends: the song
                if (k.type == CMD_NEXT) { swprintf(t.title, 96, L"Song %u", ++t.track_gen); t.flags = (t.flags & ~F_PLAYING) | F_COMING; t.dur = 0; }
                else { t.flags = (t.flags & ~(F_COMING | F_AD)) | F_PLAYING | (k.arg ? F_AD : 0); t.dur = 200; }
            } else if (k.type == CMD_NEXT || (k.type == CMD_DUCK && !k.arg)) swprintf(t.title, 96, L"Song %u", ++t.track_gen);
            if (k.type == CMD_TOGGLE) t.flags ^= F_PLAYING;
            if (k.type == CMD_RESUME && GetFileAttributesW(L"loading") == INVALID_FILE_ATTRIBUTES) t.flags |= F_PLAYING;
            if (k.type == CMD_PAUSE) t.flags &= ~F_PLAYING;
            if (k.type == CMD_QUIT) { fprintf(f, "quit\n"); return 0; }
            pub();
        }
    }
}
