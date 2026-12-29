#ifndef VUD_GOFILE_H
#define VUD_GOFILE_H
/* Uses the bounded JSON helpers in media_folder.h and the existing OpenSSL. */
#include <openssl/sha.h>
#define GOFILE_UA "Mozilla/5.0 (Windows NT 10.0; Win64; x64) AppleWebKit/537.36 (KHTML, like Gecko) Chrome/131.0.0.0 Safari/537.36"
#define GOFILE_LANG "en-US"
#define GOFILE_DEFAULT_SALT "12af056dacea0b"
#define GOFILE_SALT_PATH "ux0:data/VitaUniversalDownloader/gofile_salt.txt"
#define GOFILE_WINDOW 14400
static int go_salt(char out[128]){
 FILE *f=fopen(GOFILE_SALT_PATH,"rb");
 if(!f){if(errno!=ENOENT&&errno!=ENOTDIR)return 0;strcpy(out,GOFILE_DEFAULT_SALT);return 1;}
 /* Read the whole small file: accept BOM and surrounding whitespace, not a
  * second token, embedded NUL, truncated value, or unreadable file. */
 char raw[512];size_t n=fread(raw,1,sizeof raw-1,f);
 int ok=!ferror(f)&&fgetc(f)==EOF&&!ferror(f);
 fclose(f);
 if(!ok||!n||memchr(raw,0,n))return 0;
 raw[n]=0;char *p=raw,*end=raw+n;
 if(n>=3&&(unsigned char)p[0]==0xef&&(unsigned char)p[1]==0xbb&&(unsigned char)p[2]==0xbf)p+=3;
 while(p<end&&isspace((unsigned char)*p))p++;
 while(end>p&&isspace((unsigned char)end[-1]))end--;
 *end=0;n=(size_t)(end-p);
 if(!n||n>=127||strspn(p,"abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789-_.")!=n)return 0;
 memcpy(out,p,n+1);return 1;
}
static int64_t go_time_slot(void){
#ifdef __vita__
 SceDateTime dt;SceUInt64 now=0;
 if(sceRtcGetCurrentClock(&dt,0)>=0&&sceRtcGetTime64_t(&dt,&now)>=0&&now>0)return (int64_t)(now/GOFILE_WINDOW);
#endif
 time_t now_time=time(NULL);return now_time>0?(int64_t)now_time/GOFILE_WINDOW:-1;
}
static int go_wt(const char *token,int64_t slot,const char *salt,char out[65]){
 char input[640];unsigned char hash[SHA256_DIGEST_LENGTH];
 int n=snprintf(input,sizeof input,"%s::%s::%s::%" PRId64 "::%s",GOFILE_UA,GOFILE_LANG,token,slot,salt);
 if(n<0||(size_t)n>=sizeof input||!SHA256((const unsigned char*)input,(size_t)n,hash))return 0;
 static const char hex[]="0123456789abcdef";
 for(size_t i=0;i<sizeof hash;i++){out[i*2]=hex[hash[i]>>4];out[i*2+1]=hex[hash[i]&15];}
 out[64]=0;return 1;
}
static int go_status(char *json,char status[80]){
 Span root={json,json+strlen(json)};return mf_text(root,"status",status,80,0);
}
static int go_guest_parse(char *json,char token[256]){
 Span root={json,json+strlen(json)},data,v;
 char status[80];token[0]=0;
 if(!go_status(json,status)||strcmp(status,"ok")||!mf_member(root,"data",&data)||!mf_member(data,"token",&v))return 0;
 char *p=v.begin,*e=v.end;while(e>p&&isspace((unsigned char)e[-1]))e--;
 if(e-p<3||*p!='"'||e[-1]!='"'||e-p-2>=256)return 0;
 size_t n=(size_t)(e-p-2);
 for(size_t i=0;i<n;i++){unsigned char c=(unsigned char)p[i+1];if(!isalnum(c)&&c!='_'&&c!='-'&&c!='.')return 0;}
 memcpy(token,p+1,n);token[n]=0;return 1;
}
static int go_window_error(const char *status){
 return !strcmp(status,"error-notPremium")||!strcmp(status,"error-invalidWebsiteToken");
}
static int go_session_error(const char *status){
 return !strcmp(status,"error-accountToken")||!strcmp(status,"error-invalidToken")||!strcmp(status,"error-token");
}
static int go_host(const char *url,char host[128]){
 if(strncmp(url,"https://",8))return 0;
 const char *h=url+8,*p=strchr(h,'/');
 if(!p||p-h>=128||p-h<=10||strncasecmp(p-10,".gofile.io",10))return 0;
 for(const char *i=h;i<p-10;i++)if(!isalnum((unsigned char)*i)&&*i!='-')return 0;
 int prefix=!strncmp(p,"/download/web/",14)?14:!strncmp(p,"/download/direct/",17)?17:0;
 if(!prefix||!p[prefix]||strpbrk(url," \t\r\n\\"))return 0;
 memcpy(host,h,p-h);host[p-h]=0;
 return 1;
}
static int go_code(const char *url,char code[64]){
 const char *p=NULL;
 if(!strncmp(url,"https://gofile.io/d/",20))p=url+17;
 else if(!strncmp(url,"https://www.gofile.io/d/",24))p=url+21;
 else if(!strncmp(url,"http://gofile.io/d/",19))p=url+16;
 else if(!strncmp(url,"http://www.gofile.io/d/",23))p=url+20;
 if(!p||!identifier(code,64,p+3))return 0;
 size_t n=strlen(code);
 return n>=4&&n<=63&&(!p[3+n]||strchr("/?#",p[3+n]));
}
static int go_file(Span file,char target[URL_CAP],char name[181]){
 Span link,original;char host[128],type[24],raw[768];
 if(!mf_text(file,"type",type,sizeof type,0)||strcmp(type,"file")||
    !mf_member(file,"link",&link)||link.end-link.begin>URL_CAP+1||
    !field_text(link.begin,link.end,target,URL_CAP,0)||!go_host(target,host))return 0;
 if(name){
  name[0]=0;
  if(mf_member(file,"name",&original)&&(size_t)(original.end-original.begin)<sizeof raw&&
     field_text(original.begin,original.end,raw,sizeof raw,0))
   leaf_name(name,raw,strlen(raw),0);
 }
 return 1;
}
/* Refuse ambiguous listings, including folders with further pages. */
static int go_single(char *json,char target[URL_CAP],char name[181],char *error,size_t cap){
 if(name)name[0]=0;
 Span root={json,json+strlen(json)},data,children,meta;
 char status[80],type[20];
 if(!mf_text(root,"status",status,sizeof status,0)||strcmp(status,"ok")||!mf_member(root,"data",&data)){
  snprintf(error,cap,"Gofile: respuesta no disponible o acceso denegado");return 0;
 }
 if(go_file(data,target,name))return 1;
 if(!mf_text(data,"type",type,sizeof type,0)||strcmp(type,"folder")||
    !mf_member(data,"children",&children))goto missing;
 char *cb=drive_ws(children.begin);
 if(cb>=children.end||*cb!='{')goto missing;
 if(mf_member(root,"metadata",&meta)){
  Span pages;
  if(mf_member(meta,"totalPages",&pages)&&strtol(pages.begin,NULL,10)>1)goto many;
 }
 Span count;
 if(mf_member(data,"childrenCount",&count)&&strtol(count.begin,NULL,10)>1)goto many;
 char *p=drive_ws(cb+1);
 if(p>=children.end||*p!='"')goto missing;
 p=strchr(p+1,'"');if(!p||p>=children.end||*(p=drive_ws(p+1))!=':')goto missing;
 p=drive_ws(p+1);
 char *end=field_end(p);
 if(!end||end>=children.end||*p!='{')goto missing;
 char *after=drive_ws(end);
 if(after>=children.end)goto missing;
 if(*after==',')goto many;
 if(*after=='}'&&go_file((Span){p,end},target,name))return 1;
missing:
 snprintf(error,cap,"Gofile: sin archivo accesible o carpeta protegida");return 0;
many:
 snprintf(error,cap,"Gofile: varios archivos. Pega el enlace de descarga de uno");return 0;
}
#endif
