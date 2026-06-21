#ifndef CLOUDPOS_SESSION_H
#define CLOUDPOS_SESSION_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <time.h>

typedef struct {
    char log_dir[512];
    char remote_ip[64];
    int remote_port;
    char local_ip[64];
    int local_port;
    const char *printer_model;
    const char *printer_name;

    bool opened;
    bool closed;
    char session_id[16];
    char session_dir[768];
    int raw_fd;
    int events_fd;
    size_t bytes_written;
    int chunk_count;
    struct timespec started_at;
} session_t;

void session_init(session_t *s, const char *log_dir, const char *remote_ip, int remote_port,
                  const char *local_ip, int local_port, const char *printer_model,
                  const char *printer_name);
int session_write_raw(session_t *s, const uint8_t *data, size_t len);
bool session_close(session_t *s, const char *reason, const char *error_msg);

#endif
