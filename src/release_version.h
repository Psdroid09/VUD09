#ifndef VUD_RELEASE_VERSION_H
#define VUD_RELEASE_VERSION_H
#include <stdio.h>
#include <string.h>
#include <ctype.h>
/* The public 1.x series restarts the visible version from 1.0.
 * Only select the new named VUD09 assets, not historical 2.x beta packages. */
#define VUD_RELEASE_MAJOR 1u
#define VUD_RELEASE_MINOR 0u
#define VUD_RELEASE_PATCH 0u
static int vud_new_release_asset(const char *tag_path,size_t len){
    const char *slash=memchr(tag_path,'/',len);
    if(!slash)return 0;
    const char *tag=tag_path;
    if(*tag=='v')tag++;
    size_t n=(size_t)(slash-tag);
    if(!n||n>=32)return 0;
    char version[32]; memcpy(version,tag,n);version[n]=0;
    for(size_t i=0;i<n;i++)if(!isdigit((unsigned char)version[i])&&version[i]!='.')return 0;
    unsigned a=0,b=0,c=0;int used=0;
    if(sscanf(version,"%4u.%4u.%4u%n",&a,&b,&c,&used)!=3){
        c=0;used=0;
        if(sscanf(version,"%4u.%4u%n",&a,&b,&used)!=2)return 0;
    }
    if(used!=(int)n)return 0;
    if(!(a>VUD_RELEASE_MAJOR||(a==VUD_RELEASE_MAJOR&&(b>VUD_RELEASE_MINOR||
       (b==VUD_RELEASE_MINOR&&c>VUD_RELEASE_PATCH)))))return 0;
    char expected[48];
    int count=snprintf(expected,sizeof expected,"VUD09-%s.vpk",version);
    size_t rest=len-(size_t)(slash+1-tag_path);
    return count>0&&(size_t)count==rest&&!memcmp(slash+1,expected,rest);
}
#endif
