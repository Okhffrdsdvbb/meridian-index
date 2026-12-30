#pragma once
#include "meridian/index.hpp"

#include <charconv>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <stdexcept>
#include <string>
#include <string_view>
#include <type_traits>
#include <vector>

namespace meridian::io {
template<class T> T number(std::string_view s) {
    T value{};
    const auto* end = s.data() + s.size();
    const auto parsed = std::from_chars(s.data(), end, value);
    if (parsed.ec != std::errc{} || parsed.ptr != end)
        throw std::invalid_argument("invalid number: " + std::string(s));
    if constexpr (std::is_floating_point_v<T>)
        if (!std::isfinite(value)) throw std::invalid_argument("expected a finite number");
    return value;
}

// The input dialect deliberately has five plain numeric fields, no embedded quotes.
inline std::vector<Event> read_csv(const std::filesystem::path& path) {
    std::ifstream file(path);
    if (!file) throw std::runtime_error("cannot open input CSV");
    std::string line;
    auto next = [&] {
        if (!std::getline(file, line)) return false;
        if (!line.empty() && line.back() == '\r') line.pop_back();
        return true;
    };
    if (!next() || line != "id,time_ms,lon,lat,value")
        throw std::runtime_error("expected header id,time_ms,lon,lat,value");
    std::vector<Event> rows;
    std::size_t lineno = 1;
    while (next()) {
        ++lineno;
        std::string_view rest(line);
        auto take = [&] {
            auto pos = rest.find(',');
            if (pos == rest.npos) throw std::invalid_argument("missing field");
            auto field = rest.substr(0, pos);
            rest.remove_prefix(pos + 1);
            return field;
        };
        try {
            rows.push_back({number<std::uint64_t>(take()), number<std::int64_t>(take()),
                            {number<double>(take()), number<double>(take())}, number<double>(rest)});
        } catch (const std::invalid_argument& e) {
            throw std::invalid_argument("CSV line " + std::to_string(lineno) + ": " + e.what());
        }
    }
    if (file.bad()) throw std::runtime_error("CSV read failure");
    return rows;
}
} // namespace meridian::io
