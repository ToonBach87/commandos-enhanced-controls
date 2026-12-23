#ifndef CEC_SHA256_H
#define CEC_SHA256_H
#include <stddef.h>
#include <stdint.h>

typedef struct {
    uint32_t h[8];
    uint64_t len;
    uint8_t buf[64];
    size_t used;
} cec_sha256;

void cec_sha256_init(cec_sha256 *s);
void cec_sha256_update(cec_sha256 *s, const void *data, size_t n);
void cec_sha256_final(cec_sha256 *s, uint8_t out[32]);
void cec_sha256_hex(const uint8_t d[32], char out[65]);
#endif
