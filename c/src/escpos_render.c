#define STB_TRUETYPE_IMPLEMENTATION
#include "../vendor/stb_truetype.h"
#define STB_IMAGE_WRITE_IMPLEMENTATION
#include "../vendor/stb_image_write.h"

#include "escpos.h"
#include "render.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

typedef struct {
    uint8_t *pixels;
    int width;
    int height;
} canvas_t;

static const char *FONT_PATHS[] = {
    "/usr/share/fonts/truetype/liberation/LiberationMono-Regular.ttf",
    "/usr/share/fonts/truetype/dejavu/DejaVuSansMono.ttf",
    "/usr/share/fonts/truetype/liberation2/LiberationMono-Regular.ttf",
    "/usr/share/fonts/truetype/courier/Courier_New.ttf",
    NULL,
};

static const char *FONT_BOLD_PATHS[] = {
    "/usr/share/fonts/truetype/liberation/LiberationMono-Bold.ttf",
    "/usr/share/fonts/truetype/dejavu/DejaVuSansMono-Bold.ttf",
    "/usr/share/fonts/truetype/liberation2/LiberationMono-Bold.ttf",
    NULL,
};

static uint8_t *load_file(const char *path, size_t *len_out) {
    FILE *f = fopen(path, "rb");
    if (!f) {
        return NULL;
    }
    if (fseek(f, 0, SEEK_END) != 0) {
        fclose(f);
        return NULL;
    }
    long len = ftell(f);
    if (len <= 0) {
        fclose(f);
        return NULL;
    }
    rewind(f);
    uint8_t *buf = malloc((size_t)len);
    if (!buf) {
        fclose(f);
        return NULL;
    }
    if (fread(buf, 1, (size_t)len, f) != (size_t)len) {
        free(buf);
        fclose(f);
        return NULL;
    }
    fclose(f);
    *len_out = (size_t)len;
    return buf;
}

static const char *find_font(const char *const *paths) {
    for (int i = 0; paths[i]; i++) {
        if (access(paths[i], R_OK) == 0) {
            return paths[i];
        }
    }
    return NULL;
}

static void canvas_init(canvas_t *c, int w, int h) {
    c->width = w;
    c->height = h;
    c->pixels = calloc((size_t)w * (size_t)h, 4);
}

static void canvas_free(canvas_t *c) {
    free(c->pixels);
    memset(c, 0, sizeof(*c));
}

static void canvas_fill_white(canvas_t *c) {
    for (int i = 0; i < c->width * c->height; i++) {
        c->pixels[i * 4 + 0] = 255;
        c->pixels[i * 4 + 1] = 255;
        c->pixels[i * 4 + 2] = 255;
        c->pixels[i * 4 + 3] = 255;
    }
}

static void blit_glyph(canvas_t *c, const uint8_t *src, int sw, int sh, int dx, int dy) {
    for (int y = 0; y < sh; y++) {
        for (int x = 0; x < sw; x++) {
            uint8_t a = src[y * sw + x];
            if (a < 48) {
                continue;
            }
            int px = dx + x;
            int py = dy + y;
            if (px < 0 || py < 0 || px >= c->width || py >= c->height) {
                continue;
            }
            int idx = (py * c->width + px) * 4;
            c->pixels[idx + 0] = 0;
            c->pixels[idx + 1] = 0;
            c->pixels[idx + 2] = 0;
            c->pixels[idx + 3] = 255;
        }
    }
}

static void draw_hline(canvas_t *c, int x, int y, int w) {
    for (int i = 0; i < w; i++) {
        int px = x + i;
        if (px < 0 || px >= c->width || y < 0 || y >= c->height) {
            continue;
        }
        int idx = (y * c->width + px) * 4;
        c->pixels[idx + 0] = 0;
        c->pixels[idx + 1] = 0;
        c->pixels[idx + 2] = 0;
        c->pixels[idx + 3] = 255;
    }
}

static void set_pixel(canvas_t *c, int px, int py) {
    if (px < 0 || py < 0 || px >= c->width || py >= c->height) {
        return;
    }
    int idx = (py * c->width + px) * 4;
    c->pixels[idx + 0] = 0;
    c->pixels[idx + 1] = 0;
    c->pixels[idx + 2] = 0;
    c->pixels[idx + 3] = 255;
}

