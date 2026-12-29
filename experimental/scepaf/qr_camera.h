#ifndef VUD_QR_CAMERA_H
#define VUD_QR_CAMERA_H
#include <stddef.h>
#include <stdint.h>
#define VUD_PREVIEW_W 480
#define VUD_PREVIEW_H 360
#ifdef __cplusplus
extern "C" {
#endif
int native_qr_start(void);
void native_qr_cancel(void);
/* 0: active, 1: link, -1: error/timeout, -2: cancelled. */
int native_qr_poll(char *link,size_t cap,char *msg,size_t msgcap);
int native_qr_frame(uint8_t *gray,size_t cap);
#ifdef __cplusplus
}
#endif
#endif
