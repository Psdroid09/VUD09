#ifndef VUD_FOLDER_NAME_H
#define VUD_FOLDER_NAME_H
#include "folder.h"
/* Folder titles come from the provider, never from a guessed URL/ID. */
static inline int title_char(char *out,size_t *n,unsigned cp){
 unsigned char b[4];size_t k=0;
 if(cp<32||cp==127||cp>0x10ffff||(cp>=0xd800&&cp<=0xdfff))return 0;
 if(cp<128)b[k++]=(unsigned char)cp;
 else if(cp<2048){b[k++]=0xc0|(cp>>6);b[k++]=0x80|(cp&63);}
 else if(cp<65536){b[k++]=0xe0|(cp>>12);b[k++]=0x80|((cp>>6)&63);b[k++]=0x80|(cp&63);}
 else{b[k++]=0xf0|(cp>>18);b[k++]=0x80|((cp>>12)&63);b[k++]=0x80|((cp>>6)&63);b[k++]=0x80|(cp&63);}
 if(*n+k>180)return 0;
 memcpy(out+*n,b,k);*n+=k;return 1;
}
static inline int title_bytes(char *out,size_t *n,const char *p,size_t len){
 if(*n+len>180)return 0;
 memcpy(out+*n,p,len);*n+=len;return 1;
}
static inline int drive_title(const char *html,char out[181]){
 out[0]=0;
 const char *p=strstr(html,"<title>");if(!p)return 0;p+=7;
 const char *end=strstr(p,"</title>");if(!end)return 0;
 const char suffix[]=" - Google Drive";
 if((size_t)(end-p)<=sizeof suffix-1||memcmp(end-(sizeof suffix-1),suffix,sizeof suffix-1))return 0;
 end-=sizeof suffix-1;
 size_t n=0;
 while(p<end){
  if(*p!='&'){if(!title_bytes(out,&n,p++,1))return 0;continue;}
  const char *q=(const char *)memchr(p,';',end-p);if(!q)return 0;
  unsigned cp=0;size_t len=(size_t)(q-p+1);
  if(len==5&&!memcmp(p,"&amp;",5))cp='&';
  else if(len==6&&!memcmp(p,"&quot;",6))cp='"';
  else if(len==6&&!memcmp(p,"&apos;",6))cp=39;
  else if(len==4&&!memcmp(p,"&lt;",4))cp='<';
  else if(len==4&&!memcmp(p,"&gt;",4))cp='>';
  else if(p[1]=='#'){
   char *last;const char *start=p+2;int base=10;
   if(*start=='x'||*start=='X'){base=16;start++;}
   if(start>=q||!isxdigit((unsigned char)*start))return 0;
   unsigned long v=strtoul(start,&last,base);if(last!=q||v>0x10ffff)return 0;
   cp=(unsigned)v;
  }else return 0;
  if(!title_char(out,&n,cp))return 0;
  p=q+1;
 }
 out[n]=0;return n>0;
}
#endif
