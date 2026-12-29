#define _FILE_OFFSET_BITS 64
#define _POSIX_C_SOURCE 200809L
#include "download.h"
#include "release_version.h"
#include <curl/curl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <inttypes.h>
#include <ctype.h>
#include <time.h>
#include <pthread.h>
#include <errno.h>
#ifdef __vita__
#include <sys/socket.h>
#include <psp2/io/fcntl.h>
#include <psp2/kernel/processmgr.h>
#include <psp2/kernel/threadmgr.h>
#include <psp2/appmgr.h>
#include <psp2/rtc.h>
#include <psp2/io/stat.h>
#include <psp2/io/dirent.h>
static int64_t filesize(const char *p){SceIoStat s;return sceIoGetstat(p,&s)<0?-1:s.st_size;}
/* When the mount returns EINVAL for a missing leaf, enumerate its
 * parent before concluding that the path is absent. Never truncate an
 * existing or inaccessible file. */
static int path_absent(const char *p){
 SceIoStat st;int rc=sceIoGetstat(p,&st);
 if((uint32_t)rc==0x80010002u)return 1;
 if((uint32_t)rc!=0x80010016u)return 0;
 const char *slash=strrchr(p,'/');char parent[1024];
 if(!slash||slash==p||!slash[1]||(size_t)(slash-p)>=sizeof parent)return 0;
 memcpy(parent,p,slash-p);parent[slash-p]=0;
 SceUID fd=sceIoDopen(parent);if(fd<0)return 0;
 SceIoDirent e;int got;
 do{memset(&e,0,sizeof e);got=sceIoDread(fd,&e);}while(got>0&&strcasecmp(e.d_name,slash+1));
 sceIoDclose(fd);return got==0;
}
static int output_open(const char *p,int append){return sceIoOpen(p,SCE_O_WRONLY|SCE_O_CREAT|(append?SCE_O_APPEND:SCE_O_TRUNC),0666);}
/* Reopening a real partial must never truncate it or depend on O_APPEND.
 * Use a verified 64-bit offset and avoid creating over an existing path. */
static int partial_open(const char *p,int64_t offset,int exists){
 int fd=sceIoOpen(p,SCE_O_WRONLY|(exists?0:SCE_O_CREAT|SCE_O_EXCL),0666);
 if(fd<0)return fd;
 int64_t actual=sceIoLseek(fd,0,SCE_SEEK_END);
 if(actual!=offset){
  /* A failed SEEK_END is not proof of a missing file. Confirm the real
   * length again, then seek to that exact offset without truncating. */
  if(actual>=0||filesize(p)!=offset){sceIoClose(fd);return actual<0?(int)actual:-1;}
  actual=sceIoLseek(fd,offset,SCE_SEEK_SET);
  if(actual!=offset){sceIoClose(fd);return actual<0?(int)actual:-1;}
 }
 return fd;
}
static void partial_delay(void){sceKernelDelayThread(150000);}
static int output_write(int f,const void *p,size_t n){return sceIoWrite(f,p,n);}
static int output_close(int f){return sceIoClose(f);}
static int move_file(const char *a,const char *b){return sceIoRename(a,b);}

#include <openssl/ssl.h>
#include <openssl/err.h>
#include <openssl/evp.h>
#define TLS_LOG "ux0:data/VitaUniversalDownloader/tls.log"
static void tls_log(const char *,const char *,CURLcode,const char *,int);

/* Use the same POSIX socket interface as libcurl. Keep platform defaults
 * if querying or increasing the receive buffer is unsupported. */
static int tune_receive(void *user,curl_socket_t fd,curlsocktype purpose){
 if(purpose!=CURLSOCKTYPE_IPCXN)return CURL_SOCKOPT_OK;
 int before=-1,after=-1;
 socklen_t len=sizeof before;
 if(getsockopt(fd,SOL_SOCKET,SO_RCVBUF,&before,&len)==0){
  for(int size=512*1024;size>before && size>=32*1024;size/=2){
   if(setsockopt(fd,SOL_SOCKET,SO_RCVBUF,&size,sizeof size)==0)break;
  }
  len=sizeof after;
  if(getsockopt(fd,SOL_SOCKET,SO_RCVBUF,&after,&len)!=0)after=-1;
 }
 char info[96];
 snprintf(info,sizeof info,"Receive buffer bytes: %d -> %d (-1 unknown)",before,after);
 tls_log("Socket",(const char *)user,CURLE_OK,info,1);
 return CURL_SOCKOPT_OK;
}

/* Decode each PEM block separately and import its DER certificate directly.
 * Do not trust runtime files or disable curl's peer/hostname verification. */
static pthread_mutex_t trust_lock=PTHREAD_MUTEX_INITIALIZER;
static X509_STORE *trust_cache;
static char trust_path[256];
static CURLcode vita_ssl_ctx(CURL *curl,void *ctx,void *user){
 (void)curl;
 const char *path=user;
 /* Reuse only the immutable packaged trust store; still verify every
  * connection and hostname. A separate reference belongs to each SSL_CTX. */
 pthread_mutex_lock(&trust_lock);
 X509_STORE *cached=trust_cache&&path&&!strcmp(path,trust_path)&&X509_STORE_up_ref(trust_cache)?trust_cache:NULL;
 pthread_mutex_unlock(&trust_lock);
 if(cached){SSL_CTX_set_cert_store((SSL_CTX*)ctx,cached);return CURLE_OK;}
 int64_t size=filesize(path);
 CURLcode rc=CURLE_SSL_CACERT_BADFILE;
 char detail[256]="Invalid bundled CA data";
 unsigned char *pem=NULL,*base64=NULL,*der=NULL;
 int fd=-1,count=0,seen=0,skipped=0;
 X509_STORE *store=SSL_CTX_get_cert_store((SSL_CTX*)ctx);
 if(!store||size<=0||size>4*1024*1024)goto end;
 pem=malloc((size_t)size+1);
 if(!pem){rc=CURLE_OUT_OF_MEMORY;goto end;}
 fd=sceIoOpen(path,SCE_O_RDONLY,0);
 if(fd<0)goto end;
 size_t got=0;
 while(got<(size_t)size){int n=sceIoRead(fd,pem+got,(size_t)size-got>65536?65536:(size_t)size-got);if(n<=0)goto end;got+=(size_t)n;}
 pem[got]=0;
 const char *begin="-----BEGIN CERTIFICATE-----",*finish="-----END CERTIFICATE-----";
 char *p=(char*)pem;
 while((p=strstr(p,begin))){
  p+=strlen(begin);char *q=strstr(p,finish);if(!q)goto end;
  seen++;
  /* Compact inside this PEM block. The next block stays untouched. */
  base64=(unsigned char *)p;
  size_t n=0;
  for(char *i=p;i<q;i++)if(!isspace((unsigned char)*i))base64[n++]=(unsigned char)*i;
  if(!n||n%4)goto end;
  ERR_clear_error();
  der=malloc(3*(n/4));
  if(!der){rc=CURLE_OUT_OF_MEMORY;snprintf(detail,sizeof detail,"DER buffer allocation failed at %d",seen);goto end;}
  int len=EVP_DecodeBlock(der,base64,(int)n);
  if(len<0)goto end;
  if(base64[n-1]=='=')len--;
  if(n>1&&base64[n-2]=='=')len--;
  if(len<=0)goto end;
  const unsigned char *cur=der;
  X509 *cert=d2i_X509(NULL,&cur,len);
  if(!cert||cur!=der+len){
   X509_free(cert);
   unsigned long e,last=0;int oom=0;
   while((e=ERR_get_error())!=0){last=e;if(ERR_GET_REASON(e)==ERR_R_MALLOC_FAILURE)oom=1;}
   if(oom){rc=CURLE_OUT_OF_MEMORY;snprintf(detail,sizeof detail,"Out of memory parsing certificate %d",seen);goto end;}
   char why[128]="Invalid DER length or certificate";
   if(last)ERR_error_string_n(last,why,sizeof why);
   snprintf(detail,sizeof detail,"Skipped certificate %d: %s",seen,why);
   tls_log("Unusable trust anchor",path,CURLE_SSL_CACERT_BADFILE,detail,1);
   free(der);der=NULL;
   skipped++;p=q+strlen(finish);continue;
  }
  free(der);der=NULL;
  int added=X509_STORE_add_cert(store,cert);X509_free(cert);
  if(!added){snprintf(detail,sizeof detail,"X509_STORE_add_cert failed at certificate %d",seen);goto end;}
  count++;p=q+strlen(finish);
 }
 if(count>0){rc=CURLE_OK;snprintf(detail,sizeof detail,"Imported %d of %d trust anchors; skipped %d",count,seen,skipped);
  pthread_mutex_lock(&trust_lock);
  if(!trust_cache&&path&&strlen(path)<sizeof trust_path&&X509_STORE_up_ref(store)){trust_cache=store;strcpy(trust_path,path);}
  pthread_mutex_unlock(&trust_lock);
 }
 else snprintf(detail,sizeof detail,"No usable trust anchors; rejected %d",skipped);

end:
 if(rc!=CURLE_OK){unsigned long e=ERR_peek_last_error();if(e){size_t n=strlen(detail);if(n+3<sizeof detail){detail[n++]=':';detail[n++]=' ';ERR_error_string_n(e,detail+n,sizeof detail-n);}}}
 ERR_clear_error();
 if(fd>=0)sceIoClose(fd);
 free(pem);free(der);
 tls_log("Direct DER certificate import",path,rc,detail,1);
 return rc;
}
static pthread_mutex_t log_lock=PTHREAD_MUTEX_INITIALIZER;
static void tls_log(const char *stage,const char *ca,CURLcode code,const char *detail,int append){
 (void)append; /* Never erase diagnostics on the next folder request. */
 char line[1536];const curl_version_info_data *v=curl_version_info(CURLVERSION_NOW);
 int n=snprintf(line,sizeof line,"VUD TLS diagnostic 1.1: %s\nlibcurl: %s; TLS: %s\nCA bytes: %lld\nCode: %d %s\nDetail: %s\n",stage,v&&v->version?v->version:"?",v&&v->ssl_version?v->ssl_version:"?",(long long)(ca?filesize(ca):-1),(int)code,curl_easy_strerror(code),detail?detail:"");
 pthread_mutex_lock(&log_lock);
 /* Keep a bounded rolling history (at most two 512 KiB logs). */
 if(filesize(TLS_LOG)>=512*1024){
  remove(TLS_LOG ".old");
  if(move_file(TLS_LOG,TLS_LOG ".old")!=0){pthread_mutex_unlock(&log_lock);return;}
 }
 int fd=output_open(TLS_LOG,1);
 if(fd>=0){if(n>0)output_write(fd,line,(size_t)n<sizeof line?(size_t)n:sizeof line-1);output_close(fd);}
 pthread_mutex_unlock(&log_lock);
}

#else
#include <sys/stat.h>
#include <errno.h>
#include <fcntl.h>
#include <unistd.h>
static int64_t filesize(const char *p){struct stat s;return stat(p,&s)<0?-1:s.st_size;}
static int path_absent(const char *p){struct stat s;return lstat(p,&s)<0&&errno==ENOENT;}
static int partial_open(const char *p,int64_t offset,int exists){
 int fd=open(p,O_WRONLY|(exists?0:O_CREAT|O_EXCL),0666);
 if(fd<0)return -1;
 off_t actual=lseek(fd,0,SEEK_END);
 if(actual!=offset){close(fd);return -1;}
 return fd;
}
static void partial_delay(void){struct timespec ts={0,150000000};nanosleep(&ts,NULL);}
static int output_write(int f,const void *p,size_t n){return (int)write(f,p,n);}
static int output_close(int f){int r=fsync(f);int c=close(f);return r?r:c;}
static int move_file(const char *a,const char *b){return rename(a,b);}
#endif
#include <pthread.h>
#include "providers.h"
#include "web_links.h"
#include "filename.h"
#define PATH_CAP 1024
#define BLOCK_SIZE (1024u * 1024u)
#define BLOCK_FALLBACK (512u * 1024u)
#include "writer.h"
typedef struct {
 unsigned char *block;
 size_t pending,block_size;
 int write_failed,no_space,interrupted;
 Writer writer;
 CURLM *multi;
 char proposed[181],final[PATH_CAP];
 const char *dir;
 const char *filename_hint,*filename_url;
 int exists;
 char *page;size_t used;int overflow;const char *url;char meta[PATH_CAP];char etag[512],oldtag[512],modified[128],date[128];int fd,code,accepted,html,encoded;int64_t offset,first,last,total,length;uint64_t written;dl_progress progress;void *user;} State;
