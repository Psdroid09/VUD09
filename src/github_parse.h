#ifndef VUD_GITHUB_PARSE_H
#define VUD_GITHUB_PARSE_H
#include "github_browser.h"
#include "media_folder.h"
static int gh_token(const char *s,size_t max,int user){
 size_t n=strlen(s);if(!n||n>max||s[0]=='.'||s[0]=='-'||s[n-1]=='-')return 0;
 for(size_t i=0;i<n;i++)if(!isalnum((unsigned char)s[i])&&s[i]!='-'&&(user||(s[i]!='_'&&s[i]!='.')))return 0;
 return 1;
}
int github_public_url(const char *url,char owner[40],char repo[101]){
 const char *host="https://github.com/";owner[0]=repo[0]=0;
 if(strncmp(url,host,strlen(host)))return 0;
 const char *p=url+strlen(host),*slash=strchr(p,'/');size_t n=slash?(size_t)(slash-p):strlen(p);
 if(!n||n>=40)return 0;
 memcpy(owner,p,n);owner[n]=0;if(!gh_token(owner,39,1))return 0;
 if(!slash||!slash[1])return 1;
 p=slash+1;slash=strchr(p,'/');n=slash?(size_t)(slash-p):strlen(p);
 if(!n||n>=101||(slash&&slash[1]))return 0;
 memcpy(repo,p,n);repo[n]=0;if(n>4&&!strcmp(repo+n-4,".git"))repo[n-4]=0;
 return gh_token(repo,100,0)?2:0;
}
/* Normalize public GitHub URLs from the main download input. Never
 * interpret a non-GitHub server URL as a repository. */
int github_input_target(const char *input,char owner[40],char repo[101]){
 const char *p=input;char link[256];
 if(!strncmp(p,"https://github.com/",19))p+=19;
 else if(!strncmp(p,"http://github.com/",18))p+=18;
 else if(!strncmp(p,"https://www.github.com/",23))p+=23;
 else if(!strncmp(p,"github.com/",11))p+=11;
 else return 0;
 size_t n=strcspn(p,"?#");
 if(!n||n>=200)return 0;
 const char *slash=memchr(p,'/',n);
 if(slash&&memchr(slash+1,'/',(size_t)(p+n-slash-1))){
  if(n>=10&&!memcmp(p+n-10,"/releases/",10))n-=10;
  else if(n>=9&&!memcmp(p+n-9,"/releases",9))n-=9;
 }
 if(snprintf(link,sizeof link,"https://github.com/%.*s",(int)n,p)>=(int)sizeof link)return 0;
 return github_public_url(link,owner,repo);
}
static uint64_t gh_uint(Span obj,const char *key){
 Span v;if(!mf_member(obj,key,&v)||v.begin>=v.end||!isdigit((unsigned char)*v.begin))return 0;
 char *e;unsigned long long n=strtoull(v.begin,&e,10);while(e<v.end&&isspace((unsigned char)*e))e++;return e==v.end?n:0;
}
static int gh_true(Span obj,const char *key){Span v;return mf_member(obj,key,&v)&&v.end-v.begin==4&&!memcmp(v.begin,"true",4);}
static int gh_link(Span obj,const char *key,const char *prefix,char *out){
 if(!mf_text(obj,key,out,URL_CAP,0))return 0;
 return !strncasecmp(out,prefix,strlen(prefix))&&!strpbrk(out,"\r\n \t\\")&&strlen(out)>strlen(prefix);
}
/* Search uses a JSON object with an items array, unlike repo listings. */
static inline int gh_parse_users(char *data,int page,GithubPage *out){
 memset(out,0,sizeof *out);
 Span root={data,data+strlen(data)},items,total;
 if(!mf_member(root,"items",&items)||!mf_member(root,"total_count",&total))return 0;
 uint64_t count=gh_uint(root,"total_count");
 char *p=drive_ws(items.begin);if(p>=items.end||*p++!='[')return 0;
 p=drive_ws(p);if(*p==']')return 1;
 int seen=0;
 while(p<items.end&&*p=='{'){
  char *end=field_end(p);if(!end||end>items.end)return 0;
  Span o={p,end};char login[40],type[24];
  if(mf_text(o,"login",login,sizeof login,1)&&gh_token(login,39,1)&&
     mf_text(o,"type",type,sizeof type,0)&&(!strcmp(type,"User")||!strcmp(type,"Organization"))&&out->count<GH_PER_PAGE){
   int duplicate=0;
   for(int i=0;i<out->count;i++)if(!strcasecmp(out->items[i].name,login))duplicate=1;
   if(!duplicate){
    GithubItem *it=&out->items[out->count++];
    snprintf(it->name,sizeof it->name,"%s",login);
    snprintf(it->info,sizeof it->info,"%s",!strcmp(type,"Organization")?"Organizacion":"Usuario");
   }
  }
  seen++;p=drive_ws(end);
  if(*p==']'){
   out->more=seen>=GH_PER_PAGE&&(uint64_t)page*GH_PER_PAGE<count;
   return 1;
  }
  if(*p++!=',')return 0;
  p=drive_ws(p);
 }
 return 0;
}
static int gh_parse(char *data,int kind,const char *owner,const char *repo,GithubPage *out){
 memset(out,0,sizeof *out);char *p=drive_ws(data);
 if(*p++!='[')return 0;
  p=drive_ws(p);if(*p==']')return 1;
 int seen=0;char prefix[256];
 while(*p=='{'){
  char *end=field_end(p);if(!end)return 0;Span o={p,end};
  GithubItem it={0};int good=0;
  if(kind==GH_REPOS){
   good=mf_text(o,"name",it.name,sizeof it.name,0)&&gh_token(it.name,100,0)&&!gh_true(o,"private");
   if(!mf_text(o,"description",it.info,sizeof it.info,0))snprintf(it.info,sizeof it.info,"Repositorio publico");
  }else if(kind==GH_RELEASES){
   char date[32]={0},tag[181]={0};it.id=gh_uint(o,"id");
   good=it.id&&!gh_true(o,"draft")&&mf_text(o,"tag_name",tag,sizeof tag,0);
   if(!mf_text(o,"name",it.name,sizeof it.name,0)||!*it.name)snprintf(it.name,sizeof it.name,"%s",tag);
   mf_text(o,"published_at",date,sizeof date,0);snprintf(it.info,sizeof it.info,"%.130s | %.10s%s",tag,date,gh_true(o,"prerelease")?" beta":"");
   snprintf(prefix,sizeof prefix,"https://api.github.com/repos/%s/%s/zipball/",owner,repo);
   if(!gh_link(o,"zipball_url",prefix,it.url))it.url[0]=0;
  }else{
   snprintf(prefix,sizeof prefix,"https://github.com/%s/%s/releases/download/",owner,repo);
   good=mf_text(o,"name",it.name,sizeof it.name,0)&&gh_link(o,"browser_download_url",prefix,it.url);
   it.size=gh_uint(o,"size");snprintf(it.info,sizeof it.info,"%.2f MiB",(double)it.size/1048576.);
  }
  seen++;if(good&&out->count<GH_PER_PAGE)out->items[out->count++]=it;
  p=drive_ws(end);if(*p==']'){out->more=seen>=GH_PER_PAGE;return 1;}
  if(*p++!=',')return 0;
  p=drive_ws(p);
 }
 return 0;
}
#endif

