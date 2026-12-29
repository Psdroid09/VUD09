#ifndef VUD_AVATAR_DECODE_H
#define VUD_AVATAR_DECODE_H
#include <stddef.h>
#include <stdint.h>
#define AVATAR_SIZE 64
#define AVATAR_BYTES (AVATAR_SIZE*AVATAR_SIZE*4)
#ifdef __cplusplus
extern "C" {
#endif
int avatar_decode(const unsigned char *,size_t,uint8_t out[AVATAR_BYTES]);
#ifdef __cplusplus
}
#endif
#endif
