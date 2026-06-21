#ifndef CLOUDPOS_ESCPOS_QRCODE_H
#define CLOUDPOS_ESCPOS_QRCODE_H

#include "escpos.h"

#include <stddef.h>

int escpos_qrcode_to_raster(const char *text, size_t text_len, int module_size, int ecc_param,
                            escpos_raster_t *out);
void escpos_parse_esc_z_params(const uint8_t params[5], int *module_size, int *ecc_param);

#endif
