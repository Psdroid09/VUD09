#ifndef DOWNLOAD_H
#define DOWNLOAD_H
#include <stdint.h>
#include <stddef.h>
#define URL_CAP 4096
#define WEB_MAX 50
#define DL_LINKS 2
typedef struct {int count;char url[WEB_MAX][URL_CAP];} WebLinks;
typedef int (*dl_progress)(void *,uint64_t,uint64_t);
/* Called after complete size/HTTP validation, before publishing the file. */
typedef int (*dl_journal)(void *,uint64_t);
/* Same transfer with separately located, persistent .part/.meta sidecars.
 * Caller owns the temporary namespace and migration. */
int download_file_journaled_at(const char *,const char *,const char *,const char *,dl_progress,void *,dl_journal,void *,char *,size_t);
int download_file_journaled(const char *,const char *,const char *,dl_progress,void *,dl_journal,void *,char *,size_t);
int download_file(const char *url,const char *dest,char *auto_name,WebLinks *links,const char *ca,dl_progress progress,void *user,char *error,size_t error_size);
int download_file_clean(const char *url,const char *dest,char *auto_name,WebLinks *links,const char *ca,dl_progress progress,void *user,char *error,size_t error_size);
int download_file_resumable(const char *url,const char *dest,char *auto_name,WebLinks *links,const char *ca,dl_progress progress,void *user,char *error,size_t cap);
typedef struct {char direct[URL_CAP],name[181];uint64_t size;int size_known;} MediaPreview;
int resolve_direct_link(const char *url,const char *ca,MediaPreview *out,dl_progress progress,void *user,char *error,size_t cap);
int mediafire_preview(const char *url,const char *ca,MediaPreview *out,dl_progress progress,void *user,char *error,size_t cap);
int download_file_with_hint(const char *url,const char *hint,const char *dest,char *auto_name,const char *ca,dl_progress progress,void *user,char *error,size_t cap);
int download_file_preserve_hint(const char *url,const char *hint,const char *dest,char *auto_name,const char *ca,dl_progress progress,void *user,char *error,size_t cap);
int discard_partial(const char *url,const char *dest,int auto_name);
#endif


