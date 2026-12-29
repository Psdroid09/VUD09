#ifndef VUD_PROVIDERS_H
#define VUD_PROVIDERS_H
#include "download.h"
#include <stdio.h>
#include <string.h>
#include <strings.h>
#include <ctype.h>

enum provider { DIRECT, DRIVE, MEDIA, GO_SHARE, BAD_DRIVE, MEDIA_DIRECT };
#ifndef DRIVE_ENDPOINT
#define DRIVE_ENDPOINT "https://drive.usercontent.google.com/download?"
#endif
#define PAGE_LIMIT (1024u*1024u)

static int identifier(char *dst, size_t cap, const char *p) {
    size_t n = 0;
    while (isalnum((unsigned char)p[n]) || p[n]=='_' || p[n]=='-') n++;
    if (!n || n >= cap || (p[n] && !strchr("/?&#",p[n]))) return 0;
    memcpy(dst,p,n);
    dst[n]=0;
    return 1;
}

static const char *query_arg(const char *url,const char *key) {
    const char *q=strchr(url,'?');
    size_t n=strlen(key);
    while(q) {
        q++;
        if(!strncmp(q,key,n) && q[n]=='=') return q+n+1;
        q=strchr(q,'&');
    }
    return NULL;
}

static int media_url(const char *s);

static int media_info_url(const char *url,char *api,size_t cap) {
    const char *host=strstr(url,"://");
    if(!host)return 0;
    host+=3;
    const char *path=strchr(host,'/');
    if(!path)return 0;
    size_t n=(size_t)(path-host);
    if(!((n==13&&!strncasecmp(host,"mediafire.com",n)) ||
         (n==17&&!strncasecmp(host,"www.mediafire.com",n))))return 0;
    char id[256];
    if(strncmp(path,"/file/",6)||!identifier(id,sizeof id,path+6))return 0;
    int count=snprintf(api,cap,"https://www.mediafire.com/api/1.5/file/get_info.php?quick_key=%s&response_format=json",id);
    return count>0&&(size_t)count<cap;
}

static enum provider prepare_link(const char *url, char *target) {
    strcpy(target,url); /* caller checks URL_CAP */
    if(media_url(url))return MEDIA_DIRECT;
    const char *host=strstr(url,"://")+3;
    const char *path=strchr(host,'/');
    if(!path) return DIRECT;
    size_t n=(size_t)(path-host);
#define HOST(x) (n==sizeof(x)-1 && !strncasecmp(host,x,n))
    if(HOST("drive.google.com") || HOST("drive.usercontent.google.com")) {
        char id[256],key[256];
        const char *p=!strncmp(path,"/file/d/",8)?path+8:query_arg(path,"id");
        if(!p || !identifier(id,sizeof id,p)) return BAD_DRIVE;
        const char *resource=query_arg(path,"resourcekey");
        if(resource && !identifier(key,sizeof key,resource)) return BAD_DRIVE;
        snprintf(target,URL_CAP,DRIVE_ENDPOINT "export=download&id=%s%s%s",
                 id,resource?"&resourcekey=":"",resource?key:"");
        return DRIVE;
    }
    if(HOST("mediafire.com") || HOST("www.mediafire.com")) {
        /* Strip action=check and tracking from file share landing URLs. */
        char id[256];
        if(!strncmp(path,"/file/",6) && identifier(id,sizeof id,path+6)) {
            size_t len=strcspn(path,"?#");
            int written=snprintf(target,URL_CAP,"https://www.mediafire.com%.*s",(int)len,path);
            if(written<0 || written>=URL_CAP)
                snprintf(target,URL_CAP,"https://www.mediafire.com/file/%s",id);
        } else if(strncmp(url,"https://",8)) {
            if(strlen(url)+1>=URL_CAP) return DIRECT;
            strcpy(target,"https://");
            strcat(target,host);
        }
        return MEDIA;
    }
    if((HOST("gofile.io") || HOST("www.gofile.io")) && !strncmp(path,"/d/",3))
        return GO_SHARE;
#undef HOST
    return DIRECT;
}

/* Read a quoted attribute without crossing a tag boundary. */
static int attr(const char *tag,const char *end,const char *key,char *out,size_t cap) {
    size_t k=strlen(key);
    for(const char *p=tag;p<end;p++) {
        if(!isspace((unsigned char)*p) || (size_t)(end-p)<=k+1 ||
           strncasecmp(p+1,key,k)) continue;
        const char *q=p+1+k;
        while(q<end && isspace((unsigned char)*q)) q++;
        if(q==end || *q++!='=') continue;
        while(q<end && isspace((unsigned char)*q)) q++;
        if(q==end || (*q!='"' && *q!='\'')) continue;
        char quote=*q++;
        size_t used=0;
        while(q<end && *q!=quote) {
            if(used+1>=cap) return 0;
            if(end-q>=5 && !strncmp(q,"&amp;",5)) {out[used++]='&';q+=5;}
            else out[used++]=*q++;
        }
        out[used]=0;
        return q<end && used>0;
    }
    return 0;
}

