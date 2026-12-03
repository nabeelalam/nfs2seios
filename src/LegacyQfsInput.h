// SPDX-License-Identifier: MIT
#pragma once
#include "GuestAccess.h"
#include <cstring>
#include <memory>
#include <new>

extern "C" void *malloc32(size_t size);
extern "C" void free32(void *pointer);

// Give the legacy two-byte refill decoder trailing storage it owns.
class NfsLegacyQfsInput {
    uint32_t input;
    std::unique_ptr<void, decltype(&free32)> storage{nullptr, free32};
public:
    NfsLegacyQfsInput(uint32_t source, uint32_t size) : input(source) {
        if (size < 5) return;
        const auto *header = static_cast<const uint8_t *>(nfs_host_address(source, 2));
        const unsigned kind = header[0] & 0xfe;
        if (header[1] != 0xfb || (kind != 0x30 && kind != 0x32 && kind != 0x34))
            return;

        constexpr size_t trailer = 16;
        const void *bytes = nfs_host_address(source, size);
        storage.reset(malloc32(size_t(size) + trailer));
        if (!storage) throw std::bad_alloc();
        std::memcpy(storage.get(), bytes, size);
        std::memset(static_cast<uint8_t *>(storage.get()) + size, 0, trailer);
        input = nfs_guest_address(storage.get());
    }

    uint32_t address() const { return input; }
};
