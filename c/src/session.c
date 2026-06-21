#include "session.h"

#include "events.h"
#include "render.h"
#include "util.h"

#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

static void safe_remote(const char *ip, int port, char *out, size_t outlen) {
    size_t j = 0;
    for (size_t i = 0; ip && ip[i] && j + 1 < outlen; i++) {
        out[j++] = ip[i] == ':' ? '-' : ip[i];
    }
    snprintf(out + j, outlen - j, "_%d", port);
}

static int session_open(session_t *s) {
    if (s->opened) {
        return 0;
    }

    clock_gettime(CLOCK_REALTIME, &s->started_at);
    if (util_random_hex(s->session_id, sizeof(s->session_id), 4) != 0) {
        return -1;
    }

    char ts[32];
    util_session_timestamp(ts, sizeof(ts), &s->started_at);
    char remote[128];
    safe_remote(s->remote_ip, s->remote_port, remote, sizeof(remote));

    snprintf(s->session_dir, sizeof(s->session_dir), "%s/%s_%s_%s", s->log_dir, ts, remote,
             s->session_id);
    if (util_mkdir_p(s->session_dir) != 0) {
        return -1;
    }

    char raw_path[896];
    char events_path[896];
    snprintf(raw_path, sizeof(raw_path), "%s/raw.bin", s->session_dir);
    snprintf(events_path, sizeof(events_path), "%s/events.jsonl", s->session_dir);

    s->raw_fd = open(raw_path, O_CREAT | O_WRONLY | O_APPEND, 0644);
    s->events_fd = open(events_path, O_CREAT | O_WRONLY | O_APPEND, 0644);
    if (s->raw_fd < 0 || s->events_fd < 0) {
        if (s->raw_fd >= 0) {
            close(s->raw_fd);
        }
        if (s->events_fd >= 0) {
            close(s->events_fd);
        }
        return -1;
    }

    s->opened = true;

    char iso[40];
    util_now_iso(iso, sizeof(iso));
    dprintf(s->events_fd,
            "{\"ts\":\"%s\",\"type\":\"connect\",\"bytesWritten\":0,\"chunkCount\":0,"
            "\"remote\":\"%s:%d\",\"local\":\"%s:%d\",\"printerModel\":\"%s\","
            "\"printerName\":\"%s\"}\n",
            iso, s->remote_ip, s->remote_port, s->local_ip, s->local_port, s->printer_model,
            s->printer_name);
    return 0;
}

static void log_event(session_t *s, const char *type, const char *extra_json) {
    char iso[40];
    util_now_iso(iso, sizeof(iso));
    if (extra_json && *extra_json) {
        dprintf(s->events_fd,
                "{\"ts\":\"%s\",\"type\":\"%s\",\"bytesWritten\":%zu,\"chunkCount\":%d,%s}\n", iso,
                type, s->bytes_written, s->chunk_count, extra_json);
    } else {
        dprintf(s->events_fd,
                "{\"ts\":\"%s\",\"type\":\"%s\",\"bytesWritten\":%zu,\"chunkCount\":%d}\n", iso,
                type, s->bytes_written, s->chunk_count);
    }
}

void session_init(session_t *s, const char *log_dir, const char *remote_ip, int remote_port,
                  const char *local_ip, int local_port, const char *printer_model,
                  const char *printer_name) {
    memset(s, 0, sizeof(*s));
    util_strlcpy(s->log_dir, log_dir, sizeof(s->log_dir));
    util_strlcpy(s->remote_ip, remote_ip, sizeof(s->remote_ip));
    s->remote_port = remote_port;
    util_strlcpy(s->local_ip, local_ip, sizeof(s->local_ip));
    s->local_port = local_port;
    s->printer_model = printer_model;
    s->printer_name = printer_name;
    s->raw_fd = -1;
    s->events_fd = -1;
    clock_gettime(CLOCK_REALTIME, &s->started_at);
}

