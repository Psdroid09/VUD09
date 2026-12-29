// SPDX-License-Identifier: GPL-3.0-only
/* Homebrew VPK metadata and verified staging. Head template from VitaArchive
 * (theheroGAC, MIT; see VitaArchive-LICENSE.txt); package header algorithm
 * follows the open-source VitaShell/VitaArchive implementations. */
#include "vpk_install.h"
#include "extract.h"
#include <archive.h>
#include <archive_entry.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>
#ifdef __vita__
#include <psp2/io/fcntl.h>
#include <psp2/io/stat.h>
#include <psp2/io/dirent.h>
#include <psp2/sysmodule.h>
#include <psp2/promoterutil.h>
#include <psp2/kernel/threadmgr.h>
#include <openssl/sha.h>
#include "vpk_head_template.h"
#endif
int vud_archive_open(struct archive *,const char *);
int vud_archive_path_absent(const char *);
static uint32_t le32(const unsigned char *p){return (uint32_t)p[0]|(uint32_t)p[1]<<8|(uint32_t)p[2]<<16|(uint32_t)p[3]<<24;}
static uint32_t le16(const unsigned char *p){return (uint32_t)p[0]|(uint32_t)p[1]<<8;}
static int sfo_text(const unsigned char *s,size_t n,const char *key,char *out,size_t cap){
 if(n<20||memcmp(s,"\0PSF",4))return 0;
 uint32_t keys=le32(s+8),data=le32(s+12),count=le32(s+16);
 if(count>(n-20)/16||keys<20+16*count||keys>data||data>n)return 0;
 for(uint32_t i=0;i<count;i++){
  const unsigned char *e=s+20+16*i;
  uint32_t k=le16(e),format=le16(e+2),len=le32(e+4),off=le32(e+12);
  if(k>=data-keys)continue;
  const char *name=(const char*)s+keys+k;size_t room=data-keys-k;
  if(!memchr(name,0,room)||strcmp(name,key))continue;
  if(format!=0x204||!len||len>cap||off>n-data||len>n-data-off)return 0;
  const char *val=(const char*)s+data+off;const char *end=memchr(val,0,len);
  if(!end)return 0;
  size_t used=(size_t)(end-val);memcpy(out,val,used);out[used]=0;return 1;
 }
 return 0;
}
static int sfo_parse(const unsigned char *s,size_t n,VpkInfo *v){
 char category[8]={0};
 if(!sfo_text(s,n,"TITLE_ID",v->id,sizeof v->id)||strlen(v->id)!=9||
    !sfo_text(s,n,"CATEGORY",category,sizeof category)||strcmp(category,"gd")||
    !sfo_text(s,n,"TITLE",v->title,sizeof v->title))return 0;
 for(int i=0;i<9;i++)if(!((v->id[i]>='A'&&v->id[i]<='Z')||(v->id[i]>='0'&&v->id[i]<='9')))return 0;
 /* Never update VUD itself or firmware/system titles from this installer. */
 if(!strncmp(v->id,"NPXS",4)||!strcmp(v->id,"PSDNP0001")||!strcmp(v->id,"PSDDL0001"))return 0;
 for(char *p=v->title;*p;p++)if((unsigned char)*p<32)*p=' ';
 if(!sfo_text(s,n,"APP_VER",v->version,sizeof v->version))strcpy(v->version,"?");
 /* Homebrew only: synthesize the metadata for the selected title ID. */
 v->content_id[0]=0;
 return 1;
}
static int file_size(const char *path,uint64_t *size){
#ifdef __vita__
 SceIoStat st;if(sceIoGetstat(path,&st)<0||!SCE_S_ISREG(st.st_mode))return 0;*size=(uint64_t)st.st_size;
#else
 struct stat st;if(stat(path,&st)||!S_ISREG(st.st_mode))return 0;*size=(uint64_t)st.st_size;
#endif
 return 1;
}
int vpk_inspect(const char *path,VpkInfo *info,char *msg,size_t cap){
 memset(info,0,sizeof *info);const char *ext=strrchr(path,'.');
 if(!ext||strcasecmp(ext,".vpk")||!file_size(path,&info->size)){snprintf(msg,cap,"VPK no encontrado");return -1;}
 struct archive *a=archive_read_new();if(!a){snprintf(msg,cap,"Sin memoria");return -1;}
 int rc=-1,sfo=0,eboot=0;unsigned count=0;struct archive_entry *e;
 archive_read_support_format_zip(a);
 if(vud_archive_open(a,path)==ARCHIVE_OK){
  int result;
  while((result=archive_read_next_header(a,&e))==ARCHIVE_OK&&++count<=10000){
   const char *name=archive_entry_pathname(e);if(!name)break;
   while(!strncmp(name,"./",2))name+=2;
   if(!strcmp(name,"sce_sys/param.sfo")){
    int64_t length=archive_entry_size(e);
    if(sfo||length<=0||length>65536||archive_entry_filetype(e)!=AE_IFREG||archive_entry_is_encrypted(e)>0)break;
    unsigned char *data=malloc((size_t)length);if(!data)break;
    size_t used=0;while(used<(size_t)length){la_ssize_t got=archive_read_data(a,data+used,(size_t)length-used);if(got<=0)break;used+=(size_t)got;}
    sfo=used==(size_t)length&&sfo_parse(data,used,info);free(data);if(!sfo)break;
   }else if(!strcmp(name,"eboot.bin")){
    if(eboot||archive_entry_filetype(e)!=AE_IFREG||archive_entry_size(e)<4||archive_entry_is_encrypted(e)>0)break;
    eboot=1;
   }
   if(archive_read_data_skip(a)!=ARCHIVE_OK)break;
  }
  if(result==ARCHIVE_EOF&&sfo&&eboot)rc=0;
 }
 archive_read_free(a);
 if(rc)snprintf(msg,cap,"VPK invalido, protegido o no es una app homebrew admitida");
 else snprintf(msg,cap,"%.120s | %s | v%s",info->title,info->id,info->version);
 return rc;
}
#ifdef __vita__
static uint32_t be32(const unsigned char *p){return (uint32_t)p[0]<<24|(uint32_t)p[1]<<16|(uint32_t)p[2]<<8|p[3];}
static void package_hash(const unsigned char *p,size_t len,unsigned char *out){
 unsigned char h[20],buf[64]={0};SHA1(p,len,h);
 memcpy(buf,h+4,8);memcpy(buf+8,h+4,8);memcpy(buf+16,h+12,4);
 buf[20]=h[16];memcpy(buf+21,h+1,3);memcpy(buf+24,buf+16,8);SHA1(buf,sizeof buf,h);memcpy(out,h,16);
}
static int make_head(const char *stage,const VpkInfo *v){
 unsigned char bin[sizeof tpl_head_bin];memcpy(bin,tpl_head_bin,sizeof bin);
 char content[48]={0};snprintf(content,sizeof content,"EP9000-%s_00-0000000000000000",v->id);
 memset(bin+0x30,0,48);memcpy(bin+0x30,content,strlen(content));
 uint32_t a=be32(bin+0xd0),off=be32(bin+8),len=be32(bin+0x10),out=be32(bin+0xd4),b=be32(bin+0xe8);
 if(a>sizeof bin-16||off>sizeof bin||len<64||len-64>sizeof bin-off||out>sizeof bin-16||b>sizeof bin-16)return 0;
 package_hash(bin,a,bin+a);package_hash(bin+off,len-64,bin+out);package_hash(bin,b,bin+b);
 char path[512];snprintf(path,sizeof path,"%s/sce_sys/package",stage);
 SceIoStat st;if(sceIoMkdir(path,0777)<0&&(sceIoGetstat(path,&st)<0||!SCE_S_ISDIR(st.st_mode)))return 0;
 snprintf(path,sizeof path,"%s/sce_sys/package/head.bin",stage);
 /* Replace only in our privately extracted staging folder. */
 SceUID fd=sceIoOpen(path,SCE_O_WRONLY|SCE_O_CREAT|SCE_O_TRUNC,0666);if(fd<0)return 0;
 int wrote=sceIoWrite(fd,bin,sizeof bin);int closed=sceIoClose(fd);return wrote==sizeof bin&&closed>=0;
}
static void clean_stage(const char *path,unsigned depth){
 if(depth>64)return;
 SceIoStat st;if(sceIoGetstat(path,&st)<0)return;
 if(!SCE_S_ISDIR(st.st_mode)){sceIoRemove(path);return;}
 SceUID d=sceIoDopen(path);if(d<0)return;SceIoDirent ent;
 while(sceIoDread(d,&ent)>0){
  if(!strcmp(ent.d_name,".")||!strcmp(ent.d_name,"..")||strpbrk(ent.d_name,"/:\\"))continue;
  char child[900];if(snprintf(child,sizeof child,"%s/%s",path,ent.d_name)<(int)sizeof child)clean_stage(child,depth+1);
 }
 sceIoDclose(d);sceIoRmdir(path);
}
#endif
int vpk_install(const char *base,const char *name,const VpkInfo *expected,int delete_source,int(*stop)(void),void(*progress)(uint64_t),char *msg,size_t cap){
#ifndef __vita__
 (void)base;(void)name;(void)expected;(void)delete_source;(void)stop;(void)progress;
 snprintf(msg,cap,"Instalacion solo en Vita");return -1;
#else
 char source[900],stage[128];VpkInfo actual;
 if(strpbrk(name,"/:\\")||snprintf(source,sizeof source,"%s%s",base,name)>=(int)sizeof source||
    vpk_inspect(source,&actual,msg,cap)||strcmp(actual.id,expected->id)||strcmp(actual.version,expected->version)||
    strcmp(actual.title,expected->title)||actual.size!=expected->size){snprintf(msg,cap,"El VPK cambio o no es valido");return -1;}
 SceIoStat original={0};if(sceIoGetstat(source,&original)<0){snprintf(msg,cap,"No se pudo verificar el VPK");return -1;}
 int slot;
 for(slot=0;slot<100;slot++){snprintf(stage,sizeof stage,"ux0:data/VUDNative/vpk-stage-%d",slot);if(vud_archive_path_absent(stage))break;}
 if(slot==100){snprintf(msg,cap,"No hay espacio de trabajo libre");return -1;}
 if(unpack_archive_ex(base,name,NULL,stage,stop,progress,msg,cap))return -1;
 if(stop()){clean_stage(stage,0);snprintf(msg,cap,"Instalacion cancelada; VPK conservado");return -1;}
 /* Revalidate the metadata actually extracted before invoking the promoter. */
 char sfo[512];snprintf(sfo,sizeof sfo,"%s/sce_sys/param.sfo",stage);
 unsigned char buf[65536];SceUID fd=sceIoOpen(sfo,SCE_O_RDONLY,0);int n=-1;
 if(fd>=0){n=sceIoRead(fd,buf,sizeof buf);sceIoClose(fd);}
 VpkInfo extracted={0};
 if(n<=0||!sfo_parse(buf,(size_t)n,&extracted)||strcmp(extracted.id,actual.id)||strcmp(extracted.version,actual.version)||strcmp(extracted.title,actual.title)||!make_head(stage,&actual)){
  clean_stage(stage,0);snprintf(msg,cap,"Paquete no valido; VPK conservado");return -1;
 }
 int rc=sceSysmoduleLoadModuleInternal(SCE_SYSMODULE_INTERNAL_PROMOTER_UTIL);
 if(rc<0){clean_stage(stage,0);snprintf(msg,cap,"No se pudo cargar instalador: 0x%08x",(unsigned)rc);return -1;}
 rc=scePromoterUtilityInit();
 if(rc>=0){
  rc=scePromoterUtilityPromotePkgWithRif(stage,1);
  if(rc>=0){
   int state=1;
   do{sceKernelDelayThread(100000);rc=scePromoterUtilityGetState(&state);}while(rc>=0&&state!=0);
   if(rc>=0){int result=-1;rc=scePromoterUtilityGetResult(&result);if(rc>=0)rc=result;}
  }
  scePromoterUtilityExit();
 }
 sceSysmoduleUnloadModuleInternal(SCE_SYSMODULE_INTERNAL_PROMOTER_UTIL);
 if(rc<0){snprintf(msg,cap,"Instalacion fallo: 0x%08x; VPK y staging conservados",(unsigned)rc);return -1;}
 clean_stage(stage,0);
 SceIoStat after={0};
 if(delete_source&&sceIoGetstat(source,&after)>=0&&SCE_S_ISREG(after.st_mode)&&after.st_size==original.st_size&&!memcmp(&after.st_mtime,&original.st_mtime,sizeof after.st_mtime)&&sceIoRemove(source)>=0)snprintf(msg,cap,"Instalado %s; VPK eliminado",actual.id);
 else snprintf(msg,cap,"Instalado %s; VPK conservado",actual.id);
 return 0;
#endif
}
