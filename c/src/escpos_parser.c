#include "escpos.h"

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
        p->current_line->blank = p->current_line->span_count == 0;
    }
    p->line_count++;
    p->current_line = NULL;
    p->has_pending_align = false;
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
    return 2;
}

static int handle_gs(parser_t *p, const uint8_t *bytes, size_t len, size_t i) {
    (void)p;
    if (i + 1 >= len) {
        return 0;
    }
    uint8_t cmd = bytes[i + 1];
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
    int w = 0;
    for (size_t i = 0; i < line->span_count; i++) {
        w += escpos_measure_span_width(&line->spans[i]);
    }
    return w;
}
