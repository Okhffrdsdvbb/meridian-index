#pragma once
#include "meridian/index.hpp"

#include <ostream>

namespace meridian::io {
// Both interfaces use the same JSON schema. IDs and times are strings so
// JavaScript clients can also consume native 64-bit identifiers losslessly.
inline void write_work(std::ostream& out, const Work& w) {
    out << ",\"work\":{\"nodes_tested\":" << w.nodes_tested
        << ",\"filtered\":" << w.filtered << ",\"outside\":" << w.outside
        << ",\"summarized\":" << w.summarized << ",\"inspected\":" << w.inspected
        << ",\"distances\":" << w.distances << "}}";
}

inline void write_count(std::ostream& out, const Count& result) {
    out << "{\"matches\":" << result.matches;
    write_work(out, result.work);
}

inline void write_neighbors(std::ostream& out, const Neighbors& result,
                            const Decision* decision = nullptr) {
    out << '{';
    if (decision) {
        out << "\"plan\":\"" << name(decision->plan)
            << "\",\"eligible_by_time\":" << decision->eligible_by_time << ',';
    }
    out << "\"hits\":[";
    bool first = true;
    for (const auto& [e, d] : result.hits) {
        if (!first) out << ',';
        first = false;
        out << "{\"id\":\"" << e.id << "\",\"time_ms\":\"" << e.time_ms
            << "\",\"lon\":" << e.location.lon << ",\"lat\":" << e.location.lat
            << ",\"value\":" << e.value << ",\"km\":" << d << '}';
    }
    out << ']';
    write_work(out, result.work);
}
} // namespace meridian::io
