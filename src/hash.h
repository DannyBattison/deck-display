#ifndef DD_HASH_H
#define DD_HASH_H

#include <stddef.h>
#include <wchar.h>

/* SHA-256 as 64 lowercase hex characters (plus NUL) using Windows' built-in crypto (bcrypt). Return 1 on success. */
int dd_sha256_hex(const void* data, size_t len, char out[65]);
int dd_sha256_file_hex(const wchar_t* path, char out[65]);

#endif