static void draw_raster(canvas_t *c, const escpos_raster_t *raster, int x, int y) {
    if (!raster || !raster->data) {
        return;
    }
    int scale_x = (raster->mode == 1 || raster->mode == 3) ? 2 : 1;
    int scale_y = (raster->mode == 2 || raster->mode == 3) ? 2 : 1;

    for (int row = 0; row < raster->height; row++) {
        const uint8_t *row_data = raster->data + (size_t)row * (size_t)raster->width_bytes;
        for (int bx = 0; bx < raster->width_bytes; bx++) {
            uint8_t byte = row_data[bx];
            for (int bit = 0; bit < 8; bit++) {
                if ((byte & (0x80 >> bit)) == 0) {
                    continue;
                }
                int dot_x = bx * 8 + bit;
                for (int sy = 0; sy < scale_y; sy++) {
                    for (int sx = 0; sx < scale_x; sx++) {
                        set_pixel(c, (x + dot_x * scale_x + sx) * ESCPOS_SCALE,
                                  (y + row * scale_y + sy) * ESCPOS_SCALE);
                    }
                }
            }
        }
    }
}

static int line_advance(const escpos_line_t *line) {
    int content = escpos_measure_line_height(line);
    if (content > 0) {
        int spacing = line->line_spacing > 0 ? line->line_spacing : ESCPOS_DEFAULT_LINE_SPACING;
        return content > spacing ? content : spacing;
    }
    return line->line_spacing > 0 ? line->line_spacing : 24;
}

