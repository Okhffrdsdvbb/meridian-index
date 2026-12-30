#include "meridian/index.hpp"
#include "../src/csv.hpp"

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <iomanip>
#include <iostream>
#include <memory>
#include <numbers>
#include <queue>
#include <random>
#include <stdexcept>
#include <tuple>
#include <vector>

namespace {
using namespace meridian;
using Clock = std::chrono::steady_clock;
constexpr std::int64_t day = 86'400'000;
constexpr std::int64_t start = 1'704'067'200'000; // 2024-01-01 UTC
constexpr std::int64_t duration = 366 * day;
constexpr std::size_t k = 10;

struct Query { Location center; Filter window; };

struct Random {
    std::mt19937_64 engine;
    double unit() { return double(engine() >> 11) * 0x1.0p-53; }
    Location point() {
        return {unit() * 360 - 180, std::asin(2 * unit() - 1) * 180 / std::numbers::pi};
    }
};

std::vector<Event> synthetic(std::size_t n) {
    Random rng{std::mt19937_64{461}};
    std::vector<Event> data;
    data.reserve(n);
    for (std::size_t i = 0; i < n; ++i) {
        const auto ms = start + static_cast<std::int64_t>(rng.unit() * duration);
        data.push_back({i, ms, rng.point(), rng.unit() * 10});
    }
    return data;
}

// This is intentionally stronger than scanning every row or recomputing trigonometry.
// It stores the same preprojected points, contiguous and sorted by timestamp.
class TimeScan {
    struct Row { Event event; Point3 xyz; };
    std::vector<Row> rows_;
public:
    explicit TimeScan(const std::vector<Event>& data) {
        rows_.reserve(data.size());
        for (auto e : data) rows_.push_back({e, unit_vector(e.location)});
        std::sort(rows_.begin(), rows_.end(), [](const Row& a, const Row& b) {
            return a.event.time_ms < b.event.time_ms;
        });
    }
    std::size_t bytes() const { return rows_.size() * sizeof(Row); }
    Neighbors nearest(Query q) const {
        auto bound = [&](std::int64_t ms) {
            return std::lower_bound(rows_.begin(), rows_.end(), ms,
                [](const Row& row, std::int64_t t) { return row.event.time_ms < t; });
        };
        auto first = bound(q.window.from), last = bound(q.window.until);
        using C = std::tuple<double, std::uint64_t, const Row*>;
        std::priority_queue<C> heap;
        const auto xyz = unit_vector(q.center);
        Neighbors answer;
        answer.work.inspected = static_cast<std::size_t>(last - first);
        answer.work.filtered = rows_.size() - answer.work.inspected;
        for (auto it = first; it != last; ++it) {
            if (!q.window.accepts(it->event)) continue;
            ++answer.work.distances;
            const C entry{chord2(xyz, it->xyz), it->event.id, &*it};
            if (heap.size() < k) heap.push(entry);
            else if (entry < heap.top()) {
                heap.pop();
                heap.push(entry);
            }
        }
        answer.hits.reserve(heap.size());
        while (!heap.empty()) {
            auto [d, id, row] = heap.top();
            answer.hits.push_back({row->event, arc_km(d)});
            heap.pop();
        }
        std::reverse(answer.hits.begin(), answer.hits.end());
        return answer;
    }
};

struct Metrics {
    std::vector<double> us;
    std::uint64_t inspected{}, distances{};
    void record(const Neighbors& result, double elapsed) {
        us.push_back(elapsed);
        inspected += result.work.inspected;
        distances += result.work.distances;
    }
    void report(const char* name, const char* window, std::size_t rows, std::size_t queries,
                int repeats, std::size_t bytes, double build_ms) {
        std::sort(us.begin(), us.end());
        auto percentile = [&](std::size_t p) { return us[(us.size()*p + 99) / 100 - 1]; };
        std::cout << name << ',' << window << ',' << rows << ',' << queries << ',' << repeats
                  << ',' << k << ',' << bytes << ',' << build_ms << ',' << percentile(50)
                  << ',' << percentile(95) << ',' << percentile(99) << ','
                  << double(inspected)/us.size() << ',' << double(distances)/us.size() << '\n';
    }
};

void verify(const Neighbors& a, const Neighbors& b) {
    if (a.hits.size() != b.hits.size()) throw std::runtime_error("result size mismatch");
    for (std::size_t i = 0; i < a.hits.size(); ++i) {
        if (a.hits[i].event.id != b.hits[i].event.id || a.hits[i].km != b.hits[i].km)
            throw std::runtime_error("ordered result mismatch");
    }
}

double elapsed_ms(Clock::time_point t) {
    return std::chrono::duration<double, std::milli>(Clock::now() - t).count();
}

void benchmark(const std::vector<Event>& data, std::size_t queries, int repeats) {
    if (data.empty() || !queries || repeats < 1) throw std::invalid_argument("positive counts required");
    for (const auto& e : data) {
        if (e.time_ms < start || e.time_ms >= start + duration)
            throw std::invalid_argument("the benchmark expects UTC 2024 data");
    }
    auto before = Clock::now();
    TimeScan linear(data);
    auto linear_ms = elapsed_ms(before);
    before = Clock::now();
    Index spatial(data, {32, 0.0});
    auto spatial_ms = elapsed_ms(before);
    before = Clock::now();
    Index hybrid(data, {32, 1.0});
    auto hybrid_ms = elapsed_ms(before);
    before = Clock::now();
    Catalog adaptive(Index(data, {32, 1.0}));
    auto adaptive_ms = elapsed_ms(before);

    std::cout << std::fixed << std::setprecision(3)
              << "engine,window,rows,queries,repeats,k,payload_bytes,build_ms,p50_us,p95_us,p99_us,mean_inspected,mean_distances\n";
    for (auto [window, width] : std::array<std::pair<const char*, std::int64_t>, 4>{{
        {"hour", day/24}, {"day", day}, {"month", 30*day}, {"year", duration}}}) {
        Random rng{std::mt19937_64{2027}};
        std::array<Metrics, 4> counters;
        for (std::size_t i = 0; i < queries + 8; ++i) {
            const auto from = start + static_cast<std::int64_t>(rng.unit() * double(duration - width));
            const Query q{rng.point(), {from, from + width}};
            for (int trial = 0; trial < (i < 8 ? 1 : repeats); ++trial) {
                std::array<Neighbors, 4> results;
                // Rotate order to avoid always measuring a given engine after a scan.
                for (std::size_t offset = 0; offset < results.size(); ++offset) {
                    const auto engine = (i + trial + offset) % results.size();
                    auto t = Clock::now();
                    if (engine == 0) results[engine] = linear.nearest(q);
                    if (engine == 1) results[engine] = spatial.nearest(q.center, k, q.window);
                    if (engine == 2) results[engine] = hybrid.nearest(q.center, k, q.window);
                    if (engine == 3) results[engine] = adaptive.nearest(q.center, k, q.window).result;
                    auto us = elapsed_ms(t) * 1000;
                    if (i >= 8) counters[engine].record(results[engine], us);
                    if (results[engine].work.accounted() != data.size())
                        throw std::runtime_error("unaccounted rows");
                }
                verify(results[0], results[1]);
                verify(results[0], results[2]);
                verify(results[0], results[3]);
            }
        }
        counters[0].report("time_scan", window, data.size(), queries, repeats, linear.bytes(), linear_ms);
        counters[1].report("spatial", window, data.size(), queries, repeats, spatial.payload_bytes(), spatial_ms);
        counters[2].report("hybrid", window, data.size(), queries, repeats, hybrid.payload_bytes(), hybrid_ms);
        counters[3].report("adaptive", window, data.size(), queries, repeats, adaptive.payload_bytes(), adaptive_ms);
    }
}
} // namespace

int main(int argc, char** argv) {
    try {
        if (argc != 5) throw std::invalid_argument("meridian-bench (--synthetic N | --csv 2024.csv) queries repeats");
        const std::string_view source = argv[1];
        if (source != "--synthetic" && source != "--csv") throw std::invalid_argument("unknown data source");
        auto data = source == "--csv" ? io::read_csv(argv[2]) : synthetic(io::number<std::size_t>(argv[2]));
        benchmark(data, io::number<std::size_t>(argv[3]), io::number<int>(argv[4]));
    } catch (const std::exception& e) {
        std::cerr << e.what() << '\n';
        return 1;
    }
}
