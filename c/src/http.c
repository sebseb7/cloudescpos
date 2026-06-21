#include "http.h"

#include "config.h"
#include "events.h"
#include "util.h"

#include <arpa/inet.h>
#include <ctype.h>
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <netinet/in.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/select.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <unistd.h>

#define HTTP_READ_BUF 65536
#define HTTP_MAX_CLIENTS 32

typedef struct {
    int fd;
    int active;
    char buf[HTTP_READ_BUF];
    size_t len;
} http_client_t;

static int s_listen_fd = -1;
static char s_web_dir[512];
static char s_log_dir[512];
static http_client_t s_clients[HTTP_MAX_CLIENTS];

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

static void client_reset(http_client_t *c) {
    if (c->fd >= 0) {
        close(c->fd);
    }
    memset(c, 0, sizeof(*c));
    c->fd = -1;
}

static int client_add(int fd) {
    for (int i = 0; i < HTTP_MAX_CLIENTS; i++) {
        if (!s_clients[i].active) {
            memset(&s_clients[i], 0, sizeof(s_clients[i]));
            s_clients[i].fd = fd;
            s_clients[i].active = 1;
            return i;
        }
    }
    return -1;
}

static int write_all(int fd, const void *data, size_t len) {
    const char *p = data;
    while (len > 0) {
        ssize_t n = write(fd, p, len);
        if (n < 0) {
            if (errno == EINTR) {
                continue;
            }
            return -1;
        }
        if (n == 0) {
            return -1;
        }
        p += (size_t)n;
        len -= (size_t)n;
    }
    return 0;
}

static void send_response(int fd, int status, const char *content_type, const char *body,
                          size_t body_len) {
    char header[512];
    const char *status_text = status == 200 ? "OK" : "Not Found";
    int hlen = snprintf(header, sizeof(header),
                        "HTTP/1.1 %d %s\r\n"
                        "Content-Type: %s\r\n"
                        "Content-Length: %zu\r\n"
                        "Cache-Control: no-cache\r\n"
                        "Connection: close\r\n"
                        "\r\n",
                        status, status_text, content_type, body_len);
    (void)write_all(fd, header, (size_t)hlen);
    if (body && body_len > 0) {
        (void)write_all(fd, body, body_len);
    }
}

static void send_file(int fd, const char *path, const char *content_type) {
    FILE *f = fopen(path, "rb");
    if (!f) {
        send_response(fd, 404, "text/plain", "not found", 9);
        return;
    }
    if (fseek(f, 0, SEEK_END) != 0) {
        fclose(f);
        send_response(fd, 404, "text/plain", "not found", 9);
        return;
    }
    long len = ftell(f);
    if (len < 0) {
        fclose(f);
        send_response(fd, 404, "text/plain", "not found", 9);
        return;
    }
    rewind(f);
    char *data = malloc((size_t)len);
    if (!data) {
        fclose(f);
        send_response(fd, 500, "text/plain", "error", 5);
        return;
    }
    if (fread(data, 1, (size_t)len, f) != (size_t)len) {
        free(data);
        fclose(f);
        send_response(fd, 500, "text/plain", "error", 5);
        return;
    }
    fclose(f);
    send_response(fd, 200, content_type, data, (size_t)len);
    free(data);
}

static int request_complete(const char *buf, size_t len) {
    for (size_t i = 0; i + 3 < len; i++) {
        if (buf[i] == '\r' && buf[i + 1] == '\n' && buf[i + 2] == '\r' && buf[i + 3] == '\n') {
            return 1;
        }
    }
    return 0;
}

static void url_decode(char *s) {
    char *src = s;
    char *dst = s;
    while (*src) {
        if (*src == '%' && isxdigit((unsigned char)src[1]) && isxdigit((unsigned char)src[2])) {
            char hex[3] = {src[1], src[2], '\0'};
            *dst++ = (char)strtol(hex, NULL, 16);
            src += 3;
        } else if (*src == '+') {
            *dst++ = ' ';
            src++;
        } else {
            *dst++ = *src++;
        }
    }
    *dst = '\0';
}

