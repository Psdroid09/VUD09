// SPDX-License-Identifier: GPL-3.0-only
// Native dashboard with the existing C/OpenSSL transfer engine.
#include <sdk_compat.h>
#include <kernel.h>
#include <paf.h>
#include <libsysmodule.h>
#include <new>
#include <cstdio>
#include <string.h>
#include <cstdlib>
#include <pthread.h>
#include <psp2/net/net.h>
#include <psp2/net/netctl.h>
#include <psp2/power.h>
#include <psp2/io/dirent.h>
#include "qr_camera.h"
#include "qr.h"
#include "pad.h"
extern "C" {
#include <curl/curl.h>
#include "download.h"
#include "folder_tree.h"
#include "github_browser.h"
unsigned native_input(int);

int front_sample(int*,int*);
int vud_check_release(const char*,char*,dl_progress,char*,size_t);
#include "extract.h"
#include "vpk_install.h"
int native_inbox_open(char *,size_t,char *,size_t);
int native_inbox_poll(char *);
void native_inbox_close(void);
}
#define ROOT "ux0:data/VUDNative/"
#define CA "app0:assets/ca-bundle.crt"
#include <strings.h>
static int valid_name(const char *s){if(!*s||s[0]=='.'||strlen(s)>180||strpbrk(s,"/\\:*?\"<>|"))return 0;for(;*s;s++)if((unsigned char)*s<32)return 0;return 1;}
#include "filename.h"
#include "folder_name.h"
#include "library.h"
#include "vud_ui.h"

using namespace paf;
extern "C" {
unsigned int sceUserMainThreadStackSize = 1024u*1024u;
int _newlib_heap_size_user = 32*1024*1024;
}
static void mark(const char *s){
 sceIoMkdir("ux0:data/VUDNative",0777);
 SceUID fd=sceIoOpen("ux0:data/VUDNative/paf.log",SCE_O_WRONLY|SCE_O_CREAT|SCE_O_APPEND,0666);
 if(fd>=0){sceIoWrite(fd,s,__builtin_strlen(s));sceIoClose(fd);}
}
static bool loaded;
__attribute__((constructor(101))) static void load_native(){
 ScePafInit p={};p.global_heap_size=32*1024*1024;
 p.reserved[0]=0xEA60;p.reserved[1]=0x40000;
 int result=0;SceSysmoduleOpt opt={};opt.result=&result;
 mark("VUD09 1.0 Loading ScePaf\n");
 int rc=sceSysmoduleLoadModuleInternalWithArg(SCE_SYSMODULE_INTERNAL_PAF,sizeof p,&p,&opt);
 loaded=rc>=0&&result>=0;
 if(!loaded){char msg[100];snprintf(msg,sizeof msg,"PAF failed: 0x%08x / 0x%08x\n",(unsigned)rc,(unsigned)result);mark(msg);sceKernelExitProcess(1);}
 mark("ScePaf loaded\n");
}
void *operator new(std::size_t n){return sce_paf_malloc(n);}
void *operator new[](std::size_t n){return sce_paf_malloc(n);}
void *operator new(std::size_t n,const std::nothrow_t&) noexcept{return sce_paf_malloc(n);}
void *operator new[](std::size_t n,const std::nothrow_t&) noexcept{return sce_paf_malloc(n);}
void operator delete(void *p) noexcept{sce_paf_free(p);}
void operator delete[](void *p) noexcept{sce_paf_free(p);}
void operator delete(void *p,std::size_t) noexcept{sce_paf_free(p);}
void operator delete[](void *p,std::size_t) noexcept{sce_paf_free(p);}
static ui::Widget *root=nullptr;
static ui::TextBox *box=nullptr,*server_box=nullptr;
static int server_view=-1;static bool server_menu=false,server_confirm=false;static int tab=0,network_ok,scroll=0,selected=0;
static unsigned focus_id=0;
static bool folder_mode=false,folder_joinable=false,folder_ready=false;static int folder_busy=0,folder_abort=0,folder_result=0,folder_depth=0,folder_queue=-1;
static const int PICK_MAX=50;
static char picks[PICK_MAX][URL_CAP],batch_links[PICK_MAX][URL_CAP];
static int pick_count=0,batch_count=0,batch_next=0;
static pthread_t folder_worker;static DrivePage folder_page;static char folder_links[12][URL_CAP],folder_error[256];
static pthread_mutex_t lock=PTHREAD_MUTEX_INITIALIZER;
static pthread_t worker;
static int running,joinable,stop,paused,completed,tree,queue_index=-1;
static bool continue_queue=false;
static bool cancel_modal=false,cancel_was_running=false,keep_requested=false,resume_requested=false,discard_requested=false,discarding=false;
static int cancel_choice=0;
static uint64_t done,total;
static double rate;
static uint64_t sample_at,sample_prev;
static char current_file[181];
static char url[URL_CAP],resolved[181],status[256]="Listo";
static char preview_input[URL_CAP],preview_seen[URL_CAP],transfer_hint[URL_CAP],preview_msg[256];
static MediaPreview preview;
static pthread_t preview_thread;
static int preview_busy=0,preview_done=0,preview_abort=0,preview_rc=-1;
static uint64_t preview_started=0,preview_stamp=0;
static Job favorites[50];static int favorite_count;
static const char *favorite_notice=nullptr;static uint64_t favorite_notice_until=0;
static const wchar_t *const labels[]={L"Descargas",L"Cola",L"Archivos",L"Favoritos",L"Ajustes"};
static const unsigned tabs[]={tab_downloads,tab_queue,tab_files,tab_favorites,tab_settings};
static const unsigned row_id[]={vud_row0,vud_row1,vud_row2},row_name[]={vud_row_name0,vud_row_name1,vud_row_name2},move_id[]={vud_move0,vud_move1,vud_move2},play_id[]={vud_play0,vud_play1,vud_play2},remove_id[]={vud_remove0,vud_remove1,vud_remove2};
static const unsigned server_ids[]={vud_server_drive,vud_server_media,vud_server_github,vud_server_archive,vud_server_gofile,vud_server_http};
static const unsigned server_headers[]={vud_server_header0,vud_server_header1,vud_server_header2,vud_server_header3,vud_server_header4,vud_server_header5};
static const unsigned srv_name[]={vud_srv_name0,vud_srv_name1,vud_srv_name2,vud_srv_name3,vud_srv_name4};
static const unsigned srv_info[]={vud_srv_info0,vud_srv_info1,vud_srv_info2,vud_srv_info3,vud_srv_info4};
static const unsigned srv_icons[][5]={
 {vud_srv_file0,vud_srv_file1,vud_srv_file2,vud_srv_file3,vud_srv_file4},
 {vud_srv_folder0,vud_srv_folder1,vud_srv_folder2,vud_srv_folder3,vud_srv_folder4},
 {vud_srv_repo0,vud_srv_repo1,vud_srv_repo2,vud_srv_repo3,vud_srv_repo4},
 {vud_srv_profile0,vud_srv_profile1,vud_srv_profile2,vud_srv_profile3,vud_srv_profile4},
 {vud_srv_release0,vud_srv_release1,vud_srv_release2,vud_srv_release3,vud_srv_release4}};
static const unsigned selection_mark[]={vud_select_mark0,vud_select_mark1,vud_select_mark2};
static const unsigned row_icon[]={vud_row_icon0,vud_row_icon1,vud_row_icon2},row_info[]={vud_row_info0,vud_row_info1,vud_row_info2};
static ui::Widget *widget(unsigned id){return root?root->FindChild(id):nullptr;}
static void label(unsigned id,const wchar_t *s){
 auto *w=widget(id);if(!w)return;
 // Textbox can be edited by the system keyboard; do not cache its value.
 if(id==vud_url){w->SetString(paf::wstring(s));return;}
 struct Cache{unsigned id;wchar_t value[512];};static Cache cache[192];static unsigned used;
 size_t n=0;while(s[n]&&n<511)n++;unsigned i=0;for(;i<used;i++)if(cache[i].id==id)break;
 if(i<used&&n<511&&::memcmp(cache[i].value,s,(n+1)*sizeof(wchar_t))==0)return;
 if(i==used&&used<192){cache[i].id=id;used++;}
 if(i<192){::memcpy(cache[i].value,s,n*sizeof(wchar_t));cache[i].value[n]=0;}
 w->SetString(paf::wstring(s));
}
static void ascii_label(unsigned id,const char *s){wchar_t wide[512];size_t n=0;for(;s[n]&&n<511;n++)wide[n]=(unsigned char)s[n]<128?(unsigned char)s[n]:L'?';wide[n]=0;label(id,wide);}
static void visible(unsigned id,bool yes){auto *w=widget(id);if(w){static unsigned keys[256];static bool states[256];static int used=0;int i=0;for(;i<used;i++)if(keys[i]==id)break;if(i<used&&states[i]==yes)return;if(i==used&&used<256){keys[used++]=id;}if(i<256)states[i]=yes;w->SetActivate(yes);if(yes)w->Show(common::transition::Type_Reset);else w->Hide(common::transition::Type_Reset);}}
static bool upload_rgba(unsigned id,const uint8_t *rgba,unsigned w,unsigned h){
 auto *item=widget(id);if(!item||w*h>132u*132u)return false;
 paf::intrusive_ptr<graph::Surface> surf;
 if(item->GetTexture(surf,0,0)<0||!surf.get()||surf->GetWidth()!=w||surf->GetHeight()!=h)return false;
 uint32_t fmt=surf->GetRawTextureFormat();static uint8_t ordered[132*132*4];
 for(unsigned i=0;i<w*h;i++){
  const uint8_t *p=rgba+i*4;uint8_t *q=ordered+i*4;
  switch(fmt){
   case SCE_GXM_TEXTURE_FORMAT_U8U8U8U8_ABGR:q[0]=p[0];q[1]=p[1];q[2]=p[2];q[3]=p[3];break;
   case SCE_GXM_TEXTURE_FORMAT_U8U8U8U8_ARGB:q[0]=p[2];q[1]=p[1];q[2]=p[0];q[3]=p[3];break;
   case SCE_GXM_TEXTURE_FORMAT_U8U8U8U8_RGBA:q[0]=p[3];q[1]=p[2];q[2]=p[1];q[3]=p[0];break;
   case SCE_GXM_TEXTURE_FORMAT_U8U8U8U8_BGRA:q[0]=p[3];q[1]=p[0];q[2]=p[1];q[3]=p[2];break;
   default:return false;
  }
 }
 if(surf->Copy(0,ordered,ImageOrder_Linear,w*4,0)<0)return false;
 surf->TexFlush();return true;
}
static void set_status(const char *msg){pthread_mutex_lock(&lock);snprintf(status,sizeof status,"%s",msg);pthread_mutex_unlock(&lock);}
static bool read_url(char *out){if(!box)return false;paf::wstring w;box->GetString(w);size_t n=w.length();if(n>=URL_CAP)return false;const wchar_t *str=w.c_str();for(size_t i=0;i<n;i++){if(str[i]<32||str[i]>126)return false;out[i]=(char)str[i];}out[n]=0;return allowed_job(out,"");}
static void set_url(const char *u){static wchar_t wide[URL_CAP];size_t n=0;for(;u[n]&&n<URL_CAP-1;n++)wide[n]=(unsigned char)u[n];wide[n]=0;label(vud_url,wide);}
static void load_favorites(){FILE *f=fopen(ROOT "favoritos.txt","rb");if(!f)f=fopen(ROOT "favoritos.bak","rb");if(!f)return;while(favorite_count<50&&fgets(favorites[favorite_count].link,URL_CAP,f)){auto &j=favorites[favorite_count];j.link[strcspn(j.link,"\r\n")]=0;j.file[0]=0;if(allowed_job(j.link,""))favorite_count++;}fclose(f);}
static bool save_favorites(){
 FILE *f=fopen(ROOT "favoritos.tmp","wb");if(!f)return false;
 bool ok=true;for(int i=0;i<favorite_count;i++)if(fprintf(f,"%s\n",favorites[i].link)<0){ok=false;break;}
 if(fclose(f))ok=false;
 if(!ok){remove(ROOT "favoritos.tmp");return false;}
 if(!rename(ROOT "favoritos.tmp",ROOT "favoritos.txt")){remove(ROOT "favoritos.bak");return true;}
 // Some Vita mounts cannot rename over an existing file. Preserve it first.
 if(!rename(ROOT "favoritos.txt",ROOT "favoritos.bak")){
  if(!rename(ROOT "favoritos.tmp",ROOT "favoritos.txt")){remove(ROOT "favoritos.bak");return true;}
  rename(ROOT "favoritos.bak",ROOT "favoritos.txt");
 }
 remove(ROOT "favoritos.tmp");return false;
}
static const char *favorite_add(const char *link){
 if(!allowed_job(link,""))return "Enlace invalido";
 for(int i=0;i<favorite_count;i++)if(!strcmp(favorites[i].link,link))return "Ya esta en favoritos";
 if(favorite_count>=50)return "Favoritos llenos";
 strcpy(favorites[favorite_count].link,link);favorites[favorite_count].file[0]=0;favorite_count++;
 if(!save_favorites()){favorite_count--;return "No se pudo guardar favorito";}
 return "Favorito guardado";
}
static bool favorite_remove(int index){
 if(index<0||index>=favorite_count)return false;
 Job old=favorites[index];::memmove(favorites+index,favorites+index+1,(--favorite_count-index)*sizeof(Job));
 if(save_favorites())return true;
 ::memmove(favorites+index+1,favorites+index,(favorite_count-index)*sizeof(Job));favorites[index]=old;favorite_count++;return false;
}
#include "options.h"
static void apply_theme(){
 const unsigned backgrounds[]={vud_background,vud_theme_1,vud_theme_2,vud_theme_3,vud_theme_4};
 for(int i=0;i<VUD_THEME_COUNT;i++)visible(backgrounds[i],theme==i);
}
#include "server_history.h"
#include "extra_tools.h"
static bool media_file_input(const char *u){
 const char *a="https://www.mediafire.com/file/",*b="https://mediafire.com/file/";
 return !strncmp(u,a,strlen(a))||!strncmp(u,b,strlen(b));
}
static int preview_progress(void*,uint64_t,uint64_t){
 pthread_mutex_lock(&lock);int abort=preview_abort;pthread_mutex_unlock(&lock);
 return abort||sceKernelGetProcessTimeWide()-preview_started>22000000;
}
static void *preview_worker(void*){
 int rc=mediafire_preview(preview_input,CA,&preview,preview_progress,nullptr,preview_msg,sizeof preview_msg);
 pthread_mutex_lock(&lock);preview_rc=rc;preview_done=1;pthread_mutex_unlock(&lock);return nullptr;
}
static void cancel_preview(){
 if(preview_busy){pthread_mutex_lock(&lock);preview_abort=1;pthread_mutex_unlock(&lock);}
}
static void poll_preview(){
 char current[URL_CAP]={0};
 bool candidate=!direct_pending&&!cancel_modal&&tab==0&&server_view<0&&!folder_mode&&box&&!box->IsEditing()&&network_ok&&!joinable&&!paused&&read_url(current)&&media_file_input(current);
 if(preview_busy){
  if(!candidate||strcmp(current,preview_input))cancel_preview();
  pthread_mutex_lock(&lock);int finished=preview_done;pthread_mutex_unlock(&lock);
  if(!finished)return;
  pthread_join(preview_thread,nullptr);preview_busy=0;
  if(candidate&&!strcmp(current,preview_input)&&!preview_abort){
   preview_stamp=sceKernelGetProcessTimeWide();char msg[256];
   if(preview_rc==0){
    if(preview.size_known)snprintf(msg,sizeof msg,"Directo listo: %.140s | %.1f MiB",preview.name,preview.size/1048576.0);
    else snprintf(msg,sizeof msg,"Directo listo: %.180s",preview.name);
   }else snprintf(msg,sizeof msg,"%s",preview_msg);
   set_status(msg);
  }else{preview_stamp=0;preview_seen[0]=0;}
 }
 if(!candidate){preview_seen[0]=0;preview_stamp=0;return;}
 if(!strcmp(current,preview_seen))return;
 strcpy(preview_seen,current);strcpy(preview_input,current);preview_stamp=0;preview_done=preview_abort=0;
 preview_started=sceKernelGetProcessTimeWide();
 pthread_attr_t a;int rc=pthread_attr_init(&a);
 if(!rc){rc=pthread_attr_setstacksize(&a,512*1024);if(!rc)rc=pthread_create(&preview_thread,&a,preview_worker,nullptr);pthread_attr_destroy(&a);}
 if(rc){set_status("No se pudo consultar MediaFire; intenta descargar");return;}
 preview_busy=1;set_status("MediaFire: obteniendo enlace directo...");
}
/* The active job is saved before any bytes are written. Batch cursor is
 * checkpointed after every completed element. Never store direct CDN hints. */
