// SPDX-License-Identifier: MIT
#pragma once
#include <cstdint>

namespace nfs {
class StallSampleWindow {
    uint64_t frames = 0;
    uint64_t pumps = 0;
    unsigned consecutive = 0;
public:
    struct Update {
        bool first_stale;
        bool report;
        bool pump_advanced;
    };

    void reset(uint64_t presented, uint64_t foreground_pumps) {
        frames = presented;
        pumps = foreground_pumps;
        consecutive = 0;
    }

    Update sample(uint64_t presented, uint64_t foreground_pumps) {
        const bool pump_advanced = foreground_pumps != pumps;
        pumps = foreground_pumps;
        if (!presented || presented != frames) {
            frames = presented;
            consecutive = 0;
        } else if (consecutive < 11) {
            ++consecutive;
        }
        return {consecutive == 1, consecutive == 10, pump_advanced};
    }
};
}