static void append_receipt_json(char *out, size_t outlen, size_t *used, const char *dirname,
                                const char *log_dir) {
    char meta_path[896];
    char png_path[896];
    snprintf(meta_path, sizeof(meta_path), "%s/%s/meta.json", log_dir, dirname);
    snprintf(png_path, sizeof(png_path), "%s/%s/receipt.png", log_dir, dirname);

    struct stat st;
    if (stat(png_path, &st) != 0) {
        return;
    }

    char session_id[16] = "";
    char started_at[40] = "";
    char closed_at[40] = "";
    size_t total_bytes = 0;

    FILE *meta = fopen(meta_path, "r");
    if (meta) {
        char meta_buf[1024];
        size_t n = fread(meta_buf, 1, sizeof(meta_buf) - 1, meta);
        meta_buf[n] = '\0';
        fclose(meta);

        char *p = strstr(meta_buf, "\"sessionId\"");
        if (p) {
            sscanf(p, "\"sessionId\"%*[^\"]\"%15[^\"]\"", session_id);
        }
        p = strstr(meta_buf, "\"startedAt\"");
        if (p) {
            sscanf(p, "\"startedAt\"%*[^\"]\"%39[^\"]\"", started_at);
        }
        p = strstr(meta_buf, "\"closedAt\"");
        if (p) {
            sscanf(p, "\"closedAt\"%*[^\"]\"%39[^\"]\"", closed_at);
        }
        p = strstr(meta_buf, "\"totalBytes\"");
        if (p) {
            sscanf(p, "\"totalBytes\"%*[: ]%zu", &total_bytes);
        }
    }

    if (!session_id[0]) {
        util_basename((char *)dirname, session_id, sizeof(session_id));
    }

    char item[1024];
    snprintf(item, sizeof(item),
             "%s{\"id\":\"%s\",\"sessionId\":\"%s\",\"pngUrl\":\"/receipts/%s/"
             "receipt.png\",\"startedAt\":\"%s\",\"closedAt\":\"%s\",\"totalBytes\":%zu}",
             *used > 1 ? "," : "", dirname, session_id, dirname, started_at, closed_at,
             total_bytes);
    size_t item_len = strlen(item);
    if (*used + item_len + 2 >= outlen) {
        return;
    }
    memcpy(out + *used, item, item_len);
    *used += item_len;
}

static void handle_api_receipts(int fd) {
    char latest_dir[256] = "";
    time_t latest_mtime = 0;

    DIR *dir = opendir(s_log_dir);
    if (dir) {
        struct dirent *ent;
        while ((ent = readdir(dir)) != NULL) {
            if (ent->d_name[0] == '.') {
                continue;
            }
            char png_path[896];
            snprintf(png_path, sizeof(png_path), "%s/%s/receipt.png", s_log_dir, ent->d_name);
            struct stat st;
            if (stat(png_path, &st) != 0) {
                continue;
            }
            if (latest_dir[0] == '\0' || st.st_mtime > latest_mtime) {
                util_strlcpy(latest_dir, ent->d_name, sizeof(latest_dir));
                latest_mtime = st.st_mtime;
            }
        }
        closedir(dir);
    }

    char body[2048];
    size_t used = 0;
    body[used++] = '[';
    if (latest_dir[0] != '\0') {
        append_receipt_json(body, sizeof(body), &used, latest_dir, s_log_dir);
    }
    body[used++] = ']';
    body[used] = '\0';
    send_response(fd, 200, "application/json; charset=utf-8", body, used);
}

static int handle_request(int fd, const char *raw) {
    char method[16] = {0};
    char path[512] = {0};
    if (sscanf(raw, "%15s %511s", method, path) < 2) {
        send_response(fd, 400, "text/plain", "bad request", 11);
        return 0;
    }

    char *q = strchr(path, '?');
    if (q) {
        *q = '\0';
    }

    if (strcmp(method, "GET") != 0) {
        send_response(fd, 405, "text/plain", "method not allowed", 16);
        return 0;
    }

    if (strcmp(path, "/events") == 0) {
        char header[256];
        int hlen = snprintf(header, sizeof(header),
                            "HTTP/1.1 200 OK\r\n"
                            "Content-Type: text/event-stream\r\n"
                            "Cache-Control: no-cache\r\n"
                            "X-Accel-Buffering: no\r\n"
                            "Connection: keep-alive\r\n"
                            "\r\n");
        if (write_all(fd, header, (size_t)hlen) != 0) {
            return 0;
        }
        events_subscribe(fd);
        return 1;
    }

    if (strcmp(path, "/api/receipts") == 0) {
        handle_api_receipts(fd);
        return 0;
    }

    if (strcmp(path, "/") == 0 || strcmp(path, "/index.html") == 0) {
        char index_path[768];
        snprintf(index_path, sizeof(index_path), "%s/index.html", s_web_dir);
        send_file(fd, index_path, "text/html; charset=utf-8");
        return 0;
    }

    if (strncmp(path, "/receipts/", 10) == 0) {
        const char *rest = path + 10;
        if (strstr(rest, "..") != NULL) {
            send_response(fd, 404, "text/plain", "not found", 9);
            return 0;
        }
        char dirname[256];
        util_strlcpy(dirname, rest, sizeof(dirname));
        char *slash = strchr(dirname, '/');
        if (!slash || strcmp(slash, "/receipt.png") != 0) {
            send_response(fd, 404, "text/plain", "not found", 9);
            return 0;
        }
        *slash = '\0';
        url_decode(dirname);

        char png_path[896];
        snprintf(png_path, sizeof(png_path), "%s/%s/receipt.png", s_log_dir, dirname);
        send_file(fd, png_path, "image/png");
        return 0;
    }

    send_response(fd, 404, "text/plain", "not found", 9);
    return 0;
}

