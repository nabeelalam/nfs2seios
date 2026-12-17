#pragma once
#include "MainThreadBridge.h"
#include <atomic>
#include <cstdio>
#include <memory>

namespace nfs {
class SwapWake {
public:
    using Ticket = MainThreadBridge::RendererTicket;

    explicit SwapWake(std::atomic<bool>& pending) : pending_(pending) {}
    ~SwapWake() { if (reserved_) pending_.store(false); }
    SwapWake(const SwapWake&) = delete;
    SwapWake& operator=(const SwapWake&) = delete;

    bool reserve() {
        bool idle = false;
        reserved_ = pending_.compare_exchange_strong(idle, true);
        return reserved_;
    }

    void bind(const Ticket& ticket) { ticket_ = ticket; }

    static void service(void* context) noexcept {
        std::unique_ptr<SwapWake> wake(static_cast<SwapWake*>(context));
        if (auto ticket = wake->ticket_.lock()) {
            try {
                service_renderer_ticket(ticket);
            } catch (...) {
                // The submitting worker still reconciles this exact ticket.
                std::fputs("Swap wake could not service its renderer ticket\n", stderr);
            }
        }
    }

private:
    std::atomic<bool>& pending_;
    std::weak_ptr<Ticket::element_type> ticket_;
    bool reserved_ = false;
};
}
