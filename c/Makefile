CC      ?= gcc
CFLAGS  ?= -Wall -Wextra -O2 -std=c11 -Iinclude -Ivendor -D_POSIX_C_SOURCE=200809L -D_DEFAULT_SOURCE
LDFLAGS ?= -lm
TARGET  = cloudpos
RENDER  = cloudpos-render

SRCS = src/main.c \
       src/config.c \
       src/util.c \
       src/network.c \
       src/session.c \
       src/printer.c \
       src/escpos_parser.c \
       src/escpos_render.c \
       src/escpos_qrcode.c \
       vendor/qrcodegen.c \
       src/events.c \
       src/http.c

RENDER_SRCS = src/render_cli.c \
              src/config.c \
              src/util.c \
              src/escpos_parser.c \
              src/escpos_render.c \
              src/escpos_qrcode.c \
              vendor/qrcodegen.c

OBJS = $(SRCS:.c=.o)
RENDER_OBJS = $(RENDER_SRCS:.c=.o)

.PHONY: all clean render

all: $(TARGET)

render: $(RENDER)

$(TARGET): $(OBJS)
	$(CC) $(CFLAGS) -o $@ $^ $(LDFLAGS)

$(RENDER): $(RENDER_OBJS)
	$(CC) $(CFLAGS) -o $@ $^ $(LDFLAGS)

src/%.o: src/%.c
	$(CC) $(CFLAGS) -c -o $@ $<

vendor/%.o: vendor/%.c
	$(CC) $(CFLAGS) -c -o $@ $<

clean:
	rm -f $(OBJS) $(RENDER_OBJS) $(TARGET) $(RENDER)
