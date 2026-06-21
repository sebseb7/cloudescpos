#include "escpos.h"

#include "escpos_qrcode.h"

#include <ctype.h>
#include <stdlib.h>
#include <string.h>

static const escpos_font_metrics_t FONT_TABLE[] = {
    {12, 24, 48},
    {10, 17, 57},
    {9, 17, 64},
};

escpos_font_metrics_t escpos_font_metrics(escpos_font_id_t font) {
    if (font < 0 || font > 2) {
        return FONT_TABLE[0];
    }
    return FONT_TABLE[font];
}

static escpos_style_t default_style(void) {
    escpos_style_t s = {0};
    s.font = ESCPOS_FONT_A;
    s.line_spacing = ESCPOS_DEFAULT_LINE_SPACING;
    return s;
}

static char decode_byte(uint8_t byte, int code_page) {
    (void)code_page;
    if (byte == 0x09) {
        return '\t';
    }
    if (byte >= 0x20 && byte <= 0x7e) {
        return (char)byte;
    }
    return 0;
}

typedef struct {
    escpos_style_t state;
    escpos_font_id_t font_from_esc_m;
    int code_page;
    int pending_align;
    bool has_pending_align;

    escpos_line_t *lines;
    size_t line_count;
    size_t line_cap;

    escpos_line_t *current_line;
    escpos_span_t *current_span;
} parser_t;

static escpos_line_t *ensure_line_cap(parser_t *p, size_t need) {
    if (need <= p->line_cap) {
        return p->lines;
    }
    size_t cap = p->line_cap ? p->line_cap * 2 : 16;
    while (cap < need) {
        cap *= 2;
    }
    escpos_line_t *n = realloc(p->lines, cap * sizeof(escpos_line_t));
    if (!n) {
        return NULL;
    }
    p->lines = n;
    p->line_cap = cap;
    return n;
}

static bool ensure_span_cap(escpos_line_t *line, size_t need) {
    if (line->spans != NULL && need <= line->span_cap) {
        return true;
    }
    size_t cap = line->span_cap ? line->span_cap * 2 : 4;
    while (cap < need) {
        cap *= 2;
    }
    escpos_span_t *n = realloc(line->spans, cap * sizeof(escpos_span_t));
    if (!n) {
        return false;
    }
    line->spans = n;
    line->span_cap = cap;
    return true;
}

static void flush_span(parser_t *p) {
    if (!p->current_span || p->current_span->text_len == 0) {
        p->current_span = NULL;
        return;
    }
    if (!p->current_line) {
        escpos_line_t line = {0};
        line.align = p->has_pending_align ? p->pending_align : p->state.align;
        line.line_spacing = p->state.line_spacing;
        if (!ensure_line_cap(p, p->line_count + 1)) {
            return;
        }
        p->current_line = &p->lines[p->line_count];
        *p->current_line = line;
        p->has_pending_align = false;
    }
    if (!ensure_span_cap(p->current_line, p->current_line->span_count + 1)) {
        return;
    }
    p->current_line->spans[p->current_line->span_count++] = *p->current_span;
    free(p->current_span);
    p->current_span = NULL;
}

static void end_line(parser_t *p) {
    flush_span(p);
    if (!p->current_line) {
        if (!ensure_line_cap(p, p->line_count + 1)) {
            return;
        }
        p->current_line = &p->lines[p->line_count];
        memset(p->current_line, 0, sizeof(*p->current_line));
        p->current_line->align = p->has_pending_align ? p->pending_align : p->state.align;
        p->current_line->line_spacing = p->state.line_spacing;
        p->current_line->blank = true;
        p->has_pending_align = false;
    } else {
        p->current_line->blank = p->current_line->span_count == 0 && !p->current_line->raster;
    }
    p->line_count++;
    p->current_line = NULL;
    p->has_pending_align = false;
}

static void add_raster_line(parser_t *p, escpos_raster_t *raster) {
    if (!raster) {
        return;
    }

    flush_span(p);
    if (p->current_line) {
        end_line(p);
    }
    if (!ensure_line_cap(p, p->line_count + 1)) {
        free(raster->data);
        free(raster);
        return;
    }

    p->current_line = &p->lines[p->line_count];
    memset(p->current_line, 0, sizeof(*p->current_line));
    p->current_line->align = p->has_pending_align ? p->pending_align : p->state.align;
    p->current_line->line_spacing = p->state.line_spacing;
    p->current_line->raster = raster;
    p->current_line->blank = false;
    p->line_count++;
    p->current_line = NULL;
    p->has_pending_align = false;
}

static void add_raster(parser_t *p, const uint8_t *bytes, size_t len, size_t i) {
    if (i + 7 >= len) {
        return;
    }
    uint8_t mode = bytes[i + 3];
    int width_bytes = (int)bytes[i + 4] + ((int)bytes[i + 5] << 8);
    int height = (int)bytes[i + 6] + ((int)bytes[i + 7] << 8);
    if (width_bytes <= 0 || height <= 0) {
        return;
    }
    size_t data_len = (size_t)width_bytes * (size_t)height;
    if (i + 8 + data_len > len) {
        return;
    }

    escpos_raster_t *raster = calloc(1, sizeof(escpos_raster_t));
    if (!raster) {
        return;
    }
    raster->data = malloc(data_len);
    if (!raster->data) {
        free(raster);
        return;
    }
    memcpy(raster->data, bytes + i + 8, data_len);
    raster->data_len = data_len;
    raster->width_bytes = width_bytes;
    raster->height = height;
    raster->mode = mode;
    add_raster_line(p, raster);
}

