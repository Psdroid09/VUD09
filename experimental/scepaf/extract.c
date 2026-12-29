// SPDX-License-Identifier: GPL-3.0-only
/* Streaming archive reader. Never write outside a new extraction directory,
 * never follow archive links, never overwrite the archive or its outputs. */
#define _FILE_OFFSET_BITS 64
#define _POSIX_C_SOURCE 200809L
#include <archive.h>
#include <archive_entry.h>
#include <stdio.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>
#ifndef __vita__
#include <unistd.h>
#include <dirent.h>
#include <errno.h>
#endif
#ifdef __vita__
#include <psp2/appmgr.h>
#include <psp2/io/fcntl.h>
#include <psp2/io/stat.h>
#include <psp2/io/dirent.h>
#endif
#define OUT_LIMIT UINT64_MAX
#define ENTRY_LIMIT 10000
#define PATH_LIMIT 900
#define IO_CHUNK (128u*1024u)
static int clean_path(const char *s){
 if(!s||!*s||s[0]=='.'||s[0]=='/'||strlen(s)>700||strpbrk(s,"\\:*?\"<>|"))return 0;
 const char *start=s;
 for(const char *p=s;;p++){
  if(*p&&(unsigned char)*p<32)return 0;
  if(*p=='/'||!*p){
   size_t n=(size_t)(p-start);
   if(!n){if(!*p&&p>s&&p[-1]=='/')return 1;return 0;}
   if(n>180||start[0]=='.'||start[0]==' '||p[-1]==' '||p[-1]=='.')return 0;
   if(!*p)return 1;
   start=p+1;
  }
 }
}
#ifdef __vita__
typedef struct {SceUID fd;unsigned char buffer[IO_CHUNK];} VitaArchive;
static la_ssize_t vita_read(struct archive *a,void *data,const void **out){
 VitaArchive *v=data;int n=sceIoRead(v->fd,v->buffer,sizeof v->buffer);if(n<0){archive_set_error(a,n,"Error de lectura Vita");return -1;}*out=v->buffer;return n;
}
static la_int64_t vita_seek(struct archive *a,void *data,la_int64_t offset,int whence){
 VitaArchive *v=data;SceOff p=sceIoLseek(v->fd,offset,whence);if(p<0){archive_set_error(a,(int)p,"Error de posicion Vita");return ARCHIVE_FATAL;}return p;
}
static int vita_close(struct archive *a,void *data){(void)a;VitaArchive *v=data;if(v->fd>=0)sceIoClose(v->fd);free(v);return ARCHIVE_OK;}
static int vita_open(struct archive *a,const char *path){
 VitaArchive *v=calloc(1,sizeof *v);if(!v)return ARCHIVE_FATAL;
 v->fd=sceIoOpen(path,SCE_O_RDONLY,0);if(v->fd<0){archive_set_error(a,v->fd,"No se encontro el archivo en la ruta");free(v);return ARCHIVE_FATAL;}
 archive_read_set_seek_callback(a,vita_seek);
 return archive_read_open2(a,v,NULL,vita_read,NULL,vita_close);
}
#endif
static void archive_message(struct archive *a,char *msg,size_t len,const char *prefix){
 const char *why=archive_error_string(a);snprintf(msg,len,"%s%s%.150s",prefix,why?": ":"",why?why:"");
}
static int directory(const char *path){
#ifdef __vita__
 SceIoStat st;
 return sceIoMkdir(path,0777)>=0||(sceIoGetstat(path,&st)>=0&&SCE_S_ISDIR(st.st_mode));
#else
 struct stat st;
 if(!mkdir(path,0777))return 1;
 return !lstat(path,&st)&&S_ISDIR(st.st_mode);
#endif
}
static int exists(const char *path){
#ifdef __vita__
 SceIoStat st;int rc=sceIoGetstat(path,&st);
 if((uint32_t)rc==0x80010002u)return 0;
 if((uint32_t)rc!=0x80010016u)return 1;
 /* Some SD2Vita drivers report EINVAL for missing paths. Prove absence
  * by enumerating the parent, rather than overwriting uncertain paths. */
 char parent[PATH_LIMIT];const char *slash=strrchr(path,'/');
 if(!slash||!slash[1]||(size_t)(slash-path)>=sizeof parent)return 1;
 memcpy(parent,path,(size_t)(slash-path));parent[slash-path]=0;
 SceUID fd=sceIoDopen(parent);if(fd<0)return 1;
 SceIoDirent entry;int got;do{memset(&entry,0,sizeof entry);got=sceIoDread(fd,&entry);}while(got>0&&strcasecmp(entry.d_name,slash+1));
 sceIoDclose(fd);return got!=0;
#else
 struct stat st;
 return !lstat(path,&st);
#endif
}
#ifdef __vita__
// Some SD2Vita drivers reject O_EXCL even when the entry is new. Only
// retry in the fresh extraction stage after independently proving absence.
// Match VitaShell flags only after a second absence check within our
// newly created staging directory; never intentionally open existing files.
static SceUID create_extracted_file(const char *path,int *first_error){
 SceUID fd=sceIoOpen(path,SCE_O_WRONLY|SCE_O_CREAT|SCE_O_EXCL,0777);
 *first_error=fd<0?fd:0;
 if(fd<0&&!exists(path)){
  fd=sceIoOpen(path,SCE_O_WRONLY|SCE_O_CREAT,0777);
  if(fd<0&&!exists(path))fd=sceIoOpen(path,SCE_O_WRONLY|SCE_O_CREAT|SCE_O_TRUNC,0777);
  if(fd>=0){
   SceIoStat st;
   int check=sceIoGetstat(path,&st);
   if(check<0||!SCE_S_ISREG(st.st_mode)||st.st_size!=0){
    sceIoClose(fd);return check<0?check:-1;
   }
  }
 }
 return fd;
}
#endif