static void value(char *out,size_t cap,const char *p,size_t n){while(n&&isspace((unsigned char)*p)){p++;n--;}while(n&&isspace((unsigned char)p[n-1]))n--;if(n>=cap){out[0]=0;return;}memcpy(out,p,n);out[n]=0;}
static int strong(const char *t){size_t n=strlen(t);return n>=2&&t[0]=='"'&&t[n-1]=='"'&&!strchr(t,'\r')&&!strchr(t,'\n');}
static int validator(const char *v){return strong(v)||(*v&&curl_getdate(v,NULL)!=(time_t)-1&&!strpbrk(v,"\r\n"));}
static const char *response_validator(State *s){
 if(strong(s->etag))return s->etag;
 /* Last-Modified is usable as a strong validator only when the origin's
    Date is at least 60 seconds later (HTTP range validator rule). */
 time_t m=curl_getdate(s->modified,NULL),d=curl_getdate(s->date,NULL);
 return m!=(time_t)-1&&d!=(time_t)-1&&difftime(d,m)>=60?s->modified:"";
}
static int same_representation(State *s){return validator(s->oldtag)&&!strcmp(response_validator(s),s->oldtag);}
static int64_t unsatisfied_total(const char *p){
 while(*p==' '||*p=='\t')p++;
 if(strncmp(p,"bytes */",8))return -1;
 p+=8;if(!isdigit((unsigned char)*p))return -1;
 char *end;errno=0;long long n=strtoll(p,&end,10);
 if(errno==ERANGE||n<0)return -1;
 while(*end&&isspace((unsigned char)*end))end++;
 return *end?-1:(int64_t)n;
}
static int save_meta(State *s){FILE *f=fopen(s->meta,"wb");if(!f)return 0;int ok=fprintf(f,"%s\n%s\n",s->url,response_validator(s))>0;return fclose(f)==0&&ok;}
static size_t header(char *p,size_t a,size_t b,void *v){State *s=v;size_t n=a*b;char line[1024];if(n>=sizeof line)return n;memcpy(line,p,n);line[n]=0;
 if(!strncmp(line,"HTTP/",5)){char *sp=strchr(line,' ');s->code=sp?atoi(sp+1):0;s->proposed[0]=0;s->used=0;s->accepted=s->html=s->encoded=0;s->first=s->last=s->total=s->length=-1;s->etag[0]=s->modified[0]=s->date[0]=0;}
 else if(s->dir && !strncasecmp(line,"Content-Disposition:",20))disposition(s->proposed,line+20);
 else if(!strncasecmp(line,"ETag:",5))value(s->etag,sizeof s->etag,line+5,n-5);
 else if(!strncasecmp(line,"Last-Modified:",14))value(s->modified,sizeof s->modified,line+14,n-14);
 else if(!strncasecmp(line,"Date:",5))value(s->date,sizeof s->date,line+5,n-5);
 else if(!strncasecmp(line,"Content-Type:",13)){char t[256];value(t,sizeof t,line+13,n-13);s->html=!strncasecmp(t,"text/html",9)||!strncasecmp(t,"application/xhtml",17);}
 else if(!strncasecmp(line,"Content-Encoding:",17)){char t[128];value(t,sizeof t,line+17,n-17);s->encoded=*t&&strcasecmp(t,"identity");}
 else if(!strncasecmp(line,"Content-Length:",15)){char *end;long long x=strtoll(line+15,&end,10);if(end!=line+15&&x>=0)s->length=x;}
 else if(!strncasecmp(line,"Content-Range:",14)){long long f,l,t;if(s->code==416)s->total=unsatisfied_total(line+14);else if(sscanf(line+14," bytes %lld-%lld/%lld",&f,&l,&t)==3){s->first=f;s->last=l;s->total=t;}}
 else if(line[0]=='\r'||line[0]=='\n'){
  if(s->html||s->encoded)return n;
  if(s->dir && (s->code==200||s->code==206)){
   if(s->filename_hint&&*s->filename_hint)strcpy(s->proposed,s->filename_hint);
    else if(!*s->proposed)fallback_name(s->proposed,s->filename_url?s->filename_url:s->url);
   snprintf(s->final,sizeof s->final,"%s%s",s->dir,s->proposed);
   if(filesize(s->final)>=0){s->exists=1;return 0;}
  }
  if(s->offset){s->accepted=s->code==206&&s->first==s->offset&&s->total>s->first&&s->last==s->total-1&&same_representation(s)&&(s->length<0||s->length==s->total-s->offset);}
  else if(s->code==200){s->total=s->length;s->accepted=save_meta(s);}
#ifdef __vita__
  if(s->accepted&&s->total>=0){uint64_t capacity=0,available=0;if(sceAppMgrGetDevInfo("ux0:",&capacity,&available)>=0&&(uint64_t)(s->total-s->offset)>available){s->no_space=1;return 0;}}
#endif
 }
 return n;
}
/* The byte counter includes queued writes. Join and check the file before rename. */
static int flush_block(State *s){
 if(!writer_put(&s->writer,&s->block,s->pending)){s->write_failed=1;return 0;}
 s->written+=s->pending;
 s->pending=0;
 return 1;
}
static size_t body(char *p,size_t a,size_t b,void *v){State *s=v;size_t n=a*b;if(s->code>=300&&s->code<600)return n;if(s->page && s->html && s->code==200 && !s->encoded){
 if(n>PAGE_LIMIT-s->used){s->overflow=1;return 0;}
 memcpy(s->page+s->used,p,n);s->used+=n;s->page[s->used]=0;return n;
 }
 if(!s->accepted){return 0;}
 if(s->total>=0&&n>(uint64_t)s->total-(uint64_t)s->offset-s->written-s->pending){return 0;}
 size_t pos=0;
 while(pos<n){
  size_t take=s->block_size-s->pending;
  if(take>n-pos)take=n-pos;
  memcpy(s->block+s->pending,p+pos,take);
  pos+=take;
  s->pending+=take;
  // libcurl can deliver a whole fast response between progress notifications.
  if(s->progress && s->pending/65536 != (s->pending-take)/65536){
   s->interrupted=s->progress(s->user,s->offset+s->written+s->pending,s->total<0?0:(uint64_t)s->total);
   if(s->interrupted)return 0;
  }
  if(s->pending==s->block_size && !flush_block(s))return 0;
 }
 return n;
}
static int progress_cb(void *v,curl_off_t t,curl_off_t d,curl_off_t ut,curl_off_t ud){(void)t;(void)d;(void)ut;(void)ud;State *s=v;if(s->interrupted)return s->interrupted;s->interrupted=s->progress?s->progress(s->user,s->offset+s->written+s->pending,s->total<0?0:(uint64_t)s->total):0;return s->interrupted;}

/* Keep the easy handle attached only during a request. Poll in short intervals
 * so cancellation and the independent idle watchdog do not depend on incoming
 * bytes or libcurl invoking its progress callback. The multi handle retains
 * its connection/DNS cache for provider redirects and metadata within a job. */
#ifndef VUD_IDLE_MS
#define VUD_IDLE_MS 25000
#endif
static uint64_t monotonic_ms(void){
#ifdef __vita__
 return sceKernelGetProcessTimeWide()/1000;
#else
 struct timespec ts;clock_gettime(CLOCK_MONOTONIC,&ts);
 return (uint64_t)ts.tv_sec*1000+ts.tv_nsec/1000000;
#endif
}
static void short_wait(void){
#ifdef __vita__
 sceKernelDelayThread(20000);
#else
 struct timespec ts={0,20000000};nanosleep(&ts,NULL);
#endif
}
static CURLcode perform_request(CURL *c,State *s){
 if(!s->multi)s->multi=curl_multi_init();
 if(!s->multi)return CURLE_OUT_OF_MEMORY;
 if(curl_multi_add_handle(s->multi,c)!=CURLM_OK)return CURLE_FAILED_INIT;
 CURLcode rc=CURLE_RECV_ERROR;int running=0;curl_off_t prev=-1;
 uint64_t changed=monotonic_ms(),last_poll=0;
 for(;;){
  uint64_t now=monotonic_ms();
  if(s->interrupted||(now-last_poll>=100&&s->progress&&(s->interrupted=s->progress(s->user,s->offset+s->written+s->pending,s->total<0?0:(uint64_t)s->total)))){
   rc=CURLE_ABORTED_BY_CALLBACK;break;
  }
  if(now-last_poll>=100)last_poll=now;
  CURLMcode m=curl_multi_perform(s->multi,&running);
  if(m!=CURLM_OK){rc=CURLE_RECV_ERROR;break;}
  int left=0;CURLMsg *message;
  while((message=curl_multi_info_read(s->multi,&left))){
   if(message->msg==CURLMSG_DONE&&message->easy_handle==c){rc=message->data.result;goto end;}
  }
  if(!running)break;
  curl_off_t bytes=0;curl_easy_getinfo(c,CURLINFO_SIZE_DOWNLOAD_T,&bytes);
  now=monotonic_ms();
  if(bytes!=prev){prev=bytes;changed=now;}
  if(now-changed>=VUD_IDLE_MS){rc=CURLE_OPERATION_TIMEDOUT;break;}
  int fds=0;
  if(curl_multi_wait(s->multi,NULL,0,150,&fds)!=CURLM_OK)break;
  if(!fds)short_wait();
 }
end:
 curl_multi_remove_handle(s->multi,c);
 return rc;
}
static void finish_multi(State *s){if(s->multi){curl_multi_cleanup(s->multi);s->multi=NULL;}}

#include "media_folder.h"

/* Metadata only: never write an API/error response to the destination. */
static size_t metadata_body(char *p,size_t a,size_t b,void *v){
 State *s=v;size_t n=a*b;
 if(n>PAGE_LIMIT-s->used){s->overflow=1;return 0;}
 memcpy(s->page+s->used,p,n);s->used+=n;s->page[s->used]=0;return n;
}
static size_t metadata_header(char *p,size_t a,size_t b,void *v){
 State *s=v;size_t n=a*b;
 if(n>=5&&!memcmp(p,"HTTP/",5)){s->used=0;s->page[0]=0;}
 return n;
}
static int mf_page_for_key(const char *value,const char *id,char *out,size_t cap){
 const char *host="https://www.mediafire.com/",*alt="https://mediafire.com/";
 if(strpbrk(value," \\\r\n\t"))return 0;
 const char *path=!strncmp(value,host,strlen(host))?value+strlen(host):!strncmp(value,alt,strlen(alt))?value+strlen(alt):NULL;
 if(!path)return 0;
 const char *p=!strncmp(path,"file/",5)?path+5:!strncmp(path,"download/",9)?path+9:*path=='?'?path+1:NULL;
 size_t n=strlen(id);
 if(!p||strncmp(p,id,n)||(p[n]&&!strchr("/?&#",p[n]))||strstr(path,".."))return 0;
 int written=snprintf(out,cap,"%s%s",host,path);
 return written>0&&(size_t)written<cap;
}
static int media_metadata(CURL *c,State *s,const char *url,const char *ca,char *direct,MediaPreview *preview){
 char api[512];long code=0;
 if(!s->page||!media_info_url(url,api,sizeof api))return 0;
 s->used=0;s->overflow=0;s->page[0]=0;
 curl_easy_setopt(c,CURLOPT_URL,api);
 curl_easy_setopt(c,CURLOPT_FOLLOWLOCATION,0L);
 curl_easy_setopt(c,CURLOPT_RANGE,NULL);
 curl_easy_setopt(c,CURLOPT_HTTPHEADER,NULL);
 curl_easy_setopt(c,CURLOPT_REFERER,NULL);
 curl_easy_setopt(c,CURLOPT_USERAGENT,"VitaUniversalDownloader/1.2.6");
 curl_easy_setopt(c,CURLOPT_TIMEOUT,15L);
 curl_easy_setopt(c,CURLOPT_HEADERFUNCTION,metadata_header);
 curl_easy_setopt(c,CURLOPT_WRITEFUNCTION,metadata_body);
 CURLcode result=perform_request(c,s);
 curl_easy_getinfo(c,CURLINFO_RESPONSE_CODE,&code);
#ifdef __vita__
 char detail[768],safe[512];
 mf_diagnostic(s->page,safe,sizeof safe);
 snprintf(detail,sizeof detail,"HTTP %ld; bytes=%lu; overflow=%d; JSON=%s",code,(unsigned long)s->used,s->overflow,safe);
 tls_log("MediaFire public metadata",ca,result,detail,1);
#else
 (void)ca;
#endif
 if(result!=CURLE_OK||code!=200||s->overflow)return 0;
 char original[URL_CAP],normal[URL_CAP]={0};
 snprintf(original,sizeof original,"%s",url);
 int found=mf_public_link(s->page,direct,URL_CAP);
#ifdef __vita__
 tls_log("MediaFire metadata parser",ca,CURLE_OK,!found?"rejected: missing Success, file_info or public privacy":found==1?"public metadata only; direct absent or malformed":media_url(direct)?"valid direct link":"direct field rejected: invalid CDN host",1);
#endif
 if(!found)return 0;
 if(preview){
  Span root={s->page,s->page+s->used},resp,info;
  if(mf_member(root,"response",&resp)&&mf_member(resp,"file_info",&info)){
   char name[181],size[32];
   if(mf_text(info,"filename",name,sizeof name,0)&&!strpbrk(name,"\r\n"))snprintf(preview->name,sizeof preview->name,"%s",name);
   if(mf_text(info,"size",size,sizeof size,0)&&*size&&isdigit((unsigned char)*size)){
    char *end=NULL;unsigned long long n=strtoull(size,&end,10);
    if(end&&!*end){preview->size=(uint64_t)n;preview->size_known=1;}
   }
  }
 }
 if(found==2&&media_url(direct))return 2;
 // Metadata alone does not grant a download. Request the public link for this key.
 const char *key=query_arg(api,"quick_key");
 char id[256];
 if(!key||!identifier(id,sizeof id,key))return 1;
 Span doc={s->page,s->page+s->used},response,info,links;
 char candidate[URL_CAP];
 if(mf_member(doc,"response",&response)&&mf_member(response,"file_info",&info)&&
    mf_member(info,"links",&links)&&mf_text(links,"normal_download",candidate,sizeof candidate,0)&&strlen(candidate)<sizeof candidate-1)
  mf_page_for_key(candidate,id,normal,sizeof normal);
 snprintf(api,sizeof api,"https://www.mediafire.com/api/1.5/file/get_links.php?quick_key=%s&link_type=direct_download&response_format=json",id);
 for(int pass=0;pass<3;pass++){
  if(pass==1)snprintf(api,sizeof api,"https://www.mediafire.com/api/1.5/file/get_links.php?quick_key=%s&link_type=normal_download&response_format=json",id);
  if(pass==2)snprintf(api,sizeof api,"https://www.mediafire.com/api/1.5/file/get_links.php?quick_key=%s&response_format=json",id);
  s->used=0;s->overflow=0;s->page[0]=0;
  if(curl_easy_setopt(c,CURLOPT_URL,api)!=CURLE_OK)break;
  result=perform_request(c,s);
  curl_easy_getinfo(c,CURLINFO_RESPONSE_CODE,&code);
#ifdef __vita__
  mf_diagnostic(s->page,safe,sizeof safe);
  snprintf(detail,sizeof detail,"HTTP %ld; bytes=%lu; overflow=%d; JSON=%s",code,(unsigned long)s->used,s->overflow,safe);
  tls_log(pass==0?"MediaFire get_links direct":pass==1?"MediaFire get_links normal":"MediaFire get_links default",ca,result,detail,1);
#endif
  if(result!=CURLE_OK||s->overflow)break;
  if(code!=200)continue;
  Span root={s->page,s->page+s->used},resp,list,entry,field;
  char status[24];
  if(!mf_member(root,"response",&resp)||!mf_text(resp,"result",status,sizeof status,0)||strcmp(status,"Success")||!mf_member(resp,"links",&list))continue;
  char *first=drive_ws(list.begin);
  if(first>=list.end||*first!='[')continue;
  entry.begin=drive_ws(first+1);entry.end=list.end;
  if(mf_member(entry,"direct_download",&field)&&field.end-field.begin<URL_CAP&&mf_text(entry,"direct_download",direct,URL_CAP,0)&&media_url(direct))return 2;
  if(mf_member(entry,"normal_download",&field)&&field.end-field.begin<URL_CAP&&mf_text(entry,"normal_download",candidate,sizeof candidate,0)){
   if(media_url(candidate)){strcpy(direct,candidate);return 2;}
   if(strcmp(candidate,original))mf_page_for_key(candidate,id,normal,sizeof normal);
  }
 }
 if(*normal&&strcmp(original,normal)){
  strcpy(direct,normal);return 3;
 }
 return 1;
}