static int save_active(){
 FILE *f=fopen(ROOT "active.tmp","wb");if(!f)return 0;
 int ok=fprintf(f,"VUD-ACTIVE-1\n%d %d %d\n%s\n",location,batch_count,batch_next,url)>0;
 for(int i=0;ok&&i<batch_count;i++)ok=fprintf(f,"%s\n",batch_links[i])>0;
 if(fclose(f))ok=0;
 if(!ok){remove(ROOT "active.tmp");return 0;}
 if(!rename(ROOT "active.tmp",ROOT "active.txt")){remove(ROOT "active.bak");return 1;}
 remove(ROOT "active.bak");
 if(!rename(ROOT "active.txt",ROOT "active.bak")){
  if(!rename(ROOT "active.tmp",ROOT "active.txt")){remove(ROOT "active.bak");return 1;}
  rename(ROOT "active.bak",ROOT "active.txt");
 }
 remove(ROOT "active.tmp");return 0;
}
static void clear_active(){remove(ROOT "active.txt");remove(ROOT "active.tmp");remove(ROOT "active.bak");}
static bool read_active_line(FILE *f,char *link){
 char line[URL_CAP+2];if(!fgets(line,sizeof line,f)||!strchr(line,'\n'))return false;
 line[strcspn(line,"\r\n")]=0;if(!allowed_job(line,""))return false;strcpy(link,line);return true;
}
static void load_active(){
 FILE *f=fopen(ROOT "active.txt","rb");if(!f)f=fopen(ROOT "active.bak","rb");if(!f)return;
 char magic[32],line[80];int loc=0,count=0,next=0;
 bool ok=fgets(magic,sizeof magic,f)&&!strcmp(magic,"VUD-ACTIVE-1\n")&&fgets(line,sizeof line,f)&&
  sscanf(line,"%d %d %d",&loc,&count,&next)==3&&loc>=0&&loc<3&&count>=0&&count<=PICK_MAX&&next>=0&&next<=count&&read_active_line(f,url);
 for(int i=0;ok&&i<count;i++)ok=read_active_line(f,batch_links[i]);
 fclose(f);
 if(!ok){url[0]=0;return;}
 location=loc;batch_count=count;batch_next=next;tree=count||shared_folder(url);
 queue_index=-1;for(int i=0;!count&&i<queued;i++)if(!strcmp(jobs[i].link,url)){queue_index=i;break;}
 paused=1;set_url(url);set_status("Descarga pendiente recuperada. Pulsa reproducir");
}
static int progress_cb(void*,uint64_t d,uint64_t t){
 pthread_mutex_lock(&lock);uint64_t now=sceKernelGetProcessTimeWide();
 // Folder listing callbacks do not represent downloaded payload.
 if(!tree||d||t){
  if(!sample_at||d<sample_prev){sample_at=now;sample_prev=d;rate=0;}else if(now-sample_at>=1000000){rate=(d-sample_prev)*1000000.0/(now-sample_at)/1048576.0;sample_prev=d;sample_at=now;}
  done=d;total=t;
 }
 int r=stop;pthread_mutex_unlock(&lock);return r;
}
static int tree_summary(uint64_t,uint64_t,unsigned,int,uint64_t);
static void tree_note(const char*,const char *file,unsigned finished,unsigned previous){
 char msg[210];
 if(file){pthread_mutex_lock(&lock);snprintf(current_file,sizeof current_file,"%s",file);pthread_mutex_unlock(&lock);}
 if(file)snprintf(msg,sizeof msg,"%u completos | %.145s",finished+previous,file);
 else snprintf(msg,sizeof msg,"Consultando subcarpeta | %u completos",finished+previous);
 set_status(msg);
}
static bool retryable(const char *msg){
 int code=0;
 return (sscanf(msg,"Error %d:",&code)==1&&(code==18||code==28||code==55||code==56||code==7||code==6||code==52||code==16||code==92||code==42))||
  (sscanf(msg,"Servidor HTTP %d",&code)==1&&(code==429||code>=500))||
  (sscanf(msg,"Carpeta no disponible (HTTP %d)",&code)==1&&(code==429||code>=500));
}
static int transfer_one(const char *link,char *name,char *msg,size_t cap,bool hint){
 int rc=-1;
 for(int i=0;i<=retries;i++){
  if(zip_stop()){snprintf(msg,cap,"En pausa");return -1;}
  if(i){
   char notice[80];snprintf(notice,sizeof notice,"Sin conexion: reintento %d de %d",i,retries);set_status(notice);pthread_mutex_lock(&lock);rate=0;sample_at=sample_prev=0;pthread_mutex_unlock(&lock);
   for(int wait=0;wait<(10<<(i-1))&&!zip_stop();wait++)sceKernelDelayThread(100000);
   if(zip_stop()){snprintf(msg,cap,"En pausa");return -1;}
  }
  if(shared_folder(link))rc=download_tree_resume_named(link,destination(),CA,progress_cb,tree_note,tree_summary,name,msg,cap);
  else rc=hint&&i==0&&*transfer_hint?download_file_preserve_hint(link,transfer_hint,destination(),name,CA,progress_cb,nullptr,msg,cap):download_file(link,destination(),name,nullptr,CA,progress_cb,nullptr,msg,cap);
  if(!rc||!retryable(msg))break;
 }
 if(!rc&&!note_server_history(link,name,shared_folder(link),location))mark("Could not record server history\n");
 return rc;
}
static void *transfer(void*){
 char msg[256]="Descarga completa";int rc=0;
 if(batch_count){
  for(int i=batch_next;i<batch_count;i++){
   pthread_mutex_lock(&lock);int interrupted=stop;done=total=0;rate=0;pthread_mutex_unlock(&lock);
   if(interrupted){rc=-1;snprintf(msg,sizeof msg,"Seleccion en pausa: %d/%d completos",batch_next,batch_count);break;}
   char notice[80];snprintf(notice,sizeof notice,"Seleccion: %d de %d",i+1,batch_count);set_status(notice);
   char name[181]={0};rc=transfer_one(batch_links[i],name,msg,sizeof msg,false);
   if(rc){char reason[160];snprintf(reason,sizeof reason,"%.150s",msg);snprintf(msg,sizeof msg,"%d/%d completos: %s",batch_next,batch_count,reason);break;}
   batch_next=i+1;
   if(!save_active()){rc=-1;snprintf(msg,sizeof msg,"No se pudo guardar avance de seleccion");break;}
  }
  if(!rc)snprintf(msg,sizeof msg,"Seleccion completa: %d elementos",batch_count);
 }else rc=transfer_one(url,resolved,msg,sizeof msg,true);
 mark(rc?"Transfer paused or failed; partial retained\n":"Transfer completed\n");
 pthread_mutex_lock(&lock);completed=rc==0?1:-1;running=0;rate=0;
 if(rc)snprintf(status,sizeof status,"%s",stop?"En pausa temporal":msg);
 else snprintf(status,sizeof status,"%s",msg);
 pthread_mutex_unlock(&lock);return nullptr;
}
static void start_transfer(){
 stop=0;completed=0;running=1;rate=0;sample_at=sample_prev=0;current_file[0]=resolved[0]=0;
 set_status("Conectando / preparando...");
 pthread_attr_t a;if(pthread_attr_init(&a)){running=0;paused=1;set_status("Error de hilo. Reanuda");return;}
 int rc=pthread_attr_setstacksize(&a,512*1024);if(!rc)rc=pthread_create(&worker,&a,transfer,nullptr);pthread_attr_destroy(&a);
 if(rc){running=0;paused=1;set_status("Error creando descarga. Reanuda");}else {joinable=1;paused=0;}
}
static void launch(const char *link,int idx){
 if(joinable||running||paused)return;
 if(!network_ok){set_status("Red no disponible");return;}
 if(!allowed_job(link,"")){set_status("Introduce un enlace HTTP / HTTPS");return;}
 if(link!=url){if(!normalize_public(link,url)){set_status("Enlace no compatible");return;}}
 transfer_hint[0]=0;
 if(!preview_busy&&preview_stamp&&preview_rc==0&&sceKernelGetProcessTimeWide()-preview_stamp<60000000&&!strcmp(link,preview_input))strcpy(transfer_hint,preview.direct);
 cancel_preview();batch_count=batch_next=0;tree=shared_folder(url);queue_index=idx;for(int q=0;queue_index<0&&q<queued;q++)if(!strcmp(jobs[q].link,link)||!strcmp(jobs[q].link,url))queue_index=q;done=total=0;
 if(!save_active()){set_status("No se pudo guardar la tarea; revisa almacenamiento");return;}
 start_transfer();
}
static void launch_selection(){
 if(!pick_count||joinable||running||paused||!network_ok)return;
 cancel_preview();transfer_hint[0]=0;batch_count=pick_count;batch_next=0;for(int i=0;i<batch_count;i++)strcpy(batch_links[i],picks[i]);
 strcpy(url,batch_links[0]);tree=1;queue_index=-1;done=total=0;
 if(!save_active()){batch_count=0;set_status("No se pudo guardar la seleccion");return;}
 start_transfer();
}
static void pause_resume(){
 if(discarding||cancel_modal)return;
 if(aux_task){set_status("Usa X roja para cancelar la preparacion; la instalacion final no se interrumpe");return;}
 pthread_mutex_lock(&lock);int active=running;if(active&&!stop){stop=2;rate=0;}pthread_mutex_unlock(&lock);
 if(active){set_status("Pausando temporalmente...");return;}
 if(paused&&!joinable&&network_ok){transfer_hint[0]=0;start_transfer();}
 else if(paused)set_status("Red no disponible o tarea pendiente");
}
static void cancel_modal_show(bool on){
 cancel_modal=on;
 const unsigned ids[]={vud_cancel_dialog_bg,vud_cancel_dialog_title,vud_cancel_dialog_sel,vud_cancel_keep,vud_cancel_delete,vud_cancel_back,vud_cancel_dialog_tip};
 for(unsigned id:ids)visible(id,on);
 if(on){
  label(vud_cancel_dialog_title,L"Cancelar descarga");
  label(vud_cancel_keep,L"Conservar progreso");
  label(vud_cancel_delete,L"Eliminar datos pendientes");
  label(vud_cancel_back,L"Volver");
  label(vud_cancel_dialog_tip,L"↑ ↓ Elegir  |  X Confirmar  |  CÍRCULO Volver");
 }
}
static void cancel_modal_move(int choice){
 cancel_choice=(choice+3)%3;
 if(auto *w=widget(vud_cancel_dialog_sel))w->SetPos(0,90-75*cancel_choice,0);
}
static void *discard_worker(void*){
 // Already published files are deliberately not touched. For a batch, only
 // the currently interrupted member has unpublished data.
 const char *link=batch_count?(batch_next<batch_count?batch_links[batch_next]:nullptr):url;
 int ok=!link||!*link||(shared_folder(link)?discard_tree_partial(link,destination()):discard_partial(link,destination(),1));
 pthread_mutex_lock(&lock);
 completed=ok?1:-1;running=0;rate=0;
 snprintf(status,sizeof status,"%s",ok?"Datos pendientes eliminados":"No se pudo verificar/eliminar el parcial; progreso conservado");
 pthread_mutex_unlock(&lock);return nullptr;
}
static void start_discard(){
 if(joinable||!paused||discarding)return;
 discard_requested=false;discarding=true;stop=0;completed=0;running=1;rate=0;set_status("Eliminando datos pendientes...");
 pthread_attr_t a;int rc=pthread_attr_init(&a);
 if(!rc){rc=pthread_attr_setstacksize(&a,512*1024);if(!rc)rc=pthread_create(&worker,&a,discard_worker,nullptr);pthread_attr_destroy(&a);}
 if(rc){running=0;discarding=false;set_status("No se pudo iniciar limpieza; progreso conservado");}
 else {joinable=1;paused=0;}
}
static void wifi_receiver();
static void accept_zip_destination(int);
static void cancel_modal_accept(){
 if(!cancel_modal)return;
 int choice=cancel_choice;cancel_modal_show(false);
 if(tool_modal){
  int kind=tool_modal;tool_modal=0;
  if(kind==1&&choice<2){aux_delete=choice==1;begin_aux(3);}
  else if(kind==2){if(choice==0){set_url(aux_direct.direct);focus_id=vud_action;set_status("Directo en URL; pulsa reproducir para descargar");}else if(choice==1)save_direct();}
  else if(kind==3){if(choice==0)wifi_receiver();else if(choice==1){set_url(aux_input);focus_id=vud_url;set_status("Edita el enlace o usa la descarga normal");}}
  else if(kind==4&&choice<2)accept_zip_destination(choice);
  return;
 }
 if(choice==0){
  if(paused&&!joinable)set_status("Progreso conservado. Pulsa reproducir");
  else keep_requested=true;
 }else if(choice==1){
  discard_requested=true;if(paused&&!joinable)start_discard();
 }else if(cancel_was_running){
  if(paused&&!joinable)pause_resume();
  else resume_requested=true;
 }
 cancel_was_running=false;
}
static void cancel_transfer(){
 if(discarding||cancel_modal)return;
 if(aux_task==3){pthread_mutex_lock(&lock);stop=3;pthread_mutex_unlock(&lock);set_status("Cancelando preparacion; si ya instala, espera el resultado");return;}
 pthread_mutex_lock(&lock);bool active=running;bool transfer=*url&&(active||joinable||paused);
 if(active){stop=transfer?2:3;rate=0;}
 pthread_mutex_unlock(&lock);
 if(transfer){
  cancel_was_running=active;cancel_choice=0;cancel_modal_show(true);cancel_modal_move(0);
 }else if(active)set_status("Cancelando operacion...");
}
/* A direct download, a folder and a restored checkpoint are visible in the
 * same list as pending jobs, without duplicating a running queued job. */
