/* Static HTML anchors only: no scripts, embedded browser, or automatic requests. */
#ifndef VUD_WEB_LINKS_H
#define VUD_WEB_LINKS_H
#include <curl/curl.h>
#include "download.h"
#include "folder.h"

static int html_space(char c){return isspace((unsigned char)c);}
static const char *tag_end(const char *p){
    char q=0;
    for(;*p;p++){
        if(q){if(*p==q)q=0;}
        else if(*p=='"'||*p=='\'')q=*p;
        else if(*p=='>')return p;
    }
    return NULL;
}
static int html_href(const char *p,const char *end,char *href,int *download){
    href[0]=0;*download=0;
    while(p<end){
        while(p<end && (html_space(*p)||*p=='/'))p++;
        if(p==end)break;
        const char *k=p;
        while(p<end && !html_space(*p) && *p!='=' && *p!='/')p++;
        size_t n=(size_t)(p-k);
        if(!n){p++;continue;}
        if(n==8 && !strncasecmp(k,"download",8))*download=1;
        while(p<end && html_space(*p))p++;
        if(p==end || *p!='=')continue;
        p++;
        while(p<end && html_space(*p))p++;
        char quote=0;
        if(p<end&&(*p=='\''||*p=='"'))quote=*p++;
        const char *v=p;
        while(p<end && (quote?*p!=quote:!html_space(*p)))p++;
        if(n==4&&!strncasecmp(k,"href",4)){
            size_t used=0;
            while(v<p){
                if(used>=URL_CAP-1)return 0;
                if(p-v>=5&&(!strncasecmp(v,"&amp;",5)||!strncmp(v,"&#38;",5))){
                    href[used++]='&';v+=5;
                }else href[used++]=*v++;
            }
            href[used]=0;
        }
        if(quote&&p<end)p++;
    }
    return href[0]&&href[0]!='#'&&!strpbrk(href,"\r\n\t\\");
}
static int link_hint(const char *p,const char *end){
    for(;p<end;p++){
        if(end-p>=8&&!strncasecmp(p,"download",8))return 1;
        if(end-p>=8&&!strncasecmp(p,"descarga",8))return 1;
    }
    return 0;
}
static int file_ext(const char *path){
    static const char *extensions[]={"vpk","zip","rar","7z","tar","gz","bz2","xz","pkg","iso","bin","dat","apk","suprx","skprx","elf","pdf","epub","txt","csv","json","xml","mp3","flac","ogg","wav","mp4","mkv","avi","m4a","webm","jpg","jpeg","png","gif","webp","doc","docx","xlsx","pptx","ipa","exe","msi","dmg","deb",NULL};
    const char *dot=strrchr(path,'.');
    if(dot)for(int i=0;extensions[i];i++)if(!strcasecmp(dot+1,extensions[i]))return 1;
    return 0;
}
static int follow_href(const char *base,const char *href,char *out,int hint){
    CURLU *u=curl_url();
    char *link=NULL,*path=NULL,*scheme=NULL;
    int ok=0;
    if(!u)return 0;
    if(curl_url_set(u,CURLUPART_URL,base,CURLU_DISALLOW_USER) ||
       curl_url_set(u,CURLUPART_URL,href,CURLU_DISALLOW_USER|CURLU_ALLOW_SPACE) ||
       curl_url_get(u,CURLUPART_SCHEME,&scheme,0) ||
       (strcasecmp(scheme,"http")&&strcasecmp(scheme,"https")) ||
       curl_url_get(u,CURLUPART_PATH,&path,0))goto done;
    curl_url_set(u,CURLUPART_FRAGMENT,NULL,0);
    if(curl_url_get(u,CURLUPART_URL,&link,0)||!strcmp(link,base)||
       (!hint&&!file_ext(path)&&!shared_folder(link)&&!strstr(link,"drive.google.com/file/d/")&&!strstr(link,"mediafire.com/file/")))goto done;
    size_t n=0;
    for(const unsigned char *p=(const unsigned char*)link;*p;p++){
        if(*p<32||*p==127||n+3>=URL_CAP)goto done;
        if(*p==' '||*p>=128){
            static const char hex[]="0123456789ABCDEF";
            out[n++]='%';out[n++]=hex[*p>>4];out[n++]=hex[*p&15];
        }else out[n++]=(char)*p;
    }
    out[n]=0;ok=1;
done:
    curl_free(link);curl_free(scheme);curl_free(path);curl_url_cleanup(u);
    return ok;
}
static int scan_links(const char *html,const char *base,WebLinks *links){
    links->count=0;
    const char *p=html;
    char href[URL_CAP],resolved[URL_CAP],origin[URL_CAP];
    if(!base||strlen(base)>=URL_CAP)return 0;
    strcpy(origin,base);
    while((p=strchr(p,'<'))!=NULL && links->count<WEB_MAX){
        if(!strncmp(p,"<!--",4)){
            p=strstr(p+4,"-->");if(!p)break;
            p+=3;continue;
        }
        p++;
        const char *end=tag_end(p);
        if(!end)break;
        const char *skip=NULL;
        if(!strncasecmp(p,"script",6))skip="/script";
        if(!strncasecmp(p,"style",5))skip="/style";
        if(skip){
            p=end+1;
            while((p=strchr(p,'<'))!=NULL && strncasecmp(++p,skip,strlen(skip))){}
            if(!p)break;
            continue;
        }
        int isbase=!strncasecmp(p,"base",4)&&html_space(p[4]);
        if(isbase||((*p=='a'||*p=='A')&&html_space(p[1]))){
            int marked;
            if(html_href(p+(isbase?4:1),end,href,&marked)){
                const char *label=end+1;
                size_t len=0;
                while(len<160&&label[len]&&label[len]!='<')len++;
                int hint=marked||isbase||link_hint(p,end)||link_hint(label,label+len);
                if(follow_href(origin,href,resolved,hint)){
                    if(isbase)strcpy(origin,resolved);
                    else if(strcmp(resolved,base)){
                        int i=0;
                        while(i<links->count && strcmp(links->url[i],resolved))i++;
                        if(i==links->count)strcpy(links->url[links->count++],resolved);
                    }
                }
            }
        }
        p=end+1;
    }
    return links->count;
}
#endif
