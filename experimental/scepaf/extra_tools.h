// SPDX-License-Identifier: GPL-3.0-only
// Single shared worker: downloads, archive extraction and these tasks never overlap.
static int aux_task; // 1 resolve URL, 2 inspect VPK, 3 install VPK
static int tool_modal; // 1 install prompt, 2 direct URL prompt, 3 direct link unavailable
static bool direct_pending;
static void cancel_preview();
static char aux_input[URL_CAP],aux_hint[URL_CAP],aux_base[900],aux_name[181];
static VpkInfo aux_info;
static MediaPreview aux_direct;
static int aux_delete;
static bool vpk_name(const char *name){const char *ext=strrchr(name,'.');return ext&&!strcasecmp(ext,".vpk");}
static int aux_progress(void*,uint64_t,uint64_t){return zip_stop();}
static void *aux_worker(void*){
 char msg[256]={};int rc=-1;
 if(aux_task==1){
  if(*aux_hint)rc=resolve_direct_link(aux_hint,CA,&aux_direct,aux_progress,nullptr,msg,sizeof msg);
  if(rc&&!zip_stop())rc=resolve_direct_link(aux_input,CA,&aux_direct,aux_progress,nullptr,msg,sizeof msg);
  erase_secret(aux_hint,sizeof aux_hint);
 }
 else if(aux_task==2){
  char path[1100];snprintf(path,sizeof path,"%s%s",aux_base,aux_name);
  rc=vpk_inspect(path,&aux_info,msg,sizeof msg);
 }else if(aux_task==3)rc=vpk_install(aux_base,aux_name,&aux_info,aux_delete,zip_stop,zip_progress,msg,sizeof msg);
 pthread_mutex_lock(&lock);completed=rc?-1:1;running=0;snprintf(status,sizeof status,"%s",msg);pthread_mutex_unlock(&lock);return nullptr;
}
static bool aux_idle(){return !joinable&&!paused&&!folder_joinable&&!held_download.saved;}
static bool begin_aux(int task){
 if(!aux_idle()){set_status("Termina o reanuda la tarea actual primero");return false;}
 aux_task=task;stop=completed=0;running=1;tree=0;queue_index=-1;done=total=sample_at=sample_prev=0;rate=0;url[0]=resolved[0]=0;
 snprintf(current_file,sizeof current_file,"%s",task==1?"Resolver enlace":aux_name);
 set_status(task==1?"Resolviendo enlace directo...":task==2?"Comprobando VPK...":"Preparando instalacion VPK...");
 pthread_attr_t a;int rc=pthread_attr_init(&a);
 if(!rc){rc=pthread_attr_setstacksize(&a,512*1024);if(!rc)rc=pthread_create(&worker,&a,aux_worker,nullptr);pthread_attr_destroy(&a);}
 if(rc){running=0;aux_task=0;set_status("No se pudo iniciar tarea");return false;}
 joinable=1;return true;
}
static void start_vpk_check(const char *base,const char *name){
 if(!aux_idle()){set_status("Termina la tarea actual");return;}
 if(!vpk_name(name)||strlen(base)>=sizeof aux_base||strlen(name)>=sizeof aux_name){set_status("VPK no valido");return;}
 strcpy(aux_base,base);strcpy(aux_name,name);begin_aux(2);
}
static void direct_action(){
 if(!aux_idle()||direct_pending){set_status("Espera a que termine la consulta actual");return;}
 if(!network_ok){set_status("Red no disponible");return;}
 if(!read_url(aux_input)){set_status("Pega un enlace de archivo primero");return;}
 if(shared_folder(aux_input)){set_status("Selecciona un archivo, no una carpeta");return;}
 aux_hint[0]=0;
 if(!preview_busy&&preview_stamp&&preview_rc==0&&sceKernelGetProcessTimeWide()-preview_stamp<60000000&&!strcmp(aux_input,preview_input))strcpy(aux_hint,preview.direct);
 if(preview_busy){direct_pending=true;cancel_preview();set_status("Preparando enlace directo...");}
 else begin_aux(1);
}
static void save_direct(){
 // User explicitly requested export. No automatic persistence of signed URLs.
 FILE *f=fopen(ROOT "enlace-directo.txt","wb");
 if(!f){set_status("No se pudo guardar enlace");return;}
 int ok=fprintf(f,"%s\n",aux_direct.direct)>0;if(fclose(f))ok=0;
 set_status(ok?"Guardado: ux0:data/VUDNative/enlace-directo.txt":"Error guardando enlace");
}
