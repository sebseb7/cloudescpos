#include "config.h"
#include "http.h"
#include "network.h"
#include "printer.h"

#include <signal.h>
#include <stdio.h>
#include <stdlib.h>

static volatile sig_atomic_t g_running = 1;

static void on_signal(int sig) {
    (void)sig;
    g_running = 0;
    printer_shutdown();
    http_shutdown();
}

int main(void) {
    signal(SIGINT, on_signal);
    signal(SIGTERM, on_signal);

    config_load();

    char ips[8][64];
    int ip_count = network_local_ips(ips, 8);

    printf("\n");
    printf("  Cloud POS printer simulator — Epson TM-m30III (development only) [C]\n");
    printf("  ───────────────────────────────────────────────────────────────────\n");
    printf("  Model:      %s\n", g_config.printer_model);
    printf("  Listening:  tcp://%s:%u\n", g_config.host, g_config.port);
    for (int i = 0; i < ip_count; i++) {
        printf("  Client IP:  %s\n", ips[i]);
    }
    printf("  Port:       %u\n", g_config.port);
    printf("  Log dir:    %s\n", g_config.log_dir);
    if (ip_count > 0) {
        printf("  Viewer:     http://%s:%u\n", ips[0], g_config.http_port);
    }
    printf("\n");
    printf("  Point your POS at one of the Client IP addresses above, port %u.\n", g_config.port);
    printf("  Open the Viewer URL in a browser to watch receipts live.\n");
    printf("\n");

    if (!g_running) {
        return 0;
    }

    int rc = printer_serve(g_config.host, g_config.port, &g_running);
    return rc == 0 ? 0 : 1;
}
