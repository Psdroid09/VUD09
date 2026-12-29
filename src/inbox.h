/* One-shot HTTP inbox. All network operations are nonblocking, on the UI thread. */
#ifndef VUD_WIFI_H
#define VUD_WIFI_H
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <strings.h>
#include <stdlib.h>
#include "download.h"
#ifdef __vita__
#include <psp2/kernel/rng.h>
#include <psp2/io/fcntl.h>
static void wifi_note(const char *stage){
    int flags=SCE_O_WRONLY|SCE_O_CREAT|(!strcmp(stage,"v0.8 open")?SCE_O_TRUNC:SCE_O_APPEND);
    int fd=sceIoOpen("ux0:data/VitaUniversalDownloader/wifi.log",flags,0666);
    if(fd>=0){
        sceIoWrite(fd,stage,strlen(stage));
        sceIoWrite(fd,"\n",1);
        sceIoClose(fd);
    }
}
#include <psp2/net/net.h>
#include <psp2/net/netctl.h>
#include <psp2/kernel/processmgr.h>
static int nonblock(int s){
    int on=1;
    return sceNetSetsockopt(s,SCE_NET_SOL_SOCKET,SCE_NET_SO_NBIO,&on,sizeof on);
}
static int listen_local(char ip[16],unsigned *random){
    SceNetCtlInfo info={0};
    if(sceNetCtlInetGetInfo(SCE_NETCTL_INFO_GET_IP_ADDRESS,&info)<0 ||
       !info.ip_address[0] || !strcmp(info.ip_address,"0.0.0.0") ||
       sceKernelGetRandomNumber(random,sizeof *random)<0) return -1;
    snprintf(ip,16,"%.15s",info.ip_address);
    SceNetSockaddrIn addr={0};
    addr.sin_len=sizeof addr;
    addr.sin_family=SCE_NET_AF_INET;
    addr.sin_port=sceNetHtons(8181);
    if(sceNetInetPton(SCE_NET_AF_INET,ip,&addr.sin_addr)<0 || !addr.sin_addr.s_addr) return -1;
    int s=sceNetSocket("vud-inbox",SCE_NET_AF_INET,SCE_NET_SOCK_STREAM,SCE_NET_IPPROTO_TCP);
    if(s<0) return -1;
    int on=1;
    sceNetSetsockopt(s,SCE_NET_SOL_SOCKET,SCE_NET_SO_REUSEADDR,&on,sizeof on);
    if(nonblock(s)<0 || sceNetBind(s,(SceNetSockaddr*)&addr,sizeof addr)<0 || sceNetListen(s,3)<0){
        sceNetSocketClose(s);
        return -1;
    }
    return s;
}
static int incoming(int s){
    SceNetSockaddrIn addr;
    unsigned len=sizeof addr;
    return sceNetAccept(s,(SceNetSockaddr*)&addr,&len);
}
#define close_fd sceNetSocketClose
#define read_net(s,p,n) sceNetRecv(s,p,n,0)
#define write_net(s,p,n) sceNetSend(s,p,n,0)
#define would_block(n) ((unsigned)(n)==(unsigned)SCE_NET_ERROR_EWOULDBLOCK)
#define now_us() sceKernelGetProcessTimeWide()
#else
#include "inbox_host.h"
#define wifi_note(x) ((void)0)
#endif

static const char phone_form[]=
"<!doctype html><html lang=es><meta charset=utf-8><meta name=viewport content='width=device-width,initial-scale=1'>"
"<title>Enviar a PS Vita</title><style>*{box-sizing:border-box}body{background:#0b1828;color:#eff6ff;"
"font:16px system-ui;margin:0 auto;padding:32px 20px;max-width:490px}b{color:#74dcca;letter-spacing:2px;font-size:12px}"
"h1{font-size:30px;margin:14px 0 8px}p{color:#b9cde2;line-height:1.5}input,button{display:block;width:100%;"
"font:inherit;margin:8px 0 20px;padding:14px;border-radius:10px;background:#142b43;color:white;border:1px solid #456581}"
"button{background:#76e5cb;color:#102235;font-weight:700;border:0}small{color:#a7bdd2}</style>"
"<b>VITA UNIVERSAL DOWNLOADER · PSD09</b><h1>Enviar a PS Vita</h1><p>Usa el PIN que aparece en tu consola.</p>"
"<form method=post action=/send autocomplete=off><label>PIN de 6 cifras<input name=pin inputmode=numeric pattern='[0-9]{6}' maxlength=6 required></label>"
"<label>Enlace<input name=url type=url maxlength=4095 placeholder='https://…' required></label>"
"<label>Nombre opcional<input name=name maxlength=180 placeholder='Detectar automáticamente'></label>"
"<button>Enviar enlace</button></form><small>Pulsa X en la Vita para abrir la carpeta o descargar. Usa una red de confianza.</small></html>";