int session_write_raw(session_t *s, const uint8_t *data, size_t len) {
    if (s->closed || len == 0) {
        return 0;
    }
    if (session_open(s) != 0) {
        return -1;
    }

    ssize_t n = write(s->raw_fd, data, len);
    if (n < 0 || (size_t)n != len) {
        return -1;
    }

    size_t offset = s->bytes_written;
    s->bytes_written += len;
    s->chunk_count++;

    char extra[128];
    snprintf(extra, sizeof(extra), "\"chunkBytes\":%zu,\"chunkIndex\":%d,\"offset\":%zu", len,
             s->chunk_count, offset);
    log_event(s, "data", extra);
    return 0;
}

bool session_close(session_t *s, const char *reason, const char *error_msg) {
    if (s->closed) {
        return false;
    }
    s->closed = true;

    if (!s->opened || s->bytes_written == 0) {
        return false;
    }

    struct timespec ended;
    clock_gettime(CLOCK_REALTIME, &ended);
    long duration_ms =
        (long)((ended.tv_sec - s->started_at.tv_sec) * 1000L +
               (ended.tv_nsec - s->started_at.tv_nsec) / 1000000L);

    char started_full[32];
    char closed_iso[32];
    util_timespec_iso(&s->started_at, started_full, sizeof(started_full));
    util_timespec_iso(&ended, closed_iso, sizeof(closed_iso));

    char extra[256];
    snprintf(extra, sizeof(extra),
             "\"reason\":\"%s\",\"error\":%s,\"totalBytes\":%zu,\"durationMs\":%ld",
             reason ? reason : "close", error_msg ? "null" : "null", s->bytes_written,
             duration_ms);
    if (error_msg) {
        snprintf(extra, sizeof(extra),
                 "\"reason\":\"%s\",\"error\":\"%s\",\"totalBytes\":%zu,\"durationMs\":%ld",
                 reason ? reason : "close", error_msg, s->bytes_written, duration_ms);
    }
    log_event(s, "close", extra);

    char meta_path[896];
    snprintf(meta_path, sizeof(meta_path), "%s/meta.json", s->session_dir);
    FILE *meta = fopen(meta_path, "w");
    if (meta) {
        if (error_msg) {
            fprintf(meta,
                    "{\n"
                    "  \"sessionId\": \"%s\",\n"
                    "  \"startedAt\": \"%s\",\n"
                    "  \"closedAt\": \"%s\",\n"
                    "  \"reason\": \"%s\",\n"
                    "  \"error\": \"%s\",\n"
                    "  \"totalBytes\": %zu,\n"
                    "  \"chunkCount\": %d,\n"
                    "  \"durationMs\": %ld\n"
                    "}\n",
                    s->session_id, started_full, closed_iso, reason ? reason : "close", error_msg,
                    s->bytes_written, s->chunk_count, duration_ms);
        } else {
            fprintf(meta,
                    "{\n"
                    "  \"sessionId\": \"%s\",\n"
                    "  \"startedAt\": \"%s\",\n"
                    "  \"closedAt\": \"%s\",\n"
                    "  \"reason\": \"%s\",\n"
                    "  \"error\": null,\n"
                    "  \"totalBytes\": %zu,\n"
                    "  \"chunkCount\": %d,\n"
                    "  \"durationMs\": %ld\n"
                    "}\n",
                    s->session_id, started_full, closed_iso, reason ? reason : "close",
                    s->bytes_written, s->chunk_count, duration_ms);
        }
        fclose(meta);
    }

    close(s->raw_fd);
    close(s->events_fd);
    s->raw_fd = -1;
    s->events_fd = -1;

    char png_path[896];
    if (render_session_to_png(s->session_dir, png_path, sizeof(png_path)) == 0) {
        printf("[printer] rendered %s\n", png_path);
        receipt_event_t evt;
        memset(&evt, 0, sizeof(evt));
        util_basename(s->session_dir, evt.id, sizeof(evt.id));
        util_strlcpy(evt.session_id, s->session_id, sizeof(evt.session_id));
        snprintf(evt.png_url, sizeof(evt.png_url), "/receipts/%s/receipt.png", evt.id);
        util_strlcpy(evt.started_at, started_full, sizeof(evt.started_at));
        util_strlcpy(evt.closed_at, closed_iso, sizeof(evt.closed_at));
        evt.total_bytes = s->bytes_written;
        events_emit_receipt(&evt);
    } else {
        fprintf(stderr, "[printer] render failed for %s\n", s->session_dir);
    }

    return true;
}
