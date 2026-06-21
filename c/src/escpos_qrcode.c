#include "escpos_qrcode.h"

#include "../vendor/qrcodegen.h"

#include <stdlib.h>
#include <string.h>

static enum qrcodegen_Ecc map_ecc(int ecc_param) {
    if (ecc_param >= 51) {
        return qrcodegen_Ecc_HIGH;
    }
    if (ecc_param >= 50) {
        return qrcodegen_Ecc_QUARTILE;
    }
    if (ecc_param >= 49) {
        return qrcodegen_Ecc_MEDIUM;
    }
    if (ecc_param >= 48) {
        return qrcodegen_Ecc_LOW;
    }
    switch (ecc_param) {
    case 0:
    case 1:
        return qrcodegen_Ecc_LOW;
    case 2:
        return qrcodegen_Ecc_MEDIUM;
    case 3:
        return qrcodegen_Ecc_QUARTILE;
    case 4:
        return qrcodegen_Ecc_HIGH;
    default:
        return qrcodegen_Ecc_MEDIUM;
    }
}

void escpos_parse_esc_z_params(const uint8_t params[5], int *module_size, int *ecc_param) {
    if (params[1] == 3) {
        *module_size = (params[2] >= 1 && params[2] <= 16) ? (int)params[2] : 4;
        *ecc_param = (int)params[4];
    } else {
        *module_size = (params[2] >= 1 && params[2] <= 16) ? (int)params[2] : 4;
        *ecc_param = (int)params[3];
    }
}

static void raster_set_pixel(uint8_t *data, int width_bytes, int x, int y) {
    size_t idx = (size_t)y * (size_t)width_bytes + (size_t)(x / 8);
    data[idx] |= (uint8_t)(0x80u >> (x % 8));
}

int escpos_qrcode_to_raster(const char *text, size_t text_len, int module_size, int ecc_param,
                            escpos_raster_t *out) {
    if (!text || text_len == 0 || !out || module_size <= 0) {
        return -1;
    }

    char *payload = malloc(text_len + 1);
    if (!payload) {
        return -1;
    }
    memcpy(payload, text, text_len);
    payload[text_len] = '\0';

    size_t buf_len = qrcodegen_BUFFER_LEN_FOR_VERSION(qrcodegen_VERSION_MAX);
    uint8_t *temp = malloc(buf_len);
    uint8_t *qrcode = malloc(buf_len);
    if (!temp || !qrcode) {
        free(payload);
        free(temp);
        free(qrcode);
        return -1;
    }

    bool ok = qrcodegen_encodeText(payload, temp, qrcode, map_ecc(ecc_param), qrcodegen_VERSION_MIN,
                                   qrcodegen_VERSION_MAX, qrcodegen_Mask_AUTO, true);
    free(payload);
    free(temp);
    if (!ok) {
        free(qrcode);
        return -1;
    }

    int modules = qrcodegen_getSize(qrcode);
    int width_dots = modules * module_size;
    int height_dots = modules * module_size;
    int width_bytes = (width_dots + 7) / 8;
    size_t data_len = (size_t)width_bytes * (size_t)height_dots;

    uint8_t *data = calloc(1, data_len);
    if (!data) {
        free(qrcode);
        return -1;
    }

    for (int my = 0; my < modules; my++) {
        for (int mx = 0; mx < modules; mx++) {
            if (!qrcodegen_getModule(qrcode, mx, my)) {
                continue;
            }
            for (int dy = 0; dy < module_size; dy++) {
                for (int dx = 0; dx < module_size; dx++) {
                    raster_set_pixel(data, width_bytes, mx * module_size + dx,
                                     my * module_size + dy);
                }
            }
        }
    }
    free(qrcode);

    memset(out, 0, sizeof(*out));
    out->data = data;
    out->data_len = data_len;
    out->width_bytes = width_bytes;
    out->height = height_dots;
    out->mode = 0;
    return 0;
}
