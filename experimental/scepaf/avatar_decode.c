// SPDX-License-Identifier: GPL-3.0-only
/* Bounded decoder for public GitHub profile pictures. stb_image is distributed
 * with its own MIT/public domain license in stb_image.h. */
#define STBI_ONLY_PNG
#define STBI_ONLY_JPEG
#define STBI_ONLY_GIF
#define STBI_NO_STDIO
#define STBI_NO_SIMD
#define STBI_NO_HDR
#define STBI_NO_LINEAR
#define STBI_MAX_DIMENSIONS 512
#define STB_IMAGE_IMPLEMENTATION
#include "stb_image.h"
#include <stdint.h>
#include "avatar_decode.h"
int avatar_decode(const unsigned char *data,size_t n,uint8_t out[AVATAR_BYTES]){
 if(!data||!n||n>256*1024)return 0;
 int w,h,c;
 if(!stbi_info_from_memory(data,(int)n,&w,&h,&c)||w<=0||h<=0||w>512||h>512)return 0;
 stbi_uc *raw=stbi_load_from_memory(data,(int)n,&w,&h,&c,4);
 if(!raw)return 0;
 int size=w<h?w:h,left=(w-size)/2,top=(h-size)/2;
 for(int y=0;y<AVATAR_SIZE;y++)for(int x=0;x<AVATAR_SIZE;x++){
  int sx=left+(x*size+size/2)/AVATAR_SIZE,sy=top+(y*size+size/2)/AVATAR_SIZE;
  size_t i=((size_t)sy*w+sx)*4,j=((size_t)y*AVATAR_SIZE+x)*4;
  for(int k=0;k<4;k++)out[j+k]=raw[i+k];
 }
 stbi_image_free(raw);return 1;
}