/* Vita storage can reject paths with >10 device-relative components.
 * Partition at six relative levels. Each detached branch lives in a fresh
 * shallow directory on the same volume; assemble children before parents.
 * The same routing is exercised on host builds, without Vitadev dependencies. */
#define BRANCH_STEP 6
#define DEVICE_DEPTH_MAX 10
typedef struct {char *key; int parent; size_t prefix_len;} Branch;
typedef struct {
 Branch *items; unsigned count,cap; int started;
 char root[PATH_LIMIT];
} Branches;
static unsigned path_depth(const char *path){
 const char *colon=strchr(path,':');if(colon)path=colon+1;
 unsigned n=0;int component=0;
 for(;*path;path++){if(*path=='/')component=0;else if(!component){n++;component=1;}}
 return n;
}
static int exclusive_dir(const char *path){
#ifdef __vita__
 return sceIoMkdir(path,0777)>=0;
#else
 return mkdir(path,0777)==0;
#endif
}
static int move_dir(const char *from,const char *to){
 if(exists(to))return 0;
#ifdef __vita__
 int rc=sceIoRename(from,to);
 if(rc<0){
  char detail[2*PATH_LIMIT+100];int n=snprintf(detail,sizeof detail,"Mover rama: 0x%08x | %s => %s\n",(unsigned)rc,from,to);
  SceUID log=sceIoOpen("ux0:data/VUDNative/extract.log",SCE_O_WRONLY|SCE_O_CREAT|SCE_O_APPEND,0777);
  if(log>=0){if(n>0)sceIoWrite(log,detail,(SceSize)(n<(int)sizeof detail?n:(int)sizeof detail-1));sceIoClose(log);}
 }
 return rc>=0;
#else
 return rename(from,to)==0;
#endif
}
static int branch_path(const Branches *b,int idx,char *path,size_t cap){
 int n=snprintf(path,cap,"%s/b%04u",b->root,(unsigned)idx);
 return n>=0&&(size_t)n<cap;
}
static int get_branch(Branches *b,const char *name,size_t n,int parent){
 for(unsigned i=0;i<b->count;i++)
  if(strlen(b->items[i].key)==n&&!strncasecmp(b->items[i].key,name,n))return (int)i;
 if(b->count>=ENTRY_LIMIT)return -1;
 if(!b->started){if(!exclusive_dir(b->root))return -1;b->started=1;}
 if(b->count==b->cap){
  unsigned cap=b->cap?b->cap*2:16;
  Branch *next=realloc(b->items,cap*sizeof *next);if(!next)return -1;
  b->items=next;b->cap=cap;
 }
 char *key=malloc(n+1);if(!key)return -1;memcpy(key,name,n);key[n]=0;
 char path[PATH_LIMIT];int idx=(int)b->count;
 if(!branch_path(b,idx,path,sizeof path)||!exclusive_dir(path)){free(key);return -1;}
 b->items[b->count++]=(Branch){key,parent,parent<0?0:strlen(b->items[parent].key)+1};
 return idx;
}
static int route_entry(Branches *b,const char *folder,const char *name,int isdir,
                       char *stage,size_t cap,const char **tail){
 unsigned dirs=0;int parent=-1;*tail=name;
 for(const char *q=name;;q++){
  if(*q!='/'&&*q)continue;
  if(*q||isdir)dirs++;
  if(dirs&&dirs%BRANCH_STEP==0&&(*q||isdir)){
   parent=get_branch(b,name,(size_t)(q-name),parent);if(parent<0)return 0;
   *tail=*q?q+1:q;
  }
  if(!*q)break;
 }
 if(parent<0){if(strlen(folder)>=cap)return 0;strcpy(stage,folder);return 1;}
 return branch_path(b,parent,stage,cap);
}
static int ensure_parent(char *path,const char *stage){
 size_t n=strlen(stage);
 if(strlen(path)<=n)return 1;
 for(char *q=path+n+1;*q;q++)if(*q=='/'){
  *q=0;int ok=directory(path);*q='/';if(!ok)return 0;
 }
 return 1;
}
static int merge_branches(Branches *b,const char *folder,int (*stop)(void)){
 for(unsigned remaining=b->count;remaining>0;remaining--){
  if(stop())return 0;
  unsigned i=remaining-1;Branch *k=&b->items[i];char parent[PATH_LIMIT],from[PATH_LIMIT],to[PATH_LIMIT];
  if(k->parent<0)strcpy(parent,folder);
  else if(!branch_path(b,k->parent,parent,sizeof parent))return 0;
  if(!branch_path(b,(int)i,from,sizeof from))return 0;
  int n=snprintf(to,sizeof to,"%s/%s",parent,k->key+k->prefix_len);
  if(n<0||(size_t)n>=sizeof to||!ensure_parent(to,parent)||!move_dir(from,to))return 0;
 }
 if(b->started){
#ifdef __vita__
  sceIoRmdir(b->root);
#else
  rmdir(b->root);
#endif
 }
 return 1;
}
static void free_branches(Branches *b){
 for(unsigned i=0;i<b->count;i++)free(b->items[i].key);
 free(b->items);
}
/* Direct extraction is published only after checking all collisions.
 * Rename whole new subtrees to retain the shallow Vita staging workaround. */
