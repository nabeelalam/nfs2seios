// SPDX-License-Identifier: MIT
#include "GameTrace.h"
#include <sstream>
#include <atomic>
#include <array>
namespace {
struct Call {uint32_t id=0,stack=0;};
// Each writer owns a separate cache line. No shared counter or allocation on
// the call path; the monitor reads these words only after a presentation stall.
struct alignas(64) Sample {std::atomic<bool> owned{false};std::atomic<uint64_t> value{0};};
static_assert(ATOMIC_LLONG_LOCK_FREE==2,"Diagnostic samples require lock-free 64-bit stores");
std::array<Sample,16> samples;
std::atomic<nfs::OpponentsVisitSink> opponents_visit_sink{nullptr};
struct Lease {
    Sample *slot=nullptr;
    Lease(){for(auto &sample:samples){bool free=false;if(sample.owned.compare_exchange_strong(free,true)){slot=&sample;break;}}}
    ~Lease(){if(slot){slot->value=0;slot->owned=false;}}
};
thread_local Lease lease;
// Keep the ring and its cursor in one statically initialized TLS object.
// The destructor-bearing lease is only accessed on the first trace call.
struct TraceState {
    Call calls[32]{};
    unsigned next=0,count=0;
    Sample *slot=nullptr;
    bool attempted_lease=false;
};
thread_local TraceState trace;
#if defined(__GNUC__) || defined(__clang__)
__attribute__((noinline))
#endif
void acquire_trace_slot(TraceState &state) noexcept {
    state.slot=lease.slot;
    state.attempted_lease=true;
}
}
extern "C" void nfs_trace_guest_call(uint32_t id,uint32_t stack) noexcept{
    auto &state=trace;
    state.calls[state.next]={id,stack};
    state.next=(state.next+1)%32;
    if(state.count<32)++state.count;
    if(!state.attempted_lease)acquire_trace_slot(state);
    if(state.slot)state.slot->value.store((uint64_t(id)<<32)|stack,std::memory_order_relaxed);
}
namespace nfs {
std::string recent_game_calls(){
    const auto &state=trace;
    std::ostringstream text;
    text<<"recent native game calls (oldest first):";
    for(unsigned i=0;i<state.count;++i){
        const auto &call=state.calls[(state.next+32-state.count+i)%32];
        text<<" 0x"<<std::hex<<call.id<<"@0x"<<call.stack;
    }
    return text.str();
}
}
namespace nfs {
void set_opponents_visit_sink(OpponentsVisitSink sink) noexcept {
    opponents_visit_sink.store(sink,std::memory_order_release);
}
void log_opponents_visit(OpponentsVisit stage) noexcept {
    if(auto sink=opponents_visit_sink.load(std::memory_order_acquire)){
        try {sink(stage);} catch(...) {} // A failed diagnostic write cannot affect the menu.
    }
}
}
namespace nfs {std::string sampled_game_calls(){
    std::ostringstream text;text<<"Latest sampled original call per active thread slot (not a stack trace):";
    for(size_t i=0;i<samples.size();++i){const auto value=samples[i].value.load(std::memory_order_relaxed);if(value)text<<"\nslot "<<i<<" 0x"<<std::hex<<uint32_t(value>>32)<<"@0x"<<uint32_t(value)<<std::dec;}
    return text.str();
}}
