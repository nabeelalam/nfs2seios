// SPDX-License-Identifier: MIT
#include <SDL3/SDL_timer.h>
static struct {
    NfsMenuCachedSnapshot owner;
    uint64_t contextGeneration, sourceLife, expires;
    int width, height;
    unsigned skipped;
} setupEntryHold;

extern int nfs_setup_display_owner_current(const NfsMenuCachedSnapshot *);
static int nfs_setup_entry_should_hold(int hasReplacement){
    if(setupEntryHold.expires){
        unsigned reason=0;
        if(setupEntryHold.contextGeneration!=nfs_logo_provenance.context)reason=1;
        else if(setupEntryHold.width!=winWidth||setupEntryHold.height!=winHeight||windowResized)reason=2;
        else if(wideRace)reason=3;
        else if(SDL_GetTicksNS()>=setupEntryHold.expires)reason=4;
        else if(!nfs_menu_transition_source_life_current(setupEntryHold.owner.game,setupEntryHold.sourceLife))reason=5;
        else if(!nfs_setup_display_owner_current(&setupEntryHold.owner))reason=6;
        if(reason){
            if(setupEntryHold.skipped&&nfs_logo_trace_enabled())
                fprintf(stderr,"SETUP ENTRY HOLD invalidated reason=%u skipped=%u\n",reason,setupEntryHold.skipped);
            memset(&setupEntryHold,0,sizeof setupEntryHold);
        }else if(!hasReplacement){
            if(!setupEntryHold.skipped++ && nfs_logo_trace_enabled())
                fprintf(stderr,"SETUP ENTRY HOLD begin\n");
            return 1;
        }
    }
    return 0;
}
static void nfs_setup_entry_did_present(int transition){
        if(transition&&nfs_mtw.phase==3&&nfs_mtw.kind==8&&
           nfs_mtw.ownerForm==NFS_MENU_CACHED_SETUP&&nfs_mtw.motion.phase==-1&&
           nfs_mtw.motion.stepX==32&&nfs_mtw.cached.schema){
            setupEntryHold.owner=nfs_mtw.cached;
            setupEntryHold.contextGeneration=nfs_logo_provenance.context;
            setupEntryHold.sourceLife=nfs_mtw.sourceLife;
            setupEntryHold.expires=SDL_GetTicksNS()+UINT64_C(2500000000);
            setupEntryHold.width=winWidth;
            setupEntryHold.height=winHeight;
        }else{
            if(setupEntryHold.skipped&&nfs_logo_trace_enabled())
                fprintf(stderr,"SETUP ENTRY HOLD end skipped=%u\n",setupEntryHold.skipped);
            memset(&setupEntryHold,0,sizeof setupEntryHold);
        }
}
