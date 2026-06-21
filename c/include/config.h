#ifndef CLOUDPOS_CONFIG_H
#define CLOUDPOS_CONFIG_H

#include <stdint.h>

#define CLOUDPOS_DEFAULT_HOST "0.0.0.0"
#define CLOUDPOS_DEFAULT_PORT 9100
#define CLOUDPOS_DEFAULT_LOG_DIR "data/prints"
#define CLOUDPOS_DEFAULT_MODEL "TM-m30III"
#define CLOUDPOS_DEFAULT_NAME "Epson TM-m30III"
#define CLOUDPOS_DEFAULT_HTTP_HOST "0.0.0.0"
#define CLOUDPOS_DEFAULT_HTTP_PORT 9101
#define CLOUDPOS_DEFAULT_WEB_DIR "web"

typedef struct {
    char host[64];
    uint16_t port;
    char http_host[64];
    uint16_t http_port;
    char log_dir[512];
    char web_dir[512];
    char printer_model[64];
    char printer_name[64];
} cloudpos_config_t;

extern cloudpos_config_t g_config;

void config_load(void);

#endif
