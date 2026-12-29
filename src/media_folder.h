#ifndef VUD_MEDIA_FOLDER_H
#define VUD_MEDIA_FOLDER_H
#include "folder_parse.h"
#include "folder_name.h"
typedef struct{char *begin,*end;} Span;
static int mf_member(Span obj,const char *key,Span *out){
 char *p=drive_ws(obj.begin);
 if(p>=obj.end||*p!='{')return 0;
 p=drive_ws(p+1);
 while(p<obj.end&&*p=='"'){
  char *q=p+1;while(q<obj.end&&*q!='"'){if(*q=='\\'&&q+1<obj.end)q++;q++;}
  if(q>=obj.end)return 0;
  int match=(size_t)(q-p-1)==strlen(key)&&!strncmp(p+1,key,strlen(key));
  p=drive_ws(q+1);if(p>=obj.end||*p!=':')return 0;
  p=drive_ws(p+1);char *e=field_end(p);if(!e||e>obj.end)return 0;
  if(match){out->begin=p;out->end=e;return 1;}
  if(*e!=',')break;
  p=drive_ws(e+1);
 }
 return 0;
}
static int mf_text(Span obj,const char *key,char *out,size_t cap,int id){
 Span v;return mf_member(obj,key,&v)&&field_text(v.begin,v.end,out,cap,id);
}
/* Decode the folder-info title without silently truncating or substituting UTF-8. */
static inline int mf_folder_title(char *json,const char *key,char out[181]){
 Span root={json,json+strlen(json)},resp,info,val;
 char result[32],id[160];
 out[0]=0;
 if(!mf_member(root,"response",&resp)||!mf_text(resp,"result",result,sizeof result,0)||strcmp(result,"Success")||
    !mf_member(resp,"folder_info",&info)||!mf_text(info,"folderkey",id,sizeof id,1)||strcmp(id,key)||
    !mf_member(info,"name",&val))return 0;
 char *p=val.begin,*end=val.end;
 while(end>p&&isspace((unsigned char)end[-1]))end--;
 if(end-p<2||*p!='"'||end[-1]!='"')return 0;
 p++;end--;size_t n=0;
 while(p<end){
  if(*p!='\\'){if(!title_bytes(out,&n,p++,1))return 0;continue;}
  if(++p>=end)return 0;
  char c=*p++;
  if(c=='u'){
   if(end-p<4)return 0;
   unsigned cp=0;
   for(int i=0;i<4;i++){int v=drive_hex(*p++);if(v<0)return 0;cp=cp*16+(unsigned)v;}
   if(cp>=0xd800&&cp<=0xdbff){
    if(end-p<6||p[0]!='\\'||p[1]!='u')return 0;
    p+=2;unsigned low=0;
    for(int i=0;i<4;i++){int v=drive_hex(*p++);if(v<0)return 0;low=low*16+(unsigned)v;}
    if(low<0xdc00||low>0xdfff)return 0;
    cp=0x10000+((cp-0xd800)<<10)+(low-0xdc00);
   }
   if(!title_char(out,&n,cp))return 0;
  }else{
   if(c!='"'&&c!='\\'&&c!='/')return 0;
   if(!title_bytes(out,&n,&c,1))return 0;
  }
 }
 out[n]=0;return n>0;
}
/* Read only an explicit API direct_download field; reject truncated or escaped
   control data. Caller separately verifies the HTTPS download host. */
static inline int mf_public_link(char *json,char *out,size_t cap){
 Span root={json,json+strlen(json)},resp,info,links,v;
 char privacy[32],result[32];
 if(cap)out[0]=0;
 if(!mf_member(root,"response",&resp)||
    !mf_text(resp,"result",result,sizeof result,0)||strcmp(result,"Success")||
    !mf_member(resp,"file_info",&info)||
    !mf_text(info,"privacy",privacy,sizeof privacy,0)||strcmp(privacy,"public"))return 0;
 if(!mf_member(info,"direct_download",&v)){
  if(!mf_member(info,"links",&links)||!mf_member(links,"direct_download",&v))return 1;
 }
 char *p=v.begin,*end=v.end;
 while(end>p&&isspace((unsigned char)end[-1]))end--;
 if(end-p<2||*p!='"'||end[-1]!='"'||!cap)return 1;
 p++;end--;
 size_t n=0;
 while(p<end){
  unsigned char c=(unsigned char)*p++;
  if(c=='\\'){
   if(p==end||*p!='/')return 1;
   c=(unsigned char)*p++;
  }
  if(c<=32||c>=127||c=='"'||n+1>=cap)return 1;
  out[n++]=(char)c;
 }
 out[n]=0;
 return n?2:1;
}

/* Allowlisted diagnostics: never copy URL, key, filename, cookie, token,
   arbitrary error message, or raw JSON into logs. Numeric codes only. */