static bool queue_active(){return *url&&(joinable||paused);}
static int queue_count(){return queued+(queue_active()&&queue_index<0?1:0);}
static int queue_map(int displayed){
 if(!queue_active())return displayed;
 if(!displayed)return -1;
 int idx=displayed-1;
 if(queue_index>=0&&idx>=queue_index)idx++;
 return idx;
}
static void refresh_rows();static void refresh_footer();static void refresh_focus();static void refresh_placeholder();static void close_folder();
static bool folder_open(const char *,int);
static void layout_tab();static void change(int);
static void avatar_forget(const char *owner);
#include "github_ui.h"
#include "avatar_ui.h"
static float row_shift;
static ServerRecord menu_record;
static char local_base[900];static int local_count,local_loc,local_root_len;
static struct {char name[181];uint64_t size;bool folder;} local_items[200];
static bool menu_nested;
static bool inline_zip_matches(){
 return server_menu&&server_view==zip_ui_server&&!strcmp(menu_record.name,zip_name)&&
        !strcmp(menu_nested?local_base:paths[menu_record.loc],zip_base);
}
static bool inline_zip_active(){return inline_zip_matches()&&zip_active;}
static bool zip_picker,zip_pick_valid;
static char zip_pick_path[900],zip_pick_password[181],zip_pick_dirs[200][181];
static int zip_pick_count;
static void close_zip_picker(){zip_picker=false;zip_pick_valid=false;erase_secret(zip_pick_password,sizeof zip_pick_password);}
static void zip_pick_list(){
 zip_pick_count=0;zip_pick_valid=false;scroll=selected=0;focus_id=vud_server_search;
 SceUID fd=sceIoDopen(zip_pick_path);
 if(fd<0){set_status("No se pudo abrir el destino");return;}
 SceIoDirent d={};int got=0;
 while(zip_pick_count<200&&(got=sceIoDread(fd,&d))>0){
  if(!SCE_S_ISDIR(d.d_stat.st_mode)||!valid_name(d.d_name)||reserved_file(d.d_name)||!strncasecmp(d.d_name,"VUDX",4))continue;
  strcpy(zip_pick_dirs[zip_pick_count++],d.d_name);
 }
 sceIoDclose(fd);zip_pick_valid=got>=0;if(!zip_pick_valid){zip_pick_count=0;set_status("No se pudo leer el destino");return;}
 for(int i=1;i<zip_pick_count;i++){char name[181];strcpy(name,zip_pick_dirs[i]);int j=i;while(j>0&&strcasecmp(name,zip_pick_dirs[j-1])<0){strcpy(zip_pick_dirs[j],zip_pick_dirs[j-1]);j--;}strcpy(zip_pick_dirs[j],name);}
 scroll=selected=0;focus_id=zip_pick_count?srv_name[0]:vud_server_search;
}
static void open_zip_picker(const char *password=nullptr){
 if(joinable||folder_joinable)return;
 close_zip_picker();
 strcpy(zip_pick_path,"ux0:/");
 if(password)snprintf(zip_pick_password,sizeof zip_pick_password,"%s",password);
 zip_picker=true;zip_pick_list();layout_tab();refresh_rows();refresh_footer();refresh_focus();
}
static void zip_picker_up(){
 if(strlen(zip_pick_path)<=5){close_zip_picker();scroll=selected=0;focus_id=srv_name[0];}
 else {zip_pick_path[strlen(zip_pick_path)-1]=0;char *slash=strrchr(zip_pick_path,'/');if(slash)slash[1]=0;zip_pick_list();}
}
static int file_menu_count(){return inline_zip_active()?1:zip_picker?zip_pick_count:server_confirm?2:8;}
static void start_inline_zip(const char *password=nullptr,const char *dest=nullptr,bool direct=false){
 start_zip_at(menu_nested?local_base:paths[menu_record.loc],menu_record.name,password,dest,direct);
 if(zip_active&&joinable){zip_ui_server=server_view;scroll=selected=0;focus_id=srv_name[0];}
}

static void choose_zip_destination(){
 if(!zip_picker||!zip_pick_valid||joinable||folder_joinable){set_status("Elige una carpeta accesible");return;}
 tool_modal=4;cancel_modal_show(true);cancel_modal_move(0);
 label(vud_cancel_dialog_title,L"Extraer en esta carpeta");
 label(vud_cancel_keep,L"Extraer directamente");
 label(vud_cancel_delete,L"Crear carpeta del archivo");
 label(vud_cancel_back,L"Volver");
 ascii_label(vud_cancel_dialog_tip,zip_pick_path);
}
static void accept_zip_destination(int choice){
 if(!zip_picker||!zip_pick_valid||choice<0||choice>1)return;
 char dest[900];
 int n=choice==0?snprintf(dest,sizeof dest,"%s",zip_pick_path):snprintf(dest,sizeof dest,"%s%s.extraido",zip_pick_path,menu_record.name);
 if(n<0||n>=(int)sizeof dest){set_status("Destino demasiado largo");return;}
 start_inline_zip(zip_pick_password,dest,choice==0);
 if(zip_active&&joinable)close_zip_picker();
 layout_tab();refresh_rows();refresh_footer();refresh_focus();
}

static bool local_path(const char *name,char *out,size_t cap){
 return valid_name(name)&&!reserved_file(name)&&snprintf(out,cap,"%s%s",local_base,name)<(int)cap;
}
static void local_list(){
 local_count=0;SceUID fd=sceIoDopen(local_base);if(fd<0){set_status("No se pudo abrir la carpeta");return;}
 SceIoDirent d={};while(local_count<200&&sceIoDread(fd,&d)>0){
  if(!valid_name(d.d_name)||reserved_file(d.d_name))continue;
  auto &r=local_items[local_count++];strcpy(r.name,d.d_name);r.size=d.d_stat.st_size;r.folder=SCE_S_ISDIR(d.d_stat.st_mode);
 }sceIoDclose(fd);
}
static void local_enter(const char *name,int loc){
 char next[900];if(*local_base){if(!local_path(name,next,sizeof next-1))return;}else{
  if(loc<0||loc>=4||!valid_name(name)||snprintf(next,sizeof next-1,"%s%s",paths[loc],name)>=(int)sizeof next-1)return;
  local_loc=loc;
 }
 strcat(next,"/");if(!*local_base)local_root_len=strlen(next);
 strcpy(local_base,next);scroll=selected=0;local_list();
}
static void local_back(){
 int len=strlen(local_base);if(len<=local_root_len){local_base[0]=0;local_count=0;}
 else{local_base[len-1]=0;char *slash=strrchr(local_base,'/');if(slash)slash[1]=0;local_list();}scroll=selected=0;
}

static char search_term[181];
static int server_edit_mode=0;static bool server_edit_started;static uint64_t server_edit_deadline;
static int gh_filtered_at(int index){int n=0;for(int i=0;i<gh_count();i++){
 const char *name=gh_level?gh_cache[gh_level-1].items[i].name:gh_root_owner(i);
 if(name_contains(name,search_term)){if(n==index)return i;n++;}
 }return index<0?n:-1;
}
static int local_filtered_at(int index){int n=0;for(int i=0;i<local_count;i++)if(name_contains(local_items[i].name,search_term)){if(n==index)return i;n++;}return index<0?n:-1;}
static int favorite_filtered_at(int index){int n=0;for(int i=0;i<favorite_count;i++)if(name_contains(favorites[i].link,search_term)){if(n==index)return i;n++;}return index<0?n:-1;}
static void search_overlay(bool show){
 visible(vud_search_bg,show);visible(vud_search_title,show);visible(vud_server_edit,show);visible(vud_search_tip,show);
 if(!show)visible(vud_server_subtitle,server_view>=0);
}
static void start_server_edit(int mode,const char *content){
 if(!server_box||server_edit_mode)return;server_edit_mode=mode;server_edit_started=false;
 server_edit_deadline=sceKernelGetProcessTimeWide()+2000000;
 wchar_t text[181];size_t i=0;
 if(mode==3){
  // The online query may contain Unicode display names; start with an
  // empty field on a new search rather than mis-decoding an old query.
 }else for(;content[i]&&i<180;i++)text[i]=(unsigned char)content[i];
 text[i]=0;
 label(vud_search_title,mode==3?L"Buscar usuarios de GitHub":mode==1?L"Buscar":mode==4?L"Contrasena del archivo":L"Renombrar archivo");
 label(vud_search_tip,mode==3?L"Nombre o usuario (@). Vacío para ver perfiles guardados.":mode==1?L"Escribe un nombre y confirma. Vacío para mostrar todo.":mode==4?L"Introduce la clave. Vacio para cancelar. No se guarda.":L"Escribe el nuevo nombre del archivo.");
 search_overlay(true);server_box->SetString(paf::wstring(text));server_box->BeginEdit();
}
static void poll_server_edit(){
 if(!server_edit_mode||!server_box)return;
 if(server_box->IsEditing()){server_edit_started=true;return;}
 if(!server_edit_started){
  if(sceKernelGetProcessTimeWide()<server_edit_deadline)return;
  if(server_edit_mode==4)server_box->SetString(paf::wstring(L""));server_edit_mode=0;search_overlay(false);set_status("No se pudo abrir el teclado");return;
 }
 paf::wstring w;server_box->GetString(w);char value[181]={};bool ok=w.length()<sizeof value;
 int mode=server_edit_mode;server_edit_mode=0;search_overlay(false);
 size_t bytes=0;
 for(size_t i=0;ok&&i<w.length();i++){
  unsigned c=(unsigned)w.c_str()[i]&0xffff;
  if(mode==3){
   if(c>=0xd800&&c<=0xdbff&&i+1<w.length()){
    unsigned low=(unsigned)w.c_str()[++i]&0xffff;
    if(low<0xdc00||low>0xdfff){ok=false;break;}
    c=0x10000+((c-0xd800)<<10)+(low-0xdc00);
   }
   ok=title_char(value,&bytes,c);
  }else if(c<32||c>126)ok=false;else value[bytes++]=(char)c;
 }
 value[bytes]=0;
 if(mode==4){
  server_box->SetString(paf::wstring(L""));
  if(ok&&*value&&!joinable&&!folder_joinable&&archive_name(menu_record.name)){
   open_zip_picker(value);
  }else set_status("Extraccion con clave cancelada o clave no valida");
  erase_secret(value,sizeof value);return;
 }
 if(!ok){set_status("Texto no compatible o demasiado largo");return;}
 if(mode==3){
  if(strstr(value,"://")||strchr(value,'/')){set_status("Pega los enlaces en la pestaña Descargas");return;}
  search_term[0]=0;gh_search_start(value);layout_tab();
 }
 else if(mode==1){strcpy(search_term,value);scroll=selected=0;set_status(*value?"Filtro aplicado":"Filtro retirado");} else if(mode==2){
  if(joinable||paused||!valid_name(value)||reserved_file(value)){set_status("Nombre no valido o tarea activa");return;}
  char oldpath[512],newpath[512];ServerRecord next=menu_record;strcpy(next.name,value);SceIoStat st={};
  if(!record_path(menu_record,oldpath,sizeof oldpath)||!record_path(next,newpath,sizeof newpath)||sceIoGetstat(newpath,&st)>=0){set_status("El nombre ya existe o no es valido");return;}
  pthread_mutex_lock(&history_lock);int idx=0;for(;idx<server_count;idx++)if(server_records[idx].loc==menu_record.loc&&!strcmp(server_records[idx].name,menu_record.name))break;
  if(idx<server_count&&sceIoRename(oldpath,newpath)>=0){server_records[idx]=next;menu_record=next;if(!save_server_history())set_status("Renombrado; no se guardo historial");else set_status("Archivo renombrado");}
  else set_status("No se pudo renombrar");pthread_mutex_unlock(&history_lock);
 }
 refresh_rows();refresh_focus();
}

static int server_rows(){return server_view>=0?5:3;}
static int server_stride(){return server_view>=0?64:folder_mode||tab==3?84:100;}
static bool profiles_view(){return server_view==2&&github_tab;}
static int gh_marked(const char *link){for(int i=0;i<pick_count;i++)if(!strcmp(picks[i],link))return i;return -1;}
static void gh_toggle_mark(){
 int idx=gh_filtered_at(scroll+selected);if(gh_level!=3||idx<0||gh_joinable)return;
 const char *u=gh_cache[2].items[idx].url;int at=gh_marked(u);
 if(at>=0){for(int i=at+1;i<pick_count;i++)strcpy(picks[i-1],picks[i]);pick_count--;}
 else if(pick_count<PICK_MAX)strcpy(picks[pick_count++],u);
 char msg[80];snprintf(msg,sizeof msg,"%d archivos marcados",pick_count);set_status(msg);
}
static void gh_enqueue_marked(){
 if(!pick_count){set_status("Marca archivos con CUADRADO");return;}
 int old=queued;
 for(int i=0;i<pick_count;i++){
  bool duplicate=false;for(int j=0;j<queued;j++)if(!strcmp(jobs[j].link,picks[i]))duplicate=true;
  if(duplicate)continue;if(queued>=QUEUE_MAX){queued=old;set_status("No cabe la seleccion en cola");return;}
  strcpy(jobs[queued].link,picks[i]);jobs[queued++].file[0]=0;
 }
 if(!save_queue()){queued=old;set_status("No se pudo guardar la cola");return;}
 pick_count=0;set_status("Seleccion GitHub agregada a cola");
}

