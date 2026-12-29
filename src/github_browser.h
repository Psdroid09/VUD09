#ifndef VUD_GITHUB_BROWSER_H
#define VUD_GITHUB_BROWSER_H
#include "download.h"
#define GH_PER_PAGE 20
#define GH_ROWS (GH_PER_PAGE+1)
typedef struct {char name[181],info[181],url[URL_CAP];uint64_t id,size;} GithubItem;
typedef struct {int count,more;GithubItem items[GH_ROWS];} GithubPage;
enum GithubKind {GH_REPOS,GH_RELEASES,GH_ASSETS};
int github_input_target(const char*,char owner[40],char repo[101]);
int github_search_users(const char*,int,const char*,GithubPage*,dl_progress,char*,size_t);
int github_public_url(const char*,char owner[40],char repo[101]);
int github_list(int kind,const char *owner,const char *repo,uint64_t release,int page,const char *ca,GithubPage *out,dl_progress cb,char *msg,size_t cap);
int github_fetch_avatar(const char *owner,const char *ca,char **data,size_t *size,dl_progress cb);
#endif

