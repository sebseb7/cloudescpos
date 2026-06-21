#ifndef CLOUDPOS_UTIL_H
#define CLOUDPOS_UTIL_H

#include <stddef.h>
#include <stdint.h>
#include <time.h>

void util_strlcpy(char *dst, const char *src, size_t size);
void util_basename(const char *path, char *out, size_t outlen);
void util_timespec_iso(const struct timespec *ts, char *buf, size_t buflen);
void util_now_iso(char *buf, size_t buflen);
void util_session_timestamp(char *buf, size_t buflen, const struct timespec *ts);
int util_mkdir_p(const char *path);
int util_random_hex(char *out, size_t outlen, size_t nbytes);

#endif