static void add_qrcode_esc_z(parser_t *p, const uint8_t *params, const uint8_t *text,
                             size_t text_len) {
    int module_size = 4;
    int ecc_param = 2;
    escpos_parse_esc_z_params(params, &module_size, &ecc_param);

    escpos_raster_t *raster = calloc(1, sizeof(escpos_raster_t));
    if (!raster) {
        return;
    }
    if (escpos_qrcode_to_raster((const char *)text, text_len, module_size, ecc_param, raster) != 0) {
        free(raster);
        return;
    }
    add_raster_line(p, raster);
}

static bool style_equal(const escpos_style_t *a, const escpos_style_t *b) {
    return a->font == b->font && a->bold == b->bold && a->double_width == b->double_width &&
           a->double_height == b->double_height && a->underline == b->underline;
}

static void append_text(parser_t *p, char ch) {
    if (!ch) {
        return;
    }
    if (!p->current_line) {
        if (!ensure_line_cap(p, p->line_count + 1)) {
            return;
        }
        p->current_line = &p->lines[p->line_count];
        memset(p->current_line, 0, sizeof(*p->current_line));
        p->current_line->align = p->has_pending_align ? p->pending_align : p->state.align;
        p->current_line->line_spacing = p->state.line_spacing;
        p->has_pending_align = false;
    }
    if (!p->current_span || !style_equal(&p->current_span->style, &p->state)) {
        flush_span(p);
        p->current_span = calloc(1, sizeof(escpos_span_t));
        if (!p->current_span) {
            return;
        }
        p->current_span->style = p->state;
        p->current_span->text = malloc(16);
        if (!p->current_span->text) {
            free(p->current_span);
            p->current_span = NULL;
            return;
        }
        p->current_span->text[0] = ch;
        p->current_span->text_len = 1;
        return;
    }
    size_t nlen = p->current_span->text_len + 1;
    char *nt = realloc(p->current_span->text, nlen + 1);
    if (!nt) {
        return;
    }
    p->current_span->text = nt;
    p->current_span->text[nlen - 1] = ch;
    p->current_span->text[nlen] = '\0';
    p->current_span->text_len = nlen;
}

static void apply_esc_bang(parser_t *p, uint8_t n) {
    p->state.bold = (n & 0x08) != 0;
    p->state.double_height = (n & 0x10) != 0;
    p->state.double_width = (n & 0x20) != 0;
    p->state.underline = (n & 0x80) != 0;
    p->state.font = (n & 0x01) ? ESCPOS_FONT_B : p->font_from_esc_m;
    flush_span(p);
}

static int handle_esc(parser_t *p, const uint8_t *bytes, size_t len, size_t i) {
    if (i + 1 >= len) {
        return 0;
    }
    uint8_t cmd = bytes[i + 1];

    if (cmd == 0x40) {
        p->state = default_style();
        p->font_from_esc_m = ESCPOS_FONT_A;
        p->code_page = 0;
        flush_span(p);
        return 2;
    }
    if (cmd == 0x21 && i + 2 < len) {
        apply_esc_bang(p, bytes[i + 2]);
        return 3;
    }
    if (cmd == 0x45 && i + 2 < len) {
        p->state.bold = bytes[i + 2] != 0;
        flush_span(p);
        return 3;
    }
    if (cmd == 0x61 && i + 2 < len) {
        int align = bytes[i + 2];
        if (p->current_line && p->current_line->span_count == 0) {
            p->current_line->align = align;
        } else {
            p->pending_align = align;
            p->has_pending_align = true;
        }
        p->state.align = align;
        return 3;
    }
    if (cmd == 0x4d && i + 2 < len) {
        uint8_t font_id = bytes[i + 2];
        p->font_from_esc_m =
            font_id == 1 ? ESCPOS_FONT_B : font_id == 2 ? ESCPOS_FONT_C : ESCPOS_FONT_A;
        p->state.font = p->font_from_esc_m;
        flush_span(p);
        return 3;
    }
    if (cmd == 0x33 && i + 2 < len) {
        p->state.line_spacing = bytes[i + 2];
        return 3;
    }
    if (cmd == 0x32) {
        p->state.line_spacing = 30;
        return 2;
    }
    if (cmd == 0x74 && i + 2 < len) {
        p->code_page = bytes[i + 2];
        return 3;
    }
    if (cmd == 0x2d && i + 2 < len) {
        p->state.underline = bytes[i + 2] != 0;
        flush_span(p);
        return 3;
    }
    if (cmd == 0x64 && i + 2 < len) {
        for (int n = 0; n < bytes[i + 2]; n++) {
            end_line(p);
        }
        return 3;
    }
    if (cmd == 0x4a && i + 2 < len) {
        end_line(p);
        return 3;
    }
    if (cmd == 0x5a && i + 6 < len) {
        const uint8_t *params = bytes + i + 2;
        size_t j = i + 7;
        while (j < len && bytes[j] != 0x1b) {
            j++;
        }
        if (j > i + 7) {
            add_qrcode_esc_z(p, params, bytes + i + 7, j - (i + 7));
        }
        return (int)(j - i);
    }
    return 2;
}