/* Match the normal public download request, including HTTPS and referer. */
static void media_request_options(CURL *c){
 curl_easy_setopt(c,CURLOPT_USERAGENT,"Mozilla/5.0 (X11; Linux x86_64) AppleWebKit/537.36 (KHTML, like Gecko) Chrome/131.0.0.0 Safari/537.36");
 curl_easy_setopt(c,CURLOPT_ACCEPT_ENCODING,"identity");
 const curl_version_info_data *features=curl_version_info(CURLVERSION_NOW);
 if(curl_easy_setopt(c,CURLOPT_HTTP_VERSION,features&&(features->features&CURL_VERSION_HTTP2)?(long)CURL_HTTP_VERSION_2TLS:(long)CURL_HTTP_VERSION_1_1)!=CURLE_OK)
  curl_easy_setopt(c,CURLOPT_HTTP_VERSION,(long)CURL_HTTP_VERSION_1_1);
}
/* Resolve public MediaFire links without writing a payload to storage. */
int mediafire_preview(const char *url,const char *ca,MediaPreview *out,dl_progress progress,void *user,char *error,size_t cap){
 State s={0};CURL *c=NULL;int rc=-1;long code=0;char target[URL_CAP],direct[URL_CAP]={0},api[512];
 memset(out,0,sizeof *out);s.total=-1;s.progress=progress;s.user=user;
 if(!url||strlen(url)>=URL_CAP||strpbrk(url,"\r\n")||strncmp(url,"https://",8)){
  snprintf(error,cap,"MediaFire: enlace no valido");return -1;
 }
 if(media_url(url)){snprintf(out->direct,sizeof out->direct,"%s",url);fallback_name(out->name,url);snprintf(error,cap,"Enlace directo recibido");return 0;}
 if(prepare_link(url,target)!=MEDIA||!media_info_url(target,api,sizeof api)){
  snprintf(error,cap,"MediaFire: usa un enlace de archivo publico");return -1;
 }
 fallback_name(out->name,target);
 s.page=calloc(1,PAGE_LIMIT+1);c=curl_easy_init();
 if(!s.page||!c){snprintf(error,cap,"Sin memoria para consultar enlace");goto end;}
 curl_easy_setopt(c,CURLOPT_NOSIGNAL,1L);
 curl_easy_setopt(c,CURLOPT_CONNECTTIMEOUT,10L);
 curl_easy_setopt(c,CURLOPT_TIMEOUT,15L);
 curl_easy_setopt(c,CURLOPT_COOKIEFILE,"");
 curl_easy_setopt(c,CURLOPT_SSL_VERIFYPEER,1L);curl_easy_setopt(c,CURLOPT_SSL_VERIFYHOST,2L);
#if LIBCURL_VERSION_NUM >= 0x075500
 curl_easy_setopt(c,CURLOPT_PROTOCOLS_STR,"https");curl_easy_setopt(c,CURLOPT_REDIR_PROTOCOLS_STR,"https");
#else
 curl_easy_setopt(c,CURLOPT_PROTOCOLS,CURLPROTO_HTTPS);curl_easy_setopt(c,CURLOPT_REDIR_PROTOCOLS,CURLPROTO_HTTPS);
#endif
#ifdef __vita__
 if(!ca||curl_easy_setopt(c,CURLOPT_CAINFO,NULL)!=CURLE_OK||curl_easy_setopt(c,CURLOPT_CAPATH,NULL)!=CURLE_OK||
    curl_easy_setopt(c,CURLOPT_SSL_CTX_FUNCTION,vita_ssl_ctx)!=CURLE_OK||curl_easy_setopt(c,CURLOPT_SSL_CTX_DATA,(void*)ca)!=CURLE_OK||
    curl_easy_setopt(c,CURLOPT_SSL_SESSIONID_CACHE,0L)!=CURLE_OK){snprintf(error,cap,"MediaFire: CA no disponible");goto end;}
#else
 if(ca)curl_easy_setopt(c,CURLOPT_CAINFO,ca);
#endif
 curl_easy_setopt(c,CURLOPT_HEADERDATA,&s);curl_easy_setopt(c,CURLOPT_WRITEDATA,&s);
 curl_easy_setopt(c,CURLOPT_XFERINFOFUNCTION,progress_cb);curl_easy_setopt(c,CURLOPT_XFERINFODATA,&s);curl_easy_setopt(c,CURLOPT_NOPROGRESS,0L);
 // Try the public landing page first; metadata APIs are a fallback.
 curl_easy_setopt(c,CURLOPT_HEADERFUNCTION,metadata_header);
 curl_easy_setopt(c,CURLOPT_WRITEFUNCTION,metadata_body);
 curl_easy_setopt(c,CURLOPT_URL,target);
 curl_easy_setopt(c,CURLOPT_FOLLOWLOCATION,0L);
 media_request_options(c);
 // Follow only public canonical landing redirects for the same file key.
 char key[256];const char *arg=query_arg(api,"quick_key");
 int key_ok=arg&&identifier(key,sizeof key,arg);
 char next_page[URL_CAP];
 CURLcode result=CURLE_OK;
 for(int hop=0;hop<4;hop++){
 s.used=0;s.overflow=0;s.page[0]=0;
 result=perform_request(c,&s);
 curl_easy_getinfo(c,CURLINFO_RESPONSE_CODE,&code);
#ifdef __vita__
 char page_detail[192];
 snprintf(page_detail,sizeof page_detail,"HTTP %ld; bytes=%lu; overflow=%d; cancelled=%d; downloadButton=%d",code,(unsigned long)s.used,s.overflow,s.interrupted,strstr(s.page,"downloadButton")!=NULL);
 tls_log("MediaFire preview page",ca,result,page_detail,1);
#endif
 if(result==CURLE_OK&&code>=300&&code<400){
  char *redirect=NULL;curl_easy_getinfo(c,CURLINFO_REDIRECT_URL,&redirect);
  if(redirect&&strlen(redirect)<URL_CAP&&media_url(redirect)){strcpy(direct,redirect);rc=0;goto ready;}
  if(redirect&&key_ok&&mf_page_for_key(redirect,key,next_page,sizeof next_page)&&strcmp(next_page,target)){
   curl_easy_setopt(c,CURLOPT_REFERER,target);strcpy(target,next_page);curl_easy_setopt(c,CURLOPT_URL,target);continue;
  }
 }
 break;
 }
 if(result==CURLE_OK&&code==200&&!s.overflow&&media_link(s.page,direct)){rc=0;goto ready;}
 if(s.interrupted){snprintf(error,cap,"Consulta cancelada");goto end;}
 if(code!=401&&code!=403&&code!=429){
  // The official public metadata may contain a file link even if HTML changed.
  int verified=media_metadata(c,&s,target,ca,direct,out);
#ifdef __vita__
  tls_log("MediaFire preview resolution",ca,CURLE_OK,verified==2?"API direct":verified==3?"API public page":verified==1?"public metadata but no link":"API metadata rejected/unavailable",1);
#endif
  if(verified==2&&media_url(direct)){rc=0;goto ready;}
 }
 snprintf(error,cap,"%s",code==403?"MediaFire 403: envia enlace directo desde navegador por Wi-Fi":"MediaFire: enlace directo no disponible; intenta descargar");
 goto end;
ready:
#ifdef __vita__
 tls_log("MediaFire preview ready",ca,CURLE_OK,"Validated CDN URL present; URL redacted",1);
#endif
 snprintf(out->direct,sizeof out->direct,"%s",direct);
 snprintf(error,cap,"MediaFire: enlace directo listo");
end:
 finish_multi(&s);if(c)curl_easy_cleanup(c);
 free(s.page);return rc;
}


/* Probe public links without keeping any payload or session cookies. HEAD
 * is preferred; a one-byte GET is a fallback when HEAD is not implemented.
 * Don't report HTML, JSON or a login page as a downloadable file. */
