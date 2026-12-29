#ifndef VUD_FOLDER_H
#define VUD_FOLDER_H
#include <string.h>
#include <stdio.h>
#include <stdlib.h>
#include <ctype.h>
#include <stdint.h>
#include "download.h"
#define DRIVE_ROWS 200
#define DRIVE_ROOT "https://drive.google.com/drive/folders/"
typedef struct {
    char id[160],name[181];
    int folder,media;
    uint64_t size;
} DriveItem;
typedef struct {
    DriveItem items[DRIVE_ROWS];
    int count,limited,skipped;
} DrivePage;

static inline int drive_folder(const char *url){
    const char *h="https://drive.google.com/drive/";
    if(strncmp(url,h,strlen(h)))return 0;
    const char *p=url+strlen(h);
    if(!strncmp(p,"u/",2)){
        p+=2;
        if(!isdigit((unsigned char)*p))return 0;
        while(isdigit((unsigned char)*p))p++;
        if(*p++!='/')return 0;
    }
    if(strncmp(p,"folders/",8))return 0;
    p+=8;
    const char *id=p;
    while(isalnum((unsigned char)*p)||*p=='_'||*p=='-')p++;
    return p>id && p-id<160 && (!*p||strchr("/?#",*p));
}
static inline const char *media_folder_key(const char *url){
 const char *prefix="https://www.mediafire.com/folder/",*alt="https://mediafire.com/folder/";
 const char *p=!strncmp(url,prefix,strlen(prefix))?url+strlen(prefix):!strncmp(url,alt,strlen(alt))?url+strlen(alt):NULL;
 if(!p)return NULL;
 const char *end=p;while(isalnum((unsigned char)*end)||*end=='_'||*end=='-')end++;
 return end>p&&end-p<160&&(!*end||strchr("/?#",*end))?p:NULL;
}
static inline int shared_folder(const char *url){return drive_folder(url)||media_folder_key(url)!=NULL;}
static inline void item_url(const DriveItem *it,char *out){
    if(it->media)snprintf(out,URL_CAP,"https://www.mediafire.com/%s/%s%s",it->folder?"folder":"file",it->id,it->folder?"":"/file");
    else snprintf(out,URL_CAP,"%s%s",it->folder?DRIVE_ROOT:"https://drive.google.com/file/d/",it->id);
}
int list_folder(const char *,const char *,DrivePage *,dl_progress,char *,size_t);
int folder_title(const char *,const char *,char *,dl_progress,char *,size_t);
#endif
