// SPDX-License-Identifier: MIT
#pragma once

#include "hd/SlideshowPixels.h"

namespace nfs {
// Version 3 information packs store individually pinned lossless image streams.
// The caller authenticates the whole file before passing it to this reader.
inline uint32_t informationRead32(const unsigned char* p) {
    return uint32_t(p[0]) | (uint32_t(p[1])<<8) |
           (uint32_t(p[2])<<16) | (uint32_t(p[3])<<24);
}

inline void requireInformationPack(bool condition,const char* message) {
    if(!condition)throw message;
}

template<class Entry,class ReadMetadata>
void decodeFilteredInformationPack(const std::vector<unsigned char>& file,size_t payloadBytes,
                                   uint32_t maxImages,ReadMetadata readMetadata,
                                   std::vector<unsigned char>& payload,std::vector<Entry>& images) {
    constexpr size_t HeaderBytes=24, ImageMetadataBytes=48, RecordBytes=88;
    requireInformationPack(file.size()>=HeaderBytes,"Information artwork directory is truncated");
    const uint32_t count=informationRead32(file.data()+16);
    requireInformationPack(count && count<=maxImages && informationRead32(file.data()+20)==0,
         "Information artwork image count is invalid");
    const size_t canonicalMetadata=8+size_t(count)*ImageMetadataBytes;
    requireInformationPack(canonicalMetadata<payloadBytes,"Information artwork decoded size is invalid");
    const size_t pixelBytes=payloadBytes-canonicalMetadata;
    payload.reserve(pixelBytes);
    images.reserve(count);
    size_t at=HeaderBytes;
    for(uint32_t number=0;number<count;++number) {
        requireInformationPack(at<=file.size() && RecordBytes<=file.size()-at,"Information artwork image record is truncated");
        const auto* record=file.data()+at;
        auto image=readMetadata(record);
        nfs_slideshow::PixelPin pin{};
        pin.width=image.width;
        pin.height=image.height;
        pin.predictor=informationRead32(record+ImageMetadataBytes);
        const size_t encoded=informationRead32(record+52);
        std::memcpy(pin.rgbaSha.data(),record+56,pin.rgbaSha.size());
        at+=RecordBytes;
        requireInformationPack((pin.predictor==1 || pin.predictor==2) && encoded<=file.size()-at &&
             image.bytes<=pixelBytes-payload.size(),"Information artwork filtered image bounds are invalid");
        std::vector<unsigned char> pixels;
        requireInformationPack(nfs_slideshow::inflatePinnedPixels(file.data()+at,encoded,pin,pixels) &&
             pixels.size()==image.bytes,"Information artwork filtered image did not verify");
        std::memcpy(image.sha,pin.rgbaSha.data(),pin.rgbaSha.size());
        images.push_back({image,payload.size()});
        payload.insert(payload.end(),pixels.begin(),pixels.end());
        at+=encoded;
    }
    requireInformationPack(at==file.size() && payload.size()==pixelBytes,"Information artwork directory size mismatch");
}
}
