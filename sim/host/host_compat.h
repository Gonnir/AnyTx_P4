#pragma once
// A hoston futó tesztek és a szimulátor fordításakor mindig behúzva (-include host_compat.h).
// Linuxon / macOS-en üres; Windowson (llvm-mingw) a hiányzó POSIX-hívásokat pótolja. A firmware nem használja.
#ifdef _WIN32
#ifndef _USE_MATH_DEFINES
#define _USE_MATH_DEFINES
#endif
#ifdef __cplusplus
#include <direct.h>
#include <io.h>
#include <math.h>
#include <process.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
extern "C" __declspec(dllimport) int __stdcall MoveFileExA(const char*, const char*, unsigned long);
inline int mkdir(const char* p, int) { return _mkdir(p); }
// POSIX szerint a rename() felülírja a célt; a Windows CRT-é nem.
inline int host_rename(const char* a, const char* b) { return MoveFileExA(a, b, 1) ? 0 : -1; }
#define rename host_rename
inline char* host_mkdtemp(char* t) {
    size_t n = strlen(t); static unsigned seq = 0;
    for (int k = 0; k < 100; k++) { char s[8]; snprintf(s, sizeof s, "%06x", (unsigned)(((unsigned)_getpid() << 8) + seq++) & 0xFFFFFFu); memcpy(t + n - 6, s, 6); if (_mkdir(t) == 0) return t; }
    return nullptr;
}
#define mkdtemp host_mkdtemp
#endif
#endif
