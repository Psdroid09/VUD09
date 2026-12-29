// SPDX-License-Identifier: GPL-3.0-only
// One-shot local Wi-Fi receiver and its modal display.
static bool inbox_active;
static void clear_inbox_state(){inbox_active=false;const unsigned ids[]={vud_wifi_bg,vud_wifi_title,vud_wifi_qr,vud_wifi_help,vud_wifi_url,vud_wifi_pin,vud_wifi_note,vud_wifi_expiry,vud_wifi_cancel};for(unsigned id:ids)visible(id,false);}
static const char *const paths[]={ROOT "Archivos/",ROOT "Documentos/","ux0:download/","ux0:/"}; // index 3 is extracted results only
static int location,retries=3,pulse=1,auto_zip=0,alerts=1,sounds=1,theme=0;
static const char *const theme_names[]={"Original","Blue Horizon","Legacy Aurora","OLED Sapphire","Signature Legacy"};
#define VUD_THEME_COUNT 5
#define VUD_SETTINGS_COUNT 9
static const char *destination(){return paths[location];}
static void init_options(){
 sceIoMkdir(ROOT "Documentos",0777);sceIoMkdir("ux0:download",0777);
 FILE *f=fopen(ROOT "opciones.txt","rb");
 if(f){int a,b;if(fscanf(f,"%d %d",&a,&b)==2&&a>=0&&a<3&&b>=0&&b<=3){location=a;retries=b;int c,d,e;if(fscanf(f,"%d %d %d",&c,&d,&e)==3){pulse=c==1;auto_zip=d==1;alerts=e==1;int v;if(fscanf(f,"%d",&v)==1){sounds=v==1;if(fscanf(f,"%d",&v)==1&&v>=0&&v<VUD_THEME_COUNT)theme=v;}}}fclose(f);}
}
static void save_options(){
 FILE *f=fopen(ROOT "opciones.txt","wb");
 if(!f){set_status("No se guardaron los ajustes");return;}
 int written=fprintf(f,"%d %d %d %d %d %d %d\n",location,retries,pulse,auto_zip,alerts,sounds,theme);
 if(fclose(f)||written<0)set_status("No se guardaron los ajustes");
 else set_status("Preferencias guardadas");
}
static char zip_name[200],zip_base[900],zip_password[181],zip_output[900],zip_dest[900];static bool zip_direct;static bool zip_auto_pending,zip_active;
// UI state lives on the main thread; the worker only publishes counters and status.
static int zip_ui_server=-1,zip_ui_result;static char zip_ui_report[256];
static bool archive_name(const char *name){const char *ext=strrchr(name,'.');return ext&&(!strcasecmp(ext,".zip")||!strcasecmp(ext,".7z")||!strcasecmp(ext,".rar")||!strcasecmp(ext,".tar")||!strcasecmp(ext,".tgz")||!strcasecmp(ext,".tbz2")||!strcasecmp(ext,".txz")||((!strcasecmp(ext,".gz")||!strcasecmp(ext,".bz2")||!strcasecmp(ext,".xz"))&&strstr(name,".tar.")));}
static void zip_progress(uint64_t d){pthread_mutex_lock(&lock);done=d;uint64_t now=sceKernelGetProcessTimeWide();
 if(!sample_at||d<sample_prev){sample_at=now;sample_prev=d;rate=0;}
 else if(now-sample_at>=1000000){rate=(d-sample_prev)*1000000.0/(now-sample_at)/1048576.0;sample_at=now;sample_prev=d;}
 pthread_mutex_unlock(&lock);}
