#include "util.h"

#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

void util_strlcpy(char *dst, const char *src, size_t size) {
    if (size == 0) {
        return;
    }
    snprintf(dst, size, "%s", src ? src : "");
}

void util_basename(const char *path, char *out, size_t outlen) {
    if (!path || outlen == 0) {
        return;
    }
    const char *slash = strrchr(path, '/');
    util_strlcpy(out, slash ? slash + 1 : path, outlen);
}

void util_timespec_iso(const struct timespec *ts, char *buf, size_t buflen) {
    struct tm tm;
    gmtime_r(&ts->tv_sec, &tm);
    int ms = (int)(ts->tv_nsec / 1000000L);
    snprintf(buf, buflen, "%04d-%02d-%02dT%02d:%02d:%02d.%03dZ", tm.tm_year + 1900,
             tm.tm_mon + 1, tm.tm_mday, tm.tm_hour, tm.tm_min, tm.tm_sec, ms);
}

void util_now_iso(char *buf, size_t buflen) {
    struct timespec ts;
    clock_gettime(CLOCK_REALTIME, &ts);
    util_timespec_iso(&ts, buf, buflen);
}

void util_session_timestamp(char *buf, size_t buflen, const struct timespec *ts) {
    struct tm tm;
    localtime_r(&ts->tv_sec, &tm);
    snprintf(buf, buflen, "%04d%02d%02d_%02d%02d%02d%03ld", tm.tm_year + 1900, tm.tm_mon + 1,
             tm.tm_mday, tm.tm_hour, tm.tm_min, tm.tm_sec, ts->tv_nsec / 1000000L);
}

int util_mkdir_p(const char *path) {
    char tmp[512];
    util_strlcpy(tmp, path, sizeof(tmp));
    size_t len = strlen(tmp);
    if (len == 0) {
        return -1;
    }
    if (tmp[len - 1] == '/') {
        tmp[len - 1] = '\0';
    }

    for (char *p = tmp + 1; *p; p++) {
        if (*p == '/') {
            *p = '\0';
            if (mkdir(tmp, 0755) != 0 && errno != EEXIST) {
                return -1;
            }
            *p = '/';
        }
    }
    if (mkdir(tmp, 0755) != 0 && errno != EEXIST) {
        return -1;
    }
    return 0;
}

int util_random_hex(char *out, size_t outlen, size_t nbytes) {
    if (outlen < nbytes * 2 + 1 || nbytes > 32) {
        return -1;
    }
    int fd = open("/dev/urandom", O_RDONLY);
    if (fd < 0) {
        return -1;
    }
    uint8_t buf[32];
    ssize_t n = read(fd, buf, (ssize_t)nbytes);
    close(fd);
    if (n != (ssize_t)nbytes) {
        return -1;
    }
    static const char hex[] = "0123456789abcdef";
    for (size_t i = 0; i < nbytes; i++) {
        out[i * 2] = hex[(buf[i] >> 4) & 0xF];
        out[i * 2 + 1] = hex[buf[i] & 0xF];
    }
    out[nbytes * 2] = '\0';
    return 0;
}
