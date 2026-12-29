#ifndef VUD_FILENAME_H
#define VUD_FILENAME_H
/* Use only leaf names. Keep app state and partial files out of the namespace. */
static int reserved_file(const char *s){
    size_t n=strlen(s);
    return !n || s[0]=='.' || s[0]==' ' || s[n-1]==' ' || s[n-1]=='.' ||
        !strcasecmp(s,"historial.txt") || !strcasecmp(s,"enlace.txt") ||
        !strcasecmp(s,"favoritos.txt") || !strcasecmp(s,"ajustes.txt") || !strcasecmp(s,"cola.txt") || !strcasecmp(s,"cola.tmp") || !strcasecmp(s,"cola.bak") || !strcasecmp(s,"wifi.log") || !strcasecmp(s,"tls.log") ||
        (n>=5 && (!strcasecmp(s+n-5,".part") || !strcasecmp(s+n-5,".meta")));
}
static int digit16(char c){
    if(c>='0'&&c<='9')return c-'0';
    if(c>='A'&&c<='F')return c-'A'+10;
    if(c>='a'&&c<='f')return c-'a'+10;
    return -1;
}
static int leaf_name(char *out,const char *p,size_t len,int percent){
    char tmp[181];
    size_t n=0;
    for(size_t i=0;i<len;i++){
        unsigned char c=p[i];
        if(percent && c=='%' && i+2<len){
            int a=digit16(p[i+1]),b=digit16(p[i+2]);
            if(a>=0 && b>=0){c=(unsigned char)(16*a+b);i+=2;}
        }
        if(c<32 || c==127 || c=='/' || c=='\\' || c==':' || n>=180)return 0;
        tmp[n++]=(c>126 || strchr("*?\"<>|",c))?'_':(char)c;
    }
    tmp[n]=0;
    if(reserved_file(tmp))return 0;
    strcpy(out,tmp);
    return 1;
}
static void disposition(char *out,const char *p){
    char best[181]="";
    while((p=strchr(p,';'))!=NULL){
        p++;
        while(*p==' '||*p=='\t')p++;
        int encoded=!strncasecmp(p,"filename*=",10);
        if(!encoded && strncasecmp(p,"filename=",9))continue;
        p+=encoded?10:9;
        int quoted=*p=='"';
        if(quoted)p++;
        size_t n=strcspn(p,quoted?"\"\r\n":";\r\n");
        if(encoded){
            const char *q=(const char *)memchr(p,'\'',n);
            if(q)q=(const char *)memchr(q+1,'\'',n-(size_t)(q+1-p));
            if(q && leaf_name(out,q+1,n-(size_t)(q+1-p),1))return;
        }else leaf_name(best,p,n,0);
        p+=n;
    }
    if(*best)strcpy(out,best);
}
static unsigned url_key(const char *p){
    uint32_t hash=2166136261u;
    while(*p){hash^=(unsigned char)*p++;hash*=16777619u;}
    return hash;
}
static void fallback_name(char *out,const char *url){
    if(!url)url="";
    const char *scheme=strstr(url,"://");
    const char *path=scheme?strchr(scheme+3,'/'):NULL;
    if(path){
        const char *end=path+strcspn(path,"?#");
        const char *p=end;
        while(p>path && p[-1]!='/')p--;
        if(end-p==4 && !strncmp(p,"file",4) && p>path+1){
            end=--p;
            while(p>path && p[-1]!='/')p--;
        }
        if(memchr(p,'.',(size_t)(end-p)) && leaf_name(out,p,(size_t)(end-p),1))return;
    }
    snprintf(out,181,"descarga-%08x.bin",url_key(url));
}
#endif
