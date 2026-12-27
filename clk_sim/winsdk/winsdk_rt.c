// SPDX-License-Identifier: BSD-3-Clause
/*
 * What the C runtime of Visual C++ adds to a DLL, for a build without it: the entry point, the
 * functions the compiler calls by itself and those of string.h that the UCRT does not have. The rest
 * of the C library is the UCRT, a part of Windows.
 *
 * Compiled with -ffreestanding: otherwise the compiler makes a call of memcpy() out of the loop in
 * memcpy(). A function missing here shows up as an undefined symbol when the DLL is linked.
 */

#include <string.h>
#define WIN32_LEAN_AND_MEAN
#include <windows.h>

/* The compiler refers to it in code with floating point. */
extern int _fltused;
int _fltused = 0;

BOOL WINAPI _DllMainCRTStartup(HINSTANCE instance, DWORD reason, LPVOID reserved);
BOOL WINAPI _DllMainCRTStartup(HINSTANCE instance, DWORD reason, LPVOID reserved)
{
    (void)instance;
    (void)reason;
    (void)reserved;

    return TRUE;
}

void *memcpy(void *dst, const void *src, size_t size)
{
    unsigned char *to = dst;
    const unsigned char *from = src;
    size_t idx;

    for (idx = 0; idx < size; idx++) {
        to[idx] = from[idx];
    }

    return dst;
}

void *memmove(void *dst, const void *src, size_t size)
{
    unsigned char *to = dst;
    const unsigned char *from = src;

    if ((uintptr_t)to <= (uintptr_t)from) {
        return memcpy(dst, src, size);
    }
    while (size > 0) {
        size--;
        to[size] = from[size];
    }

    return dst;
}

void *memset(void *dst, int value, size_t size)
{
    unsigned char *to = dst;
    size_t idx;

    for (idx = 0; idx < size; idx++) {
        to[idx] = (unsigned char)value;
    }

    return dst;
}

int memcmp(const void *a, const void *b, size_t size)
{
    const unsigned char *left = a;
    const unsigned char *right = b;
    size_t idx;

    for (idx = 0; idx < size; idx++) {
        if (left[idx] != right[idx]) {
            return left[idx] < right[idx] ? -1 : 1;
        }
    }

    return 0;
}

char *strstr(const char *text, const char *part)
{
    size_t size = strlen(part);

    for (;;) {
        if (strncmp(text, part, size) == 0) {
            return (char *)(uintptr_t)text;
        }
        if (*text == '\0') {
            return NULL;
        }
        text++;
    }
}
