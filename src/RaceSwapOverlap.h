// SPDX-License-Identifier: MIT
#pragma once
#include <SDL3/SDL.h>
#if defined(SDL_PLATFORM_IOS)
#include <dispatch/dispatch.h>
#endif

#include <cstdio>
#include "FrameRate.h"
#include "FramePresentation.h"
#include "SwapWake.h"
namespace {
thread_local bool raceFrameStarted=false;
using Ticket=nfs::MainThreadBridge::RendererTicket;
std::atomic<bool> wake_pending{false};
thread_local Ticket previous_swap;

void finish_previous_swap(){
    auto ticket=std::move(previous_swap);
    if(ticket)nfs::finish_renderer_ticket(ticket);
}

bool post_swap_wake(void* context){
#if defined(SDL_PLATFORM_IOS)
    dispatch_async_f(dispatch_get_main_queue(),context,nfs::SwapWake::service);
    return true;
#else
    return SDL_RunOnMainThread(nfs::SwapWake::service,context,false);
#endif
}

bool try_overlap(int32_t interval){
    const bool raceFrame = raceFrameStarted;
    raceFrameStarted = false;
    const bool pending=bool(previous_swap);
    finish_previous_swap();
    const int limit=nfs_frame_limit();
    const bool eligible=raceFrame && !SDL_IsMainThread() && limit==0 &&
       nfs_render_width()==2360 && nfs_render_height()==1640;
    static thread_local int previousMode=-1;
    const int mode=!raceFrame ? 0 : eligible ? 1 : limit==30 ? 2 : 3;
    if(mode!=previousMode){
        previousMode=mode;
        std::fprintf(stderr,"LOCAL SWAP MODE mode=%d pending=%d\n",mode,int(pending));
    }
    if(!eligible)return false;
    auto wake=std::make_unique<nfs::SwapWake>(wake_pending);
    if(!wake->reserve())return false;
    auto ticket=nfs::submit_renderer_ticket([interval]{native_grBufferSwap(interval);return 0;});
    if(!ticket)return false;
    previous_swap=ticket;
    wake->bind(ticket);
    auto* context=wake.release();
    if(!post_swap_wake(context)){
        wake.reset(context);
        finish_previous_swap();
    }
    static thread_local bool logged=false;
    if(!logged){logged=true;std::fprintf(stderr,"LOCAL EXACT SWAP OVERLAP active\n");}
    return true;
}
}
