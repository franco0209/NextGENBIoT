// Narrowcast-NB: assemble only contiguous, timestamped sc16 samples.
#pragma once
#include <chrono>
#include <cstdint>
#include <vector>

namespace oai {
struct rx_block {
    int count;
    int64_t first_tick;
    const char *error;
};

template<class Stream, class Metadata, class Clock = std::chrono::steady_clock>
rx_block read_x300(Stream &stream, Metadata &md, void **buffers,
                   int channels, int requested, double rate)
{
    rx_block block = {0, 0, nullptr};
    if (requested <= 0 || channels <= 0 || rate <= 0)
        return {0, 0, "invalid RX configuration"};

    std::vector<void *> multi;
    if (channels > 1) multi.resize(channels);
    const auto start = Clock::now();
    // Preserve UHD startup timeout. Limit follow-up reads to one block period.
    double timeout = 0.1;
    while (block.count < requested) {
        const int left = requested - block.count;
        const int offset = block.count * 4; // sc16: two 16-bit components
        int got;
        if (channels == 1) {
            void *dst = static_cast<char *>(buffers[0]) + offset;
            got = stream.recv(dst, left, md, timeout);
        } else {
            for (int i = 0; i < channels; ++i)
                multi[i] = static_cast<char *>(buffers[i]) + offset;
            got = stream.recv(multi, left, md, timeout);
        }
        const int previous = block.count;
        block.count += got;
        if (md.error_code != Metadata::ERROR_CODE_NONE)
            block.error = "UHD RX error";
        else if (got <= 0 || got > left)
            block.error = "invalid RX length";
        else if (!md.has_time_spec)
            block.error = "missing timestamp";
        else {
            const int64_t tick = md.time_spec.to_ticks(rate);
            if (!previous) block.first_tick = tick;
            else if (tick != block.first_tick + previous)
                block.error = "timestamp discontinuity";
        }
        if (block.error || block.count == requested) break;
        timeout = requested / rate - std::chrono::duration<double>(Clock::now() - start).count();
        if (timeout <= 0) {
            block.error = "RX retry deadline";
            break;
        }
    }
    return block;
}
}
