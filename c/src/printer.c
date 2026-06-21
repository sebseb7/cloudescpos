#include "printer.h"

#include "config.h"
#include "events.h"
#include "http.h"
#include "session.h"
#include "util.h"

#include <arpa/inet.h>
#include <errno.h>
#include <fcntl.h>
#include <netinet/in.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/select.h>
#include <sys/socket.h>
#include <unistd.h>

#define MAX_CLIENTS 64
#define READ_BUF_SIZE 65536

typedef struct {
    int fd;
    session_t session;
    char remote_ip[64];
    int remote_port;
} client_t;

static int s_listen_fd = -1;
static client_t s_clients[MAX_CLIENTS];

static void client_reset(int idx) {
    memset(&s_clients[idx], 0, sizeof(s_clients[idx]));
    s_clients[idx].fd = -1;
}

static int client_add(int fd, const char *remote_ip, int remote_port, const char *local_ip,
                      int local_port) {
    for (int i = 0; i < MAX_CLIENTS; i++) {
        if (s_clients[i].fd < 0) {
            s_clients[i].fd = fd;
            util_strlcpy(s_clients[i].remote_ip, remote_ip, sizeof(s_clients[i].remote_ip));
            s_clients[i].remote_port = remote_port;
            session_init(&s_clients[i].session, g_config.log_dir, remote_ip, remote_port, local_ip,
                         local_port, g_config.printer_model, g_config.printer_name);
            return i;
        }
    }
    return -1;
}

static void client_close(int idx, const char *reason, const char *error_msg) {
    if (s_clients[idx].fd < 0) {
        return;
    }
    char remote[96];
    snprintf(remote, sizeof(remote), "%s:%d", s_clients[idx].remote_ip, s_clients[idx].remote_port);

    if (session_close(&s_clients[idx].session, reason, error_msg)) {
        printf("[printer] disconnect %s (%s)\n", remote, reason ? reason : "close");
    }
    close(s_clients[idx].fd);
    client_reset(idx);
}

static int set_nonblock(int fd) {
    int flags = fcntl(fd, F_GETFL, 0);
    if (flags < 0) {
        return -1;
    }
    return fcntl(fd, F_SETFL, flags | O_NONBLOCK);
}

static int create_listen_socket(const char *host, uint16_t port) {
    int fd = socket(AF_INET, SOCK_STREAM, 0);
    if (fd < 0) {
        return -1;
    }

    int yes = 1;
    setsockopt(fd, SOL_SOCKET, SO_REUSEADDR, &yes, sizeof(yes));

    struct sockaddr_in addr;
    memset(&addr, 0, sizeof(addr));
    addr.sin_family = AF_INET;
    addr.sin_port = htons(port);
    if (inet_pton(AF_INET, host, &addr.sin_addr) != 1) {
        close(fd);
        return -1;
    }

    if (bind(fd, (struct sockaddr *)&addr, sizeof(addr)) != 0) {
        close(fd);
        return -1;
    }
    if (listen(fd, 64) != 0) {
        close(fd);
        return -1;
    }
    if (set_nonblock(fd) != 0) {
        close(fd);
        return -1;
    }
    return fd;
}

void printer_shutdown(void) {
    if (s_listen_fd >= 0) {
        close(s_listen_fd);
        s_listen_fd = -1;
    }
    for (int i = 0; i < MAX_CLIENTS; i++) {
        if (s_clients[i].fd >= 0) {
            client_close(i, "shutdown", NULL);
        }
    }
    http_shutdown();
}

