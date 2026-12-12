// SPDX-License-Identifier: MIT
#include "HistoryArtworkLoader.h"
#include "HistoryWideFiles.h"
#include "../ManifestArtworkResidency.h"
#include "HistoryArtworkPin.h"
#include "HistoryArtProvider.h"
#include "HistorySourceCatalog.h"
#include "TextureDigest.h"
#include "InformationArtworkRows.h"
#include <zlib.h>
#include <array>
#include <cstring>
#include <fstream>
#include <vector>
#include <limits>
namespace {
constexpr size_t MaxFile=64u*1024u*1024u,MaxPayload=128u*1024u*1024u;
void need(bool ok,const char*why){if(!ok)throw why;}
uint32_t le32(const unsigned char*p){return uint32_t(p[0])|(uint32_t(p[1])<<8)|(uint32_t(p[2])<<16)|(uint32_t(p[3])<<24);}
float lefloat(const unsigned char*p){static_assert(sizeof(float)==4,"History metadata needs binary32");uint32_t bits=le32(p);float value;std::memcpy(&value,&bits,4);return value;}
unsigned hex(char c){if(c>='0'&&c<='9')return unsigned(c-'0');if(c>='a'&&c<='f')return unsigned(c-'a'+10);if(c>='A'&&c<='F')return unsigned(c-'A'+10);throw "History artwork digest pin is invalid";}
std::array<unsigned char,32>pin(){const char*p=NFS_HISTORY_ARTWORK_SHA256;need(std::strlen(p)==64,"History artwork pin is not configured");std::array<unsigned char,32>out{};for(unsigned k=0;k<32;++k)out[k]=static_cast<unsigned char>((hex(p[2*k])<<4)|hex(p[2*k+1]));return out;}
struct Inflater{z_stream z{};bool initialized=false;~Inflater(){if(initialized)inflateEnd(&z);}};
std::vector<unsigned char>inflateExact(const std::vector<unsigned char>&file,size_t bytes){
 need(file.size()>16&&file.size()-16<=std::numeric_limits<uInt>::max()&&bytes&&bytes<=MaxPayload&&bytes<=std::numeric_limits<uInt>::max(),"History compressed bounds are invalid");Inflater owner;owner.z.next_in=const_cast<Bytef*>(file.data()+16);owner.z.avail_in=uInt(file.size()-16);need(inflateInit(&owner.z)==Z_OK,"History inflater could not start");owner.initialized=true;std::vector<unsigned char>out(bytes);owner.z.next_out=out.data();owner.z.avail_out=uInt(out.size());bool ended=false;
 while(owner.z.avail_out){const auto beforeIn=owner.z.total_in,beforeOut=owner.z.total_out;int r=inflate(&owner.z,Z_NO_FLUSH);need(r==Z_OK||r==Z_STREAM_END,"History compressed data is invalid");need(owner.z.total_in!=beforeIn||owner.z.total_out!=beforeOut,"History inflater did not advance");if(r==Z_STREAM_END){ended=true;need(owner.z.avail_out==0,"History output ended early");break;}}
 if(!ended){unsigned char extra=0;owner.z.next_out=&extra;owner.z.avail_out=1;const auto before=owner.z.total_out;need(inflate(&owner.z,Z_FINISH)==Z_STREAM_END&&owner.z.total_out==before,"History output has trailing data");}
 need(owner.z.avail_in==0&&owner.z.total_out==bytes,"History compressed input has trailing data");return out;
}
void image(NfsHistoryArtImage&out,std::vector<unsigned char>&payload,size_t&at,bool filtered){
 need(at<=payload.size()&&48<=payload.size()-at,"History image metadata is truncated");const auto*p=payload.data()+at;out.sourceIndex=le32(p);out.format=1;out.width=le32(p+4);out.height=le32(p+8);need(le32(p+12)==0,"History image metadata flags are invalid");out.logicalBounds={lefloat(p+16),lefloat(p+20),lefloat(p+24),lefloat(p+28)};out.focalBounds={lefloat(p+32),lefloat(p+36),lefloat(p+40),lefloat(p+44)};at+=48;
 need(out.width&&out.height&&out.width<=8192&&out.height<=8192&&size_t(out.width)<=MaxPayload/4/out.height,"History image dimensions are invalid");const size_t count=size_t(out.width)*out.height*4;need(count<=payload.size()-at,"History image exceeds payload");out.bytes=count;if(filtered)nfs::restoreInformationArtworkRows(payload.data()+at,size_t(out.width)*4,count);out.pixels=payload.data()+at;need(nfs_texture_sha256(out.pixels,out.bytes,out.sha)!=0,"History image digest failed");at+=count;
}
int decodeAndInstall(std::vector<unsigned char> file,const std::array<unsigned char,32>&expected,size_t payloadBytes){
 unsigned char sha[32];need(nfs_texture_sha256(file.data(),file.size(),sha)&&!std::memcmp(sha,expected.data(),32),"History artwork digest differs from pin");const auto version=le32(file.data()+8);need(!std::memcmp(file.data(),"NFSHIST1",8)&&(version==1||version==2)&&le32(file.data()+12)==payloadBytes,"History artwork header is invalid");auto payload=inflateExact(file,payloadBytes);/* Inflater is finished; only the decoded owner is needed below. */std::vector<unsigned char>().swap(file);need(payload.size()>=8,"History metadata is truncated");const uint32_t imageCount=le32(payload.data());need(imageCount&&imageCount<=NFS_HISTORY_SOURCE_COUNT&&le32(payload.data()+4)==0,"History image count is invalid");std::vector<NfsHistoryArtImage>images(imageCount);size_t at=8;for(auto&i:images)image(i,payload,at,version==2);need(at==payload.size(),"History artwork payload has trailing bytes");NfsHistoryArtInput input{};input.schema=1;input.count=images.size();input.images=images.data();need(nfs_history_art_install(&input)!=0,"History immutable artwork was refused");return 1;
}
}
extern "C" int nfs_history_art_load_file(const char*path,char*error,size_t capacity){
 if(error&&capacity)error[0]=0;
 try{if(nfs_history_art_generation())return 1;const auto expected=pin();const size_t fileBytes=NFS_HISTORY_ARTWORK_FILE_BYTES,payloadBytes=NFS_HISTORY_ARTWORK_PAYLOAD_BYTES;need(fileBytes>16&&fileBytes<=MaxFile&&payloadBytes>=8&&payloadBytes<=MaxPayload,"History artwork size pin is not configured");need(path&&*path,"History artwork is not bundled");std::ifstream stream(path,std::ios::binary);need(bool(stream),"History artwork is not bundled");stream.seekg(0,std::ios::end);const auto count=stream.tellg();need(count>=0&&uint64_t(count)==fileBytes,"History artwork size differs from pin");stream.seekg(0,std::ios::beg);std::vector<unsigned char>file(fileBytes);need(bool(stream.read(reinterpret_cast<char*>(file.data()),std::streamsize(file.size())))&&stream.peek()==std::char_traits<char>::eof(),"History artwork read was incomplete");return decodeAndInstall(std::move(file),expected,payloadBytes);
 }catch(const char*why){if(error&&capacity){const size_t n=std::strlen(why)<capacity-1?std::strlen(why):capacity-1;std::memcpy(error,why,n);error[n]=0;}return 0;}catch(...){const char*why="History artwork could not be loaded";if(error&&capacity){const size_t n=std::strlen(why)<capacity-1?std::strlen(why):capacity-1;std::memcpy(error,why,n);error[n]=0;}return 0;}
}