static void client_release(int idx) {
    s_clients[idx].active = 0;
    s_clients[idx].len = 0;
    s_clients[idx].fd = -1;
}

static void client_close(int idx) {
    if (s_clients[idx].fd >= 0) {
        close(s_clients[idx].fd);
    }
    client_reset(&s_clients[idx]);
}

static void client_handle(int idx) {
    http_client_t *c = &s_clients[idx];
    while (c->len < sizeof(c->buf) - 1) {
        ssize_t n = read(c->fd, c->buf + c->len, sizeof(c->buf) - 1 - c->len);
        if (n > 0) {
            c->len += (size_t)n;
            c->buf[c->len] = '\0';
            if (!request_complete(c->buf, c->len)) {
                if (n < 4096) {
                    break;
                }
                continue;
            }
            if (handle_request(c->fd, c->buf)) {
                client_release(idx);
            } else {
                client_close(idx);
            }
            return;
        }
        if (n == 0) {
            client_close(idx);
            return;
        }
        if (errno == EAGAIN || errno == EWOULDBLOCK) {
            return;
        }
        client_close(idx);
        return;
    }
}

int http_init(const char *host, uint16_t port, const char *web_dir, const char *log_dir) {
    util_strlcpy(s_web_dir, web_dir, sizeof(s_web_dir));
    util_strlcpy(s_log_dir, log_dir, sizeof(s_log_dir));
    events_init();

    for (int i = 0; i < HTTP_MAX_CLIENTS; i++) {
        client_reset(&s_clients[i]);
    }

    s_listen_fd = create_listen_socket(host, port);
    if (s_listen_fd < 0) {
        return -1;
    }
    printf("[http] receipt viewer http://%s:%u\n", host, port);
    return 0;
}

void http_shutdown(void) {
    if (s_listen_fd >= 0) {
        close(s_listen_fd);
        s_listen_fd = -1;
    }
    for (int i = 0; i < HTTP_MAX_CLIENTS; i++) {
        if (s_clients[i].active) {
            client_close(i);
        }
    }
    events_shutdown();
}

void http_prepare_select(fd_set *rfds, int *max_fd) {
    if (s_listen_fd >= 0) {
        FD_SET(s_listen_fd, rfds);
        if (s_listen_fd > *max_fd) {
            *max_fd = s_listen_fd;
        }
    }
    for (int i = 0; i < HTTP_MAX_CLIENTS; i++) {
        if (!s_clients[i].active) {
            continue;
        }
        FD_SET(s_clients[i].fd, rfds);
        if (s_clients[i].fd > *max_fd) {
            *max_fd = s_clients[i].fd;
        }
    }
    events_prepare_select(rfds, max_fd);
}

void http_handle_select(const fd_set *rfds) {
    if (s_listen_fd >= 0 && FD_ISSET(s_listen_fd, rfds)) {
        while (1) {
            int cfd = accept(s_listen_fd, NULL, NULL);
            if (cfd < 0) {
                if (errno == EAGAIN || errno == EWOULDBLOCK) {
                    break;
                }
                perror("[http] accept");
                break;
            }
            if (set_nonblock(cfd) != 0 || client_add(cfd) < 0) {
                close(cfd);
            }
        }
    }

    for (int i = 0; i < HTTP_MAX_CLIENTS; i++) {
        if (!s_clients[i].active) {
            continue;
        }
        if (FD_ISSET(s_clients[i].fd, rfds)) {
            client_handle(i);
        }
    }

    events_handle_select(rfds);
}