static bool server_feedback_ready;
static uint64_t last_history_sync;
static void feedback(int kind){if(sounds&&server_feedback_ready)Framework::Instance()->PlayCommonSE(kind,0.65f,false);}
static void open_server(int id,bool profiles=false){
 sync_server_history(id);last_history_sync=sceKernelGetProcessTimeWide();gh_cancel();gh_search_clear();server_view=id;close_zip_picker();server_menu=server_confirm=false;pick_count=0;search_term[0]=local_base[0]=0;github_tab=profiles;gh_level=0;scroll=selected=0;tab=0;focus_id=id==2?(profiles?vud_server_profiles:vud_server_history):srv_name[0];
 set_status("Listo");layout_tab();refresh_rows();refresh_footer();refresh_placeholder();refresh_focus();
}
static void server_subtab(bool profiles){if(server_view==2&&(!server_menu&&github_tab!=profiles)){open_server(2,profiles);}}
static void server_hide_rows(){
 for(int i=0;i<5;i++){visible(srv_name[i],false);visible(srv_info[i],false);for(int k=0;k<5;k++)visible(srv_icons[k][i],false);visible(avatar_widgets[i],false);}
}
static void server_position(){
 for(int i=0;i<5;i++){float y=102-i*64+row_shift;
  if(auto *w=widget(srv_name[i]))w->SetPos(112,zip_picker?y:y+10,0);
  if(auto *w=widget(srv_info[i]))w->SetPos(112,y-12,0);
  for(int k=0;k<5;k++)if(auto *w=widget(srv_icons[k][i]))w->SetPos(-258,y,0);if(auto *w=widget(avatar_widgets[i]))w->SetPos(-258,y,0);
 }
}
static const char *const menu_names[]={"Extraer archivo comprimido","Comprobar tamano","Informacion","Renombrar","Guardar enlace en favoritos","Volver a descargar","Eliminar archivo","Extraer con contrasena"};
static const char *const menu_details[]={"ZIP, 7z, RAR, TAR | conserva el original","Comprueba los bytes registrados","Ubicacion y tamano del archivo","Cambia el nombre sin sobrescribir","Conserva el enlace original","Anade el enlace a la cola","Solicita confirmacion","ZIP cifrado compatible; no guarda clave"};
static void server_refresh(){
 bool extracting=inline_zip_active();
 visible(vud_cancel,extracting);
 if(extracting){if(auto *w=widget(vud_cancel))w->SetPos(420,102,0);label(vud_cancel,L"×");}
 for(int i=0;i<6;i++)visible(server_headers[i],i==server_view);
 ascii_label(vud_server_title,zip_picker?"Destino de extraccion":server_names[server_view]);bool gh=server_view==2;
 visible(vud_server_profiles,zip_picker||(gh&&!server_menu));visible(vud_server_history,gh&&!server_menu);visible(vud_server_underline,gh&&!server_menu);visible(vud_server_lr,gh&&!server_menu);
 label(vud_server_profiles,zip_picker?L"Atrás":L"Perfiles");label(vud_server_history,L"Descargas");label(vud_server_lr,L"L / R  Cambiar sección");
 if(auto *w=widget(vud_server_underline))w->SetPos(github_tab?-155:28,132,0);
 int count=server_menu?file_menu_count():profiles_view()?gh_filtered_at(-1):*local_base?local_filtered_at(-1):history_at(server_view,-1,nullptr,search_term);
 char line[300];if(zip_picker)snprintf(line,sizeof line,"%.250s",zip_pick_path);else if(server_menu)snprintf(line,sizeof line,"%s",menu_record.name);
 else if(profiles_view()&&gh_level)snprintf(line,sizeof line,"%.38s%s%.100s  /  %s",gh_owner,gh_level>1?"/":"",gh_level>1?gh_repo:"",gh_level==1?"Repositorios":gh_level==2?"Versiones":"Archivos");
 else if(*local_base)snprintf(line,sizeof line,"%.230s",local_base);
 else if(profiles_view()&&gh_search_active)snprintf(line,sizeof line,"%d perfiles encontrados | CUADRADO guardar",count);
 else if(profiles_view())snprintf(line,sizeof line,"%d perfiles guardados",count);
 else {uint64_t bytes=history_bytes(server_view);snprintf(line,sizeof line,"%d descargas  |  %.1f MiB en archivos",count,bytes/1048576.);}
 if(*search_term&&!server_menu)snprintf(line,sizeof line,"%d resultados | %.160s",count,search_term);if(!server_edit_mode)ascii_label(vud_server_subtitle,line);visible(vud_server_empty,!count);visible(vud_server_search,zip_picker||!server_menu);label(vud_server_search,zip_picker?L"Extraer aquí":L"Buscar");
 if(auto *w=widget(vud_server_search)){w->SetSize(zip_picker?160:110,40,0);w->SetPos(zip_picker?360:392,server_view<0&&tab==3?199:151,0);}
 if(zip_picker&&!count)label(vud_server_empty,zip_pick_valid?L"Carpeta vacía":L"No se pudo abrir la carpeta");
 else if(!count&&profiles_view()&&!gh_level&&gh_search_active){
  if(gh_joinable)label(vud_server_empty,L"Buscando usuarios en GitHub...");
  else if(*gh_search_error)ascii_label(vud_server_empty,gh_search_error);
  else label(vud_server_empty,L"No se encontraron usuarios");
 }else if(!count&&*search_term)label(vud_server_empty,L"No hay resultados para esta búsqueda");
 else if(!count)label(vud_server_empty,profiles_view()?(gh_joinable?L"Consultando GitHub…":gh_level?L"No hay elementos disponibles":L"Usa Buscar para encontrar usuarios públicos"):*local_base?L"Carpeta vacía":L"Aún no hay descargas completadas");
 for(int i=0;i<5;i++){int idx=scroll+i;bool show=idx<count;int icon=-1;bool avatar=false;visible(srv_name[i],show);visible(srv_info[i],show&&!zip_picker);
  if(show){
   if(inline_zip_active()){
    {uint64_t bytes;double speed;int cancelled;pthread_mutex_lock(&lock);bytes=done;speed=rate;cancelled=stop;pthread_mutex_unlock(&lock);
     label(srv_name[i],cancelled?L"Cancelando extracción…":L"Extrayendo archivo…");snprintf(line,sizeof line,"%.1f MiB extraidos | %.2f MiB/s",bytes/1048576.,speed);ascii_label(srv_info[i],line);icon=1;
    }
   }else if(zip_picker){
    icon=1;ascii_label(srv_name[i],zip_pick_dirs[idx]);
   }else if(server_menu&&!server_confirm&&inline_zip_matches()&&zip_ui_result&&idx==0){
    label(srv_name[i],zip_ui_result>0?L"Abrir carpeta extraída":L"Reintentar extracción");ascii_label(srv_info[i],zip_ui_result>0?zip_output:zip_ui_report);icon=zip_ui_result>0?1:0;
   }else if(server_menu){ascii_label(srv_name[i],server_confirm?(idx==0?"Cancelar":"Eliminar definitivamente"):(idx==0&&vpk_name(menu_record.name)?"Instalar VPK":menu_names[idx]));ascii_label(srv_info[i],server_confirm?(idx==0?"Conservar el archivo":"Elimina el archivo seleccionado"):(idx==0&&vpk_name(menu_record.name)?"Ver nombre, version y confirmar":menu_details[idx]));}
   else if(profiles_view()){int at=gh_filtered_at(idx);if(at<0)continue;if(!gh_level){
      const char *owner=gh_root_owner(at);icon=3;avatar=!gh_search_active&&avatar_draw(i,owner);ascii_label(srv_name[i],owner);
      if(gh_search_active){snprintf(line,sizeof line,"%s | %s",gh_root_info(at),avatar_saved(owner)?"Guardado":"CUADRADO: guardar");ascii_label(srv_info[i],line);}
      else label(srv_info[i],L"Perfil público");
     }
    else {auto &it=gh_cache[gh_level-1].items[at];icon=gh_level==1?2:gh_level==2?4:0;
     if(gh_level==3&&gh_marked(it.url)>=0){snprintf(line,sizeof line,"[x] %.180s",it.name);ascii_label(srv_name[i],line);}else ascii_label(srv_name[i],it.name);
     if(gh_level==3&&history_link_seen(it.url,false)){snprintf(line,sizeof line,"%s | Descargado antes",it.info);ascii_label(srv_info[i],line);}
     else if(gh_level==2){char prefix[512],repo_prefix[256];size_t n=strcspn(it.info,"|");while(n&&it.info[n-1]==' ')n--;
       snprintf(repo_prefix,sizeof repo_prefix,"https://github.com/%s/%s/releases/download/",gh_owner,gh_repo);snprintf(prefix,sizeof prefix,"%s%.*s/",repo_prefix,(int)n,it.info);
       if(history_link_seen(prefix,true)){snprintf(line,sizeof line,"%.180s | Descargada antes",it.info);ascii_label(srv_info[i],line);}
       else if(at==0&&history_link_seen(repo_prefix,true)){snprintf(line,sizeof line,"%.180s | Version no descargada",it.info);ascii_label(srv_info[i],line);}
       else ascii_label(srv_info[i],it.info);
     }else ascii_label(srv_info[i],it.info);}}
   else if(*local_base){int at=local_filtered_at(idx);if(at>=0){auto &r=local_items[at];icon=r.folder?1:0;ascii_label(srv_name[i],r.name);if(r.folder)label(srv_info[i],L"Carpeta");else {snprintf(line,sizeof line,"%.1f MiB",r.size/1048576.);ascii_label(srv_info[i],line);}}}
   else {ServerRecord r;if(history_at(server_view,idx,&r,search_term)){icon=r.folder?1:0;ascii_label(srv_name[i],r.name);if(r.folder)snprintf(line,sizeof line,"Carpeta%s",*r.link?"":" | Origen no registrado");else snprintf(line,sizeof line,"%.1f MiB%s",r.size/1048576.,*r.link?"":" | Origen no registrado");ascii_label(srv_info[i],line);}}
  }
  visible(avatar_widgets[i],show&&avatar);for(int k=0;k<5;k++)visible(srv_icons[k][i],show&&k==icon&&!avatar);
 }
}
static void server_action(int idx){
 if(server_menu){
  if(inline_zip_active())return;
  if(zip_picker){
   if(idx<0||idx>=zip_pick_count)return;
   size_t n=strlen(zip_pick_path),m=strlen(zip_pick_dirs[idx]);if(n+m+2>=sizeof zip_pick_path){set_status("Ruta demasiado larga");return;}
   strcat(zip_pick_path,zip_pick_dirs[idx]);strcat(zip_pick_path,"/");zip_pick_list();
   layout_tab();refresh_rows();refresh_footer();refresh_focus();return;
  }
  if(!server_confirm&&inline_zip_matches()&&zip_ui_result>0&&idx==0){
   SceIoStat output_stat={};if(!*zip_output||sceIoGetstat(zip_output,&output_stat)<0||!SCE_S_ISDIR(output_stat.st_mode)){zip_ui_result=0;set_status("La carpeta extraida ya no existe");refresh_rows();return;}
   if(strlen(zip_output)+2>=sizeof local_base){set_status("Carpeta extraida: abre su ruta con VitaShell");return;}
   server_menu=false;server_confirm=false;
   local_loc=4;
   snprintf(local_base,sizeof local_base,"%s%s",zip_output,zip_output[strlen(zip_output)-1]=='/'?"":"/");local_root_len=strlen(local_base);scroll=selected=0;local_list();
   search_term[0]=0;focus_id=srv_name[0];layout_tab();refresh_rows();refresh_footer();refresh_focus();return;
  }
  char path[900];if(!(menu_nested?local_path(menu_record.name,path,sizeof path):record_path(menu_record,path,sizeof path)))return;
  if(server_confirm){
   if(idx==1&&!menu_record.folder&&!joinable&&!paused){
    pthread_mutex_lock(&history_lock);
    int i=0;for(;i<server_count;i++)if(server_records[i].loc==menu_record.loc&&!strcmp(server_records[i].name,menu_record.name))break;
    if(i<server_count&&!sceIoRemove(path)){::memmove(server_records+i,server_records+i+1,(--server_count-i)*sizeof(ServerRecord));save_server_history();set_status("Archivo eliminado");}else set_status("No se pudo eliminar");
    pthread_mutex_unlock(&history_lock);
   }
   server_confirm=false;server_menu=false;scroll=selected=0;layout_tab();refresh_rows();return;
  }
  if(idx==0){if(joinable||folder_joinable){set_status("Termina la tarea actual");return;}
   if(vpk_name(menu_record.name)){start_vpk_check(menu_nested?local_base:paths[menu_record.loc],menu_record.name);return;}
   if(menu_record.folder||!archive_name(menu_record.name)){set_status("Selecciona ZIP, 7z, RAR o TAR");return;}open_zip_picker();}
  else if(idx==7){if(joinable||folder_joinable||!archive_name(menu_record.name)){set_status("Selecciona un comprimido sin tarea activa");return;}start_server_edit(4,"");}
  else if(idx==1){SceIoStat st={};if(menu_record.folder)set_status("Comprobacion individual de archivos solamente");else if(sceIoGetstat(path,&st)<0)set_status("Archivo no encontrado");else set_status((uint64_t)st.st_size==menu_record.size?"Tamano correcto (no verifica hash)":"Tamano distinto al registrado");}
  else if(idx==2){char msg[256];snprintf(msg,sizeof msg,"%.175s | %.2f MiB",path,menu_record.size/1048576.);set_status(msg);}
  else if(idx==3){if(menu_nested)set_status("Renombra dentro de carpetas desde VitaShell");else start_server_edit(2,menu_record.name);}
  else if(idx==4){if(!*menu_record.link){set_status("No hay enlace original");return;}set_status(favorite_add(menu_record.link));}
  else if(idx==5){if(!*menu_record.link){set_status("No hay enlace original");return;}set_url(menu_record.link);change(0);set_status("Elige otro destino en Ajustes para no sobrescribir");return;}
  else if(idx==6){if(menu_nested){set_status("Elimina dentro de carpetas desde VitaShell");return;}if(menu_record.folder){set_status("Elimina carpetas desde VitaShell");return;}if(joinable||paused){set_status("Termina la tarea actual");return;}server_confirm=true;scroll=selected=0;focus_id=srv_name[0];}
 }else if(profiles_view()){int at=gh_filtered_at(idx);search_term[0]=0;gh_row(at,1);layout_tab();}
 else if(*local_base){int at=local_filtered_at(idx);if(at>=0){auto &r=local_items[at];if(r.folder){local_enter(r.name,local_loc);search_term[0]=0;}else{menu_record={};menu_record.loc=local_loc;menu_record.size=r.size;strcpy(menu_record.name,r.name);menu_nested=true;server_menu=true;server_confirm=false;scroll=selected=0;layout_tab();}}}
 else if(history_at(server_view,idx,&menu_record,search_term)){
  if(history_missing(menu_record)){sync_server_history(server_view);scroll=selected=0;focus_id=srv_name[0];set_status("Archivo eliminado o movido");refresh_rows();refresh_focus();return;}
  if(menu_record.folder){
  if(menu_record.loc==4){if(!record_path(menu_record,local_base,sizeof local_base-1))return;if(local_base[strlen(local_base)-1]!='/')strcat(local_base,"/");local_loc=4;local_root_len=strlen(local_base);scroll=selected=0;local_list();}
  else local_enter(menu_record.name,menu_record.loc);
  search_term[0]=0;}else{menu_nested=false;server_menu=true;server_confirm=false;scroll=selected=0;focus_id=srv_name[0];layout_tab();}}
 refresh_rows();refresh_focus();refresh_footer();
}

static void position_rows(bool reset){
 const bool downloads=tab==0&&!folder_mode&&server_view<0;
 if(server_view>=0){server_position();return;}

 for(int i=0;i<3;i++){
  float y=row_shift+(folder_mode?73.5f:downloads?-57.5f:tab==3?139.f:127.5f)-i*(folder_mode||tab==3?84:100);
  unsigned ids[]={row_id[i],row_icon[i],row_name[i],row_info[i],move_id[i],play_id[i],remove_id[i],selection_mark[i]};
  float xs[]={86,-258,10,7.5f,289.5f,353.5f,419,-290};float dy[]={0,.5f,11,-10.5f,0,0,0,0};
  if(tab==4){xs[2]=-40;xs[3]=-42;xs[5]=345;dy[2]=14;dy[3]=-14;}
  else if(!folder_mode&&(tab==2||(tab==3&&!github_tab)))dy[2]=0;
  for(int k=0;k<8;k++){auto *w=widget(ids[k]);if(w){if(reset&&k==5)w->SetSize(tab==4?160:53,40,0);w->SetPos(xs[k],y+dy[k],0);}}
  if(reset)label(play_id[i],tab==4?L"Cambiar":L"▶");
 }
}
static void layout_tab(){
 const bool downloads=tab==0&&!folder_mode&&server_view<0;
 const unsigned transfer_widgets[]={vud_section,vud_file_picture,vud_folder_picture,vud_file_icon,vud_filename,vud_provider,vud_detail,vud_track,vud_fill,vud_percent,vud_action,vud_action_play_icon,vud_action_pause_icon,vud_cancel};
 for(unsigned id:transfer_widgets)visible(id,downloads);if(auto *w=widget(vud_cancel))w->SetPos(420.5f,70.5f,0);label(vud_cancel,L"X");visible(vud_folder_picture,downloads&&tree);visible(vud_file_picture,downloads&&!tree);visible(vud_action_play_icon,downloads&&!running);visible(vud_action_pause_icon,downloads&&running);visible(vud_active_border,false);visible(vud_active_card,false);visible(vud_footer_bg,false);
 visible(vud_direct,downloads);visible(vud_url,downloads);visible(vud_url_placeholder,false);visible(vud_add,downloads);visible(vud_qr,downloads);visible(vud_favorite,downloads);
 visible(vud_plus_icon,downloads);visible(vud_qr_icon,downloads);visible(vud_favorite_icon,downloads);
 if(auto *w=widget(vud_add)){w->SetSize(50,38,0);w->SetPos(293,199,0);}
 const unsigned servers[]={vud_servers_title,srv_drive,vud_server_drive,info_drive,srv_media,vud_server_media,info_media,srv_github,vud_server_github,info_github,srv_archive,vud_server_archive,info_archive,srv_gofile,vud_server_gofile,info_gofile,srv_http,vud_server_http,info_http};for(unsigned id:servers)visible(id,downloads);
 const unsigned folders[]={vud_folder_heading,vud_folder_path,vud_folder_all,vud_folder_enqueue,vud_folder_back};for(unsigned id:folders)visible(id,folder_mode);
 search_overlay(server_edit_mode!=0);visible(vud_server_search,server_view>=0&&(zip_picker||!server_menu)||tab==3);label(vud_server_search,zip_picker?L"Extraer aquí":L"Buscar");if(auto *w=widget(vud_server_search)){w->SetSize(zip_picker?160:110,40,0);w->SetPos(zip_picker?360:392,151,0);}
 visible(vud_queue_title,server_view<0&&!downloads&&!folder_mode);
 const unsigned legacy_gh[]={vud_fav_links,vud_fav_github,vud_gh_back,vud_gh_prev,vud_gh_next,vud_gh_context};for(unsigned id:legacy_gh)visible(id,false);
 visible(tab_files,false);visible(vud_nav_files,false);
 for(int i=0;i<5;i++)if(i!=2)if(auto *w=widget(tabs[i]))w->SetActivate(!folder_mode);
 for(int i=0;i<6;i++)visible(server_headers[i],server_view==i);
 visible(vud_server_title,server_view>=0);visible(vud_server_subtitle,server_view>=0);
 if(server_view<0){server_hide_rows();unsigned ids[]={vud_server_profiles,vud_server_history,vud_server_underline,vud_server_lr,vud_server_empty};for(unsigned id:ids)visible(id,false);}
 else for(int i=0;i<3;i++){unsigned ids[]={row_id[i],row_name[i],row_info[i],row_icon[i],move_id[i],play_id[i],remove_id[i],selection_mark[i]};for(unsigned id:ids)visible(id,false);}
 auto *heading=widget(vud_queue_title);if(heading)heading->SetPos(87,downloads?-13:198,0);
 row_shift=0;position_rows(true);
}
static void refresh_rows();
static void refresh_footer();
static void animate_tab(){}
static void change(int n){if(inbox_active){clear_inbox_state();native_inbox_close();}if(folder_mode)close_folder();if(server_view>=0)gh_cancel();gh_search_clear();server_view=-1;close_zip_picker();server_menu=server_confirm=false;pick_count=0;search_term[0]=local_base[0]=0;github_tab=false;if(n==2)n=3;tab=(n+5)%5;focus_id=tabs[tab];scroll=0;selected=0;layout_tab();animate_tab();label(vud_add,L"");refresh_rows();refresh_footer();refresh_placeholder();refresh_focus();}
static void tab_cb(int32_t,ui::Handler*,ui::Event*,void *p){change((int)(intptr_t)p);}
static bool editing(){return server_edit_mode||(box&&box->IsEditing())||(server_box&&server_box->IsEditing());}
static int list_count(){if(server_view>=0)return server_menu?file_menu_count():profiles_view()?gh_filtered_at(-1):*local_base?local_filtered_at(-1):history_at(server_view,-1,nullptr,search_term);
 return folder_mode?(folder_ready?folder_page.count:0):tab==1?queue_count():tab==3?favorite_filtered_at(-1):tab==4?VUD_SETTINGS_COUNT:0;}