namespace nfs_history_art_scope {
namespace {
nfs_hd::ManifestArtworkResidency residency("history",nfs_history_art_clear);
nfs_history_wide::Files panoramas(nfs_history_art_generation,nfs_history_wide::registry());
}
void configure(std::string path){
 if(path.empty())return;
 residency.configure([path=std::move(path)](char* error,size_t capacity){
  return nfs_history_art_load_file(path.c_str(),error,capacity);
 });
}
void configureVerified(nfs_hd::ManifestArtworkResidency::Load load){residency.configure(std::move(load));}
bool configurePanorama(uint32_t source,std::string path,const std::array<unsigned char,32>&pin) noexcept{return panoramas.configure(source,std::move(path),pin);}
std::shared_ptr<const nfs_history_wide::Artwork> panorama(uint32_t source,uint64_t base) noexcept{return panoramas.acquire(source,base);}
std::shared_ptr<void> acquire() noexcept{return residency.acquire();}
}

extern "C" int nfs_history_art_load_bytes(std::vector<unsigned char> file,char*error,size_t capacity){
 if(error&&capacity)error[0]=0;
 try{if(nfs_history_art_generation())return 1;const auto expected=pin();const size_t fileBytes=NFS_HISTORY_ARTWORK_FILE_BYTES,payloadBytes=NFS_HISTORY_ARTWORK_PAYLOAD_BYTES;need(fileBytes>16&&fileBytes<=MaxFile&&payloadBytes>=8&&payloadBytes<=MaxPayload,"History artwork size pin is not configured");need(file.size()==fileBytes,"Artwork buffer size differs from pin");return decodeAndInstall(std::move(file),expected,payloadBytes);
 }catch(const char*why){if(error&&capacity){const size_t n=std::strlen(why)<capacity-1?std::strlen(why):capacity-1;std::memcpy(error,why,n);error[n]=0;}return 0;}catch(...){const char*why="History artwork could not be loaded";if(error&&capacity){const size_t n=std::strlen(why)<capacity-1?std::strlen(why):capacity-1;std::memcpy(error,why,n);error[n]=0;}return 0;}
}
