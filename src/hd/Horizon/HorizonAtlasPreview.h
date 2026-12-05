#include <SDL3/SDL_filesystem.h>

#include <zlib.h>
static int nfs_horizon_atlas_track=-1;
static uintptr_t nfs_horizon_atlas_context=0;
static uint64_t nfs_horizon_atlas_generation=0;
static GLuint nfs_horizon_atlas_texture=0,nfs_horizon_atlas_program=0;
static GLint nfs_horizon_atlas_active_loc=-1,nfs_horizon_atlas_rect_loc=-1,nfs_horizon_atlas_sampler_loc=-1;
static GLint nfs_horizon_atlas_previous_unit=GL_TEXTURE0,nfs_horizon_atlas_previous_texture=0;
static int nfs_horizon_atlas_active=0,nfs_horizon_atlas_tile=-1;
static unsigned nfs_horizon_atlas_lines=0;
static unsigned nfs_horizon_atlas_layout_count=0,nfs_horizon_atlas_layout_width[4],nfs_horizon_atlas_layout_height[4],nfs_horizon_atlas_layout_views[4];
static void nfs_horizon_atlas_retired(int canDelete){
 if(canDelete&&nfs_horizon_atlas_texture&&nfs_horizon_atlas_context==(uintptr_t)g_glCtx&&nfs_horizon_atlas_generation==nfs_horizon_gpu_generation)glDeleteTextures(1,&nfs_horizon_atlas_texture);
 nfs_horizon_atlas_track=-1;nfs_horizon_atlas_context=0;nfs_horizon_atlas_generation=0;nfs_horizon_atlas_texture=0;nfs_horizon_atlas_program=0;
 nfs_horizon_atlas_active_loc=nfs_horizon_atlas_rect_loc=nfs_horizon_atlas_sampler_loc=-1;nfs_horizon_atlas_active=0;nfs_horizon_atlas_tile=-1;
 nfs_horizon_atlas_lines=0;nfs_horizon_atlas_layout_count=0;memset(nfs_horizon_atlas_layout_views,0,sizeof(nfs_horizon_atlas_layout_views));
}

