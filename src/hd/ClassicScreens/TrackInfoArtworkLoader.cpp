// SPDX-License-Identifier: MIT
#include "TrackInfoArtworkLoader.h"
#include "../ManifestArtworkResidency.h"
#include "TrackInfoArtworkPin.h"
#include "TrackInfoArtProvider.h"
#include "TrackInfoSourceCatalog.h"
#include "TextureDigest.h"
#include "InformationArtworkRows.h"
#include "FilteredInformationArtwork.h"
#include <zlib.h>
#include <array>
#include <cstring>
#include <fstream>
#include <vector>
#include <limits>
namespace {
constexpr size_t MaxFile=128u*1024u*1024u,MaxPayload=384u*1024u*1024u;
void need(bool ok,const char*why){if(!ok)throw why;}
uint32_t le32(const unsigned char*p){return uint32_t(p[0])|(uint32_t(p[1])<<8)|(uint32_t(p[2])<<16)|(uint32_t(p[3])<<24);}
float lefloat(const unsigned char*p){static_assert(sizeof(float)==4,"TrackInfo metadata needs binary32");uint32_t bits=le32(p);float value;std::memcpy(&value,&bits,4);return value;}
unsigned hex(char c){if(c>='0'&&c<='9')return unsigned(c-'0');if(c>='a'&&c<='f')return unsigned(c-'a'+10);if(c>='A'&&c<='F')return unsigned(c-'A'+10);throw "TrackInfo artwork digest pin is invalid";}
std::array<unsigned char,32>pin(){const char*p=NFS_TRACK_INFO_ARTWORK_SHA256;need(std::strlen(p)==64,"TrackInfo artwork pin is not configured");std::array<unsigned char,32>out{};for(unsigned k=0;k<32;++k)out[k]=static_cast<unsigned char>((hex(p[2*k])<<4)|hex(p[2*k+1]));return out;}
struct Inflater{z_stream z{};bool initialized=false;~Inflater(){if(initialized)inflateEnd(&z);}};
std::vector<unsigned char>inflateExact(const std::vector<unsigned char>&file,size_t bytes){
 need(file.size()>16&&file.size()-16<=std::numeric_limits<uInt>::max()&&bytes&&bytes<=MaxPayload&&bytes<=std::numeric_limits<uInt>::max(),"TrackInfo compressed bounds are invalid");Inflater owner;owner.z.next_in=const_cast<Bytef*>(file.data()+16);owner.z.avail_in=uInt(file.size()-16);need(inflateInit(&owner.z)==Z_OK,"TrackInfo inflater could not start");owner.initialized=true;std::vector<unsigned char>out(bytes);owner.z.next_out=out.data();owner.z.avail_out=uInt(out.size());bool ended=false;
 while(owner.z.avail_out){const auto beforeIn=owner.z.total_in,beforeOut=owner.z.total_out;int r=inflate(&owner.z,Z_NO_FLUSH);need(r==Z_OK||r==Z_STREAM_END,"TrackInfo compressed data is invalid");need(owner.z.total_in!=beforeIn||owner.z.total_out!=beforeOut,"TrackInfo inflater did not advance");if(r==Z_STREAM_END){ended=true;need(owner.z.avail_out==0,"TrackInfo output ended early");break;}}
 if(!ended){unsigned char extra=0;owner.z.next_out=&extra;owner.z.avail_out=1;const auto before=owner.z.total_out;need(inflate(&owner.z,Z_FINISH)==Z_STREAM_END&&owner.z.total_out==before,"TrackInfo output has trailing data");}
 need(owner.z.avail_in==0&&owner.z.total_out==bytes,"TrackInfo compressed input has trailing data");return out;
}
NfsTrackInfoArtImage readImageMetadata(const unsigned char* data) {
    NfsTrackInfoArtImage image{};
    image.sourceIndex=le32(data);
    image.width=le32(data+4);
    image.height=le32(data+8);
    image.format=1;
    need(le32(data+12)==0,"TrackInfo image metadata flags are invalid");
    image.logicalBounds={lefloat(data+16),lefloat(data+20),lefloat(data+24),lefloat(data+28)};
    image.focalBounds={lefloat(data+32),lefloat(data+36),lefloat(data+40),lefloat(data+44)};
    need(image.width && image.height && image.width<=8192 && image.height<=8192 &&
         size_t(image.width)<=MaxPayload/4/image.height,"TrackInfo image dimensions are invalid");
    image.bytes=size_t(image.width)*image.height*4;
    return image;
}

void image(NfsTrackInfoArtImage& out,std::vector<unsigned char>& payload,size_t& at,bool filtered) {
    need(at<=payload.size() && 48<=payload.size()-at,"TrackInfo image metadata is truncated");
    out=readImageMetadata(payload.data()+at);
    at+=48;
    need(out.bytes<=payload.size()-at,"TrackInfo image exceeds payload");
    if(filtered)nfs::restoreInformationArtworkRows(payload.data()+at,size_t(out.width)*4,out.bytes);
    out.pixels=payload.data()+at;
    need(nfs_texture_sha256(out.pixels,out.bytes,out.sha)!=0,"TrackInfo image digest failed");
    at+=out.bytes;
}

int decodeFiltered(const std::vector<unsigned char>& file,size_t payloadBytes) {
    struct Entry { NfsTrackInfoArtImage image; size_t offset; };
    std::vector<unsigned char> payload;
    std::vector<Entry> entries;
    nfs::decodeFilteredInformationPack(file,payloadBytes,NFS_TRACK_INFO_SOURCE_COUNT,
                                       readImageMetadata,payload,entries);
    std::vector<NfsTrackInfoArtImage> images;
    images.reserve(entries.size());
    for(const auto& entry:entries) {
        auto image=entry.image;
        image.pixels=payload.data()+entry.offset;
        images.push_back(image);
    }
    const NfsTrackInfoArtInput input{1,images.size(),images.data()};
    need(nfs_track_info_art_install(&input)!=0,"TrackInfo immutable artwork was refused");
    return 1;
}
int decodeAndInstall(const std::vector<unsigned char>&file,const std::array<unsigned char,32>&expected,size_t payloadBytes){
 unsigned char sha[32];need(nfs_texture_sha256(file.data(),file.size(),sha)&&!std::memcmp(sha,expected.data(),32),"TrackInfo artwork digest differs from pin");const auto version=le32(file.data()+8);need(!std::memcmp(file.data(),"NFSTRKIF",8)&&(version==1||version==2||version==3)&&le32(file.data()+12)==payloadBytes,"TrackInfo artwork header is invalid");
 if(version==3)return decodeFiltered(file,payloadBytes);
 auto payload=inflateExact(file,payloadBytes);need(payload.size()>=8,"TrackInfo metadata is truncated");const uint32_t imageCount=le32(payload.data());need(imageCount&&imageCount<=NFS_TRACK_INFO_SOURCE_COUNT&&le32(payload.data()+4)==0,"TrackInfo image count is invalid");std::vector<NfsTrackInfoArtImage>images(imageCount);size_t at=8;for(auto&i:images)image(i,payload,at,version==2);need(at==payload.size(),"TrackInfo artwork payload has trailing bytes");NfsTrackInfoArtInput input{};input.schema=1;input.count=images.size();input.images=images.data();need(nfs_track_info_art_install(&input)!=0,"TrackInfo immutable artwork was refused");return 1;
}
}
extern "C" int nfs_track_info_art_load_file(const char*path,char*error,size_t capacity){
 if(error&&capacity)error[0]=0;
 try{if(nfs_track_info_art_generation())return 1;const auto expected=pin();const size_t fileBytes=NFS_TRACK_INFO_ARTWORK_FILE_BYTES,payloadBytes=NFS_TRACK_INFO_ARTWORK_PAYLOAD_BYTES;need(fileBytes>16&&fileBytes<=MaxFile&&payloadBytes>=8&&payloadBytes<=MaxPayload,"TrackInfo artwork size pin is not configured");need(path&&*path,"TrackInfo artwork is not bundled");std::ifstream stream(path,std::ios::binary);need(bool(stream),"TrackInfo artwork is not bundled");stream.seekg(0,std::ios::end);const auto count=stream.tellg();need(count>=0&&uint64_t(count)==fileBytes,"TrackInfo artwork size differs from pin");stream.seekg(0,std::ios::beg);std::vector<unsigned char>file(fileBytes);need(bool(stream.read(reinterpret_cast<char*>(file.data()),std::streamsize(file.size())))&&stream.peek()==std::char_traits<char>::eof(),"TrackInfo artwork read was incomplete");return decodeAndInstall(file,expected,payloadBytes);
 }catch(const char*why){if(error&&capacity){const size_t n=std::strlen(why)<capacity-1?std::strlen(why):capacity-1;std::memcpy(error,why,n);error[n]=0;}return 0;}catch(...){const char*why="TrackInfo artwork could not be loaded";if(error&&capacity){const size_t n=std::strlen(why)<capacity-1?std::strlen(why):capacity-1;std::memcpy(error,why,n);error[n]=0;}return 0;}
}

