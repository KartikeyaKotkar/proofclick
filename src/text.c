#include "text.h"
#include <string.h>

#define MAX_BYTES (1024 * 1024)

void text_init(struct text *text)
{
    *text = (struct text){0};
    crypto_generichash_keygen(text->key);
}

void text_begin(struct text *text)
{
    crypto_generichash_init(&text->hash, text->key, sizeof text->key, sizeof text->previous);
    text->bytes = 0;
}

bool text_append(struct text *text, const unsigned char *data, size_t size)
{
    if (size > MAX_BYTES - text->bytes || memchr(data, 0, size))
        return false;
    text->bytes += size;
    crypto_generichash_update(&text->hash, data, size);
    return true;
}

void text_cancel(struct text *text)
{
    sodium_memzero(&text->hash, sizeof text->hash);
    text->bytes = 0;
}

void text_clear(struct text *text)
{
    sodium_memzero(text->previous, sizeof text->previous);
    text->baseline = EMPTY;
}

bool text_finish(struct text *text)
{
    // An empty pipe can mean the source failed to deliver anything.
    if (!text->bytes) {
        text_cancel(text);
        return false;
    }
    unsigned char digest[sizeof text->previous];
    crypto_generichash_final(&text->hash, digest, sizeof digest);
    bool changed = text->baseline == EMPTY ||
                   (text->baseline == TEXT && sodium_memcmp(digest, text->previous, sizeof digest));
    memcpy(text->previous, digest, sizeof digest);
    text->baseline = TEXT;
    sodium_memzero(digest, sizeof digest);
    text_cancel(text);
    return changed;
}
