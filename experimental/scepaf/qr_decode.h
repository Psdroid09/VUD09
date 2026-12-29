#ifndef VUD_QR_DECODE_H
#define VUD_QR_DECODE_H
#include <stddef.h>
#include <stdint.h>
#include "quirc.h"
/* Only printable HTTP(S) links are accepted. Never launch a QR automatically. */
int vud_qr_link(const uint8_t *data,size_t n,char *out,size_t cap);
int vud_qr_decode(struct quirc *decoder,const uint8_t *gray,int width,int height,char *out,size_t cap);
int vud_qr_scan(struct quirc *decoder,const uint8_t *gray,int width,int height,char *out,size_t cap,int *seen);
#endif
