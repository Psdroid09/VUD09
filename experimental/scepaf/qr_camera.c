/* Original camera adapter using the documented VitaSDK API and quirc. */
#include "qr_camera.h"
#include "qr_decode.h"
#include "download.h"
#include <psp2/camera.h>
#include <psp2/kernel/sysmem.h>
#include <psp2/kernel/processmgr.h>
#include <psp2/kernel/threadmgr.h>
#include <pthread.h>
#include <stdio.h>
#include <string.h>
#define CW 640
#define CH 480
#define QR_TIMEOUT_US 45000000ULL
static pthread_mutex_t qr_lock=PTHREAD_MUTEX_INITIALIZER;
static pthread_t qr_worker;
static int joinable,finished,cancelled,frame_ready,result;
static char link_result[URL_CAP],message[128];
static uint8_t preview[VUD_PREVIEW_W*VUD_PREVIEW_H];
static int stopped(void){
 pthread_mutex_lock(&qr_lock);int stop=cancelled;pthread_mutex_unlock(&qr_lock);return stop;
}
static void publish_frame(const uint8_t *y){
 /* Match the 480x360 on-screen preview instead of upscaling 320x240.
  * Resize outside the mutex so the UI only waits for a short copy. */
 static uint8_t scaled[VUD_PREVIEW_W*VUD_PREVIEW_H];
 for(int j=0;j<VUD_PREVIEW_H;j++)for(int i=0;i<VUD_PREVIEW_W;i++)
  scaled[j*VUD_PREVIEW_W+i]=y[(j*CH/VUD_PREVIEW_H)*CW+i*CW/VUD_PREVIEW_W];
 pthread_mutex_lock(&qr_lock);memcpy(preview,scaled,sizeof preview);
 frame_ready=1;pthread_mutex_unlock(&qr_lock);
}
static void *scan(void *unused){
 (void)unused;
 int rc=-1,opened=0,started=0,dev=SCE_CAMERA_DEVICE_BACK;
 SceUID mem=-1;void *base=NULL;char found[URL_CAP]="",msg[128]="No se pudo iniciar la camara";
 struct quirc *q=quirc_new();
 if(!q||quirc_resize(q,CW,CH)<0){snprintf(msg,sizeof msg,"Sin memoria para escanear QR");goto end;}
 mem=sceKernelAllocMemBlock("VUDQrCamera",SCE_KERNEL_MEMBLOCK_TYPE_USER_MAIN_PHYCONT_NC_RW,1024*1024,NULL);
 if(mem<0||sceKernelGetMemBlockBase(mem,&base)<0||!base){snprintf(msg,sizeof msg,"No hay memoria de camara");goto end;}
 memset(base,0,1024*1024);
 SceCameraInfo info={0};
 info.size=sizeof info;info.priority=SCE_CAMERA_PRIORITY_SHARE;info.format=SCE_CAMERA_FORMAT_YUV420_PLANE;
 info.resolution=SCE_CAMERA_RESOLUTION_640_480;info.framerate=SCE_CAMERA_FRAMERATE_30_FPS;info.range=1;
 info.pitch=0;info.buffer=0;
 info.sizeIBase=CW*CH;info.sizeUBase=info.sizeVBase=CW*CH/4;
 info.pIBase=base;info.pUBase=(uint8_t*)base+info.sizeIBase;info.pVBase=(uint8_t*)info.pUBase+info.sizeUBase;
 SceCameraInfo fallback=info;fallback.framerate=SCE_CAMERA_FRAMERATE_15_FPS;
 if(sceCameraOpen(dev,&info)<0){info=fallback;if(sceCameraOpen(dev,&info)<0)goto end;}
 opened=1;
 if(sceCameraStart(dev)<0)goto end;
 started=1;
 if(info.width&&info.width!=CW){snprintf(msg,sizeof msg,"Resolucion de camara no compatible");goto end;}
 if(info.height&&info.height!=CH){snprintf(msg,sizeof msg,"Resolucion de camara no compatible");goto end;}
 uint64_t start=sceKernelGetProcessTimeWide(),last_decode=0;unsigned errors=0;
 snprintf(msg,sizeof msg,"No se detecto un QR con enlace HTTP/HTTPS");
 while(!stopped()&&sceKernelGetProcessTimeWide()-start<QR_TIMEOUT_US){
  SceCameraRead read={0};read.size=sizeof read;read.mode=1;
  if(sceCameraRead(dev,&read)>=0){
   errors=0;
   {
    /* This camera mode writes the luma plane into the supplied noncached block. */
    publish_frame(base);
    uint64_t now=sceKernelGetProcessTimeWide();
    /* Keep preview updates frequent and give expensive full VGA QR scans
     * a separate time budget instead of decoding every camera frame. */
    if(!last_decode||now-last_decode>=220000){
     last_decode=now;
     int seen=0;
     if(vud_qr_scan(q,base,CW,CH,found,sizeof found,&seen)){rc=1;snprintf(msg,sizeof msg,"Enlace QR importado");break;}
     pthread_mutex_lock(&qr_lock);
     snprintf(message,sizeof message,"%s",seen?"QR leido sin enlace HTTP/HTTPS":"Buscando QR | Centra el codigo y evita reflejos");
     pthread_mutex_unlock(&qr_lock);
    }
   }
  }else if(++errors>=25){snprintf(msg,sizeof msg,"No llegan imagenes de la camara");break;}
  sceKernelDelayThread(18000);
 }
end:
 if(started)sceCameraStop(dev);
 if(opened)sceCameraClose(dev);
 if(mem>=0)sceKernelFreeMemBlock(mem);
 if(q)quirc_destroy(q);
 pthread_mutex_lock(&qr_lock);
 if(cancelled){rc=-2;found[0]=0;snprintf(msg,sizeof msg,"Escaner QR cerrado");}
 result=rc;snprintf(link_result,sizeof link_result,"%s",found);snprintf(message,sizeof message,"%s",msg);finished=1;
 pthread_mutex_unlock(&qr_lock);
 return NULL;
}
int native_qr_start(void){
 if(joinable)return 0;
 pthread_mutex_lock(&qr_lock);finished=cancelled=frame_ready=0;result=0;link_result[0]=message[0]=0;pthread_mutex_unlock(&qr_lock);
 pthread_attr_t attr;if(pthread_attr_init(&attr))return 0;
 int rc=pthread_attr_setstacksize(&attr,512*1024);
 if(!rc)rc=pthread_create(&qr_worker,&attr,scan,NULL);
 pthread_attr_destroy(&attr);if(rc)return 0;joinable=1;return 1;
}
void native_qr_cancel(void){pthread_mutex_lock(&qr_lock);cancelled=1;pthread_mutex_unlock(&qr_lock);}
int native_qr_poll(char *link,size_t cap,char *msg,size_t msgcap){
 if(!joinable)return 0;
 pthread_mutex_lock(&qr_lock);int r=finished?result:0;if(!r)snprintf(msg,msgcap,"%s",message);pthread_mutex_unlock(&qr_lock);
 if(!r)return 0;
 pthread_join(qr_worker,NULL);joinable=0;
 if(r==1){if(strlen(link_result)>=cap){r=-1;snprintf(msg,msgcap,"Enlace QR demasiado largo");return r;}snprintf(link,cap,"%s",link_result);}
 snprintf(msg,msgcap,"%s",message);return r;
}
int native_qr_frame(uint8_t *gray,size_t cap){
 if(cap<sizeof preview)return 0;
 pthread_mutex_lock(&qr_lock);int ok=frame_ready;
 if(ok){memcpy(gray,preview,sizeof preview);frame_ready=0;}
 pthread_mutex_unlock(&qr_lock);return ok;
}