namespace nfs_track_info_art_scope {
namespace {
nfs_hd::ManifestArtworkResidency residency("track-info",nfs_track_info_art_clear);
}
void configure(std::string path){
 if(path.empty())return;
 residency.configure([path=std::move(path)](char *error,size_t capacity){
  return nfs_track_info_art_load_file(path.c_str(),error,capacity);
 });
}
void configureVerified(nfs_hd::ManifestArtworkResidency::Load load){residency.configure(std::move(load));}
std::shared_ptr<void> acquire() noexcept{return residency.acquire();}
}

extern "C" int nfs_track_info_art_load_bytes(const std::vector<unsigned char>&file,char*error,size_t capacity){
 if(error&&capacity)error[0]=0;
 try{if(nfs_track_info_art_generation())return 1;const auto expected=pin();const size_t fileBytes=NFS_TRACK_INFO_ARTWORK_FILE_BYTES,payloadBytes=NFS_TRACK_INFO_ARTWORK_PAYLOAD_BYTES;need(fileBytes>16&&fileBytes<=MaxFile&&payloadBytes>=8&&payloadBytes<=MaxPayload,"TrackInfo artwork size pin is not configured");need(file.size()==fileBytes,"Artwork buffer size differs from pin");return decodeAndInstall(file,expected,payloadBytes);
 }catch(const char*why){if(error&&capacity){const size_t n=std::strlen(why)<capacity-1?std::strlen(why):capacity-1;std::memcpy(error,why,n);error[n]=0;}return 0;}catch(...){const char*why="TrackInfo artwork could not be loaded";if(error&&capacity){const size_t n=std::strlen(why)<capacity-1?std::strlen(why):capacity-1;std::memcpy(error,why,n);error[n]=0;}return 0;}
}
