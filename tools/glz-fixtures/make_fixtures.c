/*
 * Writes the fixtures in shakenfist-spice-compression/tests/fixtures/glz
 * with spice-server's own GLZ encoder. The README there says how to build
 * and run this.
 *
 * It draws on a small desktop, sends parts of it as GLZ images that share
 * one dictionary, and keeps what each image should look like. The expected
 * pixels are read from the desktop and never from a decode.
 */
#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <lz4hc.h>

#include "glz-encoder-dict.h"
#include "glz-encoder.h"

#define WIDTH 480
#define HEIGHT 300
/* In pixels. Both full screens and the small images fit, and the images
 * after them push the first ones out. */
#define WINDOW 330000

static uint32_t desktop[HEIGHT][WIDTH];
static uint32_t seed = 12345;

static uint32_t next(uint32_t below)
{
    seed = seed * 1103515245u + 12345u;
    return (seed >> 8) % below;
}

/* Something like text: a light background with marks that differ from row
 * to row, so that copying from the wrong row shows. */
static void paint(uint32_t x, uint32_t y, uint32_t w, uint32_t h, uint32_t kind)
{
    for (uint32_t j = y; j < y + h; j++) {
        for (uint32_t i = x; i < x + w; i++) {
            uint32_t v = ((i / 3) * 2654435761u) ^ (j * 40503u) ^ (kind * 97u);
            v ^= v >> 13;
            desktop[j][i] = (v & 31) ? 0xf0f0f0 : (v >> 5) & 0xffffff;
        }
    }
}

static void fail(GlzEncoderUsrContext *usr, const char *format, ...)
{
    va_list args;
    va_start(args, format);
    vfprintf(stderr, format, args);
    va_end(args);
    exit(1);
}

static void ignore(GlzEncoderUsrContext *usr, const char *format, ...) {}
static void *allocate(GlzEncoderUsrContext *usr, int size) { return malloc(size); }
static void release(GlzEncoderUsrContext *usr, void *ptr) { free(ptr); }
/* The whole image is passed at once, with room for its worst case. */
static int no_more(GlzEncoderUsrContext *usr, uint8_t **more) { return 0; }
/* The encoder's window points at the pixels, so they are never freed. */
static void keep(GlzEncoderUsrContext *usr, GlzUsrImageContext *image) {}

static void write_u32(FILE *file, uint32_t value)
{
    uint8_t bytes[4] = {value, value >> 8, value >> 16, value >> 24};
    fwrite(bytes, 1, 4, file);
}

static uint8_t *expected;
static size_t expected_len;

static void send(GlzEncoderContext *encoder, FILE *file, uint32_t x, uint32_t y,
                 uint32_t w, uint32_t h, int top_down)
{
    uint8_t *pixels = malloc(w * h * 4);
    size_t room = w * h * 8 + 4096;
    uint8_t *stream = malloc(room);
    GlzEncDictImageContext *context;

    for (uint32_t row = 0; row < h; row++) {
        uint32_t from = top_down ? row : h - 1 - row;
        memcpy(pixels + row * w * 4, &desktop[y + from][x], w * 4);
    }
    int len = glz_encode(encoder, LZ_IMAGE_TYPE_RGB32, w, h, top_down, pixels, h, w * 4,
                         stream, room, (GlzUsrImageContext *)pixels, &context);
    write_u32(file, len);
    fwrite(stream, 1, len, file);
    free(stream);

    expected = realloc(expected, expected_len + w * h * 4);
    for (uint32_t j = y; j < y + h; j++) {
        for (uint32_t i = x; i < x + w; i++) {
            uint32_t p = desktop[j][i];
            uint8_t rgba[4] = {p >> 16, p >> 8, p, 255};
            memcpy(expected + expected_len, rgba, 4);
            expected_len += 4;
        }
    }
}

static FILE *create(const char *dir, const char *name)
{
    char path[4096];
    snprintf(path, sizeof(path), "%s/%s", dir, name);
    FILE *file = fopen(path, "wb");
    if (!file) {
        perror(path);
        exit(1);
    }
    return file;
}

int main(int argc, char **argv)
{
    if (argc != 2) {
        fprintf(stderr, "usage: %s OUTPUT_DIR\n", argv[0]);
        return 2;
    }
    GlzEncoderUsrContext usr = {
        .error = fail,
        .warn = ignore,
        .info = ignore,
        .malloc = allocate,
        .free = release,
        .more_space = no_more,
        .more_lines = no_more,
        .free_image = keep,
    };
    GlzEncDictContext *dictionary = glz_enc_dictionary_create(WINDOW, 1, &usr);
    GlzEncoderContext *encoder = glz_encoder_create(0, dictionary, &usr);
    FILE *file = create(argv[1], "sequence.bin");

    paint(0, 0, WIDTH, HEIGHT, 1);
    send(encoder, file, 0, 0, WIDTH, HEIGHT, 0);
    paint(100, 80, 150, 60, 2);
    send(encoder, file, 0, 0, WIDTH, HEIGHT, 1);
    /* Enough small ones that a reference has to reach far back. */
    for (int i = 0; i < 80; i++) {
        /* C does not say which argument of a call is evaluated first, so
         * each number is drawn in a statement of its own. */
        uint32_t x = next(WIDTH - 24);
        uint32_t y = next(HEIGHT - 9);
        send(encoder, file, x, y, 24, 9, i % 3 == 0);
    }
    for (int i = 0; i < 12; i++) {
        uint32_t w = 40 + next(160);
        uint32_t h = 20 + next(100);
        uint32_t x = next(WIDTH - 60);
        uint32_t y = next(HEIGHT - 30);
        paint(x, y, 60, 30, 3 + i);
        x = next(WIDTH - w);
        y = next(HEIGHT - h);
        send(encoder, file, x, y, w, h, i % 3 == 0);
    }
    fclose(file);

    int bound = LZ4_compressBound(expected_len);
    char *packed = malloc(bound);
    int len = LZ4_compress_HC((char *)expected, packed, expected_len, bound, LZ4HC_CLEVEL_MAX);
    file = create(argv[1], "sequence.rgba.lz4");
    write_u32(file, expected_len);
    fwrite(packed, 1, len, file);
    fclose(file);
    return 0;
}