struct Target{unsigned id;int x,y,w;int row;};
static int targets(Target *a){
 int n=0;
 auto put=[&](unsigned id,int x,int y,int w,int row=-1){a[n++]={id,x,y,w,row};};
 if(!folder_mode)for(int i=0;i<5;i++)if(i!=2)put(tabs[i],85,194+(i>2?i-1:i)*44,145);
 if(server_view>=0){if(inline_zip_active()){put(srv_name[0],530,170,660,0);put(vud_cancel,900,170,55,0);return n;}if(zip_picker){put(vud_server_profiles,325,121,170);put(vud_server_search,840,121,160);for(int i=0;i<5&&scroll+i<list_count();i++)put(srv_name[i],566,170+i*64,744,i);return n;}if(server_view==2&&!server_menu){put(vud_server_profiles,325,121,170);put(vud_server_history,508,121,170);}if(!server_menu){put(vud_server_search,872,121,110);}for(int i=0;i<5&&scroll+i<list_count();i++)put(srv_name[i],566,170+i*64,744,i);return n;}
 if(folder_mode){put(vud_folder_all,314,137,244);put(vud_folder_enqueue,562,137,230);put(vud_folder_back,808,137,240);}
 else{
  if(tab==0){put(vud_url,464,73,548);put(vud_add,773,73,58);put(vud_qr,835,73,56);put(vud_favorite,897,73,56);}
  if(tab==3)put(vud_server_search,872,73,110);
  if(tab==0){put(vud_direct,817,123,210);put(vud_action,829,202,65);put(vud_cancel,900,202,55);for(int i=0;i<6;i++)put(server_ids[i],312+(i%3)*250,336+(i/3)*71,244);}

 }
 int count=list_count();
 for(int i=0;i<3&&scroll+i<count;i++){
  int y=(folder_mode?198:tab==3?133:144)+i*(folder_mode||tab==3?84:100);
  if(tab==4){put(row_name[i],440,y,480,i);put(play_id[i],825,y,160,i);continue;}
  put(row_name[i],490,y,484,i);
  if(folder_mode){put(move_id[i],770,y,53,i);put(play_id[i],834,y,53,i);}else if(tab==2||tab==4)put(play_id[i],834,y,53,i);
  else if(tab==1||tab==3){if(tab==1&&queue_map(scroll+i)>=0)put(move_id[i],770,y,53,i);put(play_id[i],834,y,53,i);if(tab!=3||!github_tab||!gh_level)put(remove_id[i],899,y,56,i);}
 }
 return n;
}
static void refresh_focus(){
 if(editing())return;
 Target a[32];int n=targets(a),index=-1;
 for(int i=0;i<n;i++)if(a[i].id==focus_id){index=i;break;}
 if(index<0&&n){index=0;focus_id=a[0].id;}
 if(index>=0&&a[index].row>=0)selected=a[index].row;
 if(index>=0){
  const Target &t=a[index];
  float x=t.x-480.f,y=272.f-t.y+(t.row>=0?row_shift:0.f);
  float w=t.w,h=t.x==85?44.f:t.row>=0&&t.w>200?(server_view>=0?58.f:48.f):44.f;
  static float px=-9999,py=-9999,pw=-1,ph=-1;
  if(x!=px||y!=py||w!=pw||h!=ph){if(auto *sel=widget(vud_selected_tab)){sel->SetSize(w,h,0);sel->SetPos(x,y,0);}px=x;py=y;pw=w;ph=h;}
 }
}
static void move_focus(int dx,int dy){
 Target a[32];int n=targets(a),at=-1;
 for(int i=0;i<n;i++)if(a[i].id==focus_id){at=i;break;}
 if(at<0){refresh_focus();return;}
 Target cur=a[at];
 if(dy&&cur.row>=0&&((dy>0&&cur.row==server_rows()-1&&scroll+server_rows()<list_count())||(dy<0&&cur.row==0&&scroll>0))){
  scroll+=dy;row_shift=0;position_rows(false);refresh_rows();return;
 }
 int best=-1,best_score=0x7fffffff;
 for(int i=0;i<n;i++){
  if(i==at)continue;
  int x=a[i].x-cur.x,y=a[i].y-cur.y;
  int primary=dx?x*dx:y*dy,side=dx?abs(y):abs(x);
  if(primary<=0)continue;
  // Prefer same column/row; do not jump to sidebar while scrolling rows.
  if(dy&&cur.row>=0&&a[i].x==85)continue;
  if(dx&&abs(y)>55&&cur.row>=0&&a[i].row>=0)continue;
  int score=primary+side*5;
  if(score<best_score){best=i;best_score=score;}
 }
 if(best>=0){focus_id=a[best].id;refresh_focus();}else if(dy>0&&profiles_view()&&gh_has_more())gh_next(1);
}
static void edit_cb(int32_t,ui::Handler*,ui::Event*,void*){if(box&&server_view<0&&!folder_mode&&tab==0){visible(vud_url_placeholder,false);box->BeginEdit();}}
static bool open_github_input(const char *link){
 char owner[40],repo[101];int kind=github_input_target(link,owner,repo);
 if(!kind)return false;
 if(gh_joinable){set_status("Espera la consulta actual");return true;}
 bool saved=add_profile(owner);
 open_server(2,true);set_url(link);if(kind==2||!saved){gh_open_owner(owner,repo);layout_tab();}else set_status("Perfil GitHub guardado");refresh_rows();refresh_focus();return true;
}
static void add_cb(int32_t,ui::Handler*,ui::Event*,void*){
 if(folder_mode||tab!=0||server_view>=0)return;char link[URL_CAP];if(!read_url(link)){set_status("Enlace invalido");return;}
 if(open_github_input(link))return;
 if(shared_folder(link)){folder_open(link,-1);return;}
 if(enqueue(link,"")){set_status("Enlace agregado a cola");set_url("");}
 else set_status("Enlace invalido, repetido o cola llena");
}
static void action_cb(int32_t,ui::Handler*,ui::Event*,void*){
 if(tab!=0||server_view>=0||folder_mode||(box&&box->IsEditing()))return;
 if(joinable||paused){pause_resume();return;}
 char link[URL_CAP];if(read_url(link)){if(open_github_input(link))return;if(shared_folder(link))folder_open(link,-1);else launch(link,-1);}else set_status("Introduce un enlace valido");
}
static void cancel_cb(int32_t,ui::Handler*,ui::Event*,void*){if(tab==0&&server_view<0&&!folder_mode)cancel_transfer();}
static void favorite_cb(int32_t,ui::Handler*,ui::Event*,void*){
 if(tab!=0||server_view>=0||folder_mode||editing())return;
 char link[URL_CAP];favorite_notice=read_url(link)?favorite_add(link):"Introduce un enlace valido";
 favorite_notice_until=sceKernelGetProcessTimeWide()+4500000;
}
static bool scan_active=false,scan_canceling=false,qr_menu_active=false;
static int qr_choice=0;
static void qr_menu_show(bool on){
 qr_menu_active=on;
 const unsigned ids[]={vud_qr_menu_bg,vud_qr_menu_title,vud_qr_menu_sel,vud_qr_scan_choice,vud_qr_wifi_choice,vud_qr_menu_tip};
 for(unsigned id:ids)visible(id,on);
 if(on){
  label(vud_qr_menu_title,L"Recibir enlace");
  label(vud_qr_scan_choice,L"Escanear con la cámara de la Vita");
  label(vud_qr_wifi_choice,L"Recibir enlace desde el celular");
  label(vud_qr_menu_tip,L"↑ ↓ Elegir   |   X Abrir   |   CÍRCULO Atrás");
  if(auto *w=widget(vud_qr_menu_sel))w->SetPos(0,qr_choice?-2:77,0);
 }
}
static void qr_menu_move(int choice){
 qr_choice=choice; if(auto *w=widget(vud_qr_menu_sel))w->SetPos(0,choice?-2:77,0);
}
static void wifi_receiver();
static void begin_camera();
static void qr_menu_accept(){qr_menu_show(false);if(qr_choice)wifi_receiver();else begin_camera();}
static void qr_cb(int32_t,ui::Handler*,ui::Event*,void*){
 if(scan_active||inbox_active||editing())return;
 qr_choice=0;qr_menu_show(true);
}
static void scan_show(bool on){
 const unsigned ids[]={vud_scan_bg,vud_scan_title,vud_scan_preview,vud_scan_note,vud_scan_cancel};
 for(unsigned id:ids)visible(id,on);
}
static void stop_qr_scan(){
 if(!scan_active||scan_canceling)return;
 scan_canceling=true;native_qr_cancel();label(vud_scan_note,L"Cerrando cámara...");
}
static void begin_camera(){
 if(scan_active||joinable||paused||folder_joinable){set_status("Termina la tarea antes de abrir la cámara");return;}
 if(inbox_active){clear_inbox_state();native_inbox_close();}
 cancel_preview();
 if(!native_qr_start()){set_status("No se pudo iniciar escaner QR");return;}
 scan_active=true;scan_canceling=false;scan_show(true);
 label(vud_scan_title,L"Escanear código QR");
 label(vud_scan_note,L"Centra el QR completo con margen y evita reflejos");
 label(vud_scan_cancel,L"Cancelar");
}
/* Use a unique RCO surface; never modify an existing UI icon/background.
 * If the firmware returns an unexpected format, decoding still works. */
