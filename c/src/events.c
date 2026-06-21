#include "events.h"

#include <errno.h>
#include <stdio.h>
#include <string.h>
#include <strings.h>
#include <sys/socket.h>
#include <time.h>
#include <unistd.h>

#define MAX_SSE_CLIENTS 32

typedef struct {
    int fd;
    int active;
} sse_client_t;

static sse_client_t s_clients[MAX_SSE_CLIENTS];

void events_init(void) {
    memset(s_clients, 0, sizeof(s_clients));
    for (int i = 0; i < MAX_SSE_CLIENTS; i++) {
        s_clients[i].fd = -1;
    }
}

void events_shutdown(void) {
    for (int i = 0; i < MAX_SSE_CLIENTS; i++) {
        if (s_clients[i].active) {
            close(s_clients[i].fd);
            s_clients[i].fd = -1;
            s_clients[i].active = 0;
        }
    }
}

void events_subscribe(int fd) {
    for (int i = 0; i < MAX_SSE_CLIENTS; i++) {
        if (!s_clients[i].active) {
            s_clients[i].fd = fd;
            s_clients[i].active = 1;
            dprintf(fd, ": connected\n\n");
            return;
        }
    }
    close(fd);
}

void events_unsubscribe(int fd) {
    for (int i = 0; i < MAX_SSE_CLIENTS; i++) {
        if (s_clients[i].active && s_clients[i].fd == fd) {
            close(s_clients[i].fd);
            s_clients[i].fd = -1;
            s_clients[i].active = 0;
            return;
        }
    }
}

void events_prepare_select(fd_set *rfds, int *max_fd) {
    for (int i = 0; i < MAX_SSE_CLIENTS; i++) {
        if (!s_clients[i].active) {
            continue;
        }
        FD_SET(s_clients[i].fd, rfds);
        if (s_clients[i].fd > *max_fd) {
            *max_fd = s_clients[i].fd;
        }
    }
}

void events_handle_fd(int fd) {
    char buf[64];
    ssize_t n = recv(fd, buf, sizeof(buf), MSG_DONTWAIT);
    if (n == 0) {
        events_unsubscribe(fd);
        return;
    }
    if (n < 0 && errno != EAGAIN && errno != EWOULDBLOCK) {
        events_unsubscribe(fd);
    }
}

void events_handle_select(const fd_set *rfds) {
    for (int i = 0; i < MAX_SSE_CLIENTS; i++) {
        if (s_clients[i].active && FD_ISSET(s_clients[i].fd, rfds)) {
            events_handle_fd(s_clients[i].fd);
        }
    }
}

void events_emit_receipt(const receipt_event_t *receipt) {
    if (!receipt) {
        return;
    }
    char payload[1024];
    snprintf(payload, sizeof(payload),
             "{\"id\":\"%s\",\"sessionId\":\"%s\",\"pngUrl\":\"%s\",\"startedAt\":\"%s\","
             "\"closedAt\":\"%s\",\"totalBytes\":%zu}",
             receipt->id, receipt->session_id, receipt->png_url,
             receipt->started_at[0] ? receipt->started_at : "",
             receipt->closed_at[0] ? receipt->closed_at : "", receipt->total_bytes);

    char message[1200];
    snprintf(message, sizeof(message), "event: receipt\ndata: %s\n\n", payload);

    for (int i = 0; i < MAX_SSE_CLIENTS; i++) {
        if (!s_clients[i].active) {
            continue;
        }
        if (write(s_clients[i].fd, message, strlen(message)) < 0) {
            events_unsubscribe(s_clients[i].fd);
        }
    }
}

void events_keepalive(void) {
    static time_t last_ping = 0;
    time_t now = time(NULL);
    if (now - last_ping < 15) {
        return;
    }
    last_ping = now;

    const char *ping = ": ping\n\n";
    size_t ping_len = strlen(ping);
    for (int i = 0; i < MAX_SSE_CLIENTS; i++) {
        if (!s_clients[i].active) {
            continue;
        }
        if (write(s_clients[i].fd, ping, ping_len) < 0) {
            events_unsubscribe(s_clients[i].fd);
        }
    }
}
