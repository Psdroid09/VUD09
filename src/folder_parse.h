#ifndef VUD_FOLDER_PARSE_H
#define VUD_FOLDER_PARSE_H
#include "folder.h"

/* Decode only the quoted data payload. Never evaluate page scripts. */
static int drive_hex(char c){
    const char *digits="0123456789abcdef";
    const char *p=strchr(digits,tolower((unsigned char)c));
    return p && *p ? (int)(p-digits) : -1;
}
static char *drive_data(char *html){
    char *p=strstr(html,"_DRIVE_ivd");
    if(!p || !(p=strchr(p,'=')))return NULL;
    p++;
    while(isspace((unsigned char)*p))p++;
    char quote=*p;
    if(quote!='\''&&quote!='"')return NULL;
    char *start=++p,*out=p;
    while(*p && *p!=quote){
        char c=*p++;
        if(c=='\\'){
            if(!*p)return NULL;
            c=*p++;
            if(c=='x'){
                if(!p[0]||!p[1])return NULL;
                int a=drive_hex(p[0]),b=drive_hex(p[1]);
                if(a<0 || b<0 || !(a||b))return NULL;
                c=(char)(a*16+b);p+=2;
            }else if(c!='"'&&c!='\''&&c!='\\'&&c!='/')*out++='\\';
        }
        *out++=c;
    }
    if(!*p)return NULL;
    *out=0;
    return start;
}
static char *drive_ws(char *p){
    while(isspace((unsigned char)*p))p++;
    return p;
}
/* Find the end of one JSON field, including nested arrays and quoted commas. */
static char *field_end(char *p){
    int level=0,quoted=0;
    for(;*p;p++){
        if(quoted){
            if(*p=='\\'){if(!p[1])return NULL;p++;}
            else if(*p=='"')quoted=0;
        }else if(*p=='"')quoted=1;
        else if(*p=='['||*p=='{')level++;
        else if(*p==']'||*p=='}'){
            if(!level)return p;
            level--;
        }else if(*p==','&&!level)return p;
    }
    return NULL;
}
static int field_text(char *p,char *end,char *dst,size_t cap,int id){
    while(end>p && isspace((unsigned char)end[-1]))end--;
    if(end-p<2||*p!='"'||end[-1]!='"')return 0;
    p++;end--;
    size_t n=0;
    while(p<end){
        unsigned c=(unsigned char)*p++;
        if(c=='\\'){
            if(p>=end || id)return 0;
            c=(unsigned char)*p++;
            if(c=='u'){
                if(end-p<4)return 0;
                c=0;
                for(int k=0;k<4;k++){
                    int v=drive_hex(*p++);
                    if(v<0)return 0;
                    c=c*16+(unsigned)v;
                }
            }else if(c!='"'&&c!='\\'&&c!='/')c='_';
        }
        if(id && (c>127 || (!isalnum((unsigned char)c)&&c!='-'&&c!='_')))return 0;
        if(n+1>=cap){if(id)return 0;break;}
        dst[n++]=c>=32&&c<127?(char)c:'_';
    }
    dst[n]=0;
    return n>0;
}
static int parse_folder(char *html,DrivePage *page){
    memset(page,0,sizeof *page);
    char *p=drive_data(html);
    if(!p || *p!='[')return 0;
    p=drive_ws(p+1);
    if(*p!='[')return 0;
    p=drive_ws(p+1);
    while(*p=='['){
        DriveItem item={0};
        char mime[128]="";
        p=drive_ws(p+1);
        for(int i=0;;i++){
            char *end=field_end(p);
            if(!end)return 0;
            if(i==0 && !field_text(p,end,item.id,sizeof item.id,1))item.id[0]=0;
            if(i==2 && !field_text(p,end,item.name,sizeof item.name,0))item.name[0]=0;
            if(i==3 && !field_text(p,end,mime,sizeof mime,0))mime[0]=0;
            if(i==13 && isdigit((unsigned char)*p))item.size=strtoull(p,NULL,10);
            if(*end==']'){p=drive_ws(end+1);break;}
            if(*end!=',')return 0;
            p=drive_ws(end+1);
        }
        item.folder=!strcmp(mime,"application/vnd.google-apps.folder");
        if(!*item.id||!*item.name||!*mime||(!item.folder&&!strncmp(mime,"application/vnd.google-apps.",28)))page->skipped++;
        else if(page->count<DRIVE_ROWS)page->items[page->count++]=item;
        else page->limited=1;
        if(*p!=',')break;
        p=drive_ws(p+1);
    }
    if(page->count==DRIVE_ROWS)page->limited=1;
    return *p==']';
}
#endif