typedef struct {int attachment,body_seen;uint64_t range_total;} DirectHeaders;
static size_t direct_header(char *buf,size_t sz,size_t nm,void *arg){
 size_t n=sz*nm;DirectHeaders *h=arg;
 if(n>=5&&!strncmp(buf,"HTTP/",5)){h->attachment=0;h->range_total=0;h->body_seen=0;}
 if(n>=20&&!strncasecmp(buf,"Content-Disposition:",20)){
  size_t i=20;while(i<n&&(buf[i]==' '||buf[i]=='\t'))i++;
  if(n-i>=10&&!strncasecmp(buf+i,"attachment",10))h->attachment=1;
 }
 if(n>=14&&!strncasecmp(buf,"Content-Range:",14)){
  const char *slash=memchr(buf,'/',n);
  if(slash&&slash+1<buf+n&&isdigit((unsigned char)slash[1])){
   uint64_t value=0;const char *p=slash+1;
   while(p<buf+n&&isdigit((unsigned char)*p)){unsigned digit=*p++-'0';if(value>(UINT64_MAX-digit)/10){value=0;break;}value=value*10+digit;}
   h->range_total=value;
  }
 }
 return n;
}
static size_t direct_discard(char *buf,size_t sz,size_t nm,void *arg){
 (void)buf;DirectHeaders *h=arg;if(sz&&nm)h->body_seen=1;return 0; // stop at first payload; never save it
}
static int direct_content(CURL *c,DirectHeaders *h,long status){
 char *type=NULL;curl_easy_getinfo(c,CURLINFO_CONTENT_TYPE,&type);
 return status>=200&&status<300&&(h->attachment||(type&&
   strncasecmp(type,"text/html",9)&&strncasecmp(type,"application/xhtml",17)&&
   strncasecmp(type,"application/json",16)&&strncasecmp(type,"text/xml",8)&&strncasecmp(type,"application/xml",15)));
}
#include "gofile.h"
static int go_prepare(const char *,char [URL_CAP],int,const char *,dl_progress,void *,char *,size_t,char [512],char [181]);
int resolve_direct_link(const char *url,const char *ca,MediaPreview *out,dl_progress progress,void *user,char *error,size_t cap){
 memset(out,0,sizeof *out);
 if(!url||strlen(url)>=URL_CAP||strpbrk(url,"\r\n")||(strncmp(url,"https://",8)&&strncmp(url,"http://",7))){
  snprintf(error,cap,"Enlace HTTP/HTTPS no valido");return -1;
 }
 char target[URL_CAP];enum provider p=prepare_link(url,target);
 char go_cookie[512]={0},go_server[128];
 int go=p==GO_SHARE||go_host(target,go_server);
 if(go&&!go_prepare(url,target,p==GO_SHARE,ca,progress,user,error,cap,go_cookie,out->name))return -1;
 char media_error[256]={0};
 if(p==MEDIA){
  if(!mediafire_preview(url,ca,out,progress,user,media_error,sizeof media_error)&&*out->direct){
   snprintf(target,sizeof target,"%s",out->direct);
  }else{memset(out,0,sizeof *out);snprintf(error,cap,"%s",*media_error?media_error:"MediaFire: no se obtuvo un enlace publico");return -1;}
 }
 if(p==BAD_DRIVE){snprintf(error,cap,"Drive: usa un archivo publico, no una carpeta");return -1;}
 if(progress&&progress(user,0,0)){memset(out,0,sizeof *out);snprintf(error,cap,"Consulta cancelada");return -1;}
 State s={0};s.total=-1;s.progress=progress;s.user=user;
 CURL *c=curl_easy_init();if(!c){snprintf(error,cap,"Sin memoria");return -1;}
 int rc=-1;DirectHeaders h={0};
 if(*go_cookie&&curl_easy_setopt(c,CURLOPT_COOKIELIST,go_cookie)!=CURLE_OK){
  snprintf(error,cap,"Gofile: fallo de sesion");curl_easy_cleanup(c);return -1;
 }
 curl_easy_setopt(c,CURLOPT_URL,target);
 curl_easy_setopt(c,CURLOPT_NOBODY,1L);
 curl_easy_setopt(c,CURLOPT_USERAGENT,go?GOFILE_UA:"VitaUniversalDownloader/2.5.1");
 if(go&&curl_easy_setopt(c,CURLOPT_REFERER,"https://gofile.io/")!=CURLE_OK){curl_easy_cleanup(c);snprintf(error,cap,"Gofile: no se pudo configurar Referer");return -1;}
 if(p==MEDIA||p==MEDIA_DIRECT){
  char public_page[URL_CAP];
  media_request_options(c);curl_easy_setopt(c,CURLOPT_COOKIEFILE,"");
  if(p==MEDIA){prepare_link(url,public_page);curl_easy_setopt(c,CURLOPT_REFERER,public_page);}
  else if(media_share_from_cdn(url,public_page,sizeof public_page))curl_easy_setopt(c,CURLOPT_REFERER,public_page);
 }
 curl_easy_setopt(c,CURLOPT_FOLLOWLOCATION,1L);
 curl_easy_setopt(c,CURLOPT_MAXREDIRS,8L);
 curl_easy_setopt(c,CURLOPT_NOSIGNAL,1L);
 curl_easy_setopt(c,CURLOPT_CONNECTTIMEOUT,8L);
 curl_easy_setopt(c,CURLOPT_TIMEOUT,20L);
 curl_easy_setopt(c,CURLOPT_SSL_VERIFYPEER,1L);
 curl_easy_setopt(c,CURLOPT_SSL_VERIFYHOST,2L);
#if LIBCURL_VERSION_NUM >= 0x075500
 curl_easy_setopt(c,CURLOPT_PROTOCOLS_STR,"http,https");
 curl_easy_setopt(c,CURLOPT_REDIR_PROTOCOLS_STR,!strncmp(target,"https://",8)?"https":"http,https");
#else
 curl_easy_setopt(c,CURLOPT_PROTOCOLS,CURLPROTO_HTTP|CURLPROTO_HTTPS);
 curl_easy_setopt(c,CURLOPT_REDIR_PROTOCOLS,!strncmp(target,"https://",8)?CURLPROTO_HTTPS:CURLPROTO_HTTP|CURLPROTO_HTTPS);
#endif
#ifdef __vita__
 if(!ca||curl_easy_setopt(c,CURLOPT_CAINFO,NULL)!=CURLE_OK||curl_easy_setopt(c,CURLOPT_CAPATH,NULL)!=CURLE_OK||
    curl_easy_setopt(c,CURLOPT_SSL_CTX_FUNCTION,vita_ssl_ctx)!=CURLE_OK||curl_easy_setopt(c,CURLOPT_SSL_CTX_DATA,(void*)ca)!=CURLE_OK||
    curl_easy_setopt(c,CURLOPT_SSL_SESSIONID_CACHE,0L)!=CURLE_OK){snprintf(error,cap,"CA no disponible");goto end_direct;}
#else
 if(ca)curl_easy_setopt(c,CURLOPT_CAINFO,ca);
#endif
 curl_easy_setopt(c,CURLOPT_HEADERFUNCTION,direct_header);curl_easy_setopt(c,CURLOPT_HEADERDATA,&h);
 CURLcode result=perform_request(c,&s);
 long status=0;char *effective=NULL;int used_get=0;
 curl_easy_getinfo(c,CURLINFO_RESPONSE_CODE,&status);
 // A download endpoint may support GET but no HEAD, or omit its type on HEAD.
 if(!s.interrupted&&(status==403||status==405||status==501||
     (result==CURLE_OK&&status>=200&&status<300&&!direct_content(c,&h,status)))){
  used_get=1;memset(&h,0,sizeof h);
  curl_easy_setopt(c,CURLOPT_NOBODY,0L);curl_easy_setopt(c,CURLOPT_HTTPGET,1L);
  curl_easy_setopt(c,CURLOPT_RANGE,"0-0");curl_easy_setopt(c,CURLOPT_WRITEFUNCTION,direct_discard);curl_easy_setopt(c,CURLOPT_WRITEDATA,&h);
  result=perform_request(c,&s);curl_easy_getinfo(c,CURLINFO_RESPONSE_CODE,&status);
 }
 curl_easy_getinfo(c,CURLINFO_EFFECTIVE_URL,&effective);
 if(s.interrupted||!(result==CURLE_OK||(used_get&&result==CURLE_WRITE_ERROR&&h.body_seen))||
    !effective||strlen(effective)>=URL_CAP||!direct_content(c,&h,status)||
    (p==GO_SHARE&&prepare_link(effective,(char[URL_CAP]){0})==GO_SHARE)||
    ((p==MEDIA||p==MEDIA_DIRECT)&&!media_url(effective))){
  memset(out,0,sizeof *out);
  if(s.interrupted)snprintf(error,cap,"Consulta cancelada");
  else if(p==GO_SHARE)snprintf(error,cap,"Gofile: no se pudo verificar la descarga (HTTP %ld)",status);
  else if(p==MEDIA||p==MEDIA_DIRECT)snprintf(error,cap,"MediaFire: no se pudo verificar el directo (HTTP %ld); prueba en navegador",status);
  else snprintf(error,cap,"Sin enlace de archivo verificable (HTTP %ld); usa descarga normal",status);
  goto end_direct;
 }
 strcpy(out->direct,effective);if(!*out->name)fallback_name(out->name,effective);
 curl_off_t size=-1;curl_easy_getinfo(c,CURLINFO_CONTENT_LENGTH_DOWNLOAD_T,&size);
 if(h.range_total){out->size=h.range_total;out->size_known=1;}
 else if(size>=0&&status!=206){out->size=(uint64_t)size;out->size_known=1;}
 snprintf(error,cap,"Enlace directo listo; puede caducar");rc=0;
end_direct:
 if(rc)memset(out,0,sizeof *out);
#ifdef __vita__
 {char detail[160];snprintf(detail,sizeof detail,"Result: %s",error);tls_log("Direct link validation",ca,rc?CURLE_HTTP_RETURNED_ERROR:CURLE_OK,detail,1);}
#endif
 finish_multi(&s);curl_easy_cleanup(c);return rc;
}

