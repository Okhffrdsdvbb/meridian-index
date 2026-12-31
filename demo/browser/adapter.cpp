// Small, synchronous bridge for one frozen USGS catalog per WebAssembly instance.
#include "meridian/index.hpp"
#include "response.hpp"

#include <cmath>
#include <emscripten/emscripten.h>
#include <iomanip>
#include <optional>
#include <sstream>
#include <string>
#include <utility>

namespace {
using namespace meridian;
constexpr double jan = 1704067200000.0;
constexpr double end = 1735689600000.0;
std::vector<Event> events;
std::optional<Catalog> catalog;
std::string response;
} // namespace

// Frozen IDs are contiguous and zero based. Only exact millisecond integers in
// 2024 cross the JS boundary as doubles. Reject invalid values before casting.
extern "C" {
EMSCRIPTEN_KEEPALIVE
int append_row(double lon, double lat, double time, double magnitude) {
    if (catalog || events.size() >= 100000 ||
        !(lon >= -180 && lon <= 180 && lat >= -90 && lat <= 90 &&
          time >= jan && time < end && time == std::floor(time) && std::isfinite(magnitude)))
        return 0;
    events.push_back({events.size(), static_cast<std::int64_t>(time), {lon, lat}, magnitude});
    return 1;
}

EMSCRIPTEN_KEEPALIVE
int prepare_index() {
    if (catalog || events.empty()) return 0;
    catalog.emplace(Index(std::move(events)));
    return 1;
}

// The returned string lives until the next call. The JS adapter copies it
// immediately, before yielding back to the event loop.
EMSCRIPTEN_KEEPALIVE
const char* run_query(double lon, double lat, double from, double hours,
                      double minimum, double radius) {
    const double until = from + hours * 3600000.0;
    if (!catalog || !(lon >= -180 && lon <= 180 && lat >= -90 && lat <= 90 &&
          from >= jan && from == std::floor(from) && hours >= 1 && hours == std::floor(hours) &&
          until <= end && minimum >= 2.5 && minimum <= 8 && radius >= 0 && radius <= 20050))
        return nullptr;
    const Filter filter{static_cast<std::int64_t>(from), static_cast<std::int64_t>(until),
                        minimum, 12};
    const Location center{lon, lat};
    const auto nearest = catalog->nearest(center, 5, filter);
    const auto circle = catalog->primary().count(center, radius, filter);
    std::ostringstream out;
    out << std::setprecision(17) << "{\"rows\":" << catalog->primary().size() << ",\"nearest\":";
    io::write_neighbors(out, nearest.result, &nearest.decision);
    out << ",\"circle\":";
    io::write_count(out, circle);
    out << '}';
    response = out.str();
    return response.c_str();
}
}