static int handle_gs(parser_t *p, const uint8_t *bytes, size_t len, size_t i) {
    if (i + 1 >= len) {
        return 0;
    }
    uint8_t cmd = bytes[i + 1];
    if (cmd == 0x76 && i + 2 < len && bytes[i + 2] == 0x30) {
        if (i + 7 >= len) {
            return 0;
        }
        int width_bytes = (int)bytes[i + 4] + ((int)bytes[i + 5] << 8);
        int height = (int)bytes[i + 6] + ((int)bytes[i + 7] << 8);
        if (width_bytes <= 0 || height <= 0) {
            return 0;
        }
        size_t data_len = (size_t)width_bytes * (size_t)height;
        if (i + 8 + data_len > len) {
            return 0;
        }
        add_raster(p, bytes, len, i);
        return (int)(8 + data_len);
    }
    if (cmd == 0x56) {
        if (i + 2 < len && bytes[i + 2] <= 3 && i + 3 < len) {
            return 4;
        }
        return 3;
    }
    if (cmd == 0x21 && i + 2 < len) {
        return 3;
    }
    return 2;
}

void escpos_doc_free(escpos_doc_t *doc) {
    if (!doc) {
        return;
    }
    for (size_t i = 0; i < doc->line_count; i++) {
        escpos_line_t *line = &doc->lines[i];
        for (size_t j = 0; j < line->span_count; j++) {
            free(line->spans[j].text);
        }
        free(line->spans);
        if (line->raster) {
            free(line->raster->data);
            free(line->raster);
        }
    }
    free(doc->lines);
    memset(doc, 0, sizeof(*doc));
}

int escpos_parse(const uint8_t *data, size_t len, escpos_doc_t *out) {
    parser_t p;
    memset(&p, 0, sizeof(p));
    p.state = default_style();
    p.font_from_esc_m = ESCPOS_FONT_A;

    size_t i = 0;
    while (i < len) {
        uint8_t byte = data[i];
        if (byte == 0x0a) {
            end_line(&p);
            i++;
            continue;
        }
        if (byte == 0x0d) {
            i++;
            continue;
        }
        if (byte == 0x1b) {
            int c = handle_esc(&p, data, len, i);
            if (c > 0) {
                i += (size_t)c;
                continue;
            }
        }
        if (byte == 0x1d) {
            int c = handle_gs(&p, data, len, i);
            if (c > 0) {
                i += (size_t)c;
                continue;
            }
        }
        if (byte == 0x1c || byte == 0x10 || byte == 0x1f) {
            if (i + 1 < len) {
                i += 2;
                continue;
            }
        }
        if (byte >= 0x20 || byte == 0x09) {
            append_text(&p, decode_byte(byte, p.code_page));
        }
        i++;
    }

    flush_span(&p);
    if (p.current_line) {
        p.current_line->blank = p.current_line->span_count == 0;
        p.line_count++;
    }

    out->lines = p.lines;
    out->line_count = p.line_count;
    return 0;
}

int escpos_raster_width_dots(const escpos_raster_t *raster) {
    if (!raster) {
        return 0;
    }
    int w = raster->width_bytes * 8;
    if (raster->mode == 1 || raster->mode == 3) {
        w *= 2;
    }
    return w;
}

int escpos_raster_height_dots(const escpos_raster_t *raster) {
    if (!raster) {
        return 0;
    }
    int h = raster->height;
    if (raster->mode == 2 || raster->mode == 3) {
        h *= 2;
    }
    return h;
}

int escpos_measure_span_width(const escpos_span_t *span) {
    escpos_font_metrics_t font = escpos_font_metrics(span->style.font);
    int width = 0;
    for (size_t i = 0; i < span->text_len; i++) {
        width += span->text[i] == '\t' ? font.width * 4 : font.width;
    }
    if (span->style.double_width) {
        width *= 2;
    }
    return width;
}

int escpos_measure_line_height(const escpos_line_t *line) {
    if (line->raster) {
        return escpos_raster_height_dots(line->raster);
    }
    int max_h = 0;
    for (size_t i = 0; i < line->span_count; i++) {
        escpos_font_metrics_t font = escpos_font_metrics(line->spans[i].style.font);
        int h = font.height;
        if (line->spans[i].style.double_height) {
            h *= 2;
        }
        if (h > max_h) {
            max_h = h;
        }
    }
    return max_h;
}

int escpos_measure_line_width(const escpos_line_t *line) {
    if (line->raster) {
        return escpos_raster_width_dots(line->raster);
    }
    int w = 0;
    for (size_t i = 0; i < line->span_count; i++) {
        w += escpos_measure_span_width(&line->spans[i]);
    }
    return w;
}