static int download_impl(const char *url,const char *hint,const char *dest,char *auto_name,WebLinks *links,const char *ca,dl_progress progress,void *user,char *error,size_t error_size,int clean,dl_journal journal,void *journal_user,const char *temp_base){
#define FAIL(...) do{snprintf(error,error_size,__VA_ARGS__);goto cleanup;}while(0)
 State s={0};s.fd=-1;s.total=-1;s.url=url;s.progress=progress;s.user=user;CURL *c=NULL;struct curl_slist *headers=NULL;char part[PATH_CAP],saved[URL_CAP],ifrange[600];int rc=-1,owned=0;CURLcode result;char curlerr[CURL_ERROR_SIZE]={0};
 if(strlen(url)>=URL_CAP||strpbrk(url,"\r\n")|| (strncmp(url,"https://",8)&&strncmp(url,"http://",7)))FAIL("URL HTTP/HTTPS no valida");
 char target[URL_CAP],range[64];
 enum provider provider=prepare_link(url,target);
 char go_cookie[512]={0},go_server[128],go_name[181]={0};
 int go=provider==GO_SHARE||go_host(target,go_server);
 if(go&&!go_prepare(url,target,provider==GO_SHARE,ca,progress,user,error,error_size,go_cookie,go_name))goto cleanup;
 if(go){provider=DIRECT;s.filename_hint=go_name;s.filename_url=target;}
 if(provider==BAD_DRIVE)FAIL("Drive: usa el enlace de un archivo publico");
 if(provider==MEDIA || provider==DRIVE || (links && provider==DIRECT)){
  s.page=calloc(1,PAGE_LIMIT+1);
  if(!s.page)FAIL("Sin memoria para la pagina");
 }
 char temp[PATH_CAP-10];
 if(auto_name){
  size_t len=strlen(dest);
  if(!len || dest[len-1]!='/' || len+181>=PATH_CAP)FAIL("Carpeta no valida");
  s.dir=dest;
  snprintf(temp,sizeof temp,"%s.vud-%08x",dest,url_key(url));
  dest=temp;
 }
 if(strlen(dest)+8>=PATH_CAP)FAIL("Ruta demasiado larga");
 if(temp_base&&auto_name)FAIL("Ruta temporal incompatible");
 const char *sidecar=temp_base?temp_base:dest;
 if(strlen(sidecar)+8>=PATH_CAP)FAIL("Ruta temporal demasiado larga");
 snprintf(part,sizeof part,"%s.part",sidecar);snprintf(s.meta,sizeof s.meta,"%s.meta",sidecar);
 if(!path_absent(dest))FAIL("Destino existente o inaccesible; datos conservados");
 int64_t existing=filesize(part);s.offset=existing>0?existing:0;
 if(s.offset){
  FILE *f=fopen(s.meta,"rb");int valid=0;
  if(f){int ok=fgets(saved,sizeof saved,f)!=NULL&&fgets(s.oldtag,sizeof s.oldtag,f)!=NULL;fclose(f);if(ok){saved[strcspn(saved,"\r\n")]=0;s.oldtag[strcspn(s.oldtag,"\r\n")]=0;valid=!strcmp(saved,url)&&validator(s.oldtag);}}
  if(!valid){
   if(clean!=2)FAIL("Servidor sin validador seguro; parcial conservado");
   /* Preserve incompatible old data rather than appending to it. */
   char backup[PATH_CAP];int moved=0;
   for(unsigned i=0;i<100;i++){int n=snprintf(backup,sizeof backup,"%s.bak%u",part,i);if(n<0||(size_t)n>=sizeof backup)break;if(filesize(backup)>=0)continue;if(move_file(part,backup)==0)moved=1;break;}
   if(!moved)FAIL("No se pudo conservar parcial anterior");
   s.offset=0;s.oldtag[0]=0;
  }
 }
 c=curl_easy_init();if(!c)FAIL("No se pudo iniciar curl");
 curl_easy_setopt(c,CURLOPT_ERRORBUFFER,curlerr);
 if(*go_cookie&&curl_easy_setopt(c,CURLOPT_COOKIELIST,go_cookie)!=CURLE_OK)FAIL("Gofile: fallo de sesión");
 if(s.page && provider!=DIRECT)curl_easy_setopt(c,CURLOPT_COOKIEFILE,"");
 s.block_size=BLOCK_SIZE;
 s.block=malloc(s.block_size);
 if(!s.block){s.block_size=BLOCK_FALLBACK;s.block=malloc(s.block_size);}
 if(!s.block){s.block_size=256u*1024u;s.block=malloc(s.block_size);}
 if(!s.block)FAIL("Sin memoria para el buffer de escritura");
 /* SD2Vita can transiently reject an open while its I/O settles. Recheck
  * the exact file size on every attempt; never recreate a nonempty partial. */
 int attempted=0;
 int64_t observed=-1;
 for(int attempt=0;attempt<4;attempt++){
  if(attempt)partial_delay();
  int64_t actual=filesize(part);
  observed=actual;
  if(actual>=0?actual!=s.offset:(s.offset>0||!path_absent(part)))continue;
  /* A failed stat may also mean a missing leaf under a deep directory.
   * Only create with O_EXCL; never assume it is safe to truncate. */
  attempted=1;
  s.fd=partial_open(part,s.offset,actual>=0);
  if(s.fd>=0)break;
 }
 if(s.fd<0){
#ifdef __vita__
  SceIoStat st;
  int stat_rc=sceIoGetstat(part,&st);
  char detail[192];snprintf(detail,sizeof detail,"Partial %s 0x%08x; stat=0x%08x; len=%u; offset=%" PRId64 "; actual=%" PRId64,
   attempted?"open":"size mismatch",(unsigned)s.fd,(unsigned)stat_rc,(unsigned)strlen(part),s.offset,observed);
  tls_log("Storage",ca,CURLE_WRITE_ERROR,detail,1);
   /* Local diagnostics only. No URLs, TLS secrets or tokens. */
   tls_log("Partial path",ca,CURLE_WRITE_ERROR,part,1);
   tls_log("Destination path",ca,CURLE_WRITE_ERROR,dest,1);
#endif
  if(!attempted)FAIL("Parcial distinto: %" PRId64 " de %" PRId64 "; conservado",observed,s.offset);
  FAIL("No se pudo abrir parcial (0x%08x); revisa almacenamiento",(unsigned)s.fd);
 }
 owned=1;writer_init(&s.writer,s.fd,s.block_size);
 curl_easy_setopt(c,CURLOPT_URL,target);curl_easy_setopt(c,CURLOPT_FOLLOWLOCATION,1L);curl_easy_setopt(c,CURLOPT_MAXREDIRS,8L);
#if LIBCURL_VERSION_NUM >= 0x075500
 curl_easy_setopt(c,CURLOPT_PROTOCOLS_STR,"http,https");curl_easy_setopt(c,CURLOPT_REDIR_PROTOCOLS_STR,!strncmp(target,"https://",8)?"https":"http,https");
#else
 curl_easy_setopt(c,CURLOPT_PROTOCOLS,CURLPROTO_HTTP|CURLPROTO_HTTPS);curl_easy_setopt(c,CURLOPT_REDIR_PROTOCOLS,!strncmp(target,"https://",8)?CURLPROTO_HTTPS:CURLPROTO_HTTP|CURLPROTO_HTTPS);
#endif
 curl_easy_setopt(c,CURLOPT_SSL_VERIFYPEER,1L);curl_easy_setopt(c,CURLOPT_SSL_VERIFYHOST,2L);
#ifdef __vita__
 /* Keep verification enabled and use our own immutable packaged CA store. */
 if(ca){
  curl_easy_setopt(c,CURLOPT_SOCKOPTDATA,(void *)ca);
  curl_easy_setopt(c,CURLOPT_SOCKOPTFUNCTION,tune_receive);
  CURLcode ca_rc=curl_easy_setopt(c,CURLOPT_CAINFO,NULL);
  if(ca_rc==CURLE_OK)ca_rc=curl_easy_setopt(c,CURLOPT_CAPATH,NULL);
  if(ca_rc==CURLE_OK)ca_rc=curl_easy_setopt(c,CURLOPT_SSL_CTX_FUNCTION,vita_ssl_ctx);
  if(ca_rc==CURLE_OK)ca_rc=curl_easy_setopt(c,CURLOPT_SSL_CTX_DATA,(void*)ca);
  if(ca_rc==CURLE_OK)ca_rc=curl_easy_setopt(c,CURLOPT_SSL_SESSIONID_CACHE,0L);
  tls_log("Direct certificate loader setup",ca,ca_rc,NULL,0);
  if(ca_rc!=CURLE_OK)FAIL("CA %d: consulta tls.log",(int)ca_rc);
 } else FAIL("Falta CA empaquetada");

#else
 if(ca)curl_easy_setopt(c,CURLOPT_CAINFO,ca);
#endif
 curl_easy_setopt(c,CURLOPT_TCP_KEEPALIVE,1L);curl_easy_setopt(c,CURLOPT_TCP_KEEPIDLE,20L);curl_easy_setopt(c,CURLOPT_TCP_KEEPINTVL,10L);
 curl_easy_setopt(c,CURLOPT_CONNECTTIMEOUT,15L);curl_easy_setopt(c,CURLOPT_LOW_SPEED_LIMIT,1L);curl_easy_setopt(c,CURLOPT_LOW_SPEED_TIME,25L);curl_easy_setopt(c,CURLOPT_NOSIGNAL,1L);
 if(curl_easy_setopt(c,CURLOPT_BUFFERSIZE,512L*1024L)!=CURLE_OK&&curl_easy_setopt(c,CURLOPT_BUFFERSIZE,256L*1024L)!=CURLE_OK){
  curl_easy_setopt(c,CURLOPT_BUFFERSIZE,65536L);
 }
 curl_easy_setopt(c,CURLOPT_USERAGENT,go?GOFILE_UA:"VitaUniversalDownloader/0.8");
 if(go&&curl_easy_setopt(c,CURLOPT_REFERER,"https://gofile.io/")!=CURLE_OK)FAIL("Gofile: no se pudo configurar Referer");
 curl_easy_setopt(c,CURLOPT_HTTP_CONTENT_DECODING,0L);
 int refreshed=0,using_hint=provider==MEDIA&&hint&&strlen(hint)<URL_CAP&&media_url(hint);
 if(using_hint){
  if(curl_easy_setopt(c,CURLOPT_REFERER,target)!=CURLE_OK)using_hint=0;
  else{strcpy(target,hint);curl_easy_setopt(c,CURLOPT_URL,target);}
 }
media_request:
 if(provider==MEDIA){
  curl_easy_setopt(c,CURLOPT_USERAGENT,"Mozilla/5.0 (X11; Linux x86_64) AppleWebKit/537.36 (KHTML, like Gecko) Chrome/131.0.0.0 Safari/537.36");
  curl_easy_setopt(c,CURLOPT_ACCEPT_ENCODING,"identity");
  const curl_version_info_data *features=curl_version_info(CURLVERSION_NOW);
  int h2=features&&(features->features&CURL_VERSION_HTTP2);
  CURLcode proto=curl_easy_setopt(c,CURLOPT_HTTP_VERSION,
       h2?(long)CURL_HTTP_VERSION_2TLS:(long)CURL_HTTP_VERSION_1_1);
  if(proto!=CURLE_OK)
   curl_easy_setopt(c,CURLOPT_HTTP_VERSION,(long)CURL_HTTP_VERSION_1_1);
#ifdef __vita__
  char detail[128];
  snprintf(detail,sizeof detail,"HTTP2 compiled=%d; setopt=%d; TLS verification on",h2,(int)proto);
  tls_log("MediaFire protocol capabilities",ca,proto,detail,1);
#endif
 }
 curl_easy_setopt(c,CURLOPT_HEADERFUNCTION,header);curl_easy_setopt(c,CURLOPT_HEADERDATA,&s);curl_easy_setopt(c,CURLOPT_WRITEFUNCTION,body);curl_easy_setopt(c,CURLOPT_WRITEDATA,&s);curl_easy_setopt(c,CURLOPT_XFERINFOFUNCTION,progress_cb);curl_easy_setopt(c,CURLOPT_XFERINFODATA,&s);curl_easy_setopt(c,CURLOPT_NOPROGRESS,0L);
 if(s.offset&&!headers){snprintf(ifrange,sizeof ifrange,"If-Range: %s",s.oldtag);headers=curl_slist_append(NULL,ifrange);if(!headers)FAIL("Sin memoria");curl_easy_setopt(c,CURLOPT_HTTPHEADER,headers);snprintf(range,sizeof range,"%" PRId64 "-",s.offset);curl_easy_setopt(c,CURLOPT_RANGE,range);}
 result=perform_request(c,&s);
#ifdef __vita__
 if(provider==MEDIA_DIRECT){
  char transfer_detail[128];
  snprintf(transfer_detail,sizeof transfer_detail,"HTTP %d; HTML=%d; accepted=%d",s.code,s.html,s.accepted);
  tls_log("MediaFire CDN",ca,result,transfer_detail,1);
 }
#endif
 if(provider==MEDIA_DIRECT&&!s.accepted&&!s.written&&!s.pending&&
    (result==CURLE_OK||result==CURLE_WRITE_ERROR)&&
    (s.html||s.code==403||s.code==404||s.code==410)&&media_share_from_cdn(url,target,sizeof target)){
  provider=MEDIA;refreshed=1;
  s.page=calloc(1,PAGE_LIMIT+1);
  if(!s.page)FAIL("Sin memoria para MediaFire");
  s.code=s.html=s.encoded=s.overflow=0;s.used=0;curlerr[0]=0;
  if(curl_easy_setopt(c,CURLOPT_COOKIEFILE,"")!=CURLE_OK||curl_easy_setopt(c,CURLOPT_URL,target)!=CURLE_OK)
    FAIL("MediaFire: no se pudo consultar el enlace publico");
  goto media_request;
 }
 if(using_hint&&!s.accepted&&!s.written&&!s.pending&&!s.interrupted&&
    (s.code==403||s.code==404||s.code==410||s.html)){
  using_hint=0;prepare_link(url,target);
  s.code=s.html=s.accepted=s.encoded=s.overflow=0;s.used=0;curlerr[0]=0;
  curl_easy_setopt(c,CURLOPT_REFERER,NULL);curl_easy_setopt(c,CURLOPT_URL,target);
  goto media_request;
 }
 int media_stage=using_hint?2:1;
#ifdef __vita__
 if(provider==MEDIA){
  char detail[160];long negotiated=0;
  curl_easy_getinfo(c,CURLINFO_HTTP_VERSION,&negotiated);
  snprintf(detail,sizeof detail,"HTTP %d; negotiated version=%ld; HTML=%d; encoded=%d; page bytes=%lu",s.code,negotiated,s.html,s.encoded,(unsigned long)s.used);
  tls_log("MediaFire initial request",ca,result,detail,1);
 }
#endif
 if(provider==MEDIA && s.code==403 && !s.interrupted){
  int verified=media_metadata(c,&s,refreshed?target:url,ca,target,NULL);
#ifdef __vita__
  tls_log("MediaFire resolution",ca,CURLE_OK,verified==2?"direct link":verified==3?"public page":verified?"no new link":"metadata unavailable",1);
#endif
  if(verified<2){
   if(verified)FAIL("MediaFire 403: abre el archivo en tu navegador y envia el enlace directo por Wi-Fi.");
   FAIL("MediaFire 403: pagina rechazada. Usa enlace directo del navegador.");
  }
  if(verified==2){free(s.page);s.page=NULL;}
  else s.page[0]=0;
  s.used=0;s.overflow=0;
  s.code=s.html=s.accepted=s.encoded=0;
  curlerr[0]=0;media_stage=verified==2?2:1;
  if(curl_easy_setopt(c,CURLOPT_URL,target)!=CURLE_OK||
     curl_easy_setopt(c,CURLOPT_TIMEOUT,0L)!=CURLE_OK||
     curl_easy_setopt(c,CURLOPT_FOLLOWLOCATION,1L)!=CURLE_OK||
     curl_easy_setopt(c,CURLOPT_HEADERFUNCTION,header)!=CURLE_OK||
     curl_easy_setopt(c,CURLOPT_WRITEFUNCTION,body)!=CURLE_OK||
     curl_easy_setopt(c,CURLOPT_HTTPHEADER,headers)!=CURLE_OK||
     curl_easy_setopt(c,CURLOPT_RANGE,s.offset?range:NULL)!=CURLE_OK)
   FAIL("MediaFire: no se pudo iniciar enlace autorizado");
  result=perform_request(c,&s);
 }
 if(s.overflow)FAIL("Pagina de descarga mayor de 1 MiB");
 if(result==CURLE_OK && s.page && s.html && s.code==200 && s.used){
  if(provider==DIRECT && links){
   char *effective=NULL;
   curl_easy_getinfo(c,CURLINFO_EFFECTIVE_URL,&effective);
   int found=scan_links(s.page,effective,links);
   writer_finish(&s.writer);
   output_close(s.fd);s.fd=-1;
   if(existing<0 && filesize(part)==0)remove(part);
   if(!found)FAIL("Sin enlaces visibles. Copia la URL directa del archivo.");
   snprintf(error,error_size,"%d enlaces. Revisa el destino antes de descargar.",found);
   rc=DL_LINKS;goto cleanup;
  }
  if(provider==DRIVE){
   if(!drive_confirm(s.page,target))FAIL("Drive: revisa acceso publico o cuota");
  }else {
    /* Use the actual public file page as the referrer, not the site home page.
       libcurl copies the string, so target can be replaced afterwards. */
    char *effective=NULL;
    curl_easy_getinfo(c,CURLINFO_EFFECTIVE_URL,&effective);
    const char *ref=target;
    if(effective && (!strncmp(effective,"https://www.mediafire.com/",26) ||
                     !strncmp(effective,"https://mediafire.com/",22)))ref=effective;
    if(curl_easy_setopt(c,CURLOPT_REFERER,ref)!=CURLE_OK)
      FAIL("MediaFire: no se pudo configurar la referencia");
    if(!media_link(s.page,target))FAIL("MediaFire: no se encontro el enlace de descarga");
    media_stage=2;
   }
  free(s.page);s.page=NULL;
  s.code=s.html=s.accepted=0;
  curlerr[0]=0;
  if(curl_easy_setopt(c,CURLOPT_URL,target)!=CURLE_OK)FAIL("URL de descarga no valida");
  result=perform_request(c,&s);
 }
 /* A server may report 416 when the last bytes were already written but
  * publication was interrupted, or when a Drive confirmation page receives
  * the file's Range header. Only trust an exact size with the SAME validator.
  * For Drive, resolve a fresh confirmation without Range, then retry once. */
 if(s.offset>0&&s.code==416&&!s.interrupted&&!s.written&&!s.pending){
#ifdef __vita__
  char detail[180];snprintf(detail,sizeof detail,"HTTP 416; offset=%" PRId64 "; remote=%" PRId64 "; validator_match=%d",s.offset,s.total,same_representation(&s));
  tls_log("Resume range rejected",ca,result,detail,1);
#endif
  if(result==CURLE_OK&&!s.dir&&s.total==s.offset&&same_representation(&s)){
   s.accepted=1;
  }else if(provider==DRIVE){
   prepare_link(url,target);
   if(!s.page)s.page=calloc(1,PAGE_LIMIT+1);
   if(!s.page)FAIL("Sin memoria para renovar enlace Drive");
   s.page[0]=0;s.used=0;s.overflow=0;s.code=s.accepted=s.html=s.encoded=0;curlerr[0]=0;
   if(curl_easy_setopt(c,CURLOPT_URL,target)!=CURLE_OK||
      curl_easy_setopt(c,CURLOPT_HTTPHEADER,NULL)!=CURLE_OK||
      curl_easy_setopt(c,CURLOPT_RANGE,NULL)!=CURLE_OK)
    FAIL("Drive: no se pudo renovar enlace; parcial conservado");
   /* With offset>0, an un-ranged binary 200 cannot be accepted or
    * written by header/body. Only HTML confirmation is buffered. */
   result=perform_request(c,&s);
   if(s.interrupted)FAIL("Descarga interrumpida");
   if(s.overflow)FAIL("Drive: pagina de confirmacion demasiado grande");
   int confirmed=0;
   if(result==CURLE_OK&&s.code==200&&s.html&&s.used){
    confirmed=drive_confirm(s.page,target);
    if(!confirmed)FAIL("Drive: revisa acceso publico o cuota; parcial conservado");
   }else if((result==CURLE_OK||result==CURLE_WRITE_ERROR)&&s.code==200&&!s.html&&!s.encoded&&!s.exists){
    if(s.length==s.offset&&same_representation(&s)){
     /* The full response headers independently confirm the old partial.
      * No bytes from this probe were appended. */
     s.total=s.length;s.accepted=1;result=CURLE_OK;curlerr[0]=0;
    }else{
     char *effective=NULL;curl_easy_getinfo(c,CURLINFO_EFFECTIVE_URL,&effective);
     if(effective&&strlen(effective)<sizeof target){
      strcpy(target,effective);confirmed=1;
     }
    }
   }
   if(confirmed){
    free(s.page);s.page=NULL;s.used=0;s.overflow=0;s.code=s.accepted=s.html=s.encoded=0;
    curlerr[0]=0;
    if(curl_easy_setopt(c,CURLOPT_URL,target)!=CURLE_OK||
       curl_easy_setopt(c,CURLOPT_HTTPHEADER,headers)!=CURLE_OK||
       curl_easy_setopt(c,CURLOPT_RANGE,range)!=CURLE_OK)
     FAIL("Drive: no se pudo reanudar rango; parcial conservado");
    result=perform_request(c,&s);
    if(result==CURLE_OK&&s.code==416&&!s.interrupted){
     if(!s.dir&&s.total==s.offset&&same_representation(&s))s.accepted=1;
     else{
      /* Some 416 responses omit ETag. Confirm the actual file headers
       * without Range. This probe must never append any payload. */
      int64_t rejected_total=s.total;
      if(curl_easy_setopt(c,CURLOPT_HTTPHEADER,NULL)!=CURLE_OK||
         curl_easy_setopt(c,CURLOPT_RANGE,NULL)!=CURLE_OK)
       FAIL("Drive: no se pudo verificar el rango; parcial conservado");
      s.code=s.accepted=s.html=s.encoded=0;curlerr[0]=0;
      result=perform_request(c,&s);
      if(!s.interrupted&&!s.exists&&(result==CURLE_OK||result==CURLE_WRITE_ERROR)&&
         s.code==200&&!s.html&&!s.encoded&&s.length==s.offset&&same_representation(&s)){
       s.total=s.length;s.accepted=1;result=CURLE_OK;curlerr[0]=0;
      }else if(!s.interrupted&&(result==CURLE_OK||result==CURLE_WRITE_ERROR)&&s.code==200){
       s.total=!s.html&&s.length>=0?s.length:rejected_total;s.code=416;
      }
     }
    }
   }
  }
 }
#ifdef __vita__
 if(provider==MEDIA && media_stage==2){
  char detail[128];
  snprintf(detail,sizeof detail,"HTTP %d; HTML=%d; encoded=%d",s.code,s.html,s.encoded);
  tls_log("MediaFire file request",ca,result,detail,1);
 }
 char range_detail[240];snprintf(range_detail,sizeof range_detail,"HTTP %d; offset=%" PRId64 "; range=%" PRId64 "-%" PRId64 "/%" PRId64 "; received=%" PRIu64 "; accepted=%d; callback=%d",
  s.code,s.offset,s.first,s.last,s.total,s.written+s.pending,s.accepted,s.interrupted);
 tls_log("Download range",ca,result,range_detail,1);
 tls_log("Download",ca,result,curlerr,1);

#endif
 /* Save the partial block even when the user pauses or the network fails. */
 if(s.write_failed || !flush_block(&s) || !writer_finish(&s.writer))FAIL("Error de escritura; revisa espacio y tarjeta");
 if(output_close(s.fd)<0){s.fd=-1;FAIL("Error al cerrar archivo");}s.fd=-1;
 if(s.no_space)FAIL("Espacio insuficiente en ux0:");
 if(s.exists){
  if(go){
   if(auto_name)strcpy(auto_name,s.proposed);
#ifdef __vita__
   char detail[222];snprintf(detail,sizeof detail,"Nombre: %.180s; bytes existentes=%" PRId64,s.proposed,filesize(s.final));
   tls_log("Gofile destination collision",ca,result,detail,1);
#endif
   FAIL("Ya existe: %.130s; archivo conservado",s.proposed);
  }
  FAIL("Ya existe. Cambia el nombre con CUADRADO");
 }
 if(auto_name)dest=s.final;
 double seconds=0;
 curl_easy_getinfo(c,CURLINFO_TOTAL_TIME,&seconds);
 double avg=seconds>0?(double)s.written/1048576.0/seconds:0;
#ifdef __vita__
 double first_byte=0;
 curl_easy_getinfo(c,CURLINFO_STARTTRANSFER_TIME,&first_byte);
 double payload_seconds=seconds-first_byte;
 double payload_rate=payload_seconds>0?(double)s.written/1048576.0/payload_seconds:0;
 char summary[240];
 snprintf(summary,sizeof summary,"Bytes=%" PRIu64 " writes=%" PRIu64 " block=%lu seconds=%.2f avg=%.3f MiB/s first_byte=%.2f payload=%.3f MiB/s",
 s.written,s.writer.calls,(unsigned long)s.block_size,seconds,avg,first_byte,payload_rate);
 tls_log("Transfer stats",ca,result,summary,1);
#endif
 if(!s.accepted&&s.code==403&&provider==MEDIA)
  FAIL("MediaFire HTTP 403: %s; consulta tls.log",media_stage==2?"servidor del archivo":"pagina inicial");
 if(!s.accepted&&s.code==403&&provider==MEDIA_DIRECT)
  FAIL("MediaFire 403: enlace directo rechazado o vencido; copia uno nuevo");
 if(!s.accepted&&s.code==416){
  if(s.total>=0)FAIL("HTTP 416: rango %" PRId64 " / %" PRId64 "; parcial conservado",s.offset,s.total);
  FAIL("HTTP 416: servidor rechazo rango; parcial conservado");
 }
 if(go&&!s.accepted&&(s.html||s.code==401||s.code==403))FAIL("Gofile: acceso denegado o enlace caducado");
 if(!s.accepted&&s.code>=400)FAIL("Servidor HTTP %d",s.code);
 if(!s.accepted&&s.html&&provider==MEDIA)FAIL("MediaFire: respuesta web sin archivo (HTTP %d%s)",s.code,s.encoded?", comprimida":"");
 if(!s.accepted&&s.html&&provider==MEDIA_DIRECT)FAIL("MediaFire: usa el enlace compartido /file/");
 if(!s.accepted&&s.html)FAIL("Es una pagina web, requiere adaptador o enlace directo");
 if(s.interrupted)FAIL("Descarga interrumpida");
 if(!s.accepted&&s.offset&&s.code>=200&&s.code<300)FAIL("Servidor no confirmo rango/ETag; parcial conservado");
 if(result!=CURLE_OK)FAIL("Error %d: %.110s",(int)result,result==CURLE_OPERATION_TIMEDOUT?"Sin datos; limite de espera":*curlerr?curlerr:curl_easy_strerror(result));
 if(!s.accepted)FAIL("Respuesta HTTP %d no valida",s.code);
 if(s.total>=0&&(uint64_t)s.total!=s.offset+s.written)FAIL("Tamano incompleto");
 if(filesize(part)!=(int64_t)(s.offset+s.written))FAIL("Tamano en disco incorrecto");
 if(clean&&progress&&(s.interrupted=progress(user,s.offset+s.written,s.offset+s.written)))FAIL("Descarga interrumpida");
 if(!path_absent(dest))FAIL("Destino existente o inaccesible; parcial conservado");
 if(journal&&!journal(journal_user,s.offset+s.written))FAIL("No se pudo registrar archivo completo; parcial conservado");
 int publish_rc=move_file(part,dest);
 if(publish_rc!=0){
#ifdef __vita__
  char detail[80];snprintf(detail,sizeof detail,"Rename 0x%08x",(unsigned)publish_rc);
  tls_log("Storage publish",ca,CURLE_WRITE_ERROR,detail,1);
  tls_log("Partial path",ca,CURLE_WRITE_ERROR,part,1);
  tls_log("Destination path",ca,CURLE_WRITE_ERROR,dest,1);
#endif
  FAIL("No se pudo finalizar archivo (0x%08x); parcial conservado",(unsigned)publish_rc);
 }
 if(auto_name)strcpy(auto_name,s.proposed);
 remove(s.meta);if(progress)progress(user,s.offset+s.written,s.offset+s.written);snprintf(error,error_size,"Descarga completa. Promedio: %.2f MiB/s",avg);rc=0;
cleanup:
 writer_finish(&s.writer);free(s.block);free(s.page);if(s.fd>=0)output_close(s.fd);
 finish_multi(&s);if(c)curl_easy_cleanup(c);
 curl_slist_free_all(headers);
 if((clean==1||(clean==2&&s.interrupted==1))&&rc<0&&owned){
  int a=remove(part),b=remove(s.meta);
  int failed=(a&&filesize(part)>=0)||(b&&filesize(s.meta)>=0);
  size_t used=strlen(error);
  if(used<error_size)snprintf(error+used,error_size-used,"%s",failed?". No se pudo limpiar parcial":". Parcial eliminado");
 }
 return rc;
#undef FAIL
}
int download_file(const char *url,const char *dest,char *auto_name,WebLinks *links,const char *ca,dl_progress progress,void *user,char *error,size_t cap){
 return download_impl(url,NULL,dest,auto_name,links,ca,progress,user,error,cap,0,NULL,NULL,NULL);
}
int download_file_clean(const char *url,const char *dest,char *auto_name,WebLinks *links,const char *ca,dl_progress progress,void *user,char *error,size_t cap){
 return download_impl(url,NULL,dest,auto_name,links,ca,progress,user,error,cap,1,NULL,NULL,NULL);
}

