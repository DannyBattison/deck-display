#define UNICODE
#define _UNICODE
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <bcrypt.h>
#include <stdlib.h>
#include "hash.h"

#ifndef NT_SUCCESS
#define NT_SUCCESS(s) (((NTSTATUS)(s)) >= 0)
#endif

static void to_hex(const unsigned char* d, char out[65]) {
    static const char hex[] = "0123456789abcdef";
    for (int i = 0; i < 32; i++) { out[i * 2] = hex[d[i] >> 4]; out[i * 2 + 1] = hex[d[i] & 15]; }
    out[64] = 0;
}

typedef struct { BCRYPT_ALG_HANDLE alg; BCRYPT_HASH_HANDLE h; PUCHAR obj; } Ctx;

static int ctx_open(Ctx* c) {
    DWORD objLen = 0, got = 0;
    c->alg = NULL; c->h = NULL; c->obj = NULL;
    if (!NT_SUCCESS(BCryptOpenAlgorithmProvider(&c->alg, BCRYPT_SHA256_ALGORITHM, NULL, 0))) return 0;
    if (!NT_SUCCESS(BCryptGetProperty(c->alg, BCRYPT_OBJECT_LENGTH, (PUCHAR)&objLen, sizeof objLen, &got, 0))) return 0;
    c->obj = (PUCHAR)malloc(objLen);
    if (!c->obj) return 0;
    return NT_SUCCESS(BCryptCreateHash(c->alg, &c->h, c->obj, objLen, NULL, 0, 0));
}

static void ctx_close(Ctx* c) {
    if (c->h) BCryptDestroyHash(c->h);
    if (c->alg) BCryptCloseAlgorithmProvider(c->alg, 0);
    free(c->obj);
}

int dd_sha256_hex(const void* data, size_t len, char out[65]) {
    Ctx c; unsigned char d[32]; int ok = 0;
    if (ctx_open(&c)) {
        ok = NT_SUCCESS(BCryptHashData(c.h, (PUCHAR)(len ? data : ""), (ULONG)len, 0)) &&
             NT_SUCCESS(BCryptFinishHash(c.h, d, sizeof d, 0));
        if (ok) to_hex(d, out);
    }
    ctx_close(&c);
    return ok;
}

int dd_sha256_file_hex(const wchar_t* path, char out[65]) {
    HANDLE f = CreateFileW(path, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
    if (f == INVALID_HANDLE_VALUE) return 0;
    Ctx c; unsigned char d[32]; static unsigned char buf[65536]; int ok = 0;
    if (ctx_open(&c)) {
        DWORD n; ok = 1;
        while (ReadFile(f, buf, sizeof buf, &n, NULL) && n) {
            if (!NT_SUCCESS(BCryptHashData(c.h, buf, n, 0))) { ok = 0; break; }
        }
        ok = ok && NT_SUCCESS(BCryptFinishHash(c.h, d, sizeof d, 0));
        if (ok) to_hex(d, out);
    }
    ctx_close(&c);
    CloseHandle(f);
    return ok;
}