static void scan_tick(){
 if(!scan_active)return;
 char link[URL_CAP],msg[128];int state=native_qr_poll(link,sizeof link,msg,sizeof msg);
 if(state){
  scan_active=scan_canceling=false;scan_show(false);
  if(state==1&&allowed_job(link,"")){
    set_url(link);focus_id=vud_action;refresh_focus();
    snprintf(msg,sizeof msg,"QR leido | X para abrir enlace");
   }
  set_status(msg);refresh_placeholder();return;
 }
 if(scan_canceling)return;
 if(*msg)ascii_label(vud_scan_note,msg);
 static uint8_t gray[VUD_PREVIEW_W*VUD_PREVIEW_H],rgba[VUD_PREVIEW_W*VUD_PREVIEW_H*4];
 if(!native_qr_frame(gray,sizeof gray))return;
 auto *w=widget(vud_scan_preview);
 if(!w)return;
 paf::intrusive_ptr<graph::Surface> surf;
 if(w->GetTexture(surf,0,0)<0||!surf.get()||surf->GetWidth()!=VUD_PREVIEW_W||surf->GetHeight()!=VUD_PREVIEW_H)return;
 uint32_t fmt=surf->GetRawTextureFormat();
 bool first=fmt==SCE_GXM_TEXTURE_FORMAT_U8U8U8U8_RGBA||fmt==SCE_GXM_TEXTURE_FORMAT_U8U8U8U8_BGRA;
 if(!first&&fmt!=SCE_GXM_TEXTURE_FORMAT_U8U8U8U8_ABGR&&fmt!=SCE_GXM_TEXTURE_FORMAT_U8U8U8U8_ARGB)return;
 for(unsigned i=0;i<sizeof gray;i++){
  uint8_t *p=rgba+i*4;p[0]=p[1]=p[2]=p[3]=gray[i];p[first?0:3]=255;
 }
 if(surf->Copy(0,rgba,ImageOrder_Linear,VUD_PREVIEW_W*4,0)>=0)surf->TexFlush();
}
static void wifi_receiver(){
 if(inbox_active){clear_inbox_state();native_inbox_close();set_status("Receptor cerrado");return;}
 if(!network_ok){set_status("Conecta la Vita a Wi-Fi");return;}
 change(0);
 char address[40],pin[7];
 if(!native_inbox_open(address,sizeof address,pin,sizeof pin)){set_status("No se pudo abrir receptor Wi-Fi");return;}
 inbox_active=true;Qr qr;bool ready=qr_make(&qr,address)!=0;
 if(ready){
  visible(vud_wifi_qr,true);
  static uint8_t rgba[132*132*4];
  for(int y=0;y<132;y++)for(int x=0;x<132;x++){
   int mx=x/4-4,my=y/4-4;uint8_t v=mx>=0&&my>=0&&mx<QR_SIZE&&my<QR_SIZE&&qr.m[my][mx]?0:255;
   uint8_t *p=rgba+4*(y*132+x);p[0]=p[1]=p[2]=v;p[3]=255;
  }
  ready=upload_rgba(vud_wifi_qr,rgba,132,132);
 }
 const unsigned ids[]={vud_wifi_bg,vud_wifi_title,vud_wifi_help,vud_wifi_url,vud_wifi_pin,vud_wifi_note,vud_wifi_expiry,vud_wifi_cancel};
 for(unsigned id:ids)visible(id,true);
 visible(vud_wifi_qr,ready);label(vud_wifi_title,L"Recibir enlace desde el celular");
 label(vud_wifi_help,ready?L"Escanea el QR o abre esta dirección:":L"Escribe esta dirección en el navegador:");
 ascii_label(vud_wifi_url,address);char code[32];snprintf(code,sizeof code,"PIN: %s",pin);ascii_label(vud_wifi_pin,code);
 label(vud_wifi_note,L"Misma red Wi-Fi que la Vita");label(vud_wifi_expiry,L"Válido durante 5 minutos");label(vud_wifi_cancel,L"Cerrar");
 set_status("Esperando enlace del celular");
}
static void folder_pick(int);static void toggle_pick(int);
static void row_cb(int32_t,ui::Handler*,ui::Event*,void *p){
 int n=(int)(intptr_t)p,idx=scroll+n%3,op=n/3;selected=n%3;if(folder_mode){if(op==0)toggle_pick(idx);else if(op==1)folder_pick(idx);return;}
 if(tab==2){unzip_entry(idx);return;}
 if(tab==4){if(idx==7){theme=(theme+1)%VUD_THEME_COUNT;apply_theme();save_options();return;}if(idx==8){wifi_receiver();return;}if(joinable||folder_joinable||(paused&&(idx==0||idx==5))){set_status("Espera a que termine la tarea");return;}
  if(idx==0){location=(location+1)%3;save_options();}
  else if(idx==1){retries=(retries+1)%4;save_options();}
  else if(idx==2){auto_zip=!auto_zip;save_options();}
  else if(idx==3){alerts=!alerts;save_options();}
  else if(idx==4){pulse=!pulse;save_options();}
  else if(idx==5){check_release();}else if(idx==6){sounds=!sounds;save_options();}
  return;}
 if(tab==3){idx=favorite_filtered_at(idx);if(idx<0||idx>=favorite_count)return;if(op==2){set_status(favorite_remove(idx)?"Favorito eliminado":"No se pudo guardar favoritos");}else if(op==1){set_url(favorites[idx].link);change(0);}return;}
 if(tab!=1||idx>=queue_count())return;
 int q=queue_map(idx);
 if(q<0){if(op==2)cancel_transfer();else if(op==1)pause_resume();return;}
 if(op==1&&(joinable||paused)){set_status("La descarga actual tiene prioridad");return;}
 if(q==queue_index)return;
 if(op==2){drop_job(q);if(queue_index>q)queue_index--;}
 else if(op==1){launch(jobs[q].link,q);if(joinable)change(0);}
 else if(q>0){int prev=q-1;if(prev==queue_index)prev--;if(prev<0)return;Job tmp=jobs[q];jobs[q]=jobs[prev];jobs[prev]=tmp;save_queue();}
}
static void square_cb(int32_t,ui::Handler*,ui::Event*,void*){if(editing())return;if(folder_mode){toggle_pick(scroll+selected);refresh_rows();return;}if(server_view>=0){if(profiles_view()&&gh_level==3){gh_toggle_mark();refresh_rows();return;}if(profiles_view()&&!gh_level){gh_row(gh_filtered_at(scroll+selected),2);refresh_rows();}return;}if(tab==0){if(!joinable&&!paused)set_url("");}else if(tab==1||tab==3){row_cb(0,nullptr,nullptr,(void*)(intptr_t)(6+selected));refresh_rows();}}
static void folder_back_cb(int32_t,ui::Handler*,ui::Event*,void*);
static void circle_cb(int32_t,ui::Handler*,ui::Event*,void*){if(editing())return;if(inbox_active){clear_inbox_state();native_inbox_close();set_status("Receptor cerrado");return;}if(folder_mode){folder_back_cb(0,nullptr,nullptr,nullptr);return;}if(server_view>=0){if(server_menu){if(zip_picker){zip_picker_up();layout_tab();refresh_rows();refresh_footer();refresh_focus();return;}else {server_menu=server_confirm=false;if(!*local_base)sync_server_history(server_view);else local_list();}scroll=selected=0;focus_id=srv_name[0];layout_tab();refresh_rows();refresh_footer();refresh_focus();}else if(profiles_view()){search_term[0]=0;pick_count=0;gh_back();refresh_footer();}else if(*local_base){local_back();if(!*local_base)sync_server_history(server_view);search_term[0]=0;refresh_rows();refresh_focus();}else change(0);return;}if(tab!=0){change(0);return;}pthread_mutex_lock(&lock);bool active=running;pthread_mutex_unlock(&lock);if(active)pause_resume();else if(paused)set_status("Pulsa reproducir para reanudar");else native_inbox_close();}
static void folder_all_cb(int32_t,ui::Handler*,ui::Event*,void*);
static void folder_enqueue_cb(int32_t,ui::Handler*,ui::Event*,void*);
static void cross_cb(int32_t,ui::Handler*,ui::Event*,void*){
 if(editing())return;
 for(int i=0;i<5;i++)if(!folder_mode&&focus_id==tabs[i]){if(tab!=i||server_view>=0)change(i);return;}
 if(focus_id==vud_server_search){if(zip_picker){choose_zip_destination();return;}if(profiles_view()&&!gh_level)start_server_edit(3,"");else start_server_edit(1,search_term);return;}
 if(server_view>=0){if(inline_zip_active()&&focus_id==vud_cancel){cancel_transfer();return;}if(focus_id==vud_server_profiles){if(zip_picker){zip_picker_up();layout_tab();refresh_rows();refresh_footer();refresh_focus();return;}server_subtab(true);return;}if(focus_id==vud_server_history){server_subtab(false);return;}for(int i=0;i<5;i++)if(focus_id==srv_name[i]){server_action(scroll+i);return;}return;}
 if(tab==0&&!folder_mode)for(int i=0;i<6;i++)if(focus_id==server_ids[i]){open_server(i,i==2);return;}
 if(focus_id==vud_url){edit_cb(0,nullptr,nullptr,nullptr);return;}
 if(focus_id==vud_add){add_cb(0,nullptr,nullptr,nullptr);return;}
 if(focus_id==vud_qr){qr_cb(0,nullptr,nullptr,nullptr);return;}
 if(focus_id==vud_favorite){favorite_cb(0,nullptr,nullptr,nullptr);return;}
 if(focus_id==vud_direct){direct_action();return;}
 if(focus_id==vud_action){action_cb(0,nullptr,nullptr,nullptr);return;}
 if(focus_id==vud_cancel){cancel_cb(0,nullptr,nullptr,nullptr);return;}
 if(focus_id==vud_folder_all){folder_all_cb(0,nullptr,nullptr,nullptr);return;}
 if(focus_id==vud_folder_enqueue){folder_enqueue_cb(0,nullptr,nullptr,nullptr);return;}
 if(focus_id==vud_folder_back){folder_back_cb(0,nullptr,nullptr,nullptr);return;}
 for(int i=0;i<3;i++){
  if(focus_id==row_name[i]||focus_id==play_id[i]){row_cb(0,nullptr,nullptr,(void*)(intptr_t)(3+i));break;}
  if(focus_id==move_id[i]){row_cb(0,nullptr,nullptr,(void*)(intptr_t)i);break;}
  if(focus_id==remove_id[i]){row_cb(0,nullptr,nullptr,(void*)(intptr_t)(6+i));break;}
 }
 refresh_rows();refresh_focus();
}
// Touch updates exactly the same target used by D-pad and Cross.
typedef void (*Callback)(int32_t,ui::Handler*,ui::Event*,void*);
struct Binding {unsigned id; Callback fn; void *arg;};
static bool dragging=false,contact=false,swipe_started=false;
static uint64_t ignore_until;
static void glide_rows(){
 static uint64_t prior;
 uint64_t now=sceKernelGetProcessTimeWide();
 float ms=(now-prior)/1000.f;prior=now;
 if(!dragging&&row_shift!=0){
  row_shift*=42.f/(42.f+ms);
  if(row_shift<.35f&&row_shift>-.35f)row_shift=0;
  position_rows(false);
 }
}
static void poll_swipe(){
 static int sx,sy,anchor,page,server_at_touch;
 static bool in_folder;
 int x=0,y=0,r=front_sample(&x,&y);
 uint64_t now=sceKernelGetProcessTimeWide();
 if(r<0)return;
 static int modal_tap=-1,cancel_tap=-1;
 if(cancel_modal){
  if(r==1&&cancel_tap<0)cancel_tap=x>=195&&x<=765&&y>=153&&y<=211?0:x>=195&&x<=765&&y>=228&&y<=286?1:x>=195&&x<=765&&y>=303&&y<=361?2:3;
  else if(r==2)cancel_tap=3;
  else if(!r&&cancel_tap>=0){int action=cancel_tap;cancel_tap=-1;if(action<3){cancel_modal_move(action);cancel_modal_accept();}}
  contact=dragging=false;swipe_started=true;ignore_until=now+200000;return;
 }
 cancel_tap=-1;
 if(qr_menu_active||inbox_active){
  if(r==1&&modal_tap==-1){
   modal_tap=qr_menu_active?(x>=195&&x<=765&&y>=158&&y<236?0:x>=195&&x<=765&&y>=236&&y<=308?1:2)
      :(x>=380&&x<=580&&y>=474&&y<=526?3:2);
  }else if(r==2)modal_tap=2;
  else if(!r&&modal_tap!=-1){
   int action=modal_tap;modal_tap=-1;
   if(qr_menu_active&&(action==0||action==1)){qr_menu_move(action);qr_menu_accept();}
   else if(inbox_active&&action==3){clear_inbox_state();native_inbox_close();set_status("Receptor cerrado");}
  }
  contact=dragging=false;swipe_started=true;ignore_until=now+200000;return;
 }
 modal_tap=-1;
 if(scan_active){
  if(r==1&&x>=380&&x<=580&&y>=474&&y<=526)stop_qr_scan();
  contact=dragging=false;swipe_started=true;ignore_until=now+200000;return;
 }
 if(r==2||editing()||inbox_active){contact=dragging=false;swipe_started=true;return;}
 if(!r){
  if(contact&&!swipe_started&&!dragging&&page==tab&&server_at_touch==server_view&&in_folder==folder_mode&&now>=ignore_until){
   Target a[32];int n=targets(a),best=-1,score=0x7fffffff;
   for(int i=0;i<n;i++){
    int tx=a[i].x,ty=a[i].y-(a[i].row>=0?(int)row_shift:0),w=a[i].w,h=50;
    if(tab==4&&a[i].row>=0){tx=566;w=744;h=82;}
    else if(a[i].row>=0&&w>200)h=server_view>=0?62:76;
    if(abs(sx-tx)*2>w||abs(sy-ty)*2>h)continue;
    int dist=abs(sx-tx)+abs(sy-ty);
    if(dist<score){score=dist;best=i;}
   }
   if(best>=0){
    feedback(1);focus_id=a[best].id;if(a[best].row>=0)selected=a[best].row;
    if(!folder_mode&&a[best].x==85){for(int i=0;i<5;i++)if(focus_id==tabs[i]){change(i);break;}}
    else {refresh_focus();cross_cb(0,nullptr,nullptr,nullptr);}
   }
  }
  if(swipe_started)ignore_until=now+100000;
  contact=dragging=swipe_started=false;return;
 }
 if(!contact){contact=true;dragging=swipe_started=false;sx=x;sy=anchor=y;page=tab;server_at_touch=server_view;in_folder=folder_mode;return;}
 if(in_folder!=folder_mode||page!=tab||server_at_touch!=server_view){swipe_started=true;return;}
 if(!dragging){
  if(abs(y-sy)>10||abs(x-sx)>10)swipe_started=true;
  if(abs(y-sy)<14||abs(y-sy)<=abs(x-sx))return;
  dragging=true;
  // Release native focus when a touch becomes a scroll, not a tap.
  // No native focus movement or activation is used during a swipe.
 }
 if(sx<170&&!folder_mode)return;
 int count=list_count(),distance=anchor-y;
 int rows=server_rows();if(count<=rows){if(distance>30&&profiles_view()&&gh_has_more())gh_next(1);return;}
 int stride=server_stride();
 while(abs(distance)>stride/2){
  int dir=distance>0?1:-1;
  if(scroll+dir<0||scroll+dir>count-rows){if(dir>0&&profiles_view()&&gh_has_more())gh_next(1);anchor=y;distance=0;break;}
  scroll+=dir;anchor-=stride*dir;distance=anchor-y;
  refresh_rows();
 }
 if((scroll==0&&distance<0)||(scroll==count-rows&&distance>0))distance/=4;
 row_shift=pulse?distance*.48f:0;position_rows(false);
}
// Physical controller and touch-release hit testing are the only activation paths.
// Native PAF decide events are deliberately not registered to avoid duplicate actions.
static void bind(unsigned,Callback,void * =nullptr){}
static void poll_pad(){
 static bool was_editing=false;
 bool typing=editing();
 unsigned press=native_input(typing||was_editing||contact);was_editing=typing;
 if(typing||contact||!press)return;
 if(cancel_modal){if(press&16){cancel_modal_move(2);cancel_modal_accept();}else if(press&1)cancel_modal_move(cancel_choice-1);else if(press&2)cancel_modal_move(cancel_choice+1);else if(press&128)cancel_modal_accept();return;}
 if(scan_active){if(press&(16|128))stop_qr_scan();return;}
 if(qr_menu_active){
  if(press&16)qr_menu_show(false);else if(press&1)qr_menu_move(0);else if(press&2)qr_menu_move(1);else if(press&128)qr_menu_accept();return;
 }
 if(inbox_active){if(press&16)circle_cb(0,nullptr,nullptr,nullptr);return;}
 refresh_focus();
 feedback(press&16?2:press&128?1:0);
 if((press&(256|512))&&server_view==2){server_subtab(!github_tab);}
 else if(press&1)move_focus(0,-1);
 else if(press&2)move_focus(0,1);
 else if(press&4)move_focus(-1,0);
 else if(press&8)move_focus(1,0);
 else if(press&16)circle_cb(0,nullptr,nullptr,nullptr);
 else if(press&32)square_cb(0,nullptr,nullptr,nullptr);
 else if(press&64){if(zip_picker)choose_zip_destination();else if(profiles_view()&&gh_level==3)gh_enqueue_marked();else if(server_view>=0&&!profiles_view()&&!server_menu)server_action(scroll+selected);else edit_cb(0,nullptr,nullptr,nullptr);}
 else if(press&128)cross_cb(0,nullptr,nullptr,nullptr);
 refresh_rows();refresh_focus();
}
static void refresh_placeholder(){
 if(!box)return;bool show=!folder_mode&&server_view<0&&tab==0&&!editing();if(show){paf::wstring w;box->GetString(w);show=w.length()==0;}
 visible(vud_url_placeholder,show);
}
static int browse_progress(void*,uint64_t,uint64_t){pthread_mutex_lock(&lock);int r=folder_abort;pthread_mutex_unlock(&lock);return r;}
static void *browse_worker(void*){
 int rc=list_folder(folder_links[folder_depth],CA,&folder_page,browse_progress,folder_error,sizeof folder_error);
 pthread_mutex_lock(&lock);folder_result=rc;folder_busy=0;pthread_mutex_unlock(&lock);return nullptr;
}
static bool browse_start(){
 if(folder_joinable)return false;
 folder_ready=false;scroll=selected=0;folder_abort=0;folder_busy=1;folder_error[0]=0;
 memset(&folder_page,0,sizeof folder_page);
 pthread_attr_t a;int rc=pthread_attr_init(&a);
 if(!rc){rc=pthread_attr_setstacksize(&a,512*1024);if(!rc)rc=pthread_create(&folder_worker,&a,browse_worker,nullptr);pthread_attr_destroy(&a);}
 if(rc){folder_busy=0;set_status("No se pudo listar la carpeta");return false;}
 folder_joinable=true;set_status("Consultando carpeta...");refresh_rows();refresh_focus();return true;
}
static void close_folder(){
 if(folder_joinable){pthread_mutex_lock(&lock);folder_abort=1;pthread_mutex_unlock(&lock);}
 folder_mode=false;folder_ready=false;pick_count=0;scroll=selected=0;
}
static bool folder_open(const char *link,int idx){
 if(joinable||paused||folder_joinable||!network_ok){set_status("Espera a que termine la operacion actual");return false;}
 if(!shared_folder(link))return false;
 char copy[URL_CAP];snprintf(copy,sizeof copy,"%s",link);change(0);
 folder_mode=true;folder_queue=idx;folder_depth=0;strcpy(folder_links[0],copy);
 focus_id=vud_folder_all;layout_tab();refresh_footer();refresh_placeholder();browse_start();return true;
}
static void folder_back_cb(int32_t,ui::Handler*,ui::Event*,void*){
 if(!folder_mode)return;
 if(folder_joinable){close_folder();change(0);return;}
 if(folder_depth>0){folder_depth--;focus_id=vud_folder_all;browse_start();}
 else{close_folder();change(0);set_status("Listo");}
}
static int pick_index(const char *link){for(int i=0;i<pick_count;i++)if(!strcmp(picks[i],link))return i;return -1;}
static void toggle_pick(int idx){
 if(!folder_mode||!folder_ready||folder_joinable||idx<0||idx>=folder_page.count)return;
 char link[URL_CAP];item_url(&folder_page.items[idx],link);
 int i=pick_index(link);
 if(i>=0){for(int j=i+1;j<pick_count;j++)strcpy(picks[j-1],picks[j]);pick_count--;}
 else if(pick_count<PICK_MAX)strcpy(picks[pick_count++],link);
 else{set_status("Maximo 50 elementos");return;}
 char msg[80];snprintf(msg,sizeof msg,"%d elementos seleccionados",pick_count);set_status(msg);
}
static void folder_all_cb(int32_t,ui::Handler*,ui::Event*,void*){
 if(!folder_mode||folder_joinable||!folder_ready)return;
 if(pick_count){launch_selection();if(joinable){close_folder();change(0);}return;}
 if(folder_page.limited||folder_page.skipped){set_status("Listado incompleto; elige archivos individuales");return;}
 char link[URL_CAP];strcpy(link,folder_links[folder_depth]);int idx=folder_depth==0?folder_queue:-1;
 close_folder();change(0);launch(link,idx);
}
static void folder_enqueue_cb(int32_t,ui::Handler*,ui::Event*,void*){
 if(!folder_mode||folder_joinable||!folder_ready)return;
 if(pick_count){
  int old=queued;
  for(int i=0;i<pick_count;i++){
   bool duplicate=false;for(int j=0;j<queued;j++)if(!strcmp(jobs[j].link,picks[i]))duplicate=true;
   if(duplicate)continue;
   if(queued>=QUEUE_MAX){queued=old;set_status("No cabe la seleccion en cola");return;}
   strcpy(jobs[queued].link,picks[i]);jobs[queued++].file[0]=0;
  }
  if(queued==old){set_status("Seleccion ya en cola");return;}
  if(!save_queue()){queued=old;set_status("No se pudo guardar cola");return;}
  close_folder();change(1);set_status("Seleccion agregada a cola");return;
 }
 if(folder_page.limited||folder_page.skipped){set_status("Listado incompleto; elige archivos individuales");return;}
 if(enqueue(folder_links[folder_depth],"")){close_folder();change(1);set_status("Carpeta completa agregada a cola");}
 else set_status("Carpeta repetida o cola llena");
}
static void folder_pick(int idx){
 if(!folder_mode||folder_joinable||!folder_ready||idx<0||idx>=folder_page.count)return;
 char link[URL_CAP];item_url(&folder_page.items[idx],link);
 if(folder_page.items[idx].folder){
  if(folder_depth>=11){set_status("Limite de profundidad");return;}
  strcpy(folder_links[++folder_depth],link);focus_id=vud_folder_all;browse_start();
 }else{close_folder();change(0);launch(link,-1);}
}
static int tree_summary(uint64_t planned,uint64_t needed,unsigned files,int known,uint64_t finished){
 pthread_mutex_lock(&lock);done=finished;total=known?planned:0;int interrupted=stop;pthread_mutex_unlock(&lock);
 if(finished)return interrupted;
 uint64_t cap=0,free_bytes=0;
 char msg[120];snprintf(msg,sizeof msg,"%u archivos encontrados; preparando descarga",files);set_status(msg);
 return interrupted||(known&&sceAppMgrGetDevInfo("ux0:",&cap,&free_bytes)>=0&&needed>free_bytes);
}
static const char *provider(const char *u){if(strstr(u,"archive.org/"))return "Internet Archive";if(strstr(u,"github.com/")||strstr(u,"githubusercontent.com/"))return "GitHub";if(strstr(u,"drive.google.com/"))return "Google Drive";if(strstr(u,"mediafire.com/"))return "MediaFire";if(strstr(u,"gofile.io/"))return "Gofile";return "HTTP / HTTPS";}
static void refresh_footer(){
 // Controller glyphs are separate RGBA textures, never font-dependent symbols.
 const unsigned icons[]={vud_hint_icon_cross,vud_hint_icon_circle,vud_hint_icon_square,vud_hint_icon_triangle,vud_hint_icon_vertical,vud_hint_icon_horizontal};
 const unsigned texts[]={vud_hint_text_cross,vud_hint_text_circle,vud_hint_text_square,vud_hint_text_triangle,vud_hint_text_vertical,vud_hint_text_horizontal};
 struct Hint {const wchar_t *text;int width;};
 static const Hint hints[5][6]={
  {{L"Seleccionar",130},{L"Pausar",115},{L"Limpiar",105},{L"Enlace",105},{L"Navegar",112},{L"Elegir",100}},
  {{L"Iniciar",110},{L"Atrás",100},{L"Quitar",110},{nullptr,0},{L"Navegar",96},{L"Elegir",106}},
  {{nullptr,0},{L"Atrás",110},{nullptr,0},{nullptr,0},{L"Navegar",110},{L"Ver lista",130}},
  {{L"Usar",100},{L"Atrás",100},{L"Quitar",100},{nullptr,0},{L"Navegar",100},{L"Elegir",106}},
  {{L"Cambiar",115},{L"Atrás",110},{nullptr,0},{nullptr,0},{L"Navegar",110},{L"Entrar",110}}
 };
 int left=194;
 visible(vud_footer,false);
 for(int i=0;i<6;i++){
  static const Hint folder_hints[6]={{L"Abrir",100},{L"Atrás",95},{L"Marcar",110},{nullptr,0},{L"Navegar",130},{L"Elegir",120}};
  static const Hint extract_hints[6]={{L"Elegir",100},{L"Atrás",95},{nullptr,0},{nullptr,0},{nullptr,0},{L"Seleccionar",125}};
  static const Hint picker_hints[6]={{L"Abrir",100},{L"Atrás",95},{nullptr,0},{L"Extraer aquí",155},{L"Navegar",116},{nullptr,0}};
  static const Hint server_hints[6]={{L"Abrir",100},{L"Atrás",95},{nullptr,0},{nullptr,0},{L"Navegar",116},{L"Elegir",106}};
  static const Hint profile_search_hints[6]={{L"Abrir",100},{L"Atrás",95},{L"Guardar",110},{nullptr,0},{L"Navegar",130},{L"Elegir",120}};
  static const Hint asset_hints[6]={{L"Descargar",110},{L"Atrás",93},{L"Marcar",100},{L"Encolar",110},{L"Navegar",100},{nullptr,0}};
  const Hint &h=inline_zip_active()?extract_hints[i]:zip_picker?picker_hints[i]:profiles_view()&&gh_level==3?asset_hints[i]:profiles_view()&&!gh_level&&gh_search_active?profile_search_hints[i]:server_view>=0?server_hints[i]:folder_mode?folder_hints[i]:hints[tab][i];bool show=h.text!=nullptr;
  visible(icons[i],show);visible(texts[i],show);
  if(!show)continue;
  auto *im=widget(icons[i]);if(im)im->SetPos(left+12-480,-239,0);
  auto *tx=widget(texts[i]);if(tx){tx->SetSize(h.width-30,36,0);tx->SetPos(left+28+(h.width-30)*.5f-480,-239,0);}
  label(texts[i],h.text);left+=h.width;
 }
}
static void tick(void*){
 static unsigned frames=0;
 if(frames==0)mark("First tick\n");
 poll_server_edit();
 sceKernelPowerTick(SCE_KERNEL_POWER_TICK_DISABLE_OLED_OFF);
 sceKernelPowerTick(SCE_KERNEL_POWER_TICK_DISABLE_OLED_DIMMING);
 poll_swipe();glide_rows();poll_pad();
 if(scan_active){scan_tick();sceKernelPowerTick(SCE_KERNEL_POWER_TICK_DISABLE_AUTO_SUSPEND);return;}
 refresh_focus();
 if(frames==0)mark("Input ready\n");
 animate_tab();
 if(frames<120 && ++frames==120)mark("120 ticks\n");
 gh_poll();
 const char *owners[5]={};bool avatar_allowed=profiles_view()&&!gh_level&&!gh_search_active&&!server_menu&&!editing()&&!joinable&&!paused&&!folder_joinable&&!preview_busy&&!gh_joinable;
 if(avatar_allowed)for(int i=0;i<5;i++){int at=gh_filtered_at(scroll+i);if(at>=0)owners[i]=gh_profiles[at];}
 avatar_poll(avatar_allowed,owners);

 if(folder_joinable){pthread_mutex_lock(&lock);bool busy=folder_busy;int rc=folder_result;pthread_mutex_unlock(&lock);if(!busy){pthread_join(folder_worker,nullptr);folder_joinable=false;if(folder_mode){folder_ready=rc==0;set_status(rc?folder_error:folder_page.limited||folder_page.skipped?"Listado parcial; elige archivos visibles":"Elige todo, o marca con CUADRADO");refresh_rows();refresh_focus();}}}
 char received[URL_CAP];int inbox_result=native_inbox_poll(received);if(inbox_result&&inbox_active)clear_inbox_state();if(inbox_result>0){set_url(received);focus_id=vud_action;set_status("Enlace recibido | X para descargar");}else if(inbox_result<0)set_status("Receptor Wi-Fi cerrado");
 static uint64_t last=0;uint64_t now=sceKernelGetProcessTimeWide();if(now-last<250000)return;if(!last)mark("First refresh\n");last=now;refresh_placeholder();poll_preview();
 if(server_view>=0&&!server_menu&&!profiles_view()&&!*local_base&&!editing()&&!contact&&!dragging&&!cancel_modal&&now-last_history_sync>=8000000){
  last_history_sync=now;
  if(sync_server_history(server_view)){scroll=selected=0;focus_id=srv_name[0];refresh_rows();refresh_focus();}
 }
 if(direct_pending&&!preview_busy){
  direct_pending=false;
  if(aux_idle()&&tab==0&&server_view<0&&!folder_mode)begin_aux(1);
  else set_status("Enlace directo cancelado: otra tarea activa");
 }
 pthread_mutex_lock(&lock);int active=running,finished=completed,why=stop;uint64_t d=done,t=total;double speed=rate;char live_file[181];snprintf(live_file,sizeof live_file,"%s",current_file);char msg[256];snprintf(msg,sizeof msg,"%s",status);pthread_mutex_unlock(&lock);
 if(joinable&&!active){pthread_join(worker,nullptr);joinable=0;
  if(aux_task){
   int task=aux_task;aux_task=0;stop=0;current_file[0]=0;
   if(finished>0&&!why&&(task==1||task==2)){
    tool_modal=task==1?2:1;cancel_modal_show(true);cancel_modal_move(0);
    if(task==1){label(vud_cancel_dialog_title,L"Enlace directo listo");label(vud_cancel_keep,L"Usar en el campo URL");label(vud_cancel_delete,L"Guardar enlace en TXT");label(vud_cancel_back,L"Volver");label(vud_cancel_dialog_tip,L"Puede caducar o requerir cookies. Guardar solo si confias en el destino.");}
    else {ascii_label(vud_cancel_dialog_title,aux_info.title);label(vud_cancel_keep,L"Instalar y conservar VPK");label(vud_cancel_delete,L"Instalar y eliminar VPK");label(vud_cancel_back,L"Cancelar");char tip[256];snprintf(tip,sizeof tip,"%s | v%s | Instala solo apps de confianza",aux_info.id,aux_info.version);ascii_label(vud_cancel_dialog_tip,tip);}
   }
   if(task==1&&finished<0&&!why){
    tool_modal=3;cancel_modal_show(true);cancel_modal_move(0);
    label(vud_cancel_dialog_title,L"No se pudo verificar el enlace directo");
    label(vud_cancel_keep,L"Recibir enlace del celular por Wi-Fi");
    label(vud_cancel_delete,L"Volver al campo URL");
    label(vud_cancel_back,L"Cancelar");
    ascii_label(vud_cancel_dialog_tip,msg);
   }
   refresh_rows();refresh_focus();return;
  }
  if(zip_active){
   if(inline_zip_matches()&&focus_id==vud_cancel)focus_id=srv_name[0];
   zip_active=false;zip_ui_result=finished;snprintf(zip_ui_report,sizeof zip_ui_report,"%s",msg);
   if(zip_ui_server>=0&&finished>0){
    bool recorded=false;
    for(int loc=0;loc<4;loc++){
     size_t plen=strlen(paths[loc]);if(strncmp(zip_output,paths[loc],plen)||!zip_output[plen]||strchr(zip_output+plen,'/'))continue;
     const char *folder=zip_output+plen;
     if(!note_extracted_folder(zip_ui_server,loc,folder))mark("Could not record extracted folder in history\n");
     recorded=true;break;
    }
    if(!recorded&&!note_custom_extracted(zip_ui_server,zip_output))mark("Could not record custom extraction destination\n");
   }
   if(zip_ui_server>=0&&server_view==zip_ui_server&&*local_base&&!strcmp(local_base,zip_base))local_list();
   if(held_download.saved){restore_download();refresh_rows();refresh_focus();return;}
   if(zip_ui_server>=0){stop=0;current_file[0]=0;refresh_rows();refresh_footer();refresh_focus();return;}
  }
  if(held_download.saved){restore_download();refresh_rows();refresh_focus();return;}
  if(discarding){
   discarding=false;stop=0;continue_queue=false;
   if(finished>0){clear_active();if(queue_index>=0)drop_job(queue_index);queue_index=-1;batch_count=batch_next=0;paused=0;done=total=0;current_file[0]=resolved[0]=url[0]=0;}
   else paused=1;
   refresh_rows();refresh_focus();return;
  }
  if(finished>0&&cancel_modal){cancel_modal_show(false);cancel_was_running=false;}
  if(finished>0){discard_requested=resume_requested=keep_requested=false;}
  if(*url&&finished<0&&discard_requested){paused=1;start_discard();return;}
  if(*url&&finished<0&&resume_requested){resume_requested=false;paused=1;start_transfer();return;}
  if(*url&&finished<0&&keep_requested){keep_requested=false;snprintf(msg,sizeof msg,"Progreso conservado");}
 if(*release_url){if(!why){change(0);set_url(release_url);focus_id=vud_action;refresh_focus();}release_url[0]=0;}
 if(*url&&finished<0&&why!=3){paused=1;char notice[256];snprintf(notice,sizeof notice,"%.180s | Reanudar",msg);set_status(notice);snprintf(msg,sizeof msg,"%s",notice);}
 else {
  if(*url&&(finished>0||why==3)){clear_active();batch_count=batch_next=0;if(queue_index>=0){drop_job(queue_index);continue_queue=finished>0&&!why&&queued>0;}if(finished<0){continue_queue=false;snprintf(msg,sizeof msg,"Tarea cerrada; parcial conservado");set_status(msg);}}
  if(finished>0&&*resolved){remember(resolved);if(!tree&&alerts){snprintf(msg,sizeof msg,"Descarga completa: %s",resolved);set_status(msg);}}
  queue_index=-1;paused=0;
 }
 stop=0;
 if(!tree&&finished>0&&!continue_queue&&vpk_name(resolved)&&!why){start_vpk_check(destination(),resolved);if(joinable)return;}
 const char *suffix=strrchr(resolved,'.');if(auto_zip&&!tree&&finished>0&&suffix&&archive_name(resolved)){start_zip(resolved);if(joinable){zip_auto_pending=true;return;}}
 bool completed_auto_zip=zip_auto_pending;zip_auto_pending=false;
 if(continue_queue){continue_queue=false;if((finished>0||completed_auto_zip)&&!why&&queued>0){char next[URL_CAP];strcpy(next,jobs[0].link);launch(next,0);if(joinable)return;}}
 }
 if(active||inbox_active)sceKernelPowerTick(SCE_KERNEL_POWER_TICK_DISABLE_AUTO_SUSPEND);
 static uint64_t last_bytes=0,last_change=0;
 if(!active||d!=last_bytes||!last_change){last_bytes=d;last_change=now;}
 if(active&&now-last_change>3000000)speed=0;
 if(active&&*url&&!why&&d&&now-last_change>8000000&&strncmp(msg,"Consultando",11)&&strncmp(msg,"Sin conexion",12))
  snprintf(msg,sizeof msg,"0.00 MiB/s | Esperando datos (%u s). Progreso guardado",(unsigned)((now-last_change)/1000000));
 char tmp[512];static uint64_t last_device=0;if(!last_device||now-last_device>=2000000){last_device=now;int battery=scePowerGetBatteryLifePercent();uint64_t cap=0,free_bytes=0;sceAppMgrGetDevInfo("ux0:",&cap,&free_bytes);snprintf(tmp,sizeof tmp,"%.1f GiB libres  |  %d%%",free_bytes/1073741824.0,battery);ascii_label(vud_device,tmp);}if(tab==4&&!joinable&&strncmp(msg,"Preferencias",12)&&strncmp(msg,"No se guardaron",15)&&strncmp(msg,"Espera",6)&&strncmp(msg,"Sin ",4)&&strncmp(msg,"Error",5)){
 label(vud_notice,L"");
 }else if(tab==0&&server_view<0&&!folder_mode&&favorite_notice&&now<favorite_notice_until)ascii_label(vud_notice,favorite_notice);
 else ascii_label(vud_notice,(tab==0&&server_view<0&&!folder_mode&&!active)||(tab!=0&&!folder_mode&&!strncmp(msg,"MediaFire",9))?"":msg);static bool noted=false;if(!noted){mark("Status ready\n");noted=true;}
 if(tab==0&&server_view<0&&!folder_mode){
 snprintf(tmp,sizeof tmp,"Descargas en curso (%d)",active||paused?1:0);ascii_label(vud_section,tmp);
 char file[181]="";if(*url)fallback_name(file,url);const char *display_name=active||paused?(*live_file?live_file:!active&&*resolved?resolved:!(*url)&&active?zip_name:file):"";ascii_label(vud_filename,*display_name?display_name:"Sin descarga activa");const char *ext=strrchr(display_name,'.');ascii_label(vud_provider,(active||paused)&&*url?provider(url):"");label(vud_file_icon,tree?L"":ext&&!strcasecmp(ext,".zip")?L"ZIP":ext&&!strcasecmp(ext,".vpk")?L"VPK":ext&&!strcasecmp(ext,".mp3")?L"MP3":ext&&!strcasecmp(ext,".mp4")?L"MP4":ext&&!strcasecmp(ext,".pdf")?L"PDF":L"FILE");ascii_label(vud_detail,msg);
 if(active&&t&&speed>0.01&&t>d){unsigned eta=(unsigned)((t-d)/1048576.0/speed);snprintf(tmp,sizeof tmp,"%.1f / %.1f MiB  |  %.2f MiB/s  |  %u:%02u",d/1048576.0,t/1048576.0,speed,eta/60,eta%60);}else if(active&&!(*url)&&!aux_task)snprintf(tmp,sizeof tmp,"Extraidos %.1f MiB | %.2f MiB/s",d/1048576.0,speed);else snprintf(tmp,sizeof tmp,"%.1f / %.1f MiB  |  %.2f MiB/s",d/1048576.0,t/1048576.0,speed);ascii_label(vud_detail,active&&!(*url)&&!aux_task?tmp:active&&t&&speed>0.01?tmp:msg);
 double frac=(active||paused)&&t?(double)d/t:0;if(frac>1)frac=1;if(active&&!t)snprintf(tmp,sizeof tmp,"...");else snprintf(tmp,sizeof tmp,"%.0f%%",frac*100);ascii_label(vud_percent,tmp);auto *fill=widget(vud_fill);if(fill){float width=(float)(425*frac);fill->SetSize(width>1?width:1,8,0);fill->SetPos(-199+width/2,64,0);}
 label(vud_action,L"");visible(vud_action_play_icon,!active);visible(vud_action_pause_icon,active);visible(vud_folder_picture,tree);visible(vud_file_picture,!tree);
 }
 refresh_rows();refresh_focus();
}
static void refresh_rows(){ char tmp[128];int count=list_count(),rows=server_rows();if(count>0&&scroll+selected>=count){scroll=count>rows?count-rows:0;selected=count-1-scroll;}else if(!count){scroll=selected=0;}
 if(server_view>=0){server_refresh();return;}
 if(folder_mode){label(vud_folder_heading,L"Contenido de carpeta");ascii_label(vud_folder_path,folder_links[folder_depth]);
 if(pick_count){snprintf(tmp,sizeof tmp,"Descargar seleccion (%d)",pick_count);ascii_label(vud_folder_all,tmp);label(vud_folder_enqueue,L"Encolar selección");}
 else{label(vud_folder_all,L"Descargar todo");label(vud_folder_enqueue,L"Añadir a cola");}
 }
 else if(tab==3){snprintf(tmp,sizeof tmp,"Favoritos (%d)",favorite_count);ascii_label(vud_queue_title,tmp);}else if(tab==1){snprintf(tmp,sizeof tmp,"Cola de descargas (%d)",queue_count());ascii_label(vud_queue_title,tmp);}else if(tab==4){label(vud_queue_title,L"Ajustes");}else label(vud_queue_title,tab==2?L"Archivos recientes":tab==3?L"Enlaces favoritos":L"Configuración");
 for(int i=0;i<3;i++){int idx=scroll+i;bool row=folder_mode?(folder_ready&&idx<folder_page.count):tab==1?idx<queue_count():tab==2?idx<records:tab==3?idx<favorite_filtered_at(-1):tab==4&&idx<VUD_SETTINGS_COUNT;
  visible(row_id[i],false);visible(selection_mark[i],false);visible(row_icon[i],row&&tab!=4);visible(row_name[i],row);visible(row_info[i],row&&(folder_mode||tab==1||tab==4||(tab==3&&github_tab)));visible(move_id[i],row&&(folder_mode||(tab==1&&queue_map(idx)>=0)));visible(play_id[i],row&&(folder_mode||tab==1||tab==2||tab==3||tab==4));visible(remove_id[i],row&&!folder_mode&&(tab==1||(tab==3&&(!github_tab||!gh_level))));
  if(!row)continue;

  if(folder_mode){auto &it=folder_page.items[idx];char link[URL_CAP];item_url(&it,link);label(move_id[i],pick_index(link)>=0?L"[x]":L"[ ]");label(play_id[i],L"▶");ascii_label(row_name[i],it.name);if(it.folder)label(row_info[i],L"Carpeta / Abrir");else if(it.size){snprintf(tmp,sizeof tmp,"%.1f MiB",it.size/1048576.0);ascii_label(row_info[i],tmp);}else label(row_info[i],L"Archivo");}
  else if(tab==1){
   label(move_id[i],L"↑");int q=queue_map(idx);char n[181];
   if(q<0){pthread_mutex_lock(&lock);uint64_t d=done,t=total;int state=stop;char actual[181];snprintf(actual,sizeof actual,"%s",current_file);pthread_mutex_unlock(&lock);
    fallback_name(n,url);ascii_label(row_name[i],*actual?actual:n);label(play_id[i],paused?L"▶":L"Ⅱ");
    snprintf(tmp,sizeof tmp,"%s | %.1f / %.1f MiB",state?"Pausando":paused?"En pausa":"Descargando",d/1048576.,t/1048576.);ascii_label(row_info[i],tmp);
   }else{label(play_id[i],L"▶");fallback_name(n,jobs[q].link);ascii_label(row_name[i],n);ascii_label(row_info[i],"En espera");}
  }
  else if(tab==2){ascii_label(row_name[i],recent[idx]);label(play_id[i],archive_name(recent[idx])?L"↧":L"▶");}else if(tab==3){
   if(github_tab){
    label(play_id[i],L"▶");
    if(!gh_level){ascii_label(row_name[i],gh_profiles[idx]);ascii_label(row_info[i],"Perfil publico de GitHub");}
    else{auto &it=gh_cache[gh_level-1].items[idx];ascii_label(row_name[i],it.name);ascii_label(row_info[i],it.info);}
   }else {int at=favorite_filtered_at(idx);if(at>=0)ascii_label(row_name[i],favorites[at].link);}
  }else {
   static const wchar_t *const names[]={L"Carpeta de descarga",L"Reintentos de red",L"Extracción automática inteligente",L"Aviso de descarga",L"Desplazamiento suave",L"VUD09 1.0  /  PSD09",L"Sonidos de navegación",L"Tema de fondo",L"Recibir enlace por Wi-Fi"};
   static const wchar_t *const desc[]={L"",L"Si falla la conexión con el servidor",L"Conserva original, rutas y protege archivos existentes",L"Muestra el nombre al terminar en la app",L"Animación al recorrer las listas",L"Consultar versiones publicadas en GitHub",L"Respuesta sonora de los controles",L"",L"Recibe un enlace del teléfono mediante la red local"};
   label(row_name[i],names[idx]);
   if(!idx)ascii_label(row_info[i],destination());else if(idx==7)ascii_label(row_info[i],theme_names[theme]);else label(row_info[i],desc[idx]);
   if(idx==1){snprintf(tmp,sizeof tmp,"%d",retries);ascii_label(play_id[i],tmp);}
   else label(play_id[i],idx==0||idx==7?L"Cambiar":idx==8?L"Abrir":idx==5?L"Buscar":idx==6?(sounds?L"Sí":L"No"):idx==4?(pulse?L"Sí":L"No"):(idx==2?auto_zip:alerts)?L"Sí":L"No");
  }
 }
}
static void start(Plugin *plugin){
 if(!plugin){mark("Resource plugin failed\n");Framework::Instance()->RequestShutdown();return;}
 Plugin::PageOpenParam op;op.graphics_flag=0x80;root=plugin->PageOpen(page_vud,op);if(!root){mark("Page open failed\n");Framework::Instance()->RequestShutdown();return;}
 server_feedback_ready=Framework::Instance()->InitCommonSE()>=0;
 box=static_cast<ui::TextBox*>(widget(vud_url));if(box)box->SetMaxLength(URL_CAP-1);server_box=static_cast<ui::TextBox*>(widget(vud_server_edit));if(server_box)server_box->SetMaxLength(180);
 for(int i=0;i<5;i++){label(tabs[i],labels[i]);bind(tabs[i],tab_cb,(void*)(intptr_t)i);}
 label(vud_title_text,L"VitaUniversal");label(vud_title_second,L"Downloader");label(vud_version,L"v1.0");label(vud_credit,L"By: Psdroid09");label(vud_add,L"");label(vud_qr,L"");label(vud_favorite,L"");label(vud_direct,L"Enlace directo");label(vud_cancel,L"X");
 label(vud_url_placeholder,L"URL");label(vud_servers_title,L"Servidores compatibles");label(vud_server_drive,L"Google Drive");label(info_drive,L"Archivo o carpeta");
 label(vud_server_media,L"MediaFire");label(info_media,L"Archivo o carpeta");
 label(vud_server_github,L"GitHub");label(info_github,L"Archivos públicos");
 label(vud_server_archive,L"Archive.org");label(info_archive,L"Archivos públicos");
 label(vud_server_gofile,L"Gofile");label(info_gofile,L"Público o directo");
 label(vud_server_http,L"HTTP / HTTPS");label(info_http,L"Enlace directo");label(vud_folder_all,L"Descargar todo");label(vud_folder_enqueue,L"Añadir a cola");label(vud_folder_back,L"Atrás");bind(vud_folder_all,folder_all_cb);bind(vud_folder_enqueue,folder_enqueue_cb);bind(vud_folder_back,folder_back_cb);
 bind(vud_add,add_cb);bind(vud_qr,qr_cb);bind(vud_favorite,favorite_cb);bind(vud_cancel,cancel_cb);
 for(int i=0;i<3;i++){label(move_id[i],L"↑");label(play_id[i],L"▶");label(remove_id[i],L"X");bind(move_id[i],row_cb,(void*)(intptr_t)i);bind(play_id[i],row_cb,(void*)(intptr_t)(i+3));bind(remove_id[i],row_cb,(void*)(intptr_t)(i+6));}

 bind(vud_action,action_cb);visible(vud_sleep_black,false);scan_show(false);qr_menu_show(false);cancel_modal_show(false);search_overlay(false);apply_theme();clear_inbox_state();read_queue();read_history();load_server_history();load_favorites();load_profiles();change(0);load_active();common::MainThreadCallList::Register(tick,nullptr);mark("Native page ready\n");
}
int main(){
 if(!loaded)return 1;
 Framework::InitParam p;Framework::SampleInit(&p);
 p.mode=Framework::Mode_Normal;p.surface_pool_size=32*1024*1024;p.text_surface_pool_size=4*1024*1024;
 p.graph_heap_size_on_main_memory=0;p.graph_heap_size_on_video_memory=1024*1024;p.graphics_option=7;
 auto *fw=new Framework(p);mark("Framework constructed\n");fw->LoadCommonResourceAsync();
 SceAppUtilInitParam a={};SceAppUtilBootParam b={};sceAppUtilInit(&a,&b);
 sceSysmoduleLoadModule(SCE_SYSMODULE_FIBER);
 sceSysmoduleLoadModuleInternal(SCE_SYSMODULE_INTERNAL_COMMON_GUI_DIALOG);
 sceIoMkdir("ux0:data/VitaUniversalDownloader",0777);sceIoMkdir(ROOT "Archivos",0777);sceIoMkdir(ROOT "avatars",0777);init_options();/* Interrupted folder data is intentionally retained. */
 sceSysmoduleLoadModule(SCE_SYSMODULE_NET);
 static char netmem[2*1024*1024] __attribute__((aligned(64)));
 SceNetInitParam np={};np.memory=netmem;np.size=sizeof netmem;
 network_ok=sceNetInit(&np)>=0&&sceNetCtlInit()>=0&&curl_global_init(CURL_GLOBAL_DEFAULT)==CURLE_OK;
 Plugin::InitParam plugin;plugin.name="vud_native";plugin.resource_file="app0:resource/vud_native.rco";plugin.caller_name="__main__";plugin.start_func=start;
 Plugin::LoadAsync(plugin);fw->Run();mark("Framework stopped\n");sceKernelExitProcess(0);return 0;
}