typedef struct {char *from,*to;int done;} PublishMove;
typedef struct {PublishMove *moves;size_t count,cap;} PublishPlan;
static int is_directory(const char *p){
#ifdef __vita__
 SceIoStat st;return sceIoGetstat(p,&st)>=0&&SCE_S_ISDIR(st.st_mode);
#else
 struct stat st;return !lstat(p,&st)&&S_ISDIR(st.st_mode);
#endif
}
static void empty_dir(const char *p){
#ifdef __vita__
 sceIoRmdir(p);
#else
 rmdir(p);
#endif
}
static int publish_add(PublishPlan *plan,const char *from,const char *to){
 if(plan->count>=ENTRY_LIMIT*2u)return 0;
 if(plan->count==plan->cap){
  size_t cap=plan->cap?plan->cap*2:16;
  PublishMove *next=realloc(plan->moves,cap*sizeof *next);if(!next)return 0;
  plan->moves=next;plan->cap=cap;
 }
 PublishMove m={strdup(from),to?strdup(to):NULL,0};
 if(!m.from||(to&&!m.to)){free(m.from);free(m.to);return 0;}
 plan->moves[plan->count++]=m;return 1;
}
static int plan_publish(PublishPlan *plan,const char *from,const char *to,int (*stop)(void),char *msg,size_t len){
#ifdef __vita__
 SceUID fd=sceIoDopen(from);if(fd<0)return 0;SceIoDirent e;
#else
 DIR *fd=opendir(from);if(!fd)return 0;struct dirent *e;
#endif
 int ok=1;
 for(;;){
#ifdef __vita__
  memset(&e,0,sizeof e);int got=sceIoDread(fd,&e);if(got<=0){if(got<0)ok=0;break;}const char *name=e.d_name;
#else
  errno=0;e=readdir(fd);if(!e){if(errno)ok=0;break;}const char *name=e->d_name;
#endif
  if(!strcmp(name,".")||!strcmp(name,".."))continue;
  char a[PATH_LIMIT],b[PATH_LIMIT];
  int n=snprintf(a,sizeof a,"%s/%s",from,name);
  int m=snprintf(b,sizeof b,"%s%s%s",to,to[strlen(to)-1]=='/'?"":"/",name);
  if(stop()||n<0||m<0||n>=(int)sizeof a||m>=(int)sizeof b){ok=0;break;}
#ifdef __vita__
  if(path_depth(a)>DEVICE_DEPTH_MAX||path_depth(b)>DEVICE_DEPTH_MAX){snprintf(msg,len,"Destino muy profundo; elige una carpeta mas cercana a ux0");ok=0;break;}
#endif
  if(!strcasecmp(b,from)){snprintf(msg,len,"Conflicto con carpeta temporal; original conservado");ok=0;break;}
  if(!exists(b)){if(!publish_add(plan,a,b)){ok=0;break;}}
  else if(is_directory(a)&&is_directory(b)){if(!plan_publish(plan,a,b,stop,msg,len)){ok=0;break;}}
  else {snprintf(msg,len,"Conflicto: %.150s; no se sobrescribio nada",b);ok=0;break;}
 }
#ifdef __vita__
 sceIoDclose(fd);
#else
 closedir(fd);
#endif
 return ok&&publish_add(plan,from,NULL);
}
static int publish_direct(const char *from,const char *to,int (*stop)(void),char *msg,size_t len){
 PublishPlan plan={0};
 int ok=plan_publish(&plan,from,to,stop,msg,len);
 if(ok){
  for(size_t i=0;i<plan.count;i++){
   PublishMove *m=&plan.moves[i];if(!m->to)continue;
   if(stop()||!move_dir(m->from,m->to)){ok=0;break;}m->done=1;
  }
  if(!ok){int restored=1;for(size_t i=plan.count;i>0;i--){PublishMove *m=&plan.moves[i-1];if(m->done&&!move_dir(m->to,m->from))restored=0;}
   snprintf(msg,len,"%s",restored?"Publicacion interrumpida; cambios revertidos":"Publicacion parcial; revisa el destino y el temporal");
  }else for(size_t i=0;i<plan.count;i++)if(!plan.moves[i].to)empty_dir(plan.moves[i].from);
 }
 for(size_t i=0;i<plan.count;i++){free(plan.moves[i].from);free(plan.moves[i].to);}free(plan.moves);
 return ok;
}
int unpack_archive_publish(const char *base,const char *file,const char *password,const char *dest,int direct,int (*stop)(void),
                   void (*progress)(uint64_t),char *msg,size_t len,char *output,size_t output_cap){
 if(output&&output_cap)output[0]=0;
 if(msg&&len)msg[0]=0;
 char input[PATH_LIMIT],folder[PATH_LIMIT],final[PATH_LIMIT],path[PATH_LIMIT];
 if(!clean_path(file)||strchr(file,'/')||strlen(base)+strlen(file)+24>=sizeof folder){
  snprintf(msg,len,"Ruta de archivo no valida");return -1;
 }
 snprintf(input,sizeof input,"%s%s",base,file);
 if(dest){if(strlen(dest)+24>=sizeof final){snprintf(msg,len,"Destino demasiado largo");return -1;}strcpy(final,dest);}
 else snprintf(final,sizeof final,"%s%s.extraido",base,file);
 if(!exists(input)){snprintf(msg,len,"No se encuentra el archivo original");return -1;}
 if(direct){
  size_t n=strlen(final);while(n>1&&final[n-1]=='/'&&final[n-2]!=':')final[--n]=0;
  if(!dest||!is_directory(final)){snprintf(msg,len,"El destino debe ser una carpeta existente");return -1;}
 }else if(exists(final)){snprintf(msg,len,"El archivo ya tiene carpeta extraida; no se sobrescribe");return -1;}
#ifdef __vita__
 if(path_depth(final)>DEVICE_DEPTH_MAX){snprintf(msg,len,"Destino demasiado profundo");return -1;}
#endif
 /* Stage extraction separately until the entire archive has passed. A fresh
  * staging name allows a later retry without touching an interrupted result. */
 int slot=0;
 const char *slash=strrchr(final,'/');
 int parent_len=slash?(int)(slash-final+1):0;
 const char *stage_parent=final;
#ifdef __vita__
 /* On ux0, one root component instead of download/<stage>. */
 if(!strncmp(final,"ux0:",4)){stage_parent="ux0:/";parent_len=5;}
#endif
 Branches branches={0};
 for(;slot<100;slot++){
  int n=snprintf(folder,sizeof folder,"%.*sVUDX%02d.part",parent_len,stage_parent,slot);
  int bn=snprintf(branches.root,sizeof branches.root,"%.*sVUDX%02d.tree",parent_len,stage_parent,slot);
  if(n<0||(size_t)n>=sizeof folder||bn<0||(size_t)bn>=sizeof branches.root){snprintf(msg,len,"Ruta temporal demasiado larga");return -1;}
  if(!exists(folder)&&!exists(branches.root))break;
 }
 if(slot==100){snprintf(msg,len,"Demasiadas extracciones parciales; revisa los archivos");return -1;}
 struct archive *a=archive_read_new();int rc=-1,started=0;
 unsigned char *buffer=NULL;uint64_t total=0,budget=OUT_LIMIT;unsigned entries=0,max_depth=0;
 char last_parent[PATH_LIMIT]={0};
 if(!a){snprintf(msg,len,"Sin memoria para extractor");return -1;}
 archive_read_support_filter_none(a);
 archive_read_support_filter_gzip(a);
 archive_read_support_filter_bzip2(a);
 archive_read_support_filter_xz(a);
 archive_read_support_format_tar(a);
 if(password&&*password&&archive_read_add_passphrase(a,password)!=ARCHIVE_OK){archive_message(a,msg,len,"No se pudo preparar contrasena");goto end;}
 archive_read_support_format_zip(a);
 archive_read_support_format_7zip(a);
 archive_read_support_format_rar(a);
 archive_read_support_format_rar5(a);
 #ifdef __vita__
 if(vita_open(a,input)!=ARCHIVE_OK){
#else
 if(archive_read_open_filename(a,input,IO_CHUNK)!=ARCHIVE_OK){
#endif
  archive_message(a,msg,len,"No se pudo abrir el comprimido");goto end;
 }
 buffer=malloc(IO_CHUNK);if(!buffer){snprintf(msg,len,"Sin memoria para extraer");goto end;}
#ifdef __vita__
 uint64_t capacity=0,available=0,last_space_check=0;
 if(sceAppMgrGetDevInfo("ux0:",&capacity,&available)<0){snprintf(msg,len,"No se pudo verificar espacio libre");goto end;}
 budget=available>4*1024*1024?available-4*1024*1024:0;
#endif
 struct archive_entry *entry;
 for(;;){
  if(stop()){snprintf(msg,len,"Extraccion cancelada; original conservado");goto end;}
  int result=archive_read_next_header(a,&entry);
  if(result==ARCHIVE_EOF)break;
  if(result!=ARCHIVE_OK){archive_message(a,msg,len,"Archivo danado, cifrado o formato no admitido");goto end;}
  const char *raw=archive_entry_pathname_utf8(entry);
  if(!raw)raw=archive_entry_pathname(entry);
  char normalized[701];
  if(!raw||strlen(raw)>=sizeof normalized){snprintf(msg,len,"Nombre ilegible o demasiado largo");goto end;}
  strcpy(normalized,raw);
  for(char *p=normalized;*p;p++)if(*p=='\\')*p='/';
  const char *name=normalized;
  while(name[0]=='.'&&name[1]=='/')name+=2;
  if(!*name&&archive_entry_filetype(entry)==AE_IFDIR&&!archive_entry_symlink(entry)&&!archive_entry_hardlink(entry))continue;
  mode_t type=archive_entry_filetype(entry);
  if(++entries>ENTRY_LIMIT||!clean_path(name)||(type!=AE_IFREG&&type!=AE_IFDIR)||
     archive_entry_symlink(entry)||archive_entry_hardlink(entry)||(archive_entry_is_encrypted(entry)>0&&(!password||!*password))){
   snprintf(msg,len,"Ruta, enlace o cifrado no admitido; usa extraer con contrasena si corresponde");goto end;
  }
  int64_t size=archive_entry_size(entry);
  if(type==AE_IFREG&&(size<0||!archive_entry_size_is_set(entry)||(uint64_t)size>budget-total)){
   snprintf(msg,len,"Espacio insuficiente o tamano excesivo");goto end;
  }
  /* Strip a directory's terminal slash so it counts as one component. */
  if(type==AE_IFDIR){size_t nn=strlen(normalized);while(nn&&normalized[nn-1]=='/')normalized[--nn]=0;}
  unsigned dep=path_depth(name);if(dep>max_depth)max_depth=dep;
  if(!started){
   #ifdef __vita__
   if(sceIoMkdir(folder,0777)<0)
#else
   if(mkdir(folder,0777))
#endif
   {snprintf(msg,len,"Carpeta de extraccion ya existe o sin espacio");goto end;}
   started=1;
  }
  char stage[PATH_LIMIT];const char *tail;
  if(!route_entry(&branches,folder,name,type==AE_IFDIR,stage,sizeof stage,&tail)){
   snprintf(msg,len,"No se pudo preparar rama profunda");goto end;
  }
  int n=snprintf(path,sizeof path,"%s%s%s",stage,*tail?"/":"",tail);
  if(n<0||(size_t)n>=sizeof path){snprintf(msg,len,"Ruta demasiado larga");goto end;}
#ifdef __vita__
  if(!strncmp(path,"ux0:",4)&&path_depth(path)>DEVICE_DEPTH_MAX){snprintf(msg,len,"Ruta temporal supera limite Vita");goto end;}
#endif
  /* A directory at an exact split point already exists in its own stage. */
  if(!*tail&&type==AE_IFDIR)continue;
  /* Archive entries commonly share a directory. Reuse the last verified
   * parent rather than issuing mkdir/stat for every component and file. */
  char *last_slash=strrchr(path,'/');
  if(last_slash){
   char saved=*last_slash;*last_slash=0;
   int same=!strcmp(last_parent,path);*last_slash=saved;
   if(!same){
    for(char *p=path+strlen(stage)+1;*p;p++)if(*p=='/'){
     *p=0;if(!directory(path)){snprintf(msg,len,"No se pudo crear subcarpeta");goto end;}*p='/';
    }
    size_t pn=(size_t)(last_slash-path);memcpy(last_parent,path,pn);last_parent[pn]=0;
   }
  }
  if(type==AE_IFDIR){
   if(!directory(path)){snprintf(msg,len,"No se pudo crear directorio");goto end;}
   continue;
  }
  if(exists(path)){snprintf(msg,len,"Archivo duplicado; no se sobrescribe");goto end;}
#ifdef __vita__
  if(total-last_space_check>=64u*1024u*1024u||(uint64_t)size>available-(total-last_space_check<available?total-last_space_check:available)){
   if(sceAppMgrGetDevInfo("ux0:",&capacity,&available)<0||(uint64_t)size>available){snprintf(msg,len,"Espacio insuficiente");goto end;}
   last_space_check=total;
  }
  int first_error=0;SceUID out=create_extracted_file(path,&first_error);
  if(out<0){
   char detail[PATH_LIMIT+100];int dn=snprintf(detail,sizeof detail,"Crear archivo: 0x%08x / 0x%08x | longitud %u | %s\n",(unsigned)first_error,(unsigned)out,(unsigned)strlen(path),path);
   SceUID log=sceIoOpen("ux0:data/VUDNative/extract.log",SCE_O_WRONLY|SCE_O_CREAT|SCE_O_APPEND,0777);
   if(log>=0){if(dn>0)sceIoWrite(log,detail,(SceSize)(dn<(int)sizeof detail?dn:(int)sizeof detail-1));sceIoClose(log);}
   snprintf(msg,len,"Crear archivo: 0x%08x / 0x%08x | ruta %u bytes | %.120s",(unsigned)first_error,(unsigned)out,(unsigned)strlen(path),name);goto end;
  }
#else
  FILE *out=fopen(path,"wbx");if(!out){snprintf(msg,len,"No se pudo crear archivo");goto end;}
#endif
  int ok=1;uint64_t written=0;msg[0]=0;
  for(;;){
   if(stop()){ok=0;break;}
   la_ssize_t got=archive_read_data(a,buffer,IO_CHUNK);
   if(got<0||(uint64_t)got>(uint64_t)size-written){ok=0;break;}
   if(!got)break;
   #ifdef __vita__
   size_t pos=0;
   while(pos<(size_t)got){int nwrite=sceIoWrite(out,buffer+pos,(SceSize)((size_t)got-pos));
    if(nwrite<=0||(size_t)nwrite>(size_t)got-pos){snprintf(msg,len,"Escritura: 0x%08x | %.140s",(unsigned)nwrite,name);ok=0;break;}pos+=(size_t)nwrite;}
   if(!ok)break;
#else
   if(fwrite(buffer,1,(size_t)got,out)!=(size_t)got){ok=0;break;}
#endif
   written+=(uint64_t)got;total+=(uint64_t)got;if(progress)progress(total);
  }
#ifdef __vita__
  int closed=sceIoClose(out);
#else
  int closed=fclose(out);
#endif
  if(closed||!ok||written!=(uint64_t)size){
#ifdef __vita__
   sceIoRemove(path);
#else
   remove(path);
#endif
   if(!*msg)archive_message(a,msg,len,"Extraccion interrumpida; original conservado");
   goto end;
  }
 }
 if(!started){snprintf(msg,len,"Archivo comprimido vacio");goto end;}
 if(stop()){snprintf(msg,len,"Extraccion cancelada; original conservado");goto end;}
#ifdef __vita__
 if(!dest&&!strncmp(final,"ux0:",4)&&path_depth(final)+max_depth>DEVICE_DEPTH_MAX){
  int n=snprintf(final,sizeof final,"ux0:/%s.extraido",file);
  if(n<0||(size_t)n>=sizeof final){snprintf(msg,len,"Destino raiz demasiado largo");goto end;}
 }
#endif
 if(output&&output_cap&&strlen(final)>=output_cap){snprintf(msg,len,"Destino no cabe en registro");goto end;}
 if(!merge_branches(&branches,folder,stop)){snprintf(msg,len,"No se pudo unir rama profunda; original conservado");goto end;}
 if(stop()){snprintf(msg,len,"Extraccion cancelada; original conservado");goto end;}
 if(direct?!publish_direct(folder,final,stop,msg,len):!move_dir(folder,final))
 {if(!*msg)snprintf(msg,len,"No se pudo finalizar la carpeta; original conservado");goto end;}
 rc=0;if(output&&output_cap)strcpy(output,final);snprintf(msg,len,"Extraidos %u elementos en %.150s",entries,final);
end:
 free(buffer);archive_read_free(a);free_branches(&branches);
 if(rc&&started){size_t used=strlen(msg);if(used<len)snprintf(msg+used,len-used,". Parcial %.65s conservado",folder);}
 return rc;
}

int unpack_archive_result(const char *base,const char *file,const char *password,const char *dest,int (*stop)(void),void (*progress)(uint64_t),char *msg,size_t len,char *output,size_t output_cap){
 return unpack_archive_publish(base,file,password,dest,0,stop,progress,msg,len,output,output_cap);
}
int unpack_archive_ex(const char *base,const char *file,const char *password,const char *dest,int (*stop)(void),void (*progress)(uint64_t),char *msg,size_t len){
 return unpack_archive_result(base,file,password,dest,stop,progress,msg,len,NULL,0);
}
int unpack_archive(const char *base,const char *file,int (*stop)(void),void (*progress)(uint64_t),char *msg,size_t len){
 return unpack_archive_ex(base,file,NULL,NULL,stop,progress,msg,len);
}
int vud_archive_path_absent(const char *path){return !exists(path);}
int vud_archive_open(struct archive *a,const char *path){
#ifdef __vita__
 return vita_open(a,path);
#else
 return archive_read_open_filename(a,path,64*1024);
#endif
}
