#include <initializer_list>
#include "../../targets/ARCH/USRP/USERSPACE/LIB/x300_start.hpp"
#include <cassert>
#include <cstdlib>
#include <cstdio>

int main()
{
    const int64_t master = 184320000;
    for (int64_t rate : {1920000, 7680000, 15360000, 30720000}) {
        const int64_t ratio = master / rate;
        for (int phase = 0; phase < ratio; ++phase) {
            const int64_t requested = 31318571LL * ratio + phase;
            auto target = uhd::time_spec_t::from_ticks(requested, master);
            auto aligned = oai::x300_start(target, rate);
            int64_t epoch = aligned.to_ticks(master);
            assert(epoch % ratio == 0);
            assert(std::llabs(epoch - requested) <= ratio / 2);
            for (int64_t packet : {364, 996}) {
                for (int64_t n = 0; n < 60000; ++n) {
                    const int64_t sample = n * (rate / 1000);
                    const int64_t offset = sample % packet;
                    auto start = uhd::time_spec_t::from_ticks(epoch + (sample-offset)*ratio, master);
                    auto ts = start + uhd::time_spec_t::from_ticks(offset, rate);
                    assert(ts.to_ticks(rate) == epoch / ratio + sample);
                }
            }
        }
    }
    puts("X300 start PASS");
}
