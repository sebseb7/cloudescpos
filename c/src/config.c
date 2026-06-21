#include "config.h"
#include "util.h"
#include <stdlib.h>
#include <string.h>

cloudpos_config_t g_config;

static int env_u16(const char *name, uint16_t fallback) {
    const char *v = getenv(name);
    if (!v || !*v) {
        return fallback;
    }
    long n = strtol(v, NULL, 10);
    if (n <= 0 || n > 65535) {
        return fallback;
    }
    return (uint16_t)n;
}

void config_load(void) {
    const char *host = getenv("CLOUDPOS_HOST");
    const char *log_dir = getenv("CLOUDPOS_LOG_DIR");
    const char *model = getenv("CLOUDPOS_PRINTER_MODEL");
    const char *name = getenv("CLOUDPOS_PRINTER_NAME");

    util_strlcpy(g_config.host, host && *host ? host : CLOUDPOS_DEFAULT_HOST, sizeof(g_config.host));
    g_config.port = (uint16_t)env_u16("CLOUDPOS_PORT", CLOUDPOS_DEFAULT_PORT);
    util_strlcpy(g_config.log_dir, log_dir && *log_dir ? log_dir : CLOUDPOS_DEFAULT_LOG_DIR,
                 sizeof(g_config.log_dir));
    const char *http_host = getenv("CLOUDPOS_HTTP_HOST");
    const char *web_dir = getenv("CLOUDPOS_WEB_DIR");
    util_strlcpy(g_config.http_host,
                 http_host && *http_host ? http_host : CLOUDPOS_DEFAULT_HTTP_HOST,
                 sizeof(g_config.http_host));
    g_config.http_port = (uint16_t)env_u16("CLOUDPOS_HTTP_PORT", CLOUDPOS_DEFAULT_HTTP_PORT);
    util_strlcpy(g_config.web_dir, web_dir && *web_dir ? web_dir : CLOUDPOS_DEFAULT_WEB_DIR,
                 sizeof(g_config.web_dir));
    util_strlcpy(g_config.printer_model, model && *model ? model : CLOUDPOS_DEFAULT_MODEL,
                 sizeof(g_config.printer_model));
    util_strlcpy(g_config.printer_name, name && *name ? name : CLOUDPOS_DEFAULT_NAME,
                 sizeof(g_config.printer_name));
}