static int valid_name(const char *s){if(!*s||s[0]=='.'||strlen(s)>180||strpbrk(s,"/\\:*?\"<>|"))return 0;for(;*s;s++)if((unsigned char)*s<32)return 0;return 1;}
static struct {
    int server,client,ready,attempts;
    uint64_t expiry,deadline;
    char ip[16],pin[7],input[16385],output[4096],link[URL_CAP],file[200];
    size_t used,left,sent;
} inbox={.server=-1,.client=-1};

static void disconnect_phone(void){
    if(inbox.client>=0){close_fd(inbox.client);wifi_note("client closed");}
    inbox.client=-1;
    inbox.used=inbox.left=inbox.sent=0;
}
static void inbox_close(void){
    disconnect_phone();
    if(inbox.server>=0)close_fd(inbox.server);
    memset(&inbox,0,sizeof inbox);
    inbox.server=inbox.client=-1;
}
static int inbox_open(void){
    wifi_note("v0.8 open");
    unsigned nonce=0;
    inbox_close();
    inbox.server=listen_local(inbox.ip,&nonce);
    if(inbox.server<0)return 0;
    snprintf(inbox.pin,sizeof inbox.pin,"%06u",nonce%1000000u);
    inbox.expiry=now_us()+300000000ULL;
    return 1;
}
static int hex_digit(unsigned char c){
    if(c>='0'&&c<='9')return c-'0';
    if(c>='a'&&c<='f')return c-'a'+10;
    if(c>='A'&&c<='F')return c-'A'+10;
    return -1;
}
static int decode_field(const char *s,char *out,size_t cap){
    size_t n=0;
    while(*s){
        unsigned char c=*s++;
        if(c=='+')c=' ';
        else if(c=='%'){
            if(!s[0]||!s[1])return 0;
            int a=hex_digit(s[0]),b=hex_digit(s[1]);
            if(a<0||b<0)return 0;
            c=(unsigned char)(16*a+b);s+=2;
        }
        if(c<32||c>126||n+1>=cap)return 0;
        out[n++]=(char)c;
    }
    out[n]=0;
    return n>0;
}
static void respond(const char *code,const char *page){
    wifi_note("compose reply");
    const size_t len=strlen(page);
    int n=snprintf(inbox.output,sizeof inbox.output,
        "HTTP/1.1 %s\r\nContent-Type: text/html; charset=utf-8\r\nCache-Control: no-store\r\n"
        "Connection: close\r\nX-Frame-Options: DENY\r\nReferrer-Policy: no-referrer\r\n"
        "Content-Security-Policy: default-src 'none'; style-src 'unsafe-inline'; form-action 'self'; frame-ancestors 'none'\r\n"
        "Content-Length: %u\r\n\r\n",code,(unsigned)len);
    if(n<0||(size_t)n>=sizeof inbox.output||len>sizeof inbox.output-(size_t)n){disconnect_phone();return;}
    memcpy(inbox.output+n,page,len);
    inbox.left=(size_t)n+len;
    inbox.sent=0;
}
static void handle_request(void){
    char *head=inbox.input,*body=strstr(head,"\r\n\r\n");
    if(!body)return;
    if(!strncmp(head,"GET / HTTP/1.",13)){wifi_note("GET form");respond("200 OK",phone_form);return;}
    if(strncmp(head,"POST /send HTTP/1.",18)){
        respond("404 Not Found","No disponible");return;
    }
    size_t length=0;
    for(char *p=strstr(head,"\r\n");p && p<body;){
        p+=2;
        char *end=strstr(p,"\r\n");
        if(!end)break;
        if(!strncasecmp(p,"Content-Length:",15)){
            char *tail;
            unsigned long v=strtoul(p+15,&tail,10);
            if(length||v>14000||tail!=end||v==0)goto bad;
            length=(size_t)v;
        }
        if(!strncasecmp(p,"Transfer-Encoding:",18))goto bad;
        p=end;
    }
    if(!length)goto bad;
    body+=4;
    if(inbox.used<(size_t)(body-head)+length)return;
    wifi_note("POST received");
    body[length]=0;
    char *urlpart=strchr(body,'&');
    if(!urlpart||strncmp(body,"pin=",4))goto bad;
    *urlpart++=0;
    if(strcmp(body+4,inbox.pin)){
        inbox.attempts++;
        respond("403 Forbidden","PIN incorrecto. Vuelve atras y revisa la Vita.");return;
    }
    char *namepart=strchr(urlpart,'&');
    if(!namepart||strncmp(urlpart,"url=",4))goto bad;
    *namepart++=0;
    inbox.file[0]=0;
    if(strncmp(namepart,"name=",5)||strchr(namepart,'&')||
       !decode_field(urlpart+4,inbox.link,sizeof inbox.link)||
       (namepart[5] && !decode_field(namepart+5,inbox.file,sizeof inbox.file))||
       (*inbox.file && !valid_name(inbox.file))||strpbrk(inbox.link," \\")||
       inbox.file[0]==' '||(*inbox.file && inbox.file[strlen(inbox.file)-1]==' '))goto bad;
    const char *host=NULL;
    if(!strncmp(inbox.link,"https://",8))host=inbox.link+8;
    if(!strncmp(inbox.link,"http://",7))host=inbox.link+7;
    if(!host||!strcspn(host,"/?#")||strcspn(host,"@")<strcspn(host,"/?#"))goto bad;
    wifi_note("link accepted");
    inbox.ready=1;
    respond("200 OK","<meta name=viewport content='width=device-width,initial-scale=1'><h2>Enlace recibido</h2>Revisa el archivo en la Vita y pulsa X para descargar.");
    return;
bad:
    respond("400 Bad Request","Revisa el enlace y el nombre. Usa HTTP o HTTPS y un nombre sin rutas, acentos ni caracteres especiales.");
}

