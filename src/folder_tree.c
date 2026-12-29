#define _FILE_OFFSET_BITS 64
#define _POSIX_C_SOURCE 200809L
#include "folder_tree.h"
#include <strings.h>
#include <errno.h>
#ifdef __vita__
#include <psp2/io/stat.h>
#include <psp2/io/fcntl.h>
#include <psp2/io/dirent.h>
#else
#include <sys/stat.h>
#include <unistd.h>
#include <dirent.h>
#endif
#define TREE_DEPTH 12
#define TREE_PATH 900
#define TREE_ITEMS 5000
typedef struct {
 const char *ca;dl_progress progress;tree_status notify;tree_plan_status summary;
 const char *temporaries;
 uint64_t planned,needed,finished;unsigned planned_files,scan_entries;int known,resume;unsigned files,existing,folders,entries;
 char *error;size_t cap;
} Tree;
static int fail(Tree *t,const char *msg){snprintf(t->error,t->cap,"%s",msg);return -1;}
/* Existing directories are allowed for retry; existing regular files are never
 * overwritten. Do not follow local symbolic links on hosts supporting them. */
static int path_info(const char *p,uint64_t *size){
#ifdef __vita__
 SceIoStat s;int rc=sceIoGetstat(p,&s);
 if(rc<0){
  if((uint32_t)rc==0x80010002u)return 0;
  /* Some mounts return a different error on long missing paths. Confirm
   * absence from a complete directory listing before allowing creation. */
  const char *slash=strrchr(p,'/');char parent[TREE_PATH];
  if(!slash||slash-p>=TREE_PATH||!slash[1])return -1;
  memcpy(parent,p,slash-p);parent[slash-p]=0;
  SceUID fd=sceIoDopen(parent);if(fd<0)return -1;
  SceIoDirent item;int got;
  for(;;){
   memset(&item,0,sizeof item);got=sceIoDread(fd,&item);
   if(got<=0||!strcasecmp(item.d_name,slash+1))break;
  }
  sceIoDclose(fd);
  if(got<=0)return got<0?-1:0;
  s=item.d_stat;
 }
 if(SCE_S_ISDIR(s.st_mode))return 1;
 if(!SCE_S_ISREG(s.st_mode))return -1;
#else
 struct stat s;if(lstat(p,&s)<0)return errno==ENOENT?0:-1;
 if(S_ISDIR(s.st_mode))return 1;
 if(!S_ISREG(s.st_mode))return -1;
#endif
 *size=(uint64_t)s.st_size;return 2;
}
static int ensure_dir(const char *p){
 uint64_t n=0;int kind=path_info(p,&n);
 if(kind==1)return 1;
 if(kind!=0)return 0;
#ifdef __vita__
 return sceIoMkdir(p,0777)>=0;
#else
 return mkdir(p,0700)==0;
#endif
}
static int remove_file_if_present(const char *p){
 uint64_t size=0;int kind=path_info(p,&size);
 if(!kind)return 1;
 if(kind!=2)return 0;
#ifdef __vita__
 return sceIoRemove(p)>=0;
#else
 return unlink(p)==0;
#endif
}
/* A private staging directory contains only files from the active operation.
 * Never recursively delete a final destination or a directory without our marker. */
