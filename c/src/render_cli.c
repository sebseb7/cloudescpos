#include "render.h"

#include <stdio.h>

int main(int argc, char **argv) {
    if (argc < 2) {
        fprintf(stderr, "usage: %s <session-dir|raw.bin>\n", argv[0]);
        return 1;
    }

    char out[896];
    if (render_session_to_png(argv[1], out, sizeof(out)) != 0) {
        if (render_escpos_file_to_png(argv[1], "receipt.png") != 0) {
            fprintf(stderr, "render failed\n");
            return 1;
        }
        printf("receipt.png\n");
        return 0;
    }
    printf("%s\n", out);
    return 0;
}