int printer_serve(const char *host, uint16_t port, volatile sig_atomic_t *running) {
    for (int i = 0; i < MAX_CLIENTS; i++) {
        client_reset(i);
    }

    if (util_mkdir_p(g_config.log_dir) != 0) {
        fprintf(stderr, "[printer] failed to create log dir %s\n", g_config.log_dir);
        return -1;
    }

    s_listen_fd = create_listen_socket(host, port);
    if (s_listen_fd < 0) {
        if (errno == EADDRINUSE) {
            fprintf(stderr, "[printer] port %u is already in use — stop the other process or set "
                            "CLOUDPOS_PORT\n",
                    port);
        } else {
            perror("[printer] listen");
        }
        return -1;
    }

    printf("[printer] %s (%s) listening on %s:%u\n", g_config.printer_name, g_config.printer_model,
           host, port);
    printf("[printer] raw print data -> %s\n", g_config.log_dir);

    if (http_init(g_config.http_host, g_config.http_port, g_config.web_dir, g_config.log_dir) != 0) {
        if (errno == EADDRINUSE) {
            fprintf(stderr,
                    "[http] port %u is already in use — stop the other process or set CLOUDPOS_HTTP_PORT\n",
                    g_config.http_port);
        } else {
            perror("[http] listen");
        }
        printer_shutdown();
        return -1;
    }

    uint8_t buf[READ_BUF_SIZE];

    while (running && *running) {
        fd_set rfds;
        FD_ZERO(&rfds);
        int maxfd = s_listen_fd;
        FD_SET(s_listen_fd, &rfds);

        for (int i = 0; i < MAX_CLIENTS; i++) {
            if (s_clients[i].fd >= 0) {
                FD_SET(s_clients[i].fd, &rfds);
                if (s_clients[i].fd > maxfd) {
                    maxfd = s_clients[i].fd;
                }
            }
        }

        http_prepare_select(&rfds, &maxfd);

        struct timeval tv;
        tv.tv_sec = 1;
        tv.tv_usec = 0;
        int ready = select(maxfd + 1, &rfds, NULL, NULL, &tv);
        if (ready < 0) {
            if (errno == EINTR) {
                continue;
            }
            perror("[printer] select");
            break;
        }
        if (ready == 0) {
            events_keepalive();
            continue;
        }

        http_handle_select(&rfds);

        if (FD_ISSET(s_listen_fd, &rfds)) {
            while (1) {
                struct sockaddr_in peer;
                socklen_t plen = sizeof(peer);
                int cfd = accept(s_listen_fd, (struct sockaddr *)&peer, &plen);
                if (cfd < 0) {
                    if (errno == EAGAIN || errno == EWOULDBLOCK) {
                        break;
                    }
                    perror("[printer] accept");
                    break;
                }

                char remote_ip[64];
                inet_ntop(AF_INET, &peer.sin_addr, remote_ip, sizeof(remote_ip));
                int remote_port = ntohs(peer.sin_port);

                struct sockaddr_in local;
                socklen_t llen = sizeof(local);
                char local_ip[64] = "0.0.0.0";
                int local_port = (int)port;
                if (getsockname(cfd, (struct sockaddr *)&local, &llen) == 0) {
                    inet_ntop(AF_INET, &local.sin_addr, local_ip, sizeof(local_ip));
                    local_port = ntohs(local.sin_port);
                }

                if (set_nonblock(cfd) != 0) {
                    close(cfd);
                    continue;
                }

                if (client_add(cfd, remote_ip, remote_port, local_ip, local_port) < 0) {
                    fprintf(stderr, "[printer] too many clients, dropping %s:%d\n", remote_ip,
                            remote_port);
                    close(cfd);
                }
            }
        }

        for (int i = 0; i < MAX_CLIENTS; i++) {
            int fd = s_clients[i].fd;
            if (fd < 0 || !FD_ISSET(fd, &rfds)) {
                continue;
            }

            char remote[96];
            snprintf(remote, sizeof(remote), "%s:%d", s_clients[i].remote_ip,
                     s_clients[i].remote_port);

            while (1) {
                ssize_t n = read(fd, buf, sizeof(buf));
                if (n > 0) {
                    size_t before = s_clients[i].session.bytes_written;
                    if (session_write_raw(&s_clients[i].session, buf, (size_t)n) != 0) {
                        client_close(i, "error", "write failed");
                        break;
                    }
                    if (before == 0) {
                        printf("[printer] print %s -> %s\n", remote,
                               s_clients[i].session.session_dir);
                    }
                    printf("[printer] %s +%zd bytes (session %s, total %zu)\n", remote, n,
                           s_clients[i].session.session_id,
                           s_clients[i].session.bytes_written);
                    if (n < (ssize_t)sizeof(buf)) {
                        break;
                    }
                    continue;
                }
                if (n == 0) {
                    client_close(i, "end", NULL);
                    break;
                }
                if (errno == EAGAIN || errno == EWOULDBLOCK) {
                    break;
                }
                client_close(i, "error", strerror(errno));
                break;
            }
        }
    }

    printer_shutdown();
    return 0;
}
