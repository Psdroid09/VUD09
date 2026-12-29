#ifndef VUD_QR_H
#define VUD_QR_H
#include <stdint.h>
#include <string.h>
#define QR_SIZE 25
typedef struct {uint8_t m[QR_SIZE][QR_SIZE],fixed[QR_SIZE][QR_SIZE];} Qr;
static void qr_set(Qr *q,int x,int y,int dark){if(x>=0&&x<QR_SIZE&&y>=0&&y<QR_SIZE){q->m[y][x]=dark;q->fixed[y][x]=1;}}
static uint8_t qr_mul(uint8_t a,uint8_t b){uint8_t z=0;while(b){if(b&1)z^=a;a=(uint8_t)((a<<1)^((a&128)?0x1d:0));b>>=1;}return z;}
static void qr_bits(uint8_t *d,int *pos,unsigned val,int n){for(int i=n-1;i>=0;i--){if((val>>i)&1)d[*pos/8]|=(uint8_t)(128>>(*pos%8));(*pos)++;}}
static void qr_finder(Qr *q,int cx,int cy){for(int y=-4;y<=4;y++)for(int x=-4;x<=4;x++){int a=x<0?-x:x,b=y<0?-y:y,d=a>b?a:b;qr_set(q,cx+x,cy+y,d!=2&&d!=4);}}
static int qr_make(Qr *q,const char *s){
 size_t n=strlen(s);if(n>32)return 0;
 uint8_t data[44]={0},gen[10]={0};int pos=0;
 qr_bits(data,&pos,4,4);qr_bits(data,&pos,(unsigned)n,8);
 for(size_t i=0;i<n;i++)qr_bits(data,&pos,(unsigned char)s[i],8);
 qr_bits(data,&pos,0,4);while(pos%8)qr_bits(data,&pos,0,1);
 for(int i=pos/8,p=0;i<34;i++,p++)data[i]=p%2?0x11:0xec;
 gen[9]=1;uint8_t root=1;
 for(int i=0;i<10;i++){for(int j=0;j<10;j++){gen[j]=qr_mul(gen[j],root);if(j<9)gen[j]^=gen[j+1];}root=qr_mul(root,2);}
 for(int i=0;i<34;i++){uint8_t factor=data[i]^data[34];memmove(data+34,data+35,9);data[43]=0;for(int j=0;j<10;j++)data[34+j]^=qr_mul(gen[j],factor);}
 memset(q,0,sizeof *q);
 for(int i=0;i<QR_SIZE;i++){qr_set(q,6,i,i%2==0);qr_set(q,i,6,i%2==0);}
 qr_finder(q,3,3);qr_finder(q,QR_SIZE-4,3);qr_finder(q,3,QR_SIZE-4);
 for(int y=-2;y<=2;y++)for(int x=-2;x<=2;x++){int a=x<0?-x:x,b=y<0?-y:y,d=a>b?a:b;qr_set(q,18+x,18+y,d!=1);}
 unsigned format=0x77c4;
 for(int i=0;i<=5;i++)qr_set(q,8,i,(format>>i)&1);
 qr_set(q,8,7,(format>>6)&1);qr_set(q,8,8,(format>>7)&1);qr_set(q,7,8,(format>>8)&1);
 for(int i=9;i<15;i++)qr_set(q,14-i,8,(format>>i)&1);
 for(int i=0;i<8;i++)qr_set(q,QR_SIZE-1-i,8,(format>>i)&1);
 for(int i=8;i<15;i++)qr_set(q,8,QR_SIZE-15+i,(format>>i)&1);
 qr_set(q,8,QR_SIZE-8,1);
 int bit=0;
 for(int right=QR_SIZE-1;right>=1;right-=2){if(right==6)right=5;for(int i=0;i<QR_SIZE;i++){int y=((right+1)&2)?i:QR_SIZE-1-i;for(int j=0;j<2;j++){int x=right-j;if(q->fixed[y][x])continue;int v=bit<352?((data[bit/8]>>(7-bit%8))&1):0;q->m[y][x]=v^((x+y)%2==0);bit++;}}}
 return 1;
}
#endif
