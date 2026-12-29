// SPDX-License-Identifier: GPL-3.0-only
#ifndef VUD_VPK_INSTALL_H
#define VUD_VPK_INSTALL_H
#include <stdint.h>
#include <stddef.h>
typedef struct {char title[128],id[10],version[16],content_id[48];uint64_t size;} VpkInfo;
int vpk_inspect(const char *path,VpkInfo *info,char *msg,size_t cap);
int vpk_install(const char *base,const char *name,const VpkInfo *expected,int delete_source,int(*stop)(void),void(*progress)(uint64_t),char *msg,size_t cap);
#endif