int download_file_resumable(const char *url,const char *dest,char *auto_name,WebLinks *links,const char *ca,dl_progress progress,void *user,char *error,size_t cap){
 return download_impl(url,NULL,dest,auto_name,links,ca,progress,user,error,cap,2,NULL,NULL,NULL);
}
int download_file_with_hint(const char *url,const char *hint,const char *dest,char *auto_name,const char *ca,dl_progress progress,void *user,char *error,size_t cap){
 return download_impl(url,hint,dest,auto_name,NULL,ca,progress,user,error,cap,2,NULL,NULL,NULL);
}
int download_file_preserve_hint(const char *url,const char *hint,const char *dest,char *auto_name,const char *ca,dl_progress progress,void *user,char *error,size_t cap){
 return download_impl(url,hint,dest,auto_name,NULL,ca,progress,user,error,cap,0,NULL,NULL,NULL);
}
int download_file_journaled(const char *url,const char *dest,const char *ca,dl_progress progress,void *user,dl_journal journal,void *journal_user,char *error,size_t cap){
 return download_impl(url,NULL,dest,NULL,NULL,ca,progress,user,error,cap,0,journal,journal_user,NULL);
}
int download_file_journaled_at(const char *url,const char *dest,const char *temp_base,const char *ca,dl_progress progress,void *user,dl_journal journal,void *journal_user,char *error,size_t cap){
 return download_impl(url,NULL,dest,NULL,NULL,ca,progress,user,error,cap,0,journal,journal_user,temp_base);
}
int discard_partial(const char *url,const char *dest,int auto_name){
 char tmp[PATH_CAP],part[PATH_CAP],meta[PATH_CAP],saved[URL_CAP];
 if(auto_name){int n=snprintf(tmp,sizeof tmp,"%s.vud-%08x",dest,url_key(url));if(n<0||(size_t)n>=sizeof tmp)return 0;dest=tmp;}
 size_t len=strlen(dest);if(len>=PATH_CAP-8)return 0;
 memcpy(part,dest,len);memcpy(part+len,".part",6);memcpy(meta,dest,len);memcpy(meta+len,".meta",6);
 if(path_absent(part)&&path_absent(meta))return 1;
 FILE *f=fopen(meta,"rb");
 if(!f){
  /* An empty private auto-name file may be created before HTTP headers. */
  return auto_name&&path_absent(meta)&&filesize(part)==0&&remove(part)==0;
 }
 int ok=fgets(saved,sizeof saved,f)!=NULL;fclose(f);if(!ok)return 0;
 saved[strcspn(saved,"\r\n")]=0;if(strcmp(saved,url))return 0;
 if(!path_absent(part)&&(filesize(part)<0||remove(part)))return 0;
 return path_absent(meta)||remove(meta)==0;
}
#define LIST_LIMIT (3u*1024u*1024u)
typedef struct {char *page;size_t length,limit;int overflow;time_t server_date;} FolderBuffer;
static size_t folder_body(char *p,size_t a,size_t b,void *arg){
 FolderBuffer *s=arg;
 size_t n=a*b;
 if(n>s->limit-s->length){s->overflow=1;return 0;}
 memcpy(s->page+s->length,p,n);
 s->length+=n;s->page[s->length]=0;
 return n;
}
static size_t folder_header(char *p,size_t a,size_t b,void *arg){
 FolderBuffer *fb=arg;
 size_t n=a*b;
 if(n>=5&&!memcmp(p,"HTTP/",5)){
  fb->length=0;fb->page[0]=0;fb->server_date=(time_t)-1;
 }else if(n>5&&!strncasecmp(p,"Date:",5)){
  char d[128];value(d,sizeof d,p+5,n-5);
  time_t parsed=curl_getdate(d,NULL);
  if(parsed!=(time_t)-1)fb->server_date=parsed;
 }
 return n;
}
static int bounded_request(const char *url,const char *ca,char **out,size_t *length,size_t limit,long timeout,dl_progress progress,char *error,size_t error_size,const char *bearer,int guest,void *ctx,const char *website_token,long *http_code,time_t *server_date){
#define FAIL(...) do{snprintf(error,error_size,__VA_ARGS__);goto cleanup;}while(0)
 struct curl_slist *json_headers=NULL;
 State s={0};s.user=ctx;s.progress=progress;s.total=-1;
 FolderBuffer buf={0};buf.limit=limit;buf.server_date=(time_t)-1;
 CURL *c=NULL;
 int rc=-1;
 *out=NULL;if(length)*length=0;if(http_code)*http_code=0;if(server_date)*server_date=(time_t)-1;
 c=curl_easy_init();buf.page=calloc(1,limit+1);
 if(!c||!buf.page)FAIL("Sin memoria para abrir la carpeta");
 curl_easy_setopt(c,CURLOPT_URL,url);
 curl_easy_setopt(c,CURLOPT_FOLLOWLOCATION,(bearer||guest||website_token)?0L:1L);
 if((bearer||guest||website_token)&&strncmp(url,"https://api.gofile.io/",22))FAIL("Gofile: servidor API no válido");
 if(guest){
  json_headers=curl_slist_append(NULL,"Content-Type: application/json");
  if(!json_headers||curl_easy_setopt(c,CURLOPT_POSTFIELDS,"{}")!=CURLE_OK)FAIL("Gofile: error de sesion");
  struct curl_slist *next=curl_slist_append(json_headers,"Expect:");
  if(!next)FAIL("Gofile: sin memoria para headers");
  json_headers=next;
 }
 if(bearer){
  char auth_header[320];
  int an=snprintf(auth_header,sizeof auth_header,"Authorization: Bearer %s",bearer);
  if(an<0||(size_t)an>=sizeof auth_header)FAIL("Gofile: token demasiado largo");
  struct curl_slist *next=curl_slist_append(json_headers,auth_header);
  if(!next)FAIL("Gofile: sin memoria para headers");
  json_headers=next;
 }
 if(website_token){
  char wt_header[96];
  snprintf(wt_header,sizeof wt_header,"X-Website-Token: %s",website_token);
  const char *extra[]={wt_header,"X-BL: " GOFILE_LANG,"Origin: https://gofile.io","Referer: https://gofile.io/","Accept: */*"};
  for(size_t k=0;k<sizeof extra/sizeof extra[0];k++){
   struct curl_slist *next=curl_slist_append(json_headers,extra[k]);
   if(!next)FAIL("Gofile: sin memoria para headers");
   json_headers=next;
  }
 }
 if(json_headers&&curl_easy_setopt(c,CURLOPT_HTTPHEADER,json_headers)!=CURLE_OK)FAIL("Gofile: error de sesion");
 curl_easy_setopt(c,CURLOPT_MAXREDIRS,5L);
#if LIBCURL_VERSION_NUM >= 0x075500
 curl_easy_setopt(c,CURLOPT_PROTOCOLS_STR,"https");
 curl_easy_setopt(c,CURLOPT_REDIR_PROTOCOLS_STR,"https");
#else
 curl_easy_setopt(c,CURLOPT_PROTOCOLS,CURLPROTO_HTTPS);
 curl_easy_setopt(c,CURLOPT_REDIR_PROTOCOLS,CURLPROTO_HTTPS);
#endif
 curl_easy_setopt(c,CURLOPT_SSL_VERIFYPEER,1L);curl_easy_setopt(c,CURLOPT_SSL_VERIFYHOST,2L);
#ifdef __vita__
 /* Keep verification enabled and use our own immutable packaged CA store. */
 if(ca){
  curl_easy_setopt(c,CURLOPT_SOCKOPTDATA,(void *)ca);
  curl_easy_setopt(c,CURLOPT_SOCKOPTFUNCTION,tune_receive);
  CURLcode ca_rc=curl_easy_setopt(c,CURLOPT_CAINFO,NULL);
  if(ca_rc==CURLE_OK)ca_rc=curl_easy_setopt(c,CURLOPT_CAPATH,NULL);
  if(ca_rc==CURLE_OK)ca_rc=curl_easy_setopt(c,CURLOPT_SSL_CTX_FUNCTION,vita_ssl_ctx);
  if(ca_rc==CURLE_OK)ca_rc=curl_easy_setopt(c,CURLOPT_SSL_CTX_DATA,(void*)ca);
  if(ca_rc==CURLE_OK)ca_rc=curl_easy_setopt(c,CURLOPT_SSL_SESSIONID_CACHE,0L);
  tls_log("Direct certificate loader setup",ca,ca_rc,NULL,0);
  if(ca_rc!=CURLE_OK)FAIL("CA %d: consulta tls.log",(int)ca_rc);
 } else FAIL("Falta CA empaquetada");

#else
 if(ca)curl_easy_setopt(c,CURLOPT_CAINFO,ca);
#endif
 curl_easy_setopt(c,CURLOPT_USERAGENT,website_token?GOFILE_UA:"VitaUniversalDownloader/0.8");
 curl_easy_setopt(c,CURLOPT_CONNECTTIMEOUT,timeout<15L?timeout:15L);
 curl_easy_setopt(c,CURLOPT_TIMEOUT,timeout);
 curl_easy_setopt(c,CURLOPT_NOSIGNAL,1L);
 curl_easy_setopt(c,CURLOPT_HEADERFUNCTION,folder_header);
 curl_easy_setopt(c,CURLOPT_HEADERDATA,&buf);
 curl_easy_setopt(c,CURLOPT_WRITEFUNCTION,folder_body);
 curl_easy_setopt(c,CURLOPT_WRITEDATA,&buf);
 curl_easy_setopt(c,CURLOPT_XFERINFOFUNCTION,progress_cb);
 curl_easy_setopt(c,CURLOPT_XFERINFODATA,&s);
 curl_easy_setopt(c,CURLOPT_NOPROGRESS,0L);
 CURLcode result=perform_request(c,&s);
 long code=0;
 curl_easy_getinfo(c,CURLINFO_RESPONSE_CODE,&code);if(http_code)*http_code=code;
 /* Only use a Date received over a completed, verified HTTPS transfer,
  * including HTTP authentication errors; never trust failed TLS handshakes. */
 if(server_date&&code>0&&result==CURLE_OK)*server_date=buf.server_date;
#ifdef __vita__
 char detail[100];snprintf(detail,sizeof detail,"HTTP %ld; callback=%d; bytes=%lu",code,s.interrupted,(unsigned long)buf.length);
 tls_log(website_token?(guest?"Gofile guest session":"Gofile shared content"):"Folder listing",ca,result,detail,1);
#endif
 if(buf.overflow)FAIL("%s",limit==LIST_LIMIT?"Listado mayor de 3 MiB. Abre una subcarpeta.":"Respuesta demasiado grande");
 if(result!=CURLE_OK)FAIL("Error %d: %.80s",(int)result,curl_easy_strerror(result));
 if(code!=200&&!(guest&&code==201)&&!(website_token&&(code==401||code==403)))FAIL("Carpeta no disponible (HTTP %ld)",code);
 *out=buf.page;buf.page=NULL;if(length)*length=buf.length;
 rc=0;
cleanup:
 finish_multi(&s);if(c)curl_easy_cleanup(c);
 curl_slist_free_all(json_headers);
 free(buf.page);
 return rc;
#undef FAIL
}

