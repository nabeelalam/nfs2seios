
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "TextureDigest.h"
#include "HorizonCatalog.h"
struct NfsHorizonGpuReceipt {uint32_t id,start;uintptr_t context;uint64_t generation;unsigned uploads,draws;};
static int nfs_horizon_choose(const struct NfsHorizonGpuReceipt*receipts,uintptr_t context,uint64_t generation,uint32_t bound,int*tile){
 int selected=-1;*tile=-1;if(!generation||!context||!bound)return -1;
 for(unsigned t=0;t<7;++t){
  if(!nfs_horizon_catalog[t].enabled)continue;
  int complete=1,matched=-1;
  for(unsigned i=0;i<8;++i){const struct NfsHorizonGpuReceipt*r=&receipts[t*8+i];
   if(!r->uploads||r->generation!=generation||r->context!=context){complete=0;break;}
   if(r->id==bound)matched=(int)i;
  }
  if(complete&&matched>=0){if(selected>=0){*tile=-1;return -1;}selected=(int)t;*tile=matched;}
 }
 return selected;
}
static struct NfsHorizonGpuReceipt nfs_horizon_gpu_receipts[56];
static uint64_t nfs_horizon_gpu_generation=0;
static int nfs_horizon_gpu_generation_exhausted=0;
static unsigned nfs_horizon_context_lines=0;
static void nfs_horizon_gpu_created(void){
 memset(nfs_horizon_gpu_receipts,0,sizeof(nfs_horizon_gpu_receipts));
 if(nfs_horizon_gpu_generation_exhausted)return;
 if(nfs_horizon_gpu_generation==UINT64_MAX){nfs_horizon_gpu_generation=0;nfs_horizon_gpu_generation_exhausted=1;return;}
 ++nfs_horizon_gpu_generation;
 if(nfs_horizon_context_lines++<16)fprintf(stderr,"HORIZON CONTEXT created generation=%llu token=%llx\n",(unsigned long long)nfs_horizon_gpu_generation,(unsigned long long)(uintptr_t)g_glCtx);
}
static void nfs_horizon_gpu_retired(int canDelete){
 memset(nfs_horizon_gpu_receipts,0,sizeof(nfs_horizon_gpu_receipts));
 if(nfs_horizon_context_lines++<16)fprintf(stderr,"HORIZON CONTEXT retired generation=%llu delete=%u\n",(unsigned long long)nfs_horizon_gpu_generation,canDelete?1:0);
}

static unsigned nfs_horizon_gpu_lines=0;
static int nfs_horizon_gpu_enabled(void){const char*p=getenv("NFS_PRIVATE_HORIZON_TRACE");return p&&p[0]=='1'&&!p[1];}
static int nfs_horizon_gpu_atlas_requested(void){const char*p=getenv("NFS_PRIVATE_HORIZON_ATLAS");return p&&p[0]=='1'&&!p[1];}
static void nfs_horizon_gpu_uploaded(TextureInfo*ti){
 const int saved=errno;if(!nfs_horizon_gpu_enabled()||!nfs_horizon_gpu_generation||nfs_horizon_gpu_generation_exhausted){errno=saved;return;}
 const uintptr_t p=(uintptr_t)ti->data,base=(uintptr_t)g_textureMem;
 if(p<base||p-base>sizeof(g_textureMem)){errno=saved;return;}
 const uint32_t start=(uint32_t)(p-base);
 for(unsigned i=0;i<56;++i)if(nfs_horizon_gpu_receipts[i].id==ti->id||nfs_horizon_gpu_receipts[i].start==start)memset(&nfs_horizon_gpu_receipts[i],0,sizeof(nfs_horizon_gpu_receipts[i]));
 if(ti->fmt!=GR_TEXFMT_ARGB_1555||ti->size!=128||sizeof(g_textureMem)-(p-base)<32768){errno=saved;return;}
 unsigned char digest[32];if(!nfs_texture_sha256(ti->data,32768,digest)){errno=saved;return;}
 for(unsigned i=0;i<56;++i)if(!memcmp(digest,nfs_horizon_gpu_pins[i],32)){
  struct NfsHorizonGpuReceipt*r=&nfs_horizon_gpu_receipts[i];r->id=ti->id;r->start=start;r->context=(uintptr_t)g_glCtx;r->generation=nfs_horizon_gpu_generation;r->uploads=1;
  if(nfs_horizon_gpu_lines<64&&nfs_horizon_gpu_enabled()){
   char hex[65];static const char h[]="0123456789abcdef";for(unsigned k=0;k<32;++k){hex[2*k]=h[digest[k]>>4];hex[2*k+1]=h[digest[k]&15];}hex[64]=0;
   ++nfs_horizon_gpu_lines;fprintf(stderr,"HORIZON GPU uploaded tile=%u start=%08x id=%u context=%llx size=128x128 format=%u sha=%s generation=%llu\n",i,start,ti->id,(unsigned long long)r->context,ti->fmt,hex,(unsigned long long)r->generation);
  }
  break;
 }
 errno=saved;
}
