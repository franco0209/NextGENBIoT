#pragma once
#include <uhd/types/time_spec.hpp>

namespace oai {
// Align only the requested start. Rounding fractional sample epochs in
// subsequent packet fragments can otherwise alternate by one sample.
inline uhd::time_spec_t x300_start(const uhd::time_spec_t &target, double sample_rate)
{
    return uhd::time_spec_t::from_ticks(target.to_ticks(sample_rate), sample_rate);
}
}
