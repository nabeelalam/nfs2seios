#include "OwnedArtwork.h"
#include "OwnedArtworkRecipe.h"
#include "TextureDigest.h"
#include <filesystem>
#include <optional>
namespace fs=std::filesystem;
using Digest=std::array<uint8_t,32>;
#include <algorithm>
#include <array>
#include <cstdint>
#include <fstream>
#include <vector>

struct ResourcePin {
    uint64_t size;
    std::array<uint8_t,32> digest;
};

constexpr size_t resourceCount=23;
using Catalog = std::array<ResourcePin,resourceCount>;
constexpr std::array<uint8_t,12> header{'N','F','S','A','R','T','M','1',1,0,resourceCount,0};
constexpr size_t recordSize=42;
constexpr size_t catalogSize=header.size()+recordSize*resourceCount;

bool readCatalog(const std::vector<uint8_t>& bytes,Catalog& output) {
    if(bytes.size()!=catalogSize || !std::equal(header.begin(),header.end(),bytes.begin()))
        return false;
    Catalog pending{};
    for(size_t index=0;index<pending.size();++index) {
        const auto record=bytes.begin()+header.size()+index*recordSize;
        if(record[0]!=index+1 || record[1]!=0) return false;
        for(unsigned byte=0;byte<8;++byte) pending[index].size |= uint64_t(record[2+byte])<<(byte*8);
        std::copy_n(record+10,32,pending[index].digest.begin());
        if(!pending[index].size || std::none_of(pending[index].digest.begin(),pending[index].digest.end(),
                                               [](uint8_t byte){return byte!=0;})) return false;
    }
    output=pending;
    return true;
}

std::optional<std::vector<uint8_t>> readTemplate(const fs::path& bundleDirectory,const char* filename,
                                               size_t expectedSize,const Digest& digest,size_t maximumTemplateSize) {
    if(expectedSize==0 || expectedSize>maximumTemplateSize) return std::nullopt;
    const auto path=bundleDirectory/filename;
    std::error_code error;
    const auto status=fs::symlink_status(path,error);
    if(error || !fs::is_regular_file(status)) return std::nullopt;
    std::ifstream stream(path,std::ios::binary|std::ios::ate);
    if(!stream || stream.tellg()!=std::streamoff(expectedSize)) return std::nullopt;
    stream.seekg(0);
    std::vector<uint8_t> bytes(expectedSize);
    if(!stream.read(reinterpret_cast<char*>(bytes.data()),std::streamsize(bytes.size())) ||
       stream.peek()!=std::char_traits<char>::eof()) return std::nullopt;
    Digest actual{};
    if(!nfs_texture_sha256(bytes.data(),bytes.size(),actual.data()) || actual!=digest) return std::nullopt;
    return bytes;
}


std::optional<std::vector<uint8_t>> readManifestPack(const fs::path& directory,const Catalog& catalog,
                                                     size_t index,const char* filename,size_t size,size_t limit=64u*1024u*1024u) {
    const auto& entry=catalog.at(index);
    if(entry.size!=size)return {};
    return readTemplate(directory,filename,size,entry.digest,limit);
}

std::shared_ptr<const nfs_hd::ArtworkPack> loadManifestPrimary(const std::string& gameRoot,
                                                               const std::string& templatePath,
                                                               const Digest& expected,Catalog& accepted) {
    if(templatePath.empty() || expected!=nfs_hd::owned_recipe::OutputSha)return {};
    const fs::path resource(templatePath);
    if(resource.filename()!="classic-ui.ownedz" || !resource.has_parent_path())return {};
    const auto directory=resource.parent_path();
    const auto manifestPath=directory/"personal-artwork-manifest.bin";
    std::error_code error;
    if(!fs::is_regular_file(fs::symlink_status(manifestPath,error)) || error)return {};
    std::ifstream stream(manifestPath,std::ios::binary|std::ios::ate);
    if(!stream || stream.tellg()!=std::streamoff(catalogSize))return {};
    stream.seekg(0);
    std::vector<uint8_t> manifest(catalogSize);
    if(!stream.read(reinterpret_cast<char*>(manifest.data()),std::streamsize(manifest.size())) ||
       stream.peek()!=std::char_traits<char>::eof())return {};
    Catalog pending{};
    if(!readCatalog(manifest,pending))return {};
    auto bytes=readManifestPack(directory,pending,2,"classic-ui.ownedz",nfs_hd::owned_recipe::TemplateBytes);
    if(!bytes)return {};
    auto pack=nfs_hd::loadBundledOwnedArtworkBytes(gameRoot,*bytes,expected);
    if(pack)accepted=pending;
    return pack;
}