static int fetch_bounded(const char *url,const char *ca,char **out,size_t *length,size_t limit,long timeout,dl_progress progress,char *error,size_t error_size){
 return bounded_request(url,ca,out,length,limit,timeout,progress,error,error_size,NULL,0,NULL,NULL,NULL,NULL);
}

#ifdef __vita__
/* Record only bounded, recognizable JSON statuses, never a token or a body. */
static void go_log_status(const char *stage,const char *ca,long http,int64_t slot,time_t server_date,const char *status){
 const char *known[]={"ok","error-notPremium","error-invalidWebsiteToken","error-accountToken","error-invalidToken","error-token","error-notFound","error-rateLimit","error-passwordRequired","error-passwordWrong","error-notAuthorized","error-forbidden","error-notPublic","error-guestLimit"};
 const char *safe=*status?"(unrecognized)":"(empty)";
 for(size_t i=0;i<sizeof known/sizeof known[0];i++)if(!strcmp(status,known[i])){safe=known[i];break;}
 char detail[160];snprintf(detail,sizeof detail,"HTTP %ld; slot=%" PRId64 "; srv=%lld; status=%s",http,slot,(long long)server_date,safe);
 tls_log(stage,ca,CURLE_OK,detail,1);
}
#endif
/* One memory-only guest session, reused for the same public-file listing and
 * HTTPS domain-scoped CDN cookie. No premium credentials, no private-file access. */