#define STAGE_NAME ".vud-stage"
#define STAGE_MARK ".vud-owner"
static int make_dir(const char *p){
#ifdef __vita__
 return sceIoMkdir(p,0777)>=0;
#else
 return mkdir(p,0700)==0;
#endif
}
static int remove_dir(const char *p){
#ifdef __vita__
 return sceIoRmdir(p)>=0;
#else
 return rmdir(p)==0;
#endif
}
static int clear_dir(const char *dir,unsigned depth,unsigned *budget){
 if(depth>TREE_DEPTH+2)return 0;
 int ok=1;
#ifdef __vita__
 SceUID fd=sceIoDopen(dir);if(fd<0)return 0;
 SceIoDirent entry;int ret;
 while((ret=sceIoDread(fd,&entry))>0){
  const char *name=entry.d_name;
#else
 DIR *fd=opendir(dir);if(!fd)return 0;
 struct dirent *entry;
 while((entry=readdir(fd))!=NULL){
  const char *name=entry->d_name;
#endif
  if(!strcmp(name,".")||!strcmp(name,"..")||(!depth&&!strcmp(name,STAGE_MARK)))continue;
  if(!*budget||strpbrk(name,"/\\:")){ok=0;break;}(*budget)--;
  char path[TREE_PATH+16];int n=snprintf(path,sizeof path,"%s/%s",dir,name);
  if(n<0||(size_t)n>=sizeof path){ok=0;continue;}
  uint64_t size=0;int kind=path_info(path,&size);
  if(kind==1){if(!clear_dir(path,depth+1,budget)||!remove_dir(path))ok=0;}
  else if(kind==2){if(!remove_file_if_present(path))ok=0;}
  else ok=0;
 }
#ifdef __vita__
 if(ret<0)ok=0;
 sceIoDclose(fd);
#else
 closedir(fd);
#endif
 return ok;
}
int recover_tree(const char *base){
 char stage[TREE_PATH],marker[TREE_PATH+16],magic[32];
 int n=snprintf(stage,sizeof stage,"%s%s",base,STAGE_NAME);
 if(n<0||(size_t)n>=sizeof stage)return -1;
 uint64_t size=0;int kind=path_info(stage,&size);
 if(!kind)return 0;
 if(kind!=1)return -1;
 snprintf(marker,sizeof marker,"%s/%s",stage,STAGE_MARK);
 if(path_info(marker,&size)!=2)return -1;
 FILE *fp=fopen(marker,"rb");if(!fp)return -1;
 int owned=fgets(magic,sizeof magic,fp)&&!strcmp(magic,"VUD-TREE-1\n");fclose(fp);
 if(!owned)return -1;
 unsigned budget=TREE_ITEMS*4+16;
 if(!clear_dir(stage,0,&budget))return -1;
 if(!remove_file_if_present(marker)||!remove_dir(stage))return -1;
 return 1;
}
static int begin_stage(const char *base,char *stage,size_t cap){
 int n=snprintf(stage,cap,"%s%s",base,STAGE_NAME);
 if(n<0||(size_t)n>=cap)return 0;
 if(recover_tree(base)<0||!make_dir(stage))return 0;
 char marker[TREE_PATH+16];snprintf(marker,sizeof marker,"%s/%s",stage,STAGE_MARK);
 FILE *fp=fopen(marker,"wb");
 if(!fp){remove_dir(stage);return 0;}
 int ok=fputs("VUD-TREE-1\n",fp)>=0;
 if(fclose(fp))ok=0;
 if(!ok){remove_file_if_present(marker);remove_dir(stage);}
 return ok;
}
/* A separate, persistent staging directory for each provider/root ID.
 * Ownership is checked before touching existing data. No cleanup on startup. */
static int commit_stage(const char *,const char *);
/* The short name is an index only. The full owner marker must match
 * before moving, using, or discarding any existing stage. */
static int locate_stage(const char *base,int length,const char *leaf,char *stage,char *compact,size_t cap){
 int n=snprintf(stage,cap,"%.*s.vud-resume-%s",length,base,leaf);
 if(n<0||(size_t)n>=cap)return 0;
 compact[0]=0;
 if(strlen(leaf)<=24)return 1;
 uint32_t key=2166136261u;
 for(const unsigned char *p=(const unsigned char*)leaf;*p;p++)key=(key^*p)*16777619u;
 n=snprintf(compact,cap,"%.*s.vud-%08x",length,base,(unsigned)key);
 if(n<0||(size_t)n>=cap)return 0;
 uint64_t size=0;int a=path_info(stage,&size),b=path_info(compact,&size);
 if(a<0||b<0||(a&&b))return 0;
 if(!a){strcpy(stage,compact);compact[0]=0;}
 return 1;
}
static int shorten_child(const char *stage,const char *from,const char *to,char *out,size_t cap){
 char old[TREE_PATH];uint64_t size=0;
 int m=snprintf(old,sizeof old,"%s/%s",stage,from);
 int n=snprintf(out,cap,"%s/%s",stage,to);
 if(m<0||(size_t)m>=sizeof old||n<0||(size_t)n>=cap)return 0;
 int a=path_info(old,&size),b=path_info(out,&size);
 if(a<0||b<0||a==2||b==2||(a&&b))return 0;
 return !a||commit_stage(old,out);
}
static int resume_stage(const char *root,char *stage,char *work,size_t cap){
 const char *leaf=strrchr(root,'/');if(!leaf)return 0;leaf++;
 char next[TREE_PATH];
 if(!locate_stage(root,(int)(leaf-root),leaf,stage,next,cap))return 0;
 int n=snprintf(work,cap,"%s/%s",stage,leaf);
 if(n<0||(size_t)n>=cap)return 0;
 char marker[TREE_PATH+16];snprintf(marker,sizeof marker,"%s/%s",stage,STAGE_MARK);
 uint64_t size=0;int kind=path_info(stage,&size);
 if(!kind){
  if(!make_dir(stage))return 0;
  FILE *f=fopen(marker,"wb");if(!f)return 0;
  int ok=fprintf(f,"VUD-TREE-2\n%s\n",leaf)>0;
  if(fclose(f)||!ok)return 0;
 }else if(kind!=1)return 0;
 if(path_info(marker,&size)!=2)return 0;
 FILE *f=fopen(marker,"rb");if(!f)return 0;
 char magic[32],saved[192];
 int ok=fgets(magic,sizeof magic,f)&&fgets(saved,sizeof saved,f);
 fclose(f);if(!ok)return 0;
 saved[strcspn(saved,"\r\n")]=0;
 if(strcmp(magic,"VUD-TREE-2\n")||strcmp(saved,leaf))return 0;
 if(*next){
  if(!commit_stage(stage,next))return 0;
  strcpy(stage,next);
 }
 if(strlen(leaf)>24){
  char journal[TREE_PATH];
  return shorten_child(stage,leaf,"p",work,cap)&&
         shorten_child(stage,".vud-records","r",journal,sizeof journal);
 }
#ifdef __vita__
 return shorten_child(stage,leaf,"p",work,cap);
#endif
 return 1;
}
static int commit_stage(const char *from,const char *to){
 uint64_t size=0;if(path_info(to,&size)!=0)return 0;
#ifdef __vita__
 return sceIoRename(from,to)>=0;
#else
 return rename(from,to)==0;
#endif
}
static int safe_leaf(const char *s){
 size_t n=strlen(s);
 if(!n||n>180||s[0]=='.'||s[0]==' '||s[n-1]=='.'||s[n-1]==' ')return 0;
 if(n>=5&&(!strcasecmp(s+n-5,".part")||!strcasecmp(s+n-5,".meta")))return 0;
 if(n>=7&&!strcasecmp(s+n-7,".vud-ok"))return 0;
 for(;*s;s++){unsigned char c=(unsigned char)*s;if(c<32||c==127||strchr("/\\:*?\"<>|",c))return 0;}
 return 1;
}
/* The completion journal is independent of the remote directory listing.
 * The listing size is an estimate; only the validated HTTP transfer and
 * the actual size on disk establish a completed file. */
typedef struct {const char *path,*id;} Receipt;
static int read_receipt(const char *path,const char *id,uint64_t *size,int *pending){
 uint64_t ignored=0;
 if(path_info(path,&ignored)!=2)return 0;
 FILE *f=fopen(path,"rb");if(!f)return 0;
 char saved[192],number[80],version[32],*end;
 int ok=fgets(saved,sizeof saved,f)&&fgets(number,sizeof number,f);
 if(ok){
  saved[strcspn(saved,"\r\n")]=0;number[strcspn(number,"\r\n")]=0;
  errno=0;unsigned long long n=strtoull(number,&end,10);
  ok=!strcmp(saved,id)&&isdigit((unsigned char)number[0])&&!*end&&errno!=ERANGE;
  if(ok)*size=(uint64_t)n;
 }
 *pending=ok&&fgets(version,sizeof version,f)&&!strcmp(version,"VUD-COMPLETE-1\n");
 fclose(f);return ok;
}
static int write_receipt(void *ctx,uint64_t size){
 Receipt *r=ctx;
 FILE *f=fopen(r->path,"wb");if(!f)return 0;
 int ok=fprintf(f,"%s\n%llu\nVUD-COMPLETE-1\n",r->id,(unsigned long long)size)>0;
 if(fflush(f))ok=0;
 if(fclose(f))ok=0;
 return ok;
}
/* Keep unverifiable files outside the payload, in this job's owned stage.
 * They are discarded only after the replacement folder is published or the
 * user explicitly discards the pending operation. Never move a directory. */
static int preserve_conflict(const char *path,const char *recovery){
 uint64_t size=0;int kind=path_info(path,&size);
 if(!kind)return 1;
 if(kind!=2||!ensure_dir(recovery))return 0;
 for(unsigned i=0;i<TREE_ITEMS*4;i++){
  char to[TREE_PATH+16];int n=snprintf(to,sizeof to,"%s/old-%u",recovery,i);
  if(n<0||(size_t)n>=sizeof to)return 0;
  int k=path_info(to,&size);if(k<0)return 0;
  if(!k)return commit_stage(path,to);
 }
 return 0;
}
static int clear_sidecars(const char *target,const char *recovery){
 char path[TREE_PATH+16];
 snprintf(path,sizeof path,"%s.part",target);
 if(!preserve_conflict(path,recovery))return 0;
 snprintf(path,sizeof path,"%s.meta",target);
 return preserve_conflict(path,recovery);
}
/* Keep partials away from arbitrarily deep provider folders. The owner
 * marker in the stage protects the namespace. A full identity file protects
 * against hash collisions and against reusing another download's sidecars. */
static int flat_base(const Tree *t,const char *target,const char *id,char *out,size_t cap){
 uint64_t h=UINT64_C(14695981039346656037);
 for(const unsigned char *p=(const unsigned char*)target;*p;p++)h=(h^*p)*UINT64_C(1099511628211);
 h=(h^0xff)*UINT64_C(1099511628211);
 for(const unsigned char *p=(const unsigned char*)id;*p;p++)h=(h^*p)*UINT64_C(1099511628211);
 int n=snprintf(out,cap,"%s/%016llx",t->temporaries,(unsigned long long)h);
 return n>0&&(size_t)n<cap-8;
}
static int claim_flat(const char *temp,const char *target,const char *id){
 char mark[TREE_PATH+16],part[TREE_PATH+16],meta[TREE_PATH+16];
 snprintf(mark,sizeof mark,"%s.id",temp);
 snprintf(part,sizeof part,"%s.part",temp);snprintf(meta,sizeof meta,"%s.meta",temp);
 uint64_t size=0;int kind=path_info(mark,&size);
 if(kind==2){
  FILE *f=fopen(mark,"rb");if(!f)return 0;
  char line[TREE_PATH+16],saved[192];
  int ok=fgets(line,sizeof line,f)&&fgets(saved,sizeof saved,f)&&fgetc(f)==EOF&&!ferror(f);
  fclose(f);if(!ok)return 0;
  line[strcspn(line,"\r\n")]=0;saved[strcspn(saved,"\r\n")]=0;
  return !strcmp(line,target)&&!strcmp(saved,id);
 }
 if(kind!=0||path_info(part,&size)!=0||path_info(meta,&size)!=0)return 0;
 FILE *f=fopen(mark,"wb");if(!f)return 0;
 int ok=fprintf(f,"%s\n%s\n",target,id)>0;
 if(fflush(f))ok=0;
 if(fclose(f))ok=0;
 return ok;
}
/* Only move a previous sidecar if the destination is unoccupied. If an
 * interruption occurred between moves, the next run migrates the remaining
 * sidecar. Never delete or merge ambiguous older data. */
static int relocate_sidecar(const char *from,const char *to){
 uint64_t size=0;int a=path_info(from,&size),b=path_info(to,&size);
 if(a<0||b<0||a==1||b==1||(a&&b))return 0;
 return !a||commit_stage(from,to);
}
/* Preflight lists each folder without writing to disk; the transfer phase
 * lists again and validates all paths. Unknown file sizes are never guessed. */
static int plan(Tree *t,const char *url,const char *dir,const char *records,unsigned depth){
 if(depth>=TREE_DEPTH)return fail(t,"Limite de profundidad");
 if(t->progress&&t->progress(NULL,0,0))return fail(t,"Carpeta cancelada");
 DrivePage *page=calloc(1,sizeof *page);if(!page)return fail(t,"Sin memoria para calcular carpeta");
 int rc=-1;
 if(t->notify)t->notify(dir,NULL,0,0);
 if(list_folder(url,t->ca,page,t->progress,t->error,t->cap))goto end;
 if(page->limited||page->skipped||page->count<0||page->count>DRIVE_ROWS||t->scan_entries+(unsigned)page->count>TREE_ITEMS){fail(t,"Listado incompleto; descarga por partes");goto end;}
 t->scan_entries+=(unsigned)page->count;
 for(int i=0;i<page->count;i++){
  DriveItem *it=&page->items[i];char target[TREE_PATH],link[URL_CAP],receipt[TREE_PATH];
  if(!safe_leaf(it->name)){fail(t,"Nombre no seguro");goto end;}
  for(int j=0;j<i;j++)if(!strcasecmp(it->name,page->items[j].name)){fail(t,"Nombres duplicados");goto end;}
  int n=snprintf(target,sizeof target,"%s/%s",dir,it->name);
  if(n<0||(size_t)n>=sizeof target){fail(t,"Ruta demasiado larga");goto end;}
  int rn=snprintf(receipt,sizeof receipt,"%s/%s",records,it->name);
  if(rn<0||(size_t)rn>=sizeof receipt){fail(t,"Ruta de registro demasiado larga");goto end;}
  if(it->folder){item_url(it,link);if(plan(t,link,target,receipt,depth+1))goto end;}
  else{
   uint64_t size=0;
   t->planned_files++;
   if(!it->size)t->known=0;
   if(UINT64_MAX-t->planned<it->size){fail(t,"Tamano fuera de rango");goto end;}
   t->planned+=it->size;
   int kind=path_info(target,&size),pending=0;
   uint64_t recorded=0,partial=0;char aux[TREE_PATH+16];
   if(t->resume){
    int good=read_receipt(receipt,it->id,&recorded,&pending);
    if(!good){
     snprintf(aux,sizeof aux,"%s.vud-ok",target);
     good=read_receipt(aux,it->id,&recorded,&pending);
    }
    if(kind==2&&good&&size==recorded){
     if(it->size&&it->size!=size)t->known=0;
     continue;
    }
    if(kind==0){
     snprintf(aux,sizeof aux,"%s.part",target);
     if(path_info(aux,&partial)!=2)partial=0;
     if(!flat_base(t,target,it->id,aux,sizeof aux-5)){fail(t,"Ruta temporal demasiado larga");goto end;}
     strcat(aux,".part");
     uint64_t short_size=0;
     if(path_info(aux,&short_size)==2&&short_size>partial)partial=short_size;
     if(good&&pending&&partial==recorded)continue;
    }
   }
   t->needed+=it->size>partial?it->size-partial:0;
  }
 }
 rc=0;
end:free(page);return rc;
}
static void report_tree(Tree *t){if(t->summary)t->summary(t->planned,t->needed,t->planned_files,t->known,t->finished);}
static int file_progress(void *user,uint64_t d,uint64_t total){
 Tree *t=user;
 if(!t->progress)return 0;
 (void)total;
 return t->progress(NULL,t->finished+d,t->known?t->planned:0);
}
static int visit(Tree *t,const char *url,const char *dir,const char *records,const char *recovery,unsigned depth){
 if(depth>=TREE_DEPTH||t->folders>=TREE_ITEMS)return fail(t,"Limite de profundidad o carpetas; descarga por partes");
 if(t->progress&&t->progress(NULL,0,0))return fail(t,"Carpeta cancelada");
 DrivePage *page=calloc(1,sizeof *page);if(!page)return fail(t,"Sin memoria para listar carpeta");
 int rc=-1;
 if(t->notify)t->notify(dir,NULL,t->files,t->existing);
 if(list_folder(url,t->ca,page,t->progress,t->error,t->cap))goto end;
 if(page->limited||page->skipped){fail(t,"Listado incompleto o formatos no compatibles; elige archivos manualmente");goto end;}
 if(page->count<0||page->count>DRIVE_ROWS||t->entries+(unsigned)page->count>TREE_ITEMS){fail(t,"Limite de 5000 elementos; descarga por partes");goto end;}
 t->entries+=(unsigned)page->count;
 for(int i=0;i<page->count;i++){
  if(!safe_leaf(page->items[i].name)){fail(t,"Nombre de archivo/carpeta no seguro; elige manualmente");goto end;}
  for(int j=0;j<i;j++)if(!strcasecmp(page->items[j].name,page->items[i].name)){fail(t,"Nombres duplicados; elige archivos manualmente");goto end;}
 }
 if(!ensure_dir(dir)||!ensure_dir(records)){fail(t,"No se pudo crear carpeta temporal");goto end;}
 t->folders++;
 for(int i=0;i<page->count;i++){
  if(t->progress&&t->progress(NULL,0,0)){fail(t,"Carpeta cancelada");goto end;}
  DriveItem *it=&page->items[i];char target[TREE_PATH],link[URL_CAP];
  int len=snprintf(target,sizeof target,"%s/%s",dir,it->name);
  if(len<0||(size_t)len>=sizeof target){fail(t,"Ruta de carpeta demasiado larga");goto end;}
  item_url(it,link);
  char receipt[TREE_PATH],legacy[TREE_PATH+16];
  int rn=snprintf(receipt,sizeof receipt,"%s/%s",records,it->name);
  if(rn<0||(size_t)rn>=sizeof receipt){fail(t,"Ruta de registro demasiado larga");goto end;}
  if(it->folder){if(visit(t,link,target,receipt,recovery,depth+1))goto end;continue;}
  uint64_t size=0;int kind=path_info(target,&size);
  snprintf(legacy,sizeof legacy,"%s.vud-ok",target);
  uint64_t ignored=0,recorded=0;int rk=path_info(receipt,&ignored),lk=path_info(legacy,&ignored),pending=0;
  if(kind<0||kind==1||rk<0||rk==1||lk<0||lk==1){snprintf(t->error,t->cap,"Conflicto %d/%d/%d: %.90s",kind,rk,lk,it->name);goto end;}
  int good=read_receipt(receipt,it->id,&recorded,&pending);
  int old=0;
  if(!good&&lk==2){good=read_receipt(legacy,it->id,&recorded,&pending);old=good;}
  if(kind==2&&good&&size==recorded){
   if(old){
    if(!preserve_conflict(receipt,recovery)||!commit_stage(legacy,receipt)){fail(t,"No se pudo migrar registro anterior");goto end;}
   }else if(lk&&!preserve_conflict(legacy,recovery)){fail(t,"No se pudo apartar registro antiguo");goto end;}
   char short_base[TREE_PATH];
    if(t->resume&&(!flat_base(t,target,it->id,short_base,sizeof short_base)||!claim_flat(short_base,target,it->id)||!clear_sidecars(short_base,recovery))){
     fail(t,"No se pudo limpiar temporal corto; datos conservados");goto end;
    }
    if(!clear_sidecars(target,recovery)){fail(t,"No se pudo limpiar referencias temporales");goto end;}
   if(it->size&&it->size!=size)t->known=0;
   t->existing++;t->finished+=size;report_tree(t);continue;
  }
  char part[TREE_PATH+16],meta[TREE_PATH+16],short_base[TREE_PATH];
   snprintf(part,sizeof part,"%s.part",target);snprintf(meta,sizeof meta,"%s.meta",target);
   if(t->resume){
    if(!flat_base(t,target,it->id,short_base,sizeof short_base)||!claim_flat(short_base,target,it->id)){
     fail(t,"No se pudo reservar temporal corto; datos conservados");goto end;
    }
    char short_part[TREE_PATH+16],short_meta[TREE_PATH+16];
    snprintf(short_part,sizeof short_part,"%s.part",short_base);snprintf(short_meta,sizeof short_meta,"%s.meta",short_base);
    if(!relocate_sidecar(part,short_part)||!relocate_sidecar(meta,short_meta)){
     fail(t,"No se pudo mover parcial anterior; datos conservados");goto end;
    }
    strcpy(part,short_part);strcpy(meta,short_meta);
   }
  uint64_t partial=0;int pk=path_info(part,&partial),mk=path_info(meta,&ignored);
  if(pk<0||pk==1||mk<0||mk==1){fail(t,"Parcial o metadata no compatible");goto end;}
  /* A crash between the write-ahead record and the rename is recoverable
   * without downloading the completed bytes again. */
  if(t->resume&&kind==0&&good&&!old&&pending&&pk==2&&partial==recorded){
   if(!commit_stage(part,target)){fail(t,"No se pudo recuperar archivo completo");goto end;}
   if(!preserve_conflict(meta,recovery)||!preserve_conflict(legacy,recovery)){fail(t,"No se pudo limpiar registro temporal");goto end;}
   if(it->size&&it->size!=partial)t->known=0;
   t->existing++;t->finished+=partial;report_tree(t);continue;
  }
  if(kind!=0||rk||lk){
   if(!t->resume){fail(t,"Conflicto de archivo temporal");goto end;}
   /* Older builds could publish a file before recording it. Do not trust
    * a same-name/same-size orphan: retain it and download a verified copy. */
   if(!preserve_conflict(target,recovery)||!preserve_conflict(receipt,recovery)||
      !preserve_conflict(legacy,recovery)||!clear_sidecars(t->resume?short_base:target,recovery)||!clear_sidecars(target,recovery)){
    fail(t,"No se pudo apartar archivo sin registro; datos conservados");goto end;
   }
   pk=mk=0;
  }
  if(!t->resume&&(pk||mk)){fail(t,"Existe un parcial anterior; revisa destino");goto end;}
  if(t->notify)t->notify(dir,it->name,t->files,t->existing);
  Receipt journal={receipt,it->id};
  if(t->resume){
   if(download_file_journaled_at(link,target,short_base,t->ca,file_progress,t,write_receipt,&journal,t->error,t->cap))goto end;
  }else{
   if(download_file_clean(link,target,NULL,NULL,t->ca,t->progress,NULL,t->error,t->cap))goto end;
   if(path_info(target,&size)!=2||!write_receipt(&journal,size)){fail(t,"No se pudo registrar archivo");goto end;}
  }
  if(path_info(target,&size)!=2){fail(t,"Archivo completo no accesible");goto end;}
  if(it->size&&size!=it->size)t->known=0;
  t->files++;t->finished+=size;report_tree(t);
 }
 rc=0;
end:
 free(page);return rc;
}
/* Never publish an old stage containing orphaned sidecars from a previous
 * listing. Only the known, validated legacy receipts are migrated above. */
static int clean_payload(const char *dir,unsigned depth){
 if(depth>=TREE_DEPTH)return 0;
 int ok=1;
#ifdef __vita__
 SceUID fd=sceIoDopen(dir);if(fd<0)return 0;
 SceIoDirent entry;int ret;
 while((ret=sceIoDread(fd,&entry))>0){const char *name=entry.d_name;
#else
 DIR *fd=opendir(dir);if(!fd)return 0;
 struct dirent *entry;
 while((entry=readdir(fd))!=NULL){const char *name=entry->d_name;
#endif
  if(!strcmp(name,".")||!strcmp(name,".."))continue;
  if(!safe_leaf(name)){ok=0;break;}
  char path[TREE_PATH];int n=snprintf(path,sizeof path,"%s/%s",dir,name);
  if(n<0||(size_t)n>=sizeof path){ok=0;break;}
  uint64_t size=0;int kind=path_info(path,&size);
  if(kind!=2&&(kind!=1||!clean_payload(path,depth+1))){ok=0;break;}
 }
#ifdef __vita__
 if(ret<0)ok=0;
 sceIoDclose(fd);
#else
 closedir(fd);
#endif
 return ok;
}
/* Discard only the provider/ID-owned unpublished stage. Final folders
 * and other jobs are never removed, even if names happen to match. */
int discard_tree_partial(const char *url,const char *base){
 if(!shared_folder(url))return 0;
 const char *id=media_folder_key(url);int media=id!=NULL;
 if(!id){id=strstr(url,"/folders/");if(!id)return 0;id+=9;}
 size_t n=strcspn(id,"/?#");
 char leaf[192],stage[TREE_PATH],marker[TREE_PATH+16];
 int k=snprintf(leaf,sizeof leaf,"%s-%.*s",media?"MediaFire":"Drive",(int)n,id);
 if(k<0||(size_t)k>=sizeof leaf)return 0;
 char compact[TREE_PATH];
 if(!locate_stage(base,(int)strlen(base),leaf,stage,compact,sizeof stage))return 0;
 uint64_t size=0;int kind=path_info(stage,&size);
 if(!kind)return 1;
 if(kind!=1)return 0;
 snprintf(marker,sizeof marker,"%s/%s",stage,STAGE_MARK);
 if(path_info(marker,&size)!=2)return 0;
 FILE *f=fopen(marker,"rb");if(!f)return 0;
 char magic[32],saved[192];int owned=fgets(magic,sizeof magic,f)&&fgets(saved,sizeof saved,f);
 fclose(f);if(!owned)return 0;
 saved[strcspn(saved,"\r\n")]=0;
 if(strcmp(magic,"VUD-TREE-2\n")||strcmp(saved,leaf))return 0;
 unsigned budget=TREE_ITEMS*4+16;
 if(!clear_dir(stage,0,&budget))return 0;
 return remove_file_if_present(marker)&&remove_dir(stage);
}
static int tree_impl(const char *url,const char *base,const char *ca,dl_progress progress,tree_status notify,tree_plan_status summary,char *name_out,char *error,size_t cap,int resume){
 Tree t={.ca=ca,.progress=progress,.notify=notify,.summary=summary,.known=1,.resume=resume,.error=error,.cap=cap};
 if(name_out)name_out[0]=0;
 if(!shared_folder(url))return fail(&t,"Carpeta no valida");
 const char *id=media_folder_key(url);int media=id!=NULL;
 if(!id){id=strstr(url,"/folders/");if(!id)return fail(&t,"Falta ID de carpeta");id+=9;}
 size_t n=strcspn(id,"/?#");
 char identity[TREE_PATH],root[TREE_PATH],title[181];
 if(folder_title(url,ca,title,progress,error,cap))return -1;
 if(!safe_leaf(title))return fail(&t,"Nombre original no compatible con el almacenamiento");
 int len=snprintf(root,sizeof root,"%s%s",base,title);
 if(len<0||(size_t)len>=sizeof root)return fail(&t,"Ruta demasiado larga");
 uint64_t size=0;
 if(path_info(root,&size)!=0)return fail(&t,"Carpeta de destino ya existe; no se sobrescribe");
 len=snprintf(identity,sizeof identity,"%s%s-%.*s",base,media?"MediaFire":"Drive",(int)n,id);
 if(len<0||(size_t)len>=sizeof identity)return fail(&t,"Ruta temporal demasiado larga");
 char stage[TREE_PATH],work[TREE_PATH],records[TREE_PATH],recovery[TREE_PATH],temporaries[TREE_PATH];
 if(resume){
  /* Keep the old ID-based staging path so interrupted 2.2.8 jobs can resume. */
  if(!resume_stage(identity,stage,work,sizeof stage))return fail(&t,"No se pudo abrir carpeta temporal; datos conservados");
 }else{
  if(!begin_stage(base,stage,sizeof stage))return fail(&t,"No se pudo preparar carpeta temporal");
  int m=snprintf(work,sizeof work,"%s/%s",stage,identity+strlen(base));
  if(m<0||(size_t)m>=sizeof work){recover_tree(base);return fail(&t,"Ruta temporal demasiado larga");}
 }
 int r=snprintf(records,sizeof records,"%s/%s",stage,resume&&strlen(identity+strlen(base))>24?"r":".vud-records");
 int q=snprintf(recovery,sizeof recovery,"%s/.vud-recovery",stage);
 int rc=0;
 if(q<0||(size_t)q>=sizeof recovery||r<0||(size_t)r>=sizeof records)rc=fail(&t,"Ruta de registros demasiado larga");
 if(!rc&&resume){
  int z=snprintf(temporaries,sizeof temporaries,"%s/t",stage);
  if(z<0||(size_t)z>=sizeof temporaries||!ensure_dir(temporaries))rc=fail(&t,"No se pudo preparar temporales cortos");
  else t.temporaries=temporaries;
 }
 if(!rc&&summary){
  rc=plan(&t,url,work,records,0);
  if(!rc&&summary(t.planned,t.needed,t.planned_files,t.known,0))rc=fail(&t,"Espacio insuficiente o descarga cancelada");
 }
 if(!rc)rc=visit(&t,url,work,records,recovery,0);
 if(!rc&&progress&&progress(NULL,0,0))rc=fail(&t,"Carpeta cancelada");
 if(!rc&&!clean_payload(work,0))rc=fail(&t,"La carpeta temporal contiene registros o parciales pendientes");
 if(!rc&&!commit_stage(work,root))rc=fail(&t,"No se pudo finalizar carpeta");
 if(rc&&resume){
  char reason[180];snprintf(reason,sizeof reason,"%.170s",error);
  snprintf(error,cap,"%s. Progreso conservado",reason);
  return -1;
 }
 if(rc){
  int cleaned=recover_tree(base)>=0;
  char reason[128];snprintf(reason,sizeof reason,"%.120s",error);
  snprintf(error,cap,"%s. %s",reason,cleaned?"Se elimino toda esta descarga":"Limpieza incompleta; revisa almacenamiento");
  return -1;
 }
 if(name_out)strcpy(name_out,title);
 /* The published directory is already clean; clear only the owned temporary
  * sibling containing the private journal. */
 if(resume){
  unsigned budget=TREE_ITEMS*4+16;
  char marker[TREE_PATH+16];snprintf(marker,sizeof marker,"%s/%s",stage,STAGE_MARK);
  if(!clear_dir(stage,0,&budget)||!remove_file_if_present(marker)||!remove_dir(stage)){snprintf(error,cap,"Carpeta guardada; directorio temporal conservado");return 0;}
 }else if(recover_tree(base)<0){snprintf(error,cap,"Carpeta guardada; no se pudo limpiar directorio temporal");return 0;}
 snprintf(error,cap,"Carpeta completa: %u archivos, %u anteriores, %u carpetas",t.files,t.existing,t.folders);
 return 0;
}

int download_tree_ex(const char *url,const char *base,const char *ca,dl_progress progress,tree_status notify,tree_plan_status summary,char *error,size_t cap){return tree_impl(url,base,ca,progress,notify,summary,NULL,error,cap,0);}
int download_tree_resume_named(const char *url,const char *base,const char *ca,dl_progress progress,tree_status notify,tree_plan_status summary,char *name_out,char *error,size_t cap){return tree_impl(url,base,ca,progress,notify,summary,name_out,error,cap,1);}
int download_tree_resume(const char *url,const char *base,const char *ca,dl_progress progress,tree_status notify,tree_plan_status summary,char *error,size_t cap){return download_tree_resume_named(url,base,ca,progress,notify,summary,NULL,error,cap);}
int download_tree(const char *url,const char *base,const char *ca,dl_progress progress,tree_status notify,char *error,size_t cap){return download_tree_ex(url,base,ca,progress,notify,NULL,error,cap);}