static uint32_t nfs_horizon_atlas_u32(const unsigned char*p){return(uint32_t)p[0]|(uint32_t)p[1]<<8|(uint32_t)p[2]<<16|(uint32_t)p[3]<<24;}
static int nfs_horizon_atlas_wanted(void){const char*p=getenv("NFS_PRIVATE_HORIZON_ATLAS");return p&&p[0]=='1'&&!p[1];}
static int nfs_horizon_atlas_load(int track){
 const struct NfsHorizonAtlasSpec*spec=&nfs_horizon_catalog[track];
 if(nfs_horizon_atlas_track!=track)nfs_horizon_atlas_retired(1);
 nfs_horizon_atlas_track=track;
 if(nfs_horizon_atlas_context==(uintptr_t)g_glCtx&&nfs_horizon_atlas_generation==nfs_horizon_gpu_generation)return nfs_horizon_atlas_texture!=0;
 nfs_horizon_atlas_context=(uintptr_t)g_glCtx;nfs_horizon_atlas_generation=nfs_horizon_gpu_generation;nfs_horizon_atlas_texture=0;nfs_horizon_atlas_program=0;
 FILE*file=NULL;unsigned char*packed=NULL,*pixels=NULL;int success=0;unsigned char digest[32];GLint maxSize=0,units=0;GLuint texture=0;
 const size_t bytes=spec->bytes;{
  /* The imported game folder is the working directory on iPad. The
     enhancement pack belongs to the app bundle, independently of that folder. */
  const char*base=SDL_GetBasePath();
  if(!base)goto done;
  char*path=NULL;
  if(SDL_asprintf(&path,"%s%s",base,spec->file)<0)goto done;
  file=fopen(path,"rb");
  SDL_free(path);
  if(!file)goto done;
 }
 packed=(unsigned char*)malloc(bytes);if(!packed)goto done;
 if(fread(packed,1,bytes,file)!=bytes||fgetc(file)!=EOF)goto done;
 if(!nfs_texture_sha256(packed,bytes,digest)||memcmp(digest,spec->packPin,32))goto done;
 if(memcmp(packed,"NFSHRZA1",8)||nfs_horizon_atlas_u32(packed+8)!=1||nfs_horizon_atlas_u32(packed+12)!=spec->width||nfs_horizon_atlas_u32(packed+16)!=spec->height||nfs_horizon_atlas_u32(packed+20)!=spec->decoded||nfs_horizon_atlas_u32(packed+24)!=spec->compressed||memcmp(packed+44,spec->pixelPin,32))goto done;
 pixels=(unsigned char*)malloc(spec->decoded);if(!pixels)goto done;
 {uLongf output=spec->decoded;if(uncompress(pixels,&output,packed+76,spec->compressed)!=Z_OK||output!=spec->decoded)goto done;}
 if(!nfs_texture_sha256(pixels,spec->decoded,digest)||memcmp(digest,spec->pixelPin,32))goto done;
 glGetIntegerv(GL_MAX_TEXTURE_SIZE,&maxSize);glGetIntegerv(GL_MAX_TEXTURE_IMAGE_UNITS,&units);if(maxSize<(GLint)spec->width||maxSize<(GLint)spec->height||units<3)goto done;
 glGetIntegerv(GL_ACTIVE_TEXTURE,&nfs_horizon_atlas_previous_unit);glActiveTexture(GL_TEXTURE2);glGetIntegerv(GL_TEXTURE_BINDING_2D,&nfs_horizon_atlas_previous_texture);
 glGenTextures(1,&texture);if(texture){glBindTexture(GL_TEXTURE_2D,texture);glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MIN_FILTER,GL_LINEAR);glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MAG_FILTER,GL_LINEAR);glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_WRAP_S,GL_CLAMP_TO_EDGE);glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_WRAP_T,GL_CLAMP_TO_EDGE);glTexImage2D(GL_TEXTURE_2D,0,GL_RGBA,spec->width,spec->height,0,GL_RGBA,GL_UNSIGNED_BYTE,pixels);nfs_horizon_atlas_texture=texture;success=1;}
 glBindTexture(GL_TEXTURE_2D,(GLuint)nfs_horizon_atlas_previous_texture);glActiveTexture((GLenum)nfs_horizon_atlas_previous_unit);
 done:
 if(file)fclose(file);free(packed);free(pixels);
 if(nfs_horizon_atlas_lines++<32)fprintf(stderr,"HORIZON ATLAS loaded accepted=%u track=%u size=%ux%u decodedBytes=%u generation=%llu\n",success,spec->fileId,spec->width,spec->height,spec->decoded,(unsigned long long)nfs_horizon_atlas_generation);
 return success;
}
static void nfs_horizon_atlas_before(void){
 const int saved=errno;nfs_horizon_atlas_active=0;if(!nfs_horizon_atlas_wanted()||!g_textureEnabled||!g_trianglesCount){errno=saved;return;}
 if(!nfs_horizon_gpu_generation||nfs_horizon_gpu_generation_exhausted){errno=saved;return;}
 GLint active=0,bound=0,program=0;glGetIntegerv(GL_ACTIVE_TEXTURE,&active);glGetIntegerv(GL_TEXTURE_BINDING_2D,&bound);glGetIntegerv(GL_CURRENT_PROGRAM,&program);
 if(active!=GL_TEXTURE0||program!=(GLint)g_shaderProgram){errno=saved;return;}
 int tile=-1;int track=nfs_horizon_choose(nfs_horizon_gpu_receipts,(uintptr_t)g_glCtx,nfs_horizon_gpu_generation,(uint32_t)bound,&tile);
 if(track<0||!nfs_horizon_atlas_load(track)){errno=saved;return;}
 const struct NfsHorizonAtlasSpec*spec=&nfs_horizon_catalog[track];
 if(nfs_horizon_atlas_program!=g_shaderProgram){nfs_horizon_atlas_active_loc=glGetUniformLocation(g_shaderProgram,"uHorizonActive");nfs_horizon_atlas_rect_loc=glGetUniformLocation(g_shaderProgram,"uHorizonRect");nfs_horizon_atlas_sampler_loc=glGetUniformLocation(g_shaderProgram,"uHorizonSampler");nfs_horizon_atlas_program=g_shaderProgram;}
 if(nfs_horizon_atlas_active_loc<0||nfs_horizon_atlas_rect_loc<0||nfs_horizon_atlas_sampler_loc<0){errno=saved;return;}
 nfs_horizon_atlas_previous_unit=active;glActiveTexture(GL_TEXTURE2);glGetIntegerv(GL_TEXTURE_BINDING_2D,&nfs_horizon_atlas_previous_texture);glBindTexture(GL_TEXTURE_2D,nfs_horizon_atlas_texture);glActiveTexture(GL_TEXTURE0);
 glUniform1i(nfs_horizon_atlas_sampler_loc,2);glUniform4f(nfs_horizon_atlas_rect_loc,(spec->frame[0]+tile*spec->frame[2]/8.0f)/spec->width,spec->frame[1]/spec->height,spec->frame[2]/(8.0f*spec->width),spec->frame[3]/spec->height);glUniform1f(nfs_horizon_atlas_active_loc,1.0f);nfs_horizon_atlas_active=1;nfs_horizon_atlas_tile=tile;errno=saved;
}