static int go_prepare(const char *url,char target[URL_CAP],int share,const char *ca,dl_progress progress,void *user,char *error,size_t cap,char cookie[512],char name[181]){
 if(name)name[0]=0;
 char host[128],code[64],api[256],salt[128],wt[65],status[80];
 static char guest[256];
 static pthread_mutex_t mutex=PTHREAD_MUTEX_INITIALIZER;
 char *json=NULL;long http=0;time_t srv_date=(time_t)-1;
 if(share&&!go_code(url,code)){snprintf(error,cap,"Gofile: código /d/ no válido");return 0;}
 if(!share){
  if(!go_host(target,host)){snprintf(error,cap,"Gofile: enlace no válido");return 0;}
  const char *path=strchr(target+8,'/');
  if(!path){snprintf(error,cap,"Gofile: enlace sin ruta");return 0;}
  if(strncmp(path,"/download/web/",14))return 1; // independently public direct link
 }
 if(!go_salt(salt)){snprintf(error,cap,"Gofile: gofile_salt.txt no válido");return 0;}
 int64_t base=go_time_slot();
 if(base<1)base=1; /* A verified HTTP Date can correct a bad Vita RTC. */
 const int offsets[]={0,-1,1};
 int ok=0,renewed=0,synced=0;
 pthread_mutex_lock(&mutex);
 for(int i=0;i<3;i++){
  int64_t slot=base+offsets[i];
  if(progress&&progress(user,0,0)){snprintf(error,cap,"Consulta cancelada");break;}
  if(!guest[0]){
   if(!go_wt("",slot,salt,wt)){snprintf(error,cap,"Gofile: SHA256 no disponible");break;}
   if(bounded_request("https://api.gofile.io/accounts",ca,&json,NULL,32768,18,progress,error,cap,NULL,1,user,wt,&http,&srv_date))break;
   status[0]=0;go_status(json,status);
#ifdef __vita__
   go_log_status("Gofile accounts status",ca,http,slot,srv_date,status);
#endif
   int created=(http==200||http==201)&&go_guest_parse(json,guest);
   free(json);json=NULL;
   if(!synced&&srv_date>0){
    int64_t srv_slot=(int64_t)srv_date/GOFILE_WINDOW;
    if(srv_slot>0&&srv_slot!=base){
     base=srv_slot;synced=1;
     if(!created&&go_window_error(status)){i=-1;continue;}
     if(created){slot=base;i=0;}
    }
   }
   if(!created){
    if(go_window_error(status)){snprintf(error,cap,"Gofile: token web rechazado; revisa UTC/salt");continue;}
    snprintf(error,cap,"Gofile: sesión invitada no disponible (HTTP %ld)",http);break;
   }
  }
  if(share){
   snprintf(api,sizeof api,"https://api.gofile.io/contents/%s?contentFilter=&page=1&pageSize=2&sortField=name&sortDirection=1",code);
   if(!go_wt(guest,slot,salt,wt)){snprintf(error,cap,"Gofile: SHA256 no disponible");break;}
   if(bounded_request(api,ca,&json,NULL,256*1024,25,progress,error,cap,guest,0,user,wt,&http,&srv_date))break;
   status[0]=0;go_status(json,status);
#ifdef __vita__
   go_log_status("Gofile contents status",ca,http,slot,srv_date,status);
#endif
   if(go_window_error(status)){
    free(json);json=NULL;
    if(!synced&&srv_date>0){
     int64_t srv_slot=(int64_t)srv_date/GOFILE_WINDOW;
     if(srv_slot>0&&srv_slot!=base){base=srv_slot;synced=1;i=-1;continue;}
    }
    snprintf(error,cap,"Gofile: token web rechazado; revisa UTC, salt o acceso");continue;
   }
   if(go_session_error(status)&&!renewed){free(json);json=NULL;guest[0]=0;renewed=1;i--;continue;}
   if(http!=200||strcmp(status,"ok")){
    snprintf(error,cap,"Gofile: contenido no disponible (HTTP %ld, %.55s)",http,*status?status:"sin respuesta válida");
    free(json);json=NULL;break;
   }
   int found=go_single(json,target,name,error,cap);free(json);json=NULL;
   if(!found||!go_host(target,host))break;
#ifdef __vita__
   if(name&&*name)tls_log("Gofile resolved filename",ca,CURLE_OK,name,1);
#endif
  }
  /* Domain cookie follows redirects between Gofile HTTPS nodes, but never
   * forwards the token to an unrelated domain. */
  if(snprintf(cookie,512,".gofile.io\tTRUE\t/\tTRUE\t0\taccountToken\t%s",guest)>=512){
   snprintf(error,cap,"Gofile: sesión demasiado larga");break;
  }
  ok=1;break;
 }
 free(json);pthread_mutex_unlock(&mutex);return ok;
}
static int fetch_listing(const char *url,const char *ca,char **out,dl_progress progress,char *error,size_t cap){return fetch_bounded(url,ca,out,NULL,LIST_LIMIT,45L,progress,error,cap);}

/* Resolve the original folder name before starting a tree transfer. */
int folder_title(const char *url,const char *ca,char *name,dl_progress progress,char *error,size_t cap){
 const char *id=media_folder_key(url);char *data=NULL;int ok=0;
 name[0]=0;
 if(id){
  char api[512],key[160];size_t n=strcspn(id,"/?#");
  memcpy(key,id,n);key[n]=0;
  snprintf(api,sizeof api,"https://www.mediafire.com/api/1.5/folder/get_info.php?folder_key=%s&response_format=json",key);
  if(fetch_listing(api,ca,&data,progress,error,cap))return -1;
  ok=mf_folder_title(data,key,name);
 }else{
  if(!drive_folder(url)){snprintf(error,cap,"Enlace de carpeta no valido");return -1;}
  if(fetch_listing(url,ca,&data,progress,error,cap))return -1;
  ok=drive_title(data,name);
 }
 free(data);
 if(!ok){name[0]=0;snprintf(error,cap,"No se pudo obtener el nombre original de la carpeta");return -1;}
 return 0;
}

int list_folder(const char *url,const char *ca,DrivePage *page,dl_progress progress,char *error,size_t cap){
 memset(page,0,sizeof *page);
 const char *id=media_folder_key(url);
 char *data=NULL;
 if(id){
  int n=(int)strcspn(id,"/?#");
  for(int folders=1;folders>=0;folders--){
   for(int chunk=1;chunk<=20;chunk++){
    char api[512];snprintf(api,sizeof api,"https://www.mediafire.com/api/1.5/folder/get_content.php?folder_key=%.*s&content_type=%s&chunk=%d&chunk_size=100&response_format=json",n,id,folders?"folders":"files",chunk);
    if(fetch_listing(api,ca,&data,progress,error,cap))return -1;
    int more=0,ok=mf_parse(data,page,folders,&more);free(data);data=NULL;
    if(!ok){snprintf(error,cap,"MediaFire: listado publico no disponible");return -1;}
    if(!more)break;
    if(chunk==20||page->count>=DRIVE_ROWS){page->limited=1;break;}
   }
  }
 }else{
  if(!drive_folder(url)){snprintf(error,cap,"Enlace de carpeta no valido");return -1;}
  if(fetch_listing(url,ca,&data,progress,error,cap))return -1;
  int ok=parse_folder(data,page);free(data);
  if(!ok){snprintf(error,cap,"Drive no mostro la lista. Revisa acceso sin sesion.");return -1;}
 }
 if(!page->count&&page->skipped){snprintf(error,cap,"Sin archivos compatibles");return -1;}
 snprintf(error,cap,"%d elementos visibles. %s",page->count,page->limited?"Listado limitado; abre una subcarpeta.":page->skipped?"Algunos formatos no son compatibles.":"X para abrir o descargar.");
 return 0;
}

#include "github_parse.h"
/* Public avatar endpoint only. TLS and redirects use the same packaged CA
 * as GitHub listings; downloads are bounded to 256 KiB and twelve seconds. */
int github_fetch_avatar(const char *owner,const char *ca,char **data,size_t *size,dl_progress cb){
 char url[128],msg[256];*data=NULL;*size=0;
 if(!gh_token(owner,39,1))return -1;
 snprintf(url,sizeof url,"https://github.com/%s.png?size=64",owner);
 return fetch_bounded(url,ca,data,size,256u*1024u,12L,cb,msg,sizeof msg);
}

int github_search_users(const char *query,int page,const char *ca,GithubPage *out,dl_progress cb,char *msg,size_t cap){
 memset(out,0,sizeof *out);
 if(!query||!*query||strlen(query)>180||page<1||page>50||strpbrk(query,"\r\n")){
  snprintf(msg,cap,"Busqueda GitHub no valida");return -1;
 }
 char api[1024],*data=NULL;
 CURL *c=curl_easy_init();if(!c){snprintf(msg,cap,"Sin memoria para buscar");return -1;}
 char *encoded=curl_easy_escape(c,query,0);
 int n=encoded?snprintf(api,sizeof api,"https://api.github.com/search/users?q=%s%%20in%%3Alogin%%2Cname&per_page=%d&page=%d",encoded,GH_PER_PAGE,page):-1;
 curl_free(encoded);curl_easy_cleanup(c);
 if(n<0||(size_t)n>=sizeof api){snprintf(msg,cap,"Busqueda GitHub demasiado larga");return -1;}
 if(fetch_bounded(api,ca,&data,NULL,512u*1024u,20L,cb,msg,cap)){
  if(strstr(msg,"HTTP 403")||strstr(msg,"HTTP 429"))snprintf(msg,cap,"GitHub: limite de busquedas; espera un minuto");
  else if(strstr(msg,"HTTP 422"))snprintf(msg,cap,"GitHub: revisa el nombre buscado");
  return -1;
 }
 int ok=gh_parse_users(data,page,out);free(data);
 snprintf(msg,cap,ok?"GitHub: %d perfiles encontrados":"Respuesta de busqueda GitHub no valida",out->count);
 return ok?0:-1;
}

int github_list(int kind,const char *owner,const char *repo,uint64_t release,int page,const char *ca,GithubPage *out,dl_progress cb,char *msg,size_t cap){
 memset(out,0,sizeof *out);
 if(!gh_token(owner,39,1)||kind<GH_REPOS||kind>GH_ASSETS||(kind!=GH_REPOS&&!gh_token(repo,100,0))||page<1||page>500||(kind==GH_ASSETS&&!release)){
  snprintf(msg,cap,"Perfil o repositorio no valido");return -1;
 }
 char api[512],*data=NULL;
 if(kind==GH_REPOS)snprintf(api,sizeof api,"https://api.github.com/users/%s/repos?per_page=%d&page=%d&sort=updated",owner,GH_PER_PAGE,page);
 else if(kind==GH_RELEASES)snprintf(api,sizeof api,"https://api.github.com/repos/%s/%s/releases?per_page=%d&page=%d",owner,repo,GH_PER_PAGE,page);
 else snprintf(api,sizeof api,"https://api.github.com/repos/%s/%s/releases/%" PRIu64 "/assets?per_page=%d&page=%d",owner,repo,release,GH_PER_PAGE,page);
 if(fetch_listing(api,ca,&data,cb,msg,cap)){
  if(strstr(msg,"HTTP 403")||strstr(msg,"HTTP 429"))snprintf(msg,cap,"GitHub: limite de consultas o acceso restringido; espera");
  return -1;
 }
 int ok=gh_parse(data,kind,owner,repo,out);free(data);
 snprintf(msg,cap,ok?"GitHub: %d elementos publicos":"Respuesta de GitHub no valida",out->count);
 return ok?0:-1;
}

// Only stage a newer native VPK from this project's release assets.
// Installing is a separate, explicit action in VitaShell.
int vud_check_release(const char *ca,char *out,dl_progress cb,char *msg,size_t cap){
 const char *api="https://api.github.com/repos/Psdroid09/VitaUniversalDownloader/releases/latest";
 const char *prefix="https://github.com/Psdroid09/VitaUniversalDownloader/releases/download/";
 char *page=NULL;out[0]=0;
 if(fetch_listing(api,ca,&page,cb,msg,cap)){
  if(strstr(msg,"404"))snprintf(msg,cap,"Sin versiones publicadas en GitHub");
  return -1;
 }
 char *p=page;
 while((p=strstr(p,"\"browser_download_url\""))){
  p+=strlen("\"browser_download_url\"");
  p+=strspn(p," \r\n\t:");
  if(*p!='"'||strncmp(p+1,prefix,strlen(prefix)))continue;
  char *url=p+1,*tag=url+strlen(prefix),*end=strchr(tag,'"');
  if(!end||end-url>=URL_CAP)continue;
  if(!vud_new_release_asset(tag,(size_t)(end-tag)))continue;
  memcpy(out,url,end-url);out[end-url]=0;
  break;
 }
 free(page);
 snprintf(msg,cap,"%s",*out?"Nuevo VPK disponible. Pulsa iniciar y luego usa VitaShell":"Sin una versión de VUD09 posterior a 1.0");
 return *out?0:-1;
}

