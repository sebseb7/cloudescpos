#ifndef CLOUDPOS_PRINTER_H
#define CLOUDPOS_PRINTER_H

#include <signal.h>
#include <stdint.h>

int printer_serve(const char *host, uint16_t port, volatile sig_atomic_t *running);
void printer_shutdown(void);

#endif