static int media_url(const char *s) {
    const char *prefix="https://download";
    if(strncmp(s,prefix,strlen(prefix)) || strpbrk(s," \t\r\n\\")) return 0;
    s+=strlen(prefix);
    while(isdigit((unsigned char)*s)) s++;
    return !strncmp(s,".mediafire.com/",15) && s[15];
}

/* Recover the public key and basename from /token/key/name. Never forward a CDN token. */
static int media_share_from_cdn(const char *url,char *out,size_t cap){
    if(!media_url(url))return 0;
    const char *path=strchr(url+8,'/');
    if(!path)return 0;
    const char *end=path+strcspn(path,"?#");
    const char *key=memchr(path+1,'/',(size_t)(end-path-1));
    if(!key||key==path+1)return 0;
    key++;
    const char *name=memchr(key,'/',(size_t)(end-key));
    if(!name||name-key!=15||name+1>=end||memchr(name+1,'/',(size_t)(end-name-1)))return 0;
    for(const char *p=key;p<name;p++)if(!isalnum((unsigned char)*p))return 0;
    name++;
    size_t len=(size_t)(end-name);
    if(len>720 || *name=='.')return 0;
    for(const char *p=name;p<end;p++){
        if(*p=='%'){
            if(end-p<3 || !isxdigit((unsigned char)p[1]) || !isxdigit((unsigned char)p[2]))return 0;
            if(!strncasecmp(p,"%2f",3)||!strncasecmp(p,"%5c",3)||!strncasecmp(p,"%2e",3))return 0;
            p+=2;
        }else if(!isalnum((unsigned char)*p)&&!strchr("._~-+()!,'@",*p))return 0;
    }
    int n=snprintf(out,cap,"https://www.mediafire.com/file/%.15s/%.*s/file",key,(int)len,name);
    return n>0&&(size_t)n<cap;
}

static int decode_link(const char *text,char *out) {
    const char *chars="ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    unsigned acc=0,bits=0;
    size_t n=0;
    while(*text && *text!='=') {
        const char *v=strchr(chars,*text++);
        if(!v) return 0;
        acc=(acc<<6)|(unsigned)(v-chars);
        bits+=6;
        if(bits>=8) {
            bits-=8;
            unsigned char c=(unsigned char)(acc>>bits);
            if(c<=32 || n>=URL_CAP-1) return 0;
            out[n++]=(char)c;
        }
    }
    out[n]=0;
    return media_url(out);
}

static int media_link(const char *html,char *target) {
    char id[64],value[URL_CAP*2];
    const char *p=html;
    while((p=strchr(p,'<'))) {
        if((p[1]!='a' && p[1]!='A') || !isspace((unsigned char)p[2])) {p++;continue;}
        const char *end=p+2;
        char quote=0;
        for(;*end;end++) {
            if(quote) {if(*end==quote) quote=0;}
            else if(*end=='"' || *end=='\'') quote=*end;
            else if(*end=='>') break;
        }
        if(!*end) break;
        if(attr(p,end,"id",id,sizeof id) &&
           !strcasecmp(id,"downloadButton")) {
            if(attr(p,end,"href",value,URL_CAP) && media_url(value)) {
                strcpy(target,value);
                return 1;
            }
            if(attr(p,end,"data-scrambled-url",value,sizeof value) &&
               decode_link(value,target)) return 1;
        }
        p=end+1;
    }
    return 0;
}

static int drive_confirm(const char *html,char *target) {
    const char *form=strstr(html,"<form");
    while(form) {
        const char *end=strchr(form,'>');
        char id[64];
        if(!end) return 0;
        if(attr(form,end,"id",id,sizeof id) && !strcmp(id,"download-form")) {
            const char *close=strstr(end,"</form>");
            if(!close) return 0;
            char confirm[256]="",uuid[256]="",name[64],val[256];
            const char *p=end;
            while((p=strstr(p,"<input")) && p<close) {
                end=strchr(p,'>');
                if(!end || end>close) return 0;
                if(attr(p,end,"name",name,sizeof name) && attr(p,end,"value",val,sizeof val)) {
                    if(!strcmp(name,"confirm") && !identifier(confirm,sizeof confirm,val)) return 0;
                    if(!strcmp(name,"uuid") && !identifier(uuid,sizeof uuid,val)) return 0;
                }
                p=end+1;
            }
            if(!*confirm) return 0;
            size_t n=strlen(target);
            int written=snprintf(target+n,URL_CAP-n,"&confirm=%s%s%s",confirm,*uuid?"&uuid=":"",uuid);
            return written>0 && (size_t)written<URL_CAP-n;
        }
        form=strstr(end,"<form");
    }
    return 0;
}
#endif

