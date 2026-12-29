#include "inbox.h"
int native_inbox_open(char *out,size_t cap,char *pin,size_t pin_cap){if(!inbox_open())return 0;int n=snprintf(out,cap,"http://%s:8181",inbox.ip);if(n<0||(size_t)n>=cap||pin_cap<7){inbox_close();return 0;}memcpy(pin,inbox.pin,7);return 1;}
int native_inbox_poll(char *out){if(inbox.server<0)return 0;int r=inbox_poll();if(r>0)strcpy(out,inbox.link);if(r)inbox_close();return r;}
void native_inbox_close(void){inbox_close();}

#include <psp2/ctrl.h>
#include "pad.h"
#include <psp2/touch.h>
#include <psp2/kernel/processmgr.h>
int front_sample(int *x,int *y){
 static int ready;
 if(!ready){sceTouchSetSamplingState(SCE_TOUCH_PORT_FRONT,SCE_TOUCH_SAMPLING_STATE_START);ready=1;}
 SceTouchData d={0};
 if(sceTouchPeek(SCE_TOUCH_PORT_FRONT,&d,1)<=0)return -1;
 if(!d.reportNum)return 0;
 if(d.reportNum!=1)return 2;
 *x=d.report[0].x/2;*y=d.report[0].y/2;return 1;
}
unsigned native_input(int blocked){
 static VudPad state;static int digital_ready;
 if(!digital_ready){sceCtrlSetSamplingMode(SCE_CTRL_MODE_DIGITAL);digital_ready=1;}
 SceCtrlData data={0};
 if(sceCtrlPeekBufferPositive(0,&data,1)<=0)return 0;
 unsigned mask=SCE_CTRL_UP|SCE_CTRL_DOWN|SCE_CTRL_LEFT|SCE_CTRL_RIGHT|
    SCE_CTRL_CROSS|SCE_CTRL_CIRCLE|SCE_CTRL_TRIANGLE|SCE_CTRL_SQUARE|SCE_CTRL_LTRIGGER|SCE_CTRL_RTRIGGER;
 unsigned buttons=data.buttons;
 unsigned keys=vud_edges(&state,buttons & mask,blocked);
 static unsigned held;
 static uint64_t next;
 unsigned dir=buttons&(SCE_CTRL_UP|SCE_CTRL_DOWN|SCE_CTRL_LEFT|SCE_CTRL_RIGHT);
 uint64_t now=sceKernelGetProcessTimeWide();
 if(blocked||!state.ready||!dir||(dir&(dir-1))){held=0;}
 else if(held!=dir){held=dir;next=now+340000;}
 else if(now>=next){keys|=dir;next=now+108000;}
 unsigned map[]={SCE_CTRL_UP,SCE_CTRL_DOWN,SCE_CTRL_LEFT,SCE_CTRL_RIGHT,
                 SCE_CTRL_CIRCLE,SCE_CTRL_SQUARE,SCE_CTRL_TRIANGLE,SCE_CTRL_CROSS,SCE_CTRL_LTRIGGER,SCE_CTRL_RTRIGGER};
 unsigned result=0;
 for(unsigned i=0;i<10;i++)if(keys&map[i])result|=1u<<i;
 return result;
}


/* Ext sees physical buttons even if a PAF dialog intercepted them. The
 * UI state machine still forbids rest while text entry/modals are active. */
unsigned native_rest_sample(void){
 SceCtrlData pad={0};int x,y;
 int n=sceCtrlPeekBufferPositiveExt(0,&pad,1);
 if(n<=0)n=sceCtrlPeekBufferPositive(0,&pad,1);
 if(n<=0)return 0;
 unsigned bits=VUD_REST_VALID;
 if(pad.buttons&SCE_CTRL_SELECT)bits|=VUD_REST_SELECT;
 unsigned other=SCE_CTRL_START|SCE_CTRL_UP|SCE_CTRL_DOWN|SCE_CTRL_LEFT|SCE_CTRL_RIGHT|
   SCE_CTRL_CROSS|SCE_CTRL_CIRCLE|SCE_CTRL_TRIANGLE|SCE_CTRL_SQUARE|SCE_CTRL_LTRIGGER|SCE_CTRL_RTRIGGER;
 if((pad.buttons&other)||front_sample(&x,&y)>0)bits|=VUD_REST_OTHER;
 return bits;
}