static void erase_secret(char *p,size_t n){volatile char *v=p;while(n--)*v++=0;}
static int zip_stop(){pthread_mutex_lock(&lock);int r=stop;pthread_mutex_unlock(&lock);return r;}
static void *zip_thread(void*){
 char msg[256];
 int rc=unpack_archive_publish(zip_base,zip_name,zip_password,*zip_dest?zip_dest:nullptr,zip_direct,zip_stop,zip_progress,msg,sizeof msg,zip_output,sizeof zip_output);
 erase_secret(zip_password,sizeof zip_password);
 mark(rc?"Archive failed: ":"Archive OK: ");mark(msg);mark("\n");
 pthread_mutex_lock(&lock);snprintf(status,sizeof status,"%s",msg);
 completed=rc?-1:1;running=0;pthread_mutex_unlock(&lock);return nullptr;
}
static void start_zip(const char *);
static void unzip_entry(int idx){
 if(joinable||folder_joinable||idx<0||idx>=records)return;
 const char *ext=strrchr(recent[idx],'.');
 if(!ext||!archive_name(recent[idx])){set_status("Selecciona ZIP, 7z o RAR del destino actual");return;}
 start_zip(recent[idx]);
}
// A manual extraction may temporarily borrow the worker from a paused job.
static struct {
 bool saved;
 char link[URL_CAP],name[181],file[181];
 int folder,index;
 uint64_t bytes,size;
} held_download;
static void restore_download(){
 if(!held_download.saved)return;
 strcpy(url,held_download.link);strcpy(resolved,held_download.name);
 strcpy(current_file,held_download.file);queue_index=held_download.index;
 tree=held_download.folder;done=held_download.bytes;total=held_download.size;
 paused=1;stop=0;completed=0;held_download.saved=false;
}
static void start_zip_at(const char *base,const char *name,const char *password=nullptr,const char *dest=nullptr,bool direct=false){
 if(joinable||folder_joinable||held_download.saved)return;
 char path[1100];SceIoStat st={};
 int len=snprintf(path,sizeof path,"%s%s",base,name);
 if(len<0||len>=(int)sizeof path||sceIoGetstat(path,&st)<0||!SCE_S_ISREG(st.st_mode)){
  set_status("Archivo ausente. Revisa su ruta en VitaShell");return;
 }
 if(paused){
  held_download.saved=true;strcpy(held_download.link,url);strcpy(held_download.name,resolved);
  strcpy(held_download.file,current_file);held_download.folder=tree;held_download.index=queue_index;
  held_download.bytes=done;held_download.size=total;paused=0;
 }
 zip_auto_pending=false;zip_ui_server=-1;zip_ui_result=0;zip_ui_report[0]=0;zip_output[0]=0;
 snprintf(zip_dest,sizeof zip_dest,"%s",dest?dest:"");zip_direct=direct;
 snprintf(zip_base,sizeof zip_base,"%s",base);
 snprintf(zip_name,sizeof zip_name,"%s",name);
 snprintf(zip_password,sizeof zip_password,"%s",password?password:"");
 stop=0;tree=1;completed=0;queue_index=-1;url[0]=resolved[0]=current_file[0]=0;
 done=total=sample_at=sample_prev=0;rate=0;running=1;set_status("Extrayendo archivo...");
 pthread_attr_t a;
 if(pthread_attr_init(&a)){running=0;erase_secret(zip_password,sizeof zip_password);restore_download();set_status("Error de hilo");return;}
 int rc=pthread_attr_setstacksize(&a,512*1024);
 if(!rc)rc=pthread_create(&worker,&a,zip_thread,nullptr);
 pthread_attr_destroy(&a);
 if(rc){running=0;erase_secret(zip_password,sizeof zip_password);restore_download();set_status("No se pudo abrir archivo");}else {joinable=1;zip_active=true;}
}

static void start_zip(const char *name){start_zip_at(destination(),name);}

static bool normalize_public(const char *link,char *out){
 const char *gh="https://github.com/",*ar="https://archive.org/details/";
 if(!strncmp(link,"https://mega.nz/",16)||!strncmp(link,"https://mega.co.nz/",19))return false;
 if(!strncmp(link,gh,strlen(gh))){
  auto *repo=strchr(link+strlen(gh),'/');
  auto *blob=repo?strchr(repo+1,'/'):nullptr;
  if(blob&&!strncmp(blob,"/blob/",6))return snprintf(out,URL_CAP,"https://raw.githubusercontent.com/%.*s/%s",(int)(blob-link-strlen(gh)),link+strlen(gh),blob+6)<URL_CAP;
 }
 if(!strncmp(link,ar,strlen(ar))&&strchr(link+strlen(ar),'/'))
  return snprintf(out,URL_CAP,"https://archive.org/download/%s",link+strlen(ar))<URL_CAP;
 return snprintf(out,URL_CAP,"%s",link)<URL_CAP;
}

static char release_url[URL_CAP];
static int release_progress(void*,uint64_t,uint64_t){return zip_stop();}
static void *release_thread(void*){
 char msg[256]={};
 int rc=vud_check_release(CA,release_url,release_progress,msg,sizeof msg);
 pthread_mutex_lock(&lock);
 completed=rc?-1:1;running=0;
 snprintf(status,sizeof status,"%s",msg);
 pthread_mutex_unlock(&lock);return nullptr;
}
static void check_release(){
 if(!network_ok){set_status("Red no disponible");return;}
 done=total=0;rate=0;resolved[0]=url[0]=release_url[0]=0;
 stop=0;tree=1;completed=0;queue_index=-1;running=1;set_status("Consultando GitHub...");
 pthread_attr_t a;
 if(pthread_attr_init(&a)){running=0;set_status("Error de hilo");return;}
 int rc=pthread_attr_setstacksize(&a,512*1024);
 if(!rc)rc=pthread_create(&worker,&a,release_thread,nullptr);
 pthread_attr_destroy(&a);
 if(rc){running=0;set_status("Error de red");}else joinable=1;
}

