#ifndef CLOUDPOS_EVENTS_H
#define CLOUDPOS_EVENTS_H

#include <stddef.h>
#include <sys/select.h>

typedef struct {
    char id[256];
    char session_id[16];
    char png_url[320];
    char started_at[40];
    char closed_at[40];
    size_t total_bytes;
} receipt_event_t;

void events_init(void);
void events_shutdown(void);
void events_subscribe(int fd);
void events_unsubscribe(int fd);
void events_prepare_select(fd_set *rfds, int *max_fd);
void events_handle_select(const fd_set *rfds);
void events_emit_receipt(const receipt_event_t *receipt);
void events_keepalive(void);

#endif
