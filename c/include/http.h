#ifndef CLOUDPOS_HTTP_H
#define CLOUDPOS_HTTP_H

#include <stdint.h>
#include <sys/select.h>

int http_init(const char *host, uint16_t port, const char *web_dir, const char *log_dir);
void http_shutdown(void);
void http_prepare_select(fd_set *rfds, int *max_fd);
void http_handle_select(const fd_set *rfds);

#endif
