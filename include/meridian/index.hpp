#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <limits>
#include <span>
#include <string_view>
#include <vector>

namespace meridian {

inline constexpr double earth_km = 6371.0088;

struct Location {
    double lon;
    double lat;
    bool operator==(const Location&) const = default;
};

struct Event {
    std::uint64_t id;
    std::int64_t time_ms;
    Location location;
    double value;
    bool operator==(const Event&) const = default;
};

// Time is half-open. INT64_MAX is reserved for the exclusive end sentinel.
struct Filter {
    std::int64_t from = std::numeric_limits<std::int64_t>::min();
    std::int64_t until = std::numeric_limits<std::int64_t>::max();
    double minimum = -std::numeric_limits<double>::infinity();
    double maximum = std::numeric_limits<double>::infinity();
    bool accepts(const Event& row) const noexcept;
};

struct Options {
    std::uint32_t leaf_size = 32;
    double time_weight = 1.0; // 0 selects purely spatial partitioning.
};

struct Hit {
    Event event;
    double km;
};

struct Work {
    std::uint64_t nodes_tested = 0;
    std::uint64_t filtered = 0;   // rows rejected by time/value bounds
    std::uint64_t outside = 0;    // rows rejected by geometry
    std::uint64_t summarized = 0; // rows counted from subtree summaries
    std::uint64_t inspected = 0;  // leaf rows examined, before scalar filters
    std::uint64_t distances = 0;  // exact point distances evaluated
    std::uint64_t accounted() const noexcept {
        return filtered + outside + summarized + inspected;
    }
};

struct Neighbors {
    std::vector<Hit> hits;
    Work work;
};

struct Count {
    std::uint64_t matches = 0;
    Work work;
};

// Immutable after construction. Independent const queries may run concurrently.
class Index {
public:
    explicit Index(std::vector<Event> events, Options options = {});
    Neighbors nearest(Location center, std::size_t k, Filter filter = {}) const;
    Count count(Location center, double radius_km, Filter filter = {}) const;

    void save(const std::filesystem::path& path) const;
    static Index load(const std::filesystem::path& path);
    std::size_t size() const noexcept { return rows_.size(); }
    std::size_t node_count() const noexcept { return nodes_.size(); }
    std::size_t payload_bytes() const noexcept;
    Options options() const noexcept { return options_; }

private:
    friend class Catalog;
    using Vec = std::array<double, 3>;
    struct Row { Event event; Vec xyz; };
    struct Box {
        Vec low, high;
        std::int64_t first_ms, last_ms;
        double min_value, max_value;
        bool disjoint(Filter f) const noexcept;
        bool covered(Filter f) const noexcept;
        double near2(Vec p) const noexcept;
        double far2(Vec p) const noexcept;
        void expand(const Box& other) noexcept;
        bool operator==(const Box&) const = default;
    };
    // Preorder. An interior node's left child is its successor. right == 0 marks a leaf.
    struct Node { Box box; std::uint32_t start, length, right; };
    Index(std::vector<Event> events, Options options, bool ordered);
    static Box bounds(const Row& row) noexcept;
    std::uint32_t build(std::uint32_t start, std::uint32_t length, std::vector<Node>& nodes,
                        std::vector<std::uint32_t>* order = nullptr);
    Neighbors search(Location center, std::size_t k, Filter filter,
                     std::span<const Node> tree, std::span<const std::uint32_t> order) const;
    std::uint32_t restore(std::uint32_t start, std::uint32_t length);

    Options options_;
    std::vector<Row> rows_;
    std::vector<Node> nodes_;
};

enum class Plan { time_slice, hybrid, spatial };
std::string_view name(Plan plan) noexcept;

struct Policy {
    std::size_t scan_limit = 512;
    double spatial_fraction = 0.25;
};

struct Decision {
    Plan plan;
    std::size_t eligible_by_time;
};

struct Planned {
    Decision decision;
    Neighbors result;
};

// An opt-in set of access paths. One payload, two permutations, one clock column.
// The additional views are rebuilt on open and never enter the snapshot format.
class Catalog {
public:
    explicit Catalog(Index index, Policy policy = {});
    Decision explain(Filter filter = {}) const;
    Planned nearest(Location center, std::size_t k, Filter filter = {}) const;
    std::size_t payload_bytes() const noexcept;
    const Index& primary() const noexcept { return index_; }
private:
    using Offset = std::uint32_t;
    struct Slice { Decision decision; std::size_t begin; };
    Slice select(Filter filter) const;
    Index index_;
    Policy policy_;
    std::vector<Offset> by_time_, by_space_;
    std::vector<std::int64_t> clocks_;
    std::vector<Index::Node> spatial_;
};

// These helpers also power the time-sorted linear baseline in the benchmark.
using Point3 = std::array<double, 3>;
Point3 unit_vector(Location point);
double chord2(const Point3& a, const Point3& b) noexcept;
double arc_km(double squared_chord) noexcept;

} // namespace meridian