static void nfs_horizon_atlas_after(void){const int saved=errno;
 if(nfs_horizon_atlas_active){
  glUniform1f(nfs_horizon_atlas_active_loc,0.0f);glActiveTexture(GL_TEXTURE2);glBindTexture(GL_TEXTURE_2D,(GLuint)nfs_horizon_atlas_previous_texture);glActiveTexture((GLenum)nfs_horizon_atlas_previous_unit);
  if(nfs_horizon_gpu_enabled()){
   GLint viewport[4];glGetIntegerv(GL_VIEWPORT,viewport);
   if(nfs_horizon_atlas_lines++<32)fprintf(stderr,"HORIZON ATLAS submitted tile=%d atlas=%u triangles=%u viewport=%d,%d,%d,%d generation=%llu\n",nfs_horizon_atlas_tile,nfs_horizon_atlas_texture,g_trianglesCount,viewport[0],viewport[1],viewport[2],viewport[3],(unsigned long long)nfs_horizon_atlas_generation);
   unsigned slot=0;while(slot<nfs_horizon_atlas_layout_count&&(nfs_horizon_atlas_layout_width[slot]!=(unsigned)viewport[2]||nfs_horizon_atlas_layout_height[slot]!=(unsigned)viewport[3]))++slot;
   if(slot==nfs_horizon_atlas_layout_count&&slot<4){nfs_horizon_atlas_layout_width[slot]=(unsigned)viewport[2];nfs_horizon_atlas_layout_height[slot]=(unsigned)viewport[3];nfs_horizon_atlas_layout_views[slot]=0;++nfs_horizon_atlas_layout_count;}
   if(slot<4){unsigned bit=viewport[1]?2u:1u;if(!(nfs_horizon_atlas_layout_views[slot]&bit)){nfs_horizon_atlas_layout_views[slot]|=bit;fprintf(stderr,"HORIZON ATLAS layout generation=%llu tile=%d viewport=%d,%d,%d,%d\n",(unsigned long long)nfs_horizon_atlas_generation,nfs_horizon_atlas_tile,viewport[0],viewport[1],viewport[2],viewport[3]);}}
  }
 }
 nfs_horizon_atlas_active=0;errno=saved;
}
