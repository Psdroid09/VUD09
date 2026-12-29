// SPDX-License-Identifier: GPL-3.0-only
/* Public GitHub browser; no credentials/tokens, one bounded request at a time.
 * Saved profiles persist; page snapshots are kept in RAM during navigation. */
static bool github_tab=false,gh_joinable=false;
static char gh_profiles[50][40],gh_owner[40],gh_repo[101],gh_source[URL_CAP],gh_error[256];
static bool gh_search_active=false,gh_search_more=false;
static char gh_query[181],gh_search_error[256];
static int gh_search_count,gh_search_page=1;
static struct {char name[40],info[24];} gh_search_items[100];
static int gh_profile_count,gh_level,gh_page=1,gh_busy,gh_abort,gh_result;
static uint64_t gh_release;
#define GH_CACHE_MAX 100
static struct {int count,more;GithubItem items[GH_CACHE_MAX];} gh_cache[3];
static GithubPage gh_result_page;
static bool gh_valid[3];
static int gh_saved_page[3];
static pthread_t gh_thread;
static int request_level,request_page;static char request_owner[40],request_repo[101],request_query[181];static uint64_t request_release;
static void load_profiles(){
 FILE *f=fopen(ROOT "github.txt","rb");if(!f)f=fopen(ROOT "github.bak","rb");if(!f)return;
 char line[80],owner[40],repo[101],link[100];
 while(gh_profile_count<50&&fgets(line,sizeof line,f)){
  line[strcspn(line,"\r\n")]=0;snprintf(link,sizeof link,"https://github.com/%s",line);
  if(github_public_url(link,owner,repo)!=1)continue;
  bool duplicate=false;for(int i=0;i<gh_profile_count;i++)if(!strcasecmp(owner,gh_profiles[i]))duplicate=true;
  if(!duplicate)strcpy(gh_profiles[gh_profile_count++],owner);
 }
 fclose(f);
}
static bool save_profiles(){
 FILE *f=fopen(ROOT "github.tmp","wb");if(!f)return false;
 bool ok=true;for(int i=0;i<gh_profile_count;i++)if(fprintf(f,"%s\n",gh_profiles[i])<0)ok=false;
 if(fclose(f))ok=false;
 if(ok&&!rename(ROOT "github.tmp",ROOT "github.txt"))return true;
 if(ok){remove(ROOT "github.bak");if(!rename(ROOT "github.txt",ROOT "github.bak")){
  if(!rename(ROOT "github.tmp",ROOT "github.txt")){remove(ROOT "github.bak");return true;}
  rename(ROOT "github.bak",ROOT "github.txt");
 }}
 remove(ROOT "github.tmp");return false;
}
static bool add_profile(const char *owner){
 for(int i=0;i<gh_profile_count;i++)if(!strcasecmp(owner,gh_profiles[i]))return true;
 if(gh_profile_count>=50)return false;
 strcpy(gh_profiles[gh_profile_count++],owner);
 if(save_profiles())return true;
 --gh_profile_count;return false;
}
static int gh_progress(void*,uint64_t,uint64_t){pthread_mutex_lock(&lock);int r=gh_abort;pthread_mutex_unlock(&lock);return r;}
static void *gh_worker(void*){
 int rc=request_level==0?
  github_search_users(request_query,request_page,CA,&gh_result_page,gh_progress,gh_error,sizeof gh_error):
  github_list(request_level-1,request_owner,request_repo,request_release,request_page,CA,&gh_result_page,gh_progress,gh_error,sizeof gh_error);
 pthread_mutex_lock(&lock);gh_result=rc;gh_busy=0;pthread_mutex_unlock(&lock);return nullptr;
}
static void gh_cancel(){if(gh_joinable){pthread_mutex_lock(&lock);gh_abort=1;pthread_mutex_unlock(&lock);}}
static void gh_request(){
 if((!gh_level&&!gh_search_active)||gh_joinable||!network_ok){set_status("Espera la consulta o revisa Wi-Fi");return;}
 request_level=gh_level;request_page=gh_level?gh_page:gh_search_page;request_release=gh_release;strcpy(request_owner,gh_owner);strcpy(request_repo,gh_repo);strcpy(request_query,gh_query);
 gh_busy=1;gh_abort=0;gh_result=-1;
 pthread_attr_t a;int rc=pthread_attr_init(&a);
 if(!rc){rc=pthread_attr_setstacksize(&a,512*1024);if(!rc)rc=pthread_create(&gh_thread,&a,gh_worker,nullptr);pthread_attr_destroy(&a);}
 if(rc){gh_busy=0;set_status("No se pudo iniciar consulta GitHub");return;}
 gh_joinable=true;set_status("Consultando GitHub...");
}
static void gh_search_clear(){
 gh_search_active=gh_search_more=false;gh_search_count=0;gh_search_page=1;
 gh_query[0]=gh_search_error[0]=0;
}
static bool gh_search_start(const char *value){
 if(gh_joinable){set_status("Espera la consulta actual");return false;}
 if(!network_ok&&*value){set_status("Revisa la conexion Wi-Fi");return false;}
 gh_search_clear();scroll=selected=0;
 while(*value==' ')value++;
 if(*value=='@')value++;
 size_t n=strlen(value);while(n&&value[n-1]==' ')n--;
 if(!n){set_status("Perfiles guardados");return true;}
 if(n>=sizeof gh_query){set_status("Nombre demasiado largo");return false;}
 memcpy(gh_query,value,n);gh_query[n]=0;
 gh_search_active=true;gh_request();return true;
}
static const char *gh_root_owner(int idx){return gh_search_active?gh_search_items[idx].name:gh_profiles[idx];}
static const char *gh_root_info(int idx){return gh_search_active?gh_search_items[idx].info:"Perfil publico";}
static bool gh_has_more(){
 return gh_level?gh_valid[gh_level-1]&&gh_cache[gh_level-1].more:gh_search_active&&gh_search_more;
}
static void gh_poll(){
 if(!gh_joinable)return;
 pthread_mutex_lock(&lock);int busy=gh_busy,rc=gh_result,aborted=gh_abort;pthread_mutex_unlock(&lock);
 if(busy)return;
 pthread_join(gh_thread,nullptr);gh_joinable=false;
 if(aborted||server_view!=2||!github_tab||request_level!=gh_level)return;
 if(!gh_level){
  if(!gh_search_active||request_page!=gh_search_page||strcmp(request_query,gh_query))return;
  if(!rc){
   if(gh_search_page==1)gh_search_count=0;
   for(int i=0;i<gh_result_page.count&&gh_search_count<100;i++){
    const auto &it=gh_result_page.items[i];bool duplicate=false;
    for(int j=0;j<gh_search_count;j++)if(!strcasecmp(gh_search_items[j].name,it.name))duplicate=true;
    if(duplicate)continue;
    auto &row=gh_search_items[gh_search_count++];
    snprintf(row.name,sizeof row.name,"%.39s",it.name);
    snprintf(row.info,sizeof row.info,"%.23s",it.info);
   }
   gh_search_more=gh_result_page.more&&gh_search_count<100;
   gh_search_error[0]=0;
  }else{
   snprintf(gh_search_error,sizeof gh_search_error,"%s",gh_error);
   if(gh_search_page>1)gh_search_page--;
   gh_search_more=false;
  }
  set_status(gh_error);refresh_rows();refresh_focus();return;
 }
 if(request_page!=gh_page)return;
 if(!rc){auto &cache=gh_cache[gh_level-1];if(gh_page==1)cache.count=0;
  for(int i=0;i<gh_result_page.count&&cache.count<GH_CACHE_MAX;i++)cache.items[cache.count++]=gh_result_page.items[i];
  cache.more=gh_result_page.more&&cache.count<GH_CACHE_MAX;gh_valid[gh_level-1]=true;gh_saved_page[gh_level-1]=gh_page;
  if(gh_level==3&&gh_page==1&&*gh_source&&cache.count<GH_CACHE_MAX){
   GithubItem &it=cache.items[cache.count++];memset(&it,0,sizeof it);
   strcpy(it.name,"Codigo fuente (ZIP)");strcpy(it.info,"Archivo fuente");strcpy(it.url,gh_source);
  }
 }else if(gh_page>1){gh_page--;gh_cache[gh_level-1].more=0;}
 set_status(gh_error);refresh_rows();refresh_focus();
}
static int gh_count(){return !gh_level?(gh_search_active?gh_search_count:gh_profile_count):gh_valid[gh_level-1]?gh_cache[gh_level-1].count:0;}
static void gh_open_owner(const char *owner,const char *repo){
 if(gh_joinable){set_status("Espera la consulta actual");return;}
 strcpy(gh_owner,owner);strcpy(gh_repo,repo);
 gh_level=*repo?2:1;gh_page=1;memset(gh_valid,0,sizeof gh_valid);scroll=selected=0;gh_request();
}
static void gh_back(){
 if(gh_joinable)gh_cancel();
 if(!gh_level){if(gh_search_active){gh_search_clear();scroll=selected=0;set_status("Perfiles guardados");layout_tab();refresh_rows();refresh_focus();return;}change(0);return;}
 gh_level--;scroll=selected=0;
 if(gh_level){gh_page=gh_valid[gh_level-1]?gh_saved_page[gh_level-1]:1;if(!gh_valid[gh_level-1])gh_request();}
 else gh_page=1;
 layout_tab();refresh_rows();refresh_focus();
}
static void gh_next(int delta){
 if(delta<=0||gh_joinable||!gh_has_more())return;
 if(gh_level)gh_page++;else gh_search_page++;
 gh_request();
}
static void gh_row(int idx,int op){
 if(gh_joinable||idx<0||idx>=gh_count())return;
 if(!gh_level){
  if(gh_search_active){
   const char *owner=gh_root_owner(idx);
   if(op==2)set_status(add_profile(owner)?"Perfil guardado":"No se pudo guardar; lista llena");
   else if(op==1)gh_open_owner(owner,"");
   return;
  }
  if(op==2){char old[40];strcpy(old,gh_profiles[idx]);::memmove(gh_profiles+idx,gh_profiles+idx+1,(--gh_profile_count-idx)*sizeof gh_profiles[0]);if(!save_profiles()){::memmove(gh_profiles+idx+1,gh_profiles+idx,(gh_profile_count-idx)*sizeof gh_profiles[0]);strcpy(gh_profiles[idx],old);gh_profile_count++;set_status("No se pudo guardar perfiles");}else avatar_forget(old);}
  else if(op==1)gh_open_owner(gh_profiles[idx],"");
  return;
 }
 GithubItem &it=gh_cache[gh_level-1].items[idx];
 if(op!=1)return;
 if(gh_level==1){snprintf(gh_repo,sizeof gh_repo,"%s",it.name);gh_level=2;gh_page=1;scroll=selected=0;gh_valid[1]=gh_valid[2]=false;gh_request();}
 else if(gh_level==2){gh_release=it.id;strcpy(gh_source,it.url);gh_level=3;gh_page=1;scroll=selected=0;gh_valid[2]=false;gh_request();}
 else if(!joinable&&!paused){set_url(it.url);change(0);launch(it.url,-1);}
 else if(enqueue(it.url,""))set_status("Archivo GitHub agregado a cola");
 else set_status("Cola llena o duplicada");
}

