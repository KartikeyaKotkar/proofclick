#pragma once

#include <stdbool.h>
#include <sodium.h>

struct text {
    unsigned char key[crypto_generichash_KEYBYTES];
    unsigned char previous[crypto_generichash_BYTES];
    enum { UNKNOWN, EMPTY, TEXT } baseline;
    crypto_generichash_state hash;
    size_t bytes;
};

void text_init(struct text *text);
void text_begin(struct text *text);
bool text_append(struct text *text, const unsigned char *data, size_t size);
bool text_finish(struct text *text);
void text_cancel(struct text *text);
void text_clear(struct text *text);