static inline int mf_error_number(Span obj,const char *key){
 Span v;if(!mf_member(obj,key,&v))return -1;
 char *p=drive_ws(v.begin),*end=v.end;
 while(end>p&&isspace((unsigned char)end[-1]))end--;
 if(end-p>=2&&*p=='"'&&end[-1]=='"'){p++;end--;}
 if(p==end||end-p>8)return -1;
 int n=0;for(;p<end;p++){if(!isdigit((unsigned char)*p))return -1;n=n*10+(*p-'0');}
 return n;
}
static inline const char *mf_json_shape(Span v){
 char *p=drive_ws(v.begin);if(p>=v.end)return "empty";
 switch(*p){case '{':return "object";case '[':return "array";case '"':return "string";case 'n':return "null";default:return "other";}
}
static inline void mf_diagnostic(char *json,char *out,size_t cap){
 Span root={json,json+strlen(json)},resp,info,links,entry,v;
 const char *result="missing",*privacy="missing",*shape="missing";
 int error=-1,error_msg=0,has_info=0,has_name=0,has_size=0,normal=0,direct=0,root_direct=0,root_normal=0;
 char word[32];
 int envelope=mf_member(root,"response",&resp);
 if(envelope){
  if(mf_text(resp,"result",word,sizeof word,0))
   result=!strcmp(word,"Success")?"Success":!strcmp(word,"Error")?"Error":"other";
  error=mf_error_number(resp,"error");if(error<0)error=mf_error_number(resp,"error_code");
  error_msg=mf_member(resp,"message",&v)||mf_member(resp,"error_message",&v);
  has_info=mf_member(resp,"file_info",&info);
  if(has_info){
   if(mf_text(info,"privacy",word,sizeof word,0))
    privacy=!strcmp(word,"public")?"public":!strcmp(word,"private")?"private":"other";
   has_name=mf_member(info,"filename",&v);
   has_size=mf_member(info,"size",&v);
   root_direct=mf_member(info,"direct_download",&v);
   root_normal=mf_member(info,"normal_download",&v);
  }
  if((has_info&&mf_member(info,"links",&links))||mf_member(resp,"links",&links)){
   shape=mf_json_shape(links);
   entry=links;
   if(!strcmp(shape,"array")){
    entry.begin=drive_ws(drive_ws(links.begin)+1);
    entry.end=links.end;
   }
   direct=mf_member(entry,"direct_download",&v);
   normal=mf_member(entry,"normal_download",&v);
  }
 }
 snprintf(out,cap,"{\"response\":%d,\"result\":\"%s\",\"error\":%d,\"message_present\":%d,\"file_info\":%d,\"privacy\":\"%s\",\"filename_present\":%d,\"size_present\":%d,\"links_type\":\"%s\",\"direct_present\":%d,\"normal_present\":%d,\"info_direct_present\":%d,\"info_normal_present\":%d}",
  envelope,result,error,error_msg,has_info,privacy,has_name,has_size,shape,direct,normal,root_direct,root_normal);
}
static int mf_parse(char *json,DrivePage *page,int folders,int *more){
 Span root={json,json+strlen(json)},resp,content,arr;
 char value[32];
 if(!mf_member(root,"response",&resp)||!mf_text(resp,"result",value,sizeof value,0)||strcmp(value,"Success"))return 0;
 if(!mf_member(resp,"folder_content",&content)||!mf_member(content,folders?"folders":"files",&arr))return 0;
 if(!mf_text(content,"more_chunks",value,sizeof value,0)|| (strcmp(value,"yes")&&strcmp(value,"no")))return 0;
 *more=!strcmp(value,"yes");
 char *p=drive_ws(arr.begin);if(p>=arr.end||*p!='[')return 0;
 p=drive_ws(p+1);
 while(p<arr.end&&*p=='{'){
  char *e=field_end(p);if(!e||e>arr.end)return 0;
  Span obj={p,e};DriveItem it={0};it.folder=folders;it.media=1;
  if(!mf_text(obj,folders?"folderkey":"quickkey",it.id,sizeof it.id,1)||
     !mf_text(obj,folders?"name":"filename",it.name,sizeof it.name,0))page->skipped++;
  else{
   if(!folders&&mf_text(obj,"size",value,sizeof value,0)){
    char *end=NULL;unsigned long long n=strtoull(value,&end,10);
    if(end&&end!=value&&!*end&&value[0]!='-')it.size=(uint64_t)n;
   }
   char privacy[24];
   if(mf_text(obj,"privacy",privacy,sizeof privacy,0)&&strcmp(privacy,"public"))page->skipped++;
   else if(page->count>=DRIVE_ROWS)page->limited=1;
   else{
    int duplicate=0;for(int i=0;i<page->count;i++)if(page->items[i].folder==it.folder&&!strcmp(page->items[i].id,it.id))duplicate=1;
    if(!duplicate)page->items[page->count++]=it;
   }
  }
  p=drive_ws(e);
  if(*p!=',')break;
  p=drive_ws(p+1);
 }
 return *p==']';
}
#endif
