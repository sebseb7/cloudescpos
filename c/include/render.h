#ifndef CLOUDPOS_RENDER_H
#define CLOUDPOS_RENDER_H

#include <stddef.h>

int render_session_to_png(const char *session_dir, char *out_path, size_t out_path_len);
int render_escpos_file_to_png(const char *input_path, const char *output_path);

#endif
