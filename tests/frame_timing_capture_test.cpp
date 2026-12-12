// SPDX-License-Identifier: MIT
#include "FrameTimingCapture.h"
#include "StallSampleWindow.h"
#include <cassert>

static void verify_stall_recovery() {
    nfs::StallSampleWindow samples;
    for (unsigned i = 0; i < 20; ++i) {
        const auto blank = samples.sample(0, i);
        assert(!blank.first_stale && !blank.report);
    }
    samples.reset(8, 20);
    for (unsigned i = 1; i <= 20; ++i) {
        const auto stalled = samples.sample(8, 20 + i / 2);
        assert(stalled.first_stale == (i == 1));
        assert(stalled.report == (i == 10));
        assert(stalled.pump_advanced == (i % 2 == 0));
    }
    assert(!samples.sample(9, 40).report);
    for (unsigned i = 1; i <= 10; ++i) {
        const auto stalled = samples.sample(9, 40);
        assert(stalled.first_stale == (i == 1));
        assert(stalled.report == (i == 10));
        assert(!stalled.pump_advanced);
    }
    samples.reset(10, 41);
    for (unsigned i = 0; i < 9; ++i) assert(!samples.sample(10, 41).report);
    samples.reset(10, 41);
    assert(samples.sample(10, 41).first_stale);
}

int main(){
 verify_stall_recovery();
 nfs::FrameTimingCapture c;NfsFrameTiming rows[1024]{};
 assert(!c.snapshot().enabled);c.presented(10);assert(c.drain(rows,1024)==0);
 c.published(100,59.5);auto s=c.snapshot();assert(s.fps_timestamp_ns==100&&s.fps==59.5);
 c.capture(true);c.presented(200,0,NFS_FRAME_RACE_WORLD);c.presented(220,4,NFS_FRAME_NO_RACE_WORLD);
 auto content=c.content_totals();assert(content.classified==2&&content.race_world==1);
 assert(content.window_epoch==c.snapshot().window_epoch);
 assert(c.drain(nullptr,100)==0&&c.drain(rows,0)==0);
 assert(c.drain(rows,1)==1&&rows[0].frame_id==1&&rows[0].interval_ns==0);
 c.reset();s=c.snapshot();assert(s.fps_timestamp_ns==0&&s.fps==0);
 c.presented(250);assert(c.drain(rows,1024)==2);
 assert(c.content_totals().classified==2 && c.content_totals().window_epoch>content.window_epoch);
 assert(rows[0].frame_id==2&&rows[0].interval_ns==20&&rows[0].swap_call_ns==4);
 assert(rows[1].frame_id==3&&rows[1].interval_ns==0&&rows[1].window_epoch>rows[0].window_epoch);
 c.presented(260);c.capture(false);c.presented(270);s=c.snapshot();assert(!s.enabled&&s.latest_frame_id==4&&s.latest_timestamp_ns==260);
 c.capture(true);c.presented(280);assert(c.drain(rows,1024)==2);
 assert(rows[0].frame_id==4&&rows[1].frame_id==5&&rows[1].interval_ns==0&&rows[1].window_epoch>rows[0].window_epoch);
 for(unsigned i=0;i<1030;++i)c.presented(300+i*10);
 s=c.snapshot();assert(s.dropped_total==6&&s.latest_frame_id==1035);
 assert(c.drain(rows,1024)==1024);assert(rows[0].frame_id==12&&rows[1023].frame_id==1035);
 for(unsigned i=1;i<1024;++i)assert(rows[i].frame_id==rows[i-1].frame_id+1&&rows[i].timestamp_ns>rows[i-1].timestamp_ns&&rows[i].interval_ns==10);
 assert(c.drain(rows,1024)==0);c.presented(1);assert(c.drain(rows,1)==1&&rows[0].interval_ns==0);
 c.capture(false);c.reset();s=c.snapshot();assert(!s.enabled&&s.fps==0&&s.fps_timestamp_ns==0&&s.dropped_total==6);
}
