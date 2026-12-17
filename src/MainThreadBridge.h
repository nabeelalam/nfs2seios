// SPDX-License-Identifier: MIT
#pragma once
#include <thread>
#include <stdint.h>
#include <functional>
#include <memory>
#include <deque>
#include <atomic>
#include "WorkerControl.h"
namespace nfs {
using MainTask=void(*)(void *);
using MainScheduler=void(*)(MainTask,void *);
// Construct and bind on the app's main thread before starting game workers.
// A scheduler must execute synchronously, exactly once, on that owner thread.
// Consumed includes queued ownership and intentional retirement discard.
// UseExistingOwnerPath never queues or executes the supplied operation.
enum class OwnedRendererAcceptance {Consumed,UseExistingOwnerPath};
// Bound the queue while allowing larger bursts of race geometry between owner drains.
constexpr unsigned renderer_queue_capacity = 1024;
class MainThreadBridge {
    struct Command;
    struct AsyncTicket;
    std::shared_ptr<const unsigned char> const renderer_identity=std::make_shared<const unsigned char>(0);
    const std::thread::id owner;
    MainScheduler scheduler;
    std::mutex renderer_mutex;
    std::condition_variable renderer_changed;
    bool renderer_suspended=false;std::atomic<bool> renderer_retired{false},renderer_retiring{false};
    std::mutex command_mutex;
    std::condition_variable command_changed;
    std::deque<std::shared_ptr<Command>> commands;
    unsigned command_depth=0; // Accessed only by the renderer owner.
    std::shared_ptr<Command> append_command(std::function<int32_t()> operation);
    void drain_commands(const std::shared_ptr<Command> &target);
    void finish_command(const std::shared_ptr<Command> &target,bool borrowed);
public:
    using RendererTicket=std::shared_ptr<const AsyncTicket>;
    RendererTicket submit_renderer_ticket(std::function<int32_t()> operation);
    void finish_renderer_ticket(const RendererTicket& ticket);
    bool service_renderer_ticket(const RendererTicket& ticket);
    explicit MainThreadBridge(MainScheduler schedule):owner(std::this_thread::get_id()),scheduler(schedule){}
    void execute(MainTask task,void *context);
    void execute_renderer(MainTask task,void *context);
    void suspend_renderer(bool suspended);
    void wake_renderer();
    void retire_renderer();
    int32_t renderer_barrier(std::function<int32_t()> operation);
    void enqueue_renderer(std::function<int32_t()> operation);
// Worker callers must own all captures and store Consumed before checking stop.
// Consumed also covers retirement discard: never retry an accepted operation.
// A worker exception means this operation was not accepted; prior work may have run.
// Owner callers receive UseExistingOwnerPath without executing the operation.
    OwnedRendererAcceptance enqueue_owned_renderer(std::function<int32_t()> operation);
};
void bind_main_thread_bridge(MainThreadBridge *bridge);
void run_on_main(MainTask task,void *context);
void run_renderer_on_main(MainTask task,void *context);
void suspend_renderer(bool suspended);
int32_t renderer_barrier(std::function<int32_t()> operation);
void enqueue_renderer(std::function<int32_t()> operation);
OwnedRendererAcceptance enqueue_owned_renderer(std::function<int32_t()> operation);
MainThreadBridge::RendererTicket submit_renderer_ticket(std::function<int32_t()> operation);
void finish_renderer_ticket(const MainThreadBridge::RendererTicket& ticket);
bool service_renderer_ticket(const MainThreadBridge::RendererTicket& ticket);
void flush_renderer_commands();
MainScheduler sdl_main_thread_scheduler();
MainScheduler apple_main_thread_scheduler();
// Yield without putting the iOS main dispatch queue behind an SDL sleep.
void wait_for_main_work(bool capped_frame_rate = false, bool backgrounded = false);
struct RendererTiming {
    uint64_t calls=0,queue_ns=0,execution_ns=0,execution_max_ns=0,queue_max_ns=0;
    uint64_t race_texture_batches=0;
    uint64_t race_swap_async_callbacks=0;
    int race_texture_slots=-1;
};
void set_renderer_timing_capture(bool enabled);
RendererTiming take_renderer_timing();
template<class F> int32_t renderer_operation(F operation){
    check_worker_stop();
    const auto result=renderer_barrier([&operation]{return operation();});
    // Do not unwind/free borrowed guest buffers while native work is pending.
    check_worker_stop();return result;
}
// Callers must capture every deferred argument by value, including vertices.
// Borrowed buffers, palette reads, output values and presentation use barriers.
template<class F> void renderer_command(F operation){
    check_worker_stop();enqueue_renderer(std::move(operation));check_worker_stop();
}
}
