// SPDX-License-Identifier: GPL-3.0-only
/* One background task, keyed by the immutable username snapshot. Never write
 * a PAF texture from the worker. No image work competes with active transfers. */
#include "avatar_decode.h"
#define AVATAR_MAX 50
struct AvatarEntry {char owner[40];uint8_t pixels[AVATAR_BYTES];bool valid;uint64_t retry;};
static AvatarEntry avatars[AVATAR_MAX];
static unsigned avatar_cursor;
static pthread_t avatar_thread;
static bool avatar_joinable,avatar_done,avatar_abort,avatar_ok,avatar_network;
static char avatar_owner[40];
static uint8_t avatar_result[AVATAR_BYTES];
static uint64_t avatar_started;
static const unsigned avatar_widgets[]={vud_srv_avatar0,vud_srv_avatar1,vud_srv_avatar2,vud_srv_avatar3,vud_srv_avatar4};
static char avatar_rows[5][40];
static bool avatar_saved(const char *owner){
 for(int i=0;i<gh_profile_count;i++)if(!strcasecmp(owner,gh_profiles[i]))return true;
 return false;
}
static AvatarEntry *avatar_entry(const char *owner,bool create){
 for(auto &entry:avatars)if(*entry.owner&&!strcasecmp(owner,entry.owner))return &entry;
 if(!create)return nullptr;
 for(auto &entry:avatars)if(!*entry.owner||!avatar_saved(entry.owner)){
  entry={};snprintf(entry.owner,sizeof entry.owner,"%s",owner);return &entry;
 }
 auto &entry=avatars[avatar_cursor++%AVATAR_MAX];entry={};snprintf(entry.owner,sizeof entry.owner,"%s",owner);return &entry;
}
static int avatar_progress(void*,uint64_t,uint64_t){
 pthread_mutex_lock(&lock);bool cancel=avatar_abort;pthread_mutex_unlock(&lock);
 return cancel||sceKernelGetProcessTimeWide()-avatar_started>14000000ULL;
}
static void avatar_path(char *out,size_t cap,const char *owner,const char *suffix){
 snprintf(out,cap,ROOT "avatars/%s.%s",owner,suffix);
}
static void *avatar_worker(void*){
 char cache[160],tmp[160];avatar_path(cache,sizeof cache,avatar_owner,"rgba");avatar_path(tmp,sizeof tmp,avatar_owner,"tmp");
 bool ok=false;FILE *f=fopen(cache,"rb");
 if(f){char tag[4];ok=fread(tag,1,4,f)==4&&!memcmp(tag,"VUA1",4)&&fread(avatar_result,1,sizeof avatar_result,f)==sizeof avatar_result&&fgetc(f)==EOF;fclose(f);}
 if(!ok&&avatar_network&&!avatar_progress(nullptr,0,0)){
  char *data=nullptr;size_t n=0;
  if(!github_fetch_avatar(avatar_owner,CA,&data,&n,avatar_progress)&&!avatar_progress(nullptr,0,0))
   ok=avatar_decode((const unsigned char*)data,n,avatar_result);
  free(data);
  if(ok&&!avatar_progress(nullptr,0,0)){
   f=fopen(tmp,"wb");
   if(f){bool wrote=fwrite("VUA1",1,4,f)==4&&fwrite(avatar_result,1,sizeof avatar_result,f)==sizeof avatar_result;if(fclose(f))wrote=false;
    if(wrote){if(rename(tmp,cache))remove(tmp);}else remove(tmp);}
  }
 }
 pthread_mutex_lock(&lock);avatar_ok=ok;avatar_done=true;pthread_mutex_unlock(&lock);
 return nullptr;
}
static void avatar_forget(const char *owner){
 if(auto *entry=avatar_entry(owner,false))entry->owner[0]=0;
 for(auto &row:avatar_rows)if(!strcasecmp(row,owner))row[0]=0;
 char path[160];avatar_path(path,sizeof path,owner,"rgba");remove(path);
 avatar_path(path,sizeof path,owner,"tmp");remove(path);
}
static bool avatar_draw(int row,const char *owner){
 AvatarEntry *entry=avatar_entry(owner,false);
 if(!entry||!entry->valid){avatar_rows[row][0]=0;return false;}
 if(strcasecmp(avatar_rows[row],owner)){
  visible(avatar_widgets[row],true);
  if(!upload_rgba(avatar_widgets[row],entry->pixels,AVATAR_SIZE,AVATAR_SIZE))return false;
  snprintf(avatar_rows[row],sizeof avatar_rows[row],"%s",owner);
 }
 return true;
}
static void avatar_poll(bool allowed,const char *const owners[5]){
 if(avatar_joinable){
  pthread_mutex_lock(&lock);
  bool ready=avatar_done;if(!allowed)avatar_abort=true;
  bool success=avatar_ok,aborted=avatar_abort;
  pthread_mutex_unlock(&lock);
  if(!ready)return;
  pthread_join(avatar_thread,nullptr);avatar_joinable=false;
  if(avatar_saved(avatar_owner)){
   if(!aborted){auto *entry=avatar_entry(avatar_owner,true);entry->valid=success;entry->retry=sceKernelGetProcessTimeWide()+60000000ULL;if(success)::memcpy(entry->pixels,avatar_result,sizeof avatar_result);}
  }else avatar_forget(avatar_owner);
 }
 if(!allowed)return;
 for(int i=0;i<5;i++){
  const char *owner=owners[i];if(!owner||!*owner)continue;
  auto *entry=avatar_entry(owner,true);if(entry->valid||sceKernelGetProcessTimeWide()<entry->retry)continue;
  snprintf(avatar_owner,sizeof avatar_owner,"%s",owner);
  avatar_started=sceKernelGetProcessTimeWide();avatar_network=network_ok!=0;avatar_done=avatar_abort=avatar_ok=false;
  pthread_attr_t a;int rc=pthread_attr_init(&a);
  if(!rc){rc=pthread_attr_setstacksize(&a,512*1024);if(!rc)rc=pthread_create(&avatar_thread,&a,avatar_worker,nullptr);pthread_attr_destroy(&a);}
  if(rc)entry->retry=avatar_started+60000000ULL;else avatar_joinable=true;
  break;
 }
}
