#ifndef CLOUDPOS_ESCPOS_H
#define CLOUDPOS_ESCPOS_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define ESCPOS_PAPER_WIDTH 576
#define ESCPOS_SCALE 1
#define ESCPOS_DEFAULT_LINE_SPACING 30

typedef enum { ESCPOS_FONT_A = 0, ESCPOS_FONT_B = 1, ESCPOS_FONT_C = 2 } escpos_font_id_t;

typedef struct {
    escpos_font_id_t font;
    bool bold;
    bool double_width;
    bool double_height;
    bool underline;
    int align;
    int line_spacing;
} escpos_style_t;

typedef struct {
    escpos_style_t style;
    char *text;
    size_t text_len;
} escpos_span_t;

typedef struct {
    uint8_t *data;
    size_t data_len;
    int width_bytes;
    int height;
    int mode;
} escpos_raster_t;

typedef struct {
    int align;
    int line_spacing;
    bool blank;
    escpos_span_t *spans;
    size_t span_count;
    size_t span_cap;
    escpos_raster_t *raster;
} escpos_line_t;

typedef struct {
    escpos_line_t *lines;
    size_t line_count;
} escpos_doc_t;

typedef struct {
    int width;
    int height;
    int cols;
} escpos_font_metrics_t;

escpos_font_metrics_t escpos_font_metrics(escpos_font_id_t font);
void escpos_doc_free(escpos_doc_t *doc);
int escpos_parse(const uint8_t *data, size_t len, escpos_doc_t *out);
int escpos_measure_span_width(const escpos_span_t *span);
int escpos_measure_line_height(const escpos_line_t *line);
int escpos_measure_line_width(const escpos_line_t *line);
int escpos_raster_width_dots(const escpos_raster_t *raster);
int escpos_raster_height_dots(const escpos_raster_t *raster);

#endif
