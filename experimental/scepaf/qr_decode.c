#include "qr_decode.h"
#include <string.h>
#include <strings.h>
int vud_qr_link(const uint8_t *data,size_t n,char *out,size_t cap){
 if(!data||!out)return 0;
 while(n&&strchr(" \r\n\t",*data)&&*data){data++;n--;}
 while(n&&data[n-1]&&strchr(" \r\n\t",data[n-1]))n--;
 size_t scheme=0;
 if(n>=8&&!strncasecmp((const char*)data,"https://",8))scheme=8;
 else if(n>=7&&!strncasecmp((const char*)data,"http://",7))scheme=7;
 if(!scheme||n>=cap||n<=scheme)return 0;
 for(size_t i=0;i<n;i++)if(data[i]<=32||data[i]>=127||data[i]==92)return 0;
 /* Require a nonempty authority, reject userinfo, and never accept a second URL. */
 size_t end=scheme;
 while(end<n&&!strchr("/?#",data[end])){
  if(data[end]=='@'||data[end]=='\\')return 0;
  end++;
 }
 if(end==scheme)return 0;
 memcpy(out,data,n);memcpy(out,scheme==8?"https://":"http://",scheme);out[n]=0;return 1;
}
int vud_qr_scan(struct quirc *decoder,const uint8_t *gray,int width,int height,char *out,size_t cap,int *seen){
 int w,h;uint8_t *img=quirc_begin(decoder,&w,&h);
 if(!img||w!=width||h!=height||w<=0||h<=0)return 0;
 /* Try the raw frame, then compensate for glare and uneven lighting
  * using a 49x49 sliding mean. Last pass handles light codes on dark. */
 if(w>640||h>480)return 0;
 for(int pass=0;pass<3;pass++){
 if(pass)img=quirc_begin(decoder,&w,&h);
 if(!pass)memcpy(img,gray,(size_t)w*h);
 else if(pass==2){for(int i=0;i<w*h;i++)img[i]=255-gray[i];}
 else{
  int col[640]={0};
  for(int y=0;y<h;y++){
   for(int k=y?y+24:0;k<=y+24&&k<h;k++)
    for(int x=0;x<w;x++)col[x]+=gray[k*w+x];
   if(y>24)for(int x=0;x<w;x++)col[x]-=gray[(y-25)*w+x];
   int rows=(y+25<h?y+25:h)-(y>24?y-24:0),sum=0;
   for(int x=0;x<w;x++){
    for(int k=x?x+24:0;k<=x+24&&k<w;k++)sum+=col[k];
    if(x>24)sum-=col[x-25];
    int area=rows*((x+25<w?x+25:w)-(x>24?x-24:0));
    img[y*w+x]=(gray[y*w+x]+4)*area<sum?0:255;
   }
  }
 }
 quirc_end(decoder);
 for(int i=0;i<quirc_count(decoder);i++){
  struct quirc_code code;struct quirc_data data;
  quirc_extract(decoder,i,&code);
  quirc_decode_error_t err=quirc_decode(&code,&data);
  if(err){quirc_flip(&code);err=quirc_decode(&code,&data);}
  if(!err&&seen)*seen=1;
  if(!err&&data.payload_len>0&&vud_qr_link(data.payload,(size_t)data.payload_len,out,cap))return 1;
 }
 }
 return 0;
}

int vud_qr_decode(struct quirc *decoder,const uint8_t *gray,int width,int height,char *out,size_t cap){
 return vud_qr_scan(decoder,gray,width,height,out,cap,NULL);
}