static int render_doc(const escpos_doc_t *doc, uint8_t **png_out, int *png_len) {
    const char *regular_path = find_font(FONT_PATHS);
    if (!regular_path) {
        return -1;
    }
    const char *bold_path = find_font(FONT_BOLD_PATHS);
    if (!bold_path) {
        bold_path = regular_path;
    }

    size_t reg_len = 0;
    size_t bold_len = 0;
    uint8_t *reg_data = load_file(regular_path, &reg_len);
    uint8_t *bold_data = load_file(bold_path, &bold_len);
    if (!reg_data) {
        free(bold_data);
        return -1;
    }
    if (!bold_data) {
        bold_data = reg_data;
        bold_len = reg_len;
    }

    stbtt_fontinfo reg_font;
    stbtt_fontinfo bold_font;
    if (!stbtt_InitFont(&reg_font, reg_data, stbtt_GetFontOffsetForIndex(reg_data, 0)) ||
        !stbtt_InitFont(&bold_font, bold_data, stbtt_GetFontOffsetForIndex(bold_data, 0))) {
        free(reg_data);
        if (bold_data != reg_data) {
            free(bold_data);
        }
        return -1;
    }

    int logical_h = 40;
    for (size_t i = 0; i < doc->line_count; i++) {
        logical_h += line_advance(&doc->lines[i]);
    }

    int w = ESCPOS_PAPER_WIDTH * ESCPOS_SCALE;
    int h = logical_h * ESCPOS_SCALE;
    canvas_t canvas;
    canvas_init(&canvas, w, h);
    canvas_fill_white(&canvas);

    int y = 0;
    for (size_t li = 0; li < doc->line_count; li++) {
        const escpos_line_t *line = &doc->lines[li];
        int line_w = escpos_measure_line_width(line);
        int line_h = line_advance(line);
        int x = 0;
        if (line->align == 1) {
            x = (ESCPOS_PAPER_WIDTH - line_w) / 2;
            if (x < 0) {
                x = 0;
            }
        } else if (line->align == 2) {
            x = ESCPOS_PAPER_WIDTH - line_w;
            if (x < 0) {
                x = 0;
            }
        }

        int cursor = x;
        if (line->raster) {
            draw_raster(&canvas, line->raster, x, y);
            y += line_h;
            continue;
        }
        for (size_t si = 0; si < line->span_count; si++) {
            const escpos_span_t *span = &line->spans[si];
            escpos_font_metrics_t fm = escpos_font_metrics(span->style.font);
            int char_w = fm.width * (span->style.double_width ? 2 : 1);
            int char_h = fm.height * (span->style.double_height ? 2 : 1);
            stbtt_fontinfo *font = span->style.bold ? &bold_font : &reg_font;
            float base_scale = stbtt_ScaleForPixelHeight(font, (float)(fm.height * ESCPOS_SCALE));
            float scale_x = base_scale * (span->style.double_width ? 2.0f : 1.0f);
            float scale_y = base_scale * (span->style.double_height ? 2.0f : 1.0f);

            for (size_t ci = 0; ci < span->text_len; ci++) {
                unsigned char ch = (unsigned char)span->text[ci];
                if (ch == '\t') {
                    cursor += char_w * 4;
                    continue;
                }

                int x0 = 0;
                int y0 = 0;
                int x1 = 0;
                int y1 = 0;
                int xoff = 0;
                int yoff = 0;
                int gw = 0;
                int gh = 0;
                stbtt_GetCodepointBitmapBox(font, ch, scale_x, scale_y, &x0, &y0, &x1, &y1);
                gw = x1 - x0;
                gh = y1 - y0;
                if (gw > 0 && gh > 0) {
                    uint8_t *bmp =
                        stbtt_GetCodepointBitmap(font, scale_x, scale_y, ch, &gw, &gh, &xoff, &yoff);
                    if (bmp) {
                        int baseline = y + char_h;
                        int dx = cursor * ESCPOS_SCALE + xoff;
                        int dy = baseline * ESCPOS_SCALE + yoff;
                        blit_glyph(&canvas, bmp, gw, gh, dx, dy);
                        stbtt_FreeBitmap(bmp, NULL);
                    }
                }

                if (span->style.underline) {
                    draw_hline(&canvas, cursor * ESCPOS_SCALE, (y + char_h - 2) * ESCPOS_SCALE,
                               char_w * ESCPOS_SCALE);
                }
                cursor += char_w;
            }
        }
        y += line_h;
    }

    int out_len = 0;
    uint8_t *png = stbi_write_png_to_mem(canvas.pixels, canvas.width * 4, canvas.width, canvas.height,
                                         4, &out_len);
    canvas_free(&canvas);
    if (reg_data) {
        free(reg_data);
    }
    if (bold_data && bold_data != reg_data) {
        free(bold_data);
    }
    if (!png) {
        return -1;
    }
    *png_out = png;
    *png_len = out_len;
    return 0;
}

int render_escpos_file_to_png(const char *input_path, const char *output_path) {
    size_t len = 0;
    uint8_t *data = load_file(input_path, &len);
    if (!data) {
        return -1;
    }

    escpos_doc_t doc;
    memset(&doc, 0, sizeof(doc));
    if (escpos_parse(data, len, &doc) != 0) {
        free(data);
        return -1;
    }
    free(data);

    uint8_t *png = NULL;
    int png_len = 0;
    if (render_doc(&doc, &png, &png_len) != 0) {
        escpos_doc_free(&doc);
        return -1;
    }
    escpos_doc_free(&doc);

    FILE *out = fopen(output_path, "wb");
    if (!out) {
        STBIW_FREE(png);
        return -1;
    }
    fwrite(png, 1, (size_t)png_len, out);
    fclose(out);
    STBIW_FREE(png);
    return 0;
}

int render_session_to_png(const char *session_dir, char *out_path, size_t out_path_len) {
    char raw_bin[896];
    char raw_txt[896];
    snprintf(raw_bin, sizeof(raw_bin), "%s/raw.bin", session_dir);
    snprintf(raw_txt, sizeof(raw_txt), "%s/raw.txt", session_dir);

    const char *input = NULL;
    if (access(raw_bin, R_OK) == 0) {
        input = raw_bin;
    } else if (access(raw_txt, R_OK) == 0) {
        input = raw_txt;
    } else {
        return -1;
    }

    snprintf(out_path, out_path_len, "%s/receipt.png", session_dir);
    return render_escpos_file_to_png(input, out_path);
}
