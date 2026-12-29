#ifndef VUD_FOLDER_TREE_H
#define VUD_FOLDER_TREE_H
#include "folder.h"
typedef void (*tree_status)(const char *folder,const char *file,unsigned completed,unsigned skipped);
typedef int (*tree_plan_status)(uint64_t total,uint64_t needed,unsigned files,int known,uint64_t finished);
int download_tree_ex(const char *url,const char *base,const char *ca,dl_progress progress,tree_status notify,tree_plan_status summary,char *error,size_t cap);
/* name_out, when nonnull, must hold 181 bytes. */
int download_tree_resume_named(const char *url,const char *base,const char *ca,dl_progress progress,tree_status notify,tree_plan_status summary,char *name_out,char *error,size_t cap);
int download_tree_resume(const char *url,const char *base,const char *ca,dl_progress progress,tree_status notify,tree_plan_status summary,char *error,size_t cap);
int download_tree(const char *url,const char *base,const char *ca,dl_progress progress,tree_status notify,char *error,size_t cap);
int recover_tree(const char *base);
int discard_tree_partial(const char *url,const char *base);
#endif

