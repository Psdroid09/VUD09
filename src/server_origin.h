// SPDX-License-Identifier: GPL-3.0-only
#ifndef VUD_SERVER_ORIGIN_H
#define VUD_SERVER_ORIGIN_H
#include <string.h>
#include <strings.h>
static int origin_host(const char *u,const char *domain){
 const char *h=strstr(u,"://");if(!h)return 0;h+=3;
 size_t n=strcspn(h,"/?#"),d=strlen(domain);
 if(memchr(h,'@',n))return 0;
 const char *port=(const char*)memchr(h,':',n);if(port)n=port-h;
 return n>=d&&!strncasecmp(h+n-d,domain,d)&&(n==d||h[n-d-1]=='.');
}
static int server_origin(const char *u){
 if(origin_host(u,"google.com")&&origin_host(u,"drive.google.com"))return 0;
 if(origin_host(u,"googleusercontent.com")||origin_host(u,"drive.usercontent.google.com"))return 0;
 if(origin_host(u,"mediafire.com"))return 1;
 if(origin_host(u,"github.com")||origin_host(u,"githubusercontent.com"))return 2;
 if(origin_host(u,"archive.org"))return 3;
 if(origin_host(u,"gofile.io"))return 4;
 return 5;
}
#endif
