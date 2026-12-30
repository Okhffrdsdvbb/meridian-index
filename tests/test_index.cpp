#include "meridian/index.hpp"

#include <algorithm>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <future>
#include <iostream>
#include <random>
#include <stdexcept>
#include <tuple>
#include <vector>

namespace {
using namespace meridian;
using i64 = std::int64_t;
using u64 = std::uint64_t;
int checks = 0;

#define CHECK(condition) do { ++checks; if (!(condition)) \
    throw std::runtime_error("line " + std::to_string(__LINE__) + ": " #condition); } while (false)

template<class F> void invalid(F operation) {
    try { operation(); }
    catch (const std::exception&) { ++checks; return; }
    throw std::runtime_error("expected rejection");
}

void edge_cases() {
    const Index empty({});
    CHECK(empty.nearest({0, 0}, 1).hits.empty());
    CHECK(empty.count({0, 0}, 1).matches == 0);
    const std::vector<Event> events{
        {7, -1, {-180, 0}, 0}, {3, 0, {180, 0}, 1},
        {8, 1, {90, 90}, 2}, {1, 2, {-80, 90}, 3},
        {9, 3, {0, 0}, 4}, {2, 4, {-179.9, 0}, 5},
    };
    for (double weight : {0., 1., 4.}) {
        const Index tree(events, {1, weight});
        CHECK(tree.nearest({180, 0}, 1).hits[0].event.id == 3);
        CHECK(tree.nearest({100, 90}, 1).hits[0].event.id == 1);
        CHECK(tree.count({-180, 0}, 0).matches == 2);
        CHECK(tree.count({0, 90}, 0).matches == 2);
        CHECK(tree.count({180, 0}, 0, {-1, 0}).matches == 1);
        CHECK(tree.count({180, 0}, 0, {0, 0}).matches == 0);
        CHECK(tree.count({0, 0}, 24000, {0, 4, 2, 3}).matches == 2);
        auto all = tree.count({0, 0}, 24000);
        CHECK(all.matches == events.size() && all.work.summarized == events.size());
        CHECK(all.work.inspected == 0 && all.work.nodes_tested == 1);
        auto hits = tree.nearest({180, 0}, 999);
        CHECK(hits.hits.size() == events.size());
        CHECK(hits.hits[2].event.id == 2);
        CHECK(std::abs(hits.hits[2].km - 11.119508) < 1e-5);
        CHECK(tree.count({180, 0}, hits.hits[2].km).matches == 3);
        CHECK(std::abs(hits.hits.back().km - 20015.11444) < 1e-4);
    }
    const auto low = std::numeric_limits<i64>::min();
    const auto high = std::numeric_limits<i64>::max();
    const Index extremes({{0, low, {1, 0}, 1}, {1, high-1, {1, 0}, 1}}, {1, 1});
    CHECK(extremes.count({1, 0}, 0, {low, high}).matches == 2);
    CHECK(extremes.nearest({1, 0}, 1, {high-1, high}).hits[0].event.id == 1);

    invalid([&] { Index bad({events[0], events[0]}); });
    invalid([&] { Index bad({{1, high, {0, 0}, 1}}); });
    invalid([&] { Index bad({{1, 0, {0, 0}, NAN}}); });
    invalid([&] { Index bad(events, {0, 1}); });
    invalid([&] { Index bad(events, {1, -1}); });
    invalid([&] { empty.count({0, 0}, -1); });
    invalid([&] { empty.count({181, 0}, 1); });
    invalid([&] { empty.nearest({0, NAN}, 1); });
    invalid([&] { empty.nearest({0, 0}, 0); });
    invalid([&] { empty.nearest({0, 0}, 1, {2, 1}); });
    invalid([&] { empty.count({0, 0}, 0, {0, 1, 1, 0}); });

    std::vector<Event> same;
    for (u64 i = 1000; i != 0; --i) same.push_back({i, 8, {3, 2}, 9});
    auto tied = Index(same, {1, 0}).nearest({0, 0}, 10);
    for (std::size_t i = 0; i < 10; ++i) CHECK(tied.hits[i].event.id == i+1);
}

std::vector<Event> dataset() {
    std::mt19937 gen(403);
    std::vector<Event> data;
    for (u64 i = 0; i != 3001; ++i) {
        data.push_back({i, static_cast<i64>(gen() % 500) - 250,
                        {double(gen() % 361) - 180, double(gen() % 181) - 90},
                        double(gen() % 50) / 10});
    }
    return data;
}

void differential(const Index& idx, const std::vector<Event>& events) {
    std::mt19937 gen(145);
    for (int trial = 0; trial < 240; ++trial) {
        Location q{double(gen()%361)-180, double(gen()%181)-90};
        const auto k = 1 + gen()%70;
        Filter f{static_cast<i64>(gen()%650) - 325, 0, double(gen()%12)/4, 4};
        f.until = f.from + gen()%800;
        const auto radius = double(gen()%20500);
        if (trial%4 == 0) f = {};
        const auto xyz = unit_vector(q);
        std::vector<std::pair<double, u64>> brute;
        std::size_t count = 0;
        for (const auto& e : events) {
            if (!f.accepts(e)) continue;
            auto d = chord2(xyz, unit_vector(e.location));
            brute.emplace_back(d, e.id);
            count += arc_km(d) <= radius;
        }
        std::sort(brute.begin(), brute.end());
        auto found = idx.nearest(q, k, f);
        CHECK(found.work.accounted() == events.size());
        CHECK(found.work.distances <= found.work.inspected);
        CHECK(found.hits.size() == std::min<std::size_t>(brute.size(), k));
        for (std::size_t j = 0; j < found.hits.size(); ++j) {
            CHECK(found.hits[j].event == events[brute[j].second]);
            CHECK(std::abs(found.hits[j].km - arc_km(brute[j].first)) < 1e-8);
        }
        const auto answer = idx.count(q, radius, f);
        CHECK(answer.work.accounted() == events.size());
        CHECK(answer.matches == count);
    }
}

void snapshots() {
    auto events = dataset();
    const auto path = std::filesystem::path("roundtrip-test.mri");
    Index({}).save(path);
    CHECK(Index::load(path).size() == 0);
    for (const auto options : {Options{1, 0}, Options{17, 1}, Options{128, 5}, Options{65536, 0}}) {
        const Index fresh(events, options);
        fresh.save(path);
        CHECK(std::filesystem::file_size(path) == 28 + 40 * events.size());
        const auto loaded = Index::load(path);
        CHECK(loaded.node_count() == fresh.node_count());
        CHECK(loaded.options().time_weight == options.time_weight);
        differential(fresh, events);
        differential(loaded, events);
    }

    for (int offset : {0, 8, 12, 20, 55, 9911}) {
        Index(events).save(path);
        std::fstream file(path, std::ios::in | std::ios::out | std::ios::binary);
        file.seekg(offset);
        const int byte = file.get();
        file.seekp(offset);
        file.put(static_cast<char>(byte ^ 1));
        file.close();
        invalid([&] { Index::load(path); });
    }
    for (auto length : {30, 25, 0}) {
        std::filesystem::resize_file(path, length);
        invalid([&] { Index::load(path); });
    }
    std::filesystem::remove(path);
}

void plans() {
    const auto data = dataset();
    const Catalog adaptive(Index(data, {17, 1.0}));
    CHECK(adaptive.explain({0, 1}).plan == Plan::time_slice);
    CHECK(adaptive.explain({-50, 50}).plan == Plan::hybrid);
    CHECK(adaptive.explain().plan == Plan::spatial);
    CHECK(adaptive.explain({0, 0}).eligible_by_time == 0);
    CHECK(adaptive.nearest({30, 10}, 10, {0, 0}).result.hits.empty());
    CHECK(adaptive.payload_bytes() > adaptive.primary().payload_bytes());
    invalid([&] { Catalog bad(Index(data, {2, 0})); });
    invalid([&] { Catalog bad(Index(data), {0, 1.5}); });
    std::mt19937 gen(92);
    for (int i = 0; i < 500; ++i) {
        Filter f{-70, static_cast<i64>(gen()%340)-70, 0.4, 2.5};
        Location q{double(gen()%361)-180, double(gen()%181)-90};
        auto expected = adaptive.primary().nearest(q, 18, f);
        auto actual = adaptive.nearest(q, 18, f);
        auto population = std::count_if(data.begin(), data.end(), [&](auto e) {
            return e.time_ms >= f.from && e.time_ms < f.until;
        });
        CHECK(actual.decision.eligible_by_time == static_cast<std::size_t>(population));
        CHECK(actual.result.work.accounted() == data.size());
        CHECK(actual.result.hits.size() == expected.hits.size());
        for (std::size_t j = 0; j < expected.hits.size(); ++j) {
            CHECK(actual.result.hits[j].event == expected.hits[j].event);
            CHECK(actual.result.hits[j].km == expected.hits[j].km);
        }
    }
}

void concurrent_readers() {
    const Index tree(dataset(), {8, 2.0});
    auto run = [&] {
        u64 sum = 0;
        for (int i = 0; i != 200; ++i) {
            auto hits = tree.nearest({double(i-100), 23}, 10, {-50, 40});
            for (const auto& h : hits.hits) sum = sum * 31 + h.event.id;
            sum += tree.count({0, 0}, i * 12).matches;
        }
        return sum;
    };
    std::vector<std::future<u64>> tasks;
    for (int i = 0; i < 8; ++i) tasks.push_back(std::async(std::launch::async, run));
    const auto expected = run();
    for (auto& t : tasks) CHECK(t.get() == expected);
}
} // namespace

int main() {
    try {
        edge_cases();
        snapshots();
        plans();
        concurrent_readers();
        std::cout << checks << " checks passed\n";
        return 0;
    } catch (const std::exception& ex) {
        std::cerr << ex.what() << '\n';
        return 1;
    }
}
