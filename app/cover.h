#pragma once
#include <stddef.h>
#include <stdint.h>
/* Decodes a JPEG (or PNG) cover, crops it square and scales it to size x size UI pixels. Returns 0 on success. */
int cover_decode(const uint8_t *data, size_t len, uint32_t *out, int size);
