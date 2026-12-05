// SPDX-License-Identifier: MIT
#pragma once
#include <cstdio>
#include <functional>
#include <memory>
#include <mutex>
#include <string>
#include <utility>

namespace nfs_hd {
// Used by screen-owned providers. An independent token can travel through
// the renderer queue, so its generation remains valid through the last draw.
class ManifestArtworkResidency {
public:
    using Load=std::function<int(char*,size_t)>;
private:
    using Clear=void (*)();
    struct Visit {
        ManifestArtworkResidency* owner=nullptr;
        ~Visit(){
            if(owner)owner->release();
        }
    };

    std::mutex mutex;
    size_t visits=0;
    bool unavailable=false;
    const char* label;
    Load load;
    Clear clear;

    void release(){
        std::lock_guard<std::mutex> lock(mutex);
        if(--visits==0)clear();
    }

public:
    ManifestArtworkResidency(const char* name,Clear close)
        : label(name),clear(close){}

    void configure(Load resource){
        std::lock_guard<std::mutex> lock(mutex);
        if(!load)load=std::move(resource);
    }

    std::shared_ptr<void> acquire() noexcept{
        try{
            auto visit=std::make_shared<Visit>();
            std::lock_guard<std::mutex> lock(mutex);
            if(!load||unavailable)return {};
            if(!visits){
                char error[128]{};
                if(!load(error,sizeof error)){
                    unavailable=true;
                    std::fprintf(stderr,"Optional %s artwork: %s\n",label,error);
                    return {};
                }
            }
            ++visits;
            visit->owner=this;
            return visit;
        }catch(...){return {};}
    }
};
}
