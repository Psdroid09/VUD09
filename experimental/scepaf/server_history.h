// SPDX-License-Identifier: GPL-3.0-only
#include "server_origin.h"
#include <time.h>
#define SERVER_MAX 200
struct ServerRecord {int server,loc,folder;uint64_t size;char name[181],link[URL_CAP],custom[900];};
static ServerRecord server_records[SERVER_MAX];
static int server_count;
static pthread_mutex_t history_lock=PTHREAD_MUTEX_INITIALIZER;
static const char *const server_names[]={"Google Drive","MediaFire","GitHub","Archive.org","Gofile","HTTP / HTTPS"};
static bool valid_custom_path(const char *p){
 if(strncmp(p,"ux0:/",5)||strlen(p)>=900||strpbrk(p,"\\:*?\"<>|")!=p+3)return false;
 // The only colon is the device separator; validate each path component.
 const char *q=p+5;
 while(*q){const char *end=strchr(q,'/');size_t n=end?(size_t)(end-q):strlen(q);if(!n||n>180)return false;
  char part[181];memcpy(part,q,n);part[n]=0;if(!valid_name(part)||reserved_file(part)||!strncasecmp(part,"VUDX",4))return false;
  if(!end)break;q=end+1;
 }
 return true;
}
static bool record_path(const ServerRecord &r,char *out,size_t cap){
 if(r.loc==4)return r.folder&&valid_custom_path(r.custom)&&snprintf(out,cap,"%s",r.custom)<(int)cap;
 return r.loc>=0&&r.loc<4&&(r.loc!=3||r.folder)&&valid_name(r.name)&&!reserved_file(r.name)&&snprintf(out,cap,"%s%s",paths[r.loc],r.name)<(int)cap;
}
static bool save_server_history(){
 FILE *f=fopen(ROOT "servidores.tmp","wb");if(!f)return false;
 bool ok=fputs("VUD-SERVERS-2\n",f)>=0;
 for(int i=0;i<server_count&&ok;i++){auto &r=server_records[i];ok=fprintf(f,"%d %d %d %llu\n%s\n%s\n%s\n",r.server,r.loc,r.folder,(unsigned long long)r.size,r.name,r.link,r.custom)>0;}
 if(fclose(f))ok=false;
 if(ok&&!rename(ROOT "servidores.tmp",ROOT "servidores.txt"))return true;
 if(ok){remove(ROOT "servidores.bak");if(!rename(ROOT "servidores.txt",ROOT "servidores.bak")){
  if(!rename(ROOT "servidores.tmp",ROOT "servidores.txt")){remove(ROOT "servidores.bak");return true;}
  rename(ROOT "servidores.bak",ROOT "servidores.txt");
 }}
 remove(ROOT "servidores.tmp");return false;
}
// A missing path is different from an inaccessible one. Some Vita storage
// drivers return EINVAL when a leaf is absent; verify by enumerating its
// existing parent before removing the record. Never touch the actual files.
static bool history_missing(const ServerRecord &r){
 char path[900];if(!record_path(r,path,sizeof path))return false;
 SceIoStat st={};int rc=sceIoGetstat(path,&st);
 if(rc>=0)return r.folder?!SCE_S_ISDIR(st.st_mode):!SCE_S_ISREG(st.st_mode);
 if((uint32_t)rc==0x80010002u)return true;
 if((uint32_t)rc!=0x80010016u)return false;
 size_t n=strlen(path);while(n>5&&path[n-1]=='/')path[--n]=0;
 char *slash=strrchr(path,'/'),*colon=strchr(path,':');
 const char *leaf=slash?slash+1:colon?colon+1:path;
 if(!*leaf)return false;
 char parent[900];size_t size=leaf-path;
 if(!size||size>=sizeof parent)return false;
 memcpy(parent,path,size);parent[size]=0;
 // The trailing slash is accepted by VitaShell and works for ux0:/.
 SceUID fd=sceIoDopen(parent);if(fd<0)return false;
 SceIoDirent e={};int got;
 while((got=sceIoDread(fd,&e))>0)if(!strcasecmp(e.d_name,leaf))break;
 sceIoDclose(fd);return got==0;
}
// Refresh a server as a single consistent snapshot. Keep links in Favorites
// and preserve records whose paths cannot be checked (e.g. a storage error).
static int sync_server_history(int server){
 SceUID root=sceIoDopen("ux0:/");if(root<0)return 0;sceIoDclose(root);
 pthread_mutex_lock(&history_lock);
 int kept=0,removed=0;
 for(int i=0;i<server_count;i++){
  if((server<0||server_records[i].server==server)&&history_missing(server_records[i])){removed++;continue;}
  if(kept!=i)server_records[kept]=server_records[i];kept++;
 }
 server_count=kept;
 static bool pending_save=false;
 if(removed)pending_save=true;
 if(pending_save&&save_server_history())pending_save=false;
 pthread_mutex_unlock(&history_lock);
 return removed;
}
static void load_server_history(){
 FILE *f=fopen(ROOT "servidores.txt","rb");if(!f)f=fopen(ROOT "servidores.bak","rb");
 if(f){char line[128],name[183],link[URL_CAP+2],custom[902];int version=0;
 if(fgets(line,sizeof line,f)){if(!strcmp(line,"VUD-SERVERS-1\n"))version=1;else if(!strcmp(line,"VUD-SERVERS-2\n"))version=2;}
 if(version){
  while(server_count<SERVER_MAX&&fgets(line,sizeof line,f)&&fgets(name,sizeof name,f)&&fgets(link,sizeof link,f)){
   ServerRecord r={};unsigned long long bytes;
   custom[0]=0;if(version==2){if(!fgets(custom,sizeof custom,f)||!strchr(custom,'\n'))break;custom[strcspn(custom,"\r\n")]=0;}
   if(sscanf(line,"%d %d %d %llu",&r.server,&r.loc,&r.folder,&bytes)!=4||r.server<0||r.server>5||r.loc<0||r.loc>(version==2?4:3)||(r.loc>=3&&!r.folder)||r.folder<0||r.folder>1||!strchr(name,'\n')||!strchr(link,'\n'))continue;
   name[strcspn(name,"\r\n")]=0;link[strcspn(link,"\r\n")]=0;
   if(!valid_name(name)||reserved_file(name)||(*link&&!allowed_job(link,"")))continue;
   if(r.loc==4&&!valid_custom_path(custom))continue;r.size=bytes;strcpy(r.name,name);strcpy(r.link,link);if(r.loc==4)strcpy(r.custom,custom);server_records[server_count++]=r;
  }
 }fclose(f);return;}
 // Older versions stored names only. Never guess which server supplied them.
 for(int i=0;i<records;i++)for(int loc=0;loc<3;loc++){
  ServerRecord r={};r.server=5;r.loc=loc;snprintf(r.name,sizeof r.name,"%s",recent[i]);
  char path[512];SceIoStat st={};if(!record_path(r,path,sizeof path)||sceIoGetstat(path,&st)<0)continue;
  r.folder=SCE_S_ISDIR(st.st_mode);r.size=st.st_size;bool duplicate=false;
  for(int j=0;j<server_count;j++)if(server_records[j].loc==loc&&!strcmp(server_records[j].name,r.name))duplicate=true;
  if(!duplicate&&server_count<SERVER_MAX)server_records[server_count++]=r;
 }
 save_server_history();
}
static bool note_server_history(const char *link,const char *name,int folder,int loc){
 ServerRecord r={};r.server=server_origin(link);r.loc=loc;r.folder=folder;
 snprintf(r.name,sizeof r.name,"%s",name);
 char path[512];SceIoStat st={};if(!record_path(r,path,sizeof path)||sceIoGetstat(path,&st)<0)return false;
 r.size=st.st_size;snprintf(r.link,sizeof r.link,"%s",link);
 pthread_mutex_lock(&history_lock);
 int i=0;for(;i<server_count;i++)if(server_records[i].loc==loc&&!strcmp(server_records[i].name,r.name))break;
 if(i==server_count&&server_count<SERVER_MAX)server_count++;
 if(i>=server_count)i=server_count-1;
 ::memmove(server_records+1,server_records,i*sizeof r);server_records[0]=r;
 bool ok=save_server_history();pthread_mutex_unlock(&history_lock);return ok;
}
// Extracted folders are local results, not new downloads. Keep the server
// grouping but do not attach a remote URL to a generated folder.
static bool note_extracted_folder(int server,int loc,const char *name){
 if(server<0||server>5||loc<0||loc>3||!valid_name(name)||reserved_file(name))return false;
 ServerRecord r={};r.server=server;r.loc=loc;r.folder=1;strcpy(r.name,name);
 char path[512];SceIoStat st={};if(!record_path(r,path,sizeof path)||sceIoGetstat(path,&st)<0||!SCE_S_ISDIR(st.st_mode))return false;
 pthread_mutex_lock(&history_lock);
 int i=0;for(;i<server_count;i++)if(server_records[i].loc==loc&&!strcmp(server_records[i].name,name))break;
 if(i==server_count&&server_count<SERVER_MAX)server_count++;
 if(i>=server_count)i=server_count-1;
 ::memmove(server_records+1,server_records,i*sizeof r);server_records[0]=r;
 bool ok=save_server_history();pthread_mutex_unlock(&history_lock);return ok;
}
static bool note_custom_extracted(int server,const char *path){
 if(server<0||server>5||!valid_custom_path(path))return false;
 ServerRecord r={};r.server=server;r.loc=4;r.folder=1;strcpy(r.custom,path);
 size_t n=strlen(r.custom);while(n>5&&r.custom[n-1]=='/')r.custom[--n]=0;
 const char *name=strrchr(r.custom,'/')+1;snprintf(r.name,sizeof r.name,"%s",*name?name:"Raiz ux0");
 pthread_mutex_lock(&history_lock);
 int i=0;for(;i<server_count;i++)if(server_records[i].server==server&&server_records[i].loc==4&&!strcmp(server_records[i].custom,r.custom))break;
 if(i==server_count&&server_count<SERVER_MAX)server_count++;
 if(i>=server_count)i=server_count-1;
 ::memmove(server_records+1,server_records,i*sizeof r);server_records[0]=r;
 bool ok=save_server_history();pthread_mutex_unlock(&history_lock);return ok;
}
static bool name_contains(const char *name,const char *query){
 if(!*query)return true;size_t n=strlen(query);for(;*name;name++)if(!strncasecmp(name,query,n))return true;return false;
}
static int history_at(int server,int index,ServerRecord *out,const char *query=""){
 pthread_mutex_lock(&history_lock);int n=0,found=0;
 for(int i=0;i<server_count;i++)if(server_records[i].server==server&&name_contains(server_records[i].name,query)){if(n==index&&out){*out=server_records[i];found=1;break;}n++;}
 pthread_mutex_unlock(&history_lock);return out?found:n;
}

static uint64_t history_bytes(int server){
 pthread_mutex_lock(&history_lock);uint64_t bytes=0;for(int i=0;i<server_count;i++)if(server_records[i].server==server&&!server_records[i].folder)bytes+=server_records[i].size;
 pthread_mutex_unlock(&history_lock);return bytes;
}
static bool history_link_seen(const char *u,bool prefix){
 if(!*u)return false;pthread_mutex_lock(&history_lock);bool found=false;
 for(int i=0;i<server_count;i++)if(prefix?!strncmp(server_records[i].link,u,strlen(u)):!strcmp(server_records[i].link,u)){found=true;break;}
 pthread_mutex_unlock(&history_lock);return found;
}