/* One accept, read or write per frame; never block input or rendering. */
static int inbox_poll(void){
    uint64_t now=now_us();
    if(inbox.client>=0 && now>=inbox.deadline)disconnect_phone();
    if(inbox.client<0){
        if(inbox.ready)return 1;
        if(inbox.attempts>=5||now>=inbox.expiry)return -1;
        int fd=incoming(inbox.server);
        if(fd>=0){
            wifi_note("client connected");
            if(nonblock(fd)<0){close_fd(fd);return -1;}
            inbox.client=fd;inbox.deadline=now+4000000ULL;
        }
        return 0;
    }
    if(inbox.left){
        if(!inbox.sent)wifi_note("send reply");
        size_t chunk=inbox.left>1024?1024:inbox.left;
        int n=write_net(inbox.client,inbox.output+inbox.sent,chunk);
        if(n>0 && (size_t)n<=chunk){
            inbox.sent+=(size_t)n;inbox.left-=(size_t)n;
            if(!inbox.left){wifi_note("reply sent");disconnect_phone();}
        }
        else if(!would_block(n))disconnect_phone();
    }else{
        size_t room=sizeof inbox.input-1-inbox.used;
        if(room>2048)room=2048;
        int n=read_net(inbox.client,inbox.input+inbox.used,room);
        if(n>0 && (size_t)n<=room){
            if(!inbox.used)wifi_note("reading request");
            inbox.used+=(size_t)n;
            inbox.input[inbox.used]=0;
            if(memchr(inbox.input,0,inbox.used)){disconnect_phone();return 0;}
            handle_request();
            if(inbox.used==sizeof inbox.input-1&&!inbox.left)disconnect_phone();
        }else if(!would_block(n))disconnect_phone();
    }
    return 0;
}
#endif
