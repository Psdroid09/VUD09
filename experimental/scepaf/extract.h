#ifndef VUD_EXTRACT_H
#define VUD_EXTRACT_H
#include <stdint.h>
#include <stddef.h>
int unpack_archive_publish(const char *,const char *,const char *,const char *,int,int(*)(void),void(*)(uint64_t),char *,size_t,char *,size_t);
int unpack_archive_result(const char *,const char *,const char *,const char *,int(*)(void),void(*)(uint64_t),char *,size_t,char *,size_t);
int unpack_archive_ex(const char *,const char *,const char *,const char *,int(*)(void),void(*)(uint64_t),char *,size_t);
int unpack_archive(const char *,const char *,int(*)(void),void(*)(uint64_t),char *,size_t);
#endif
