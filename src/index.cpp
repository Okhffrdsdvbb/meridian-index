#include "meridian/index.hpp"

#include <algorithm>
#include <cmath>
#include <functional>
#include <numbers>
#include <numeric>
#include <queue>
#include <stdexcept>
#include <tuple>
#include <utility>

namespace meridian {
namespace {
void validate_filter(Filter f) {
    if (f.from > f.until || !(f.minimum <= f.maximum))
        throw std::invalid_argument("reversed time or value bounds, or NaN");
}

// Convert *after* subtraction in the unsigned ring, even when the range crosses zero.
double span(std::int64_t lo, std::int64_t hi) {
    return static_cast<double>(static_cast<std::uint64_t>(hi) - static_cast<std::uint64_t>(lo));
}
} // namespace

Point3 unit_vector(Location p) {
    if (!(p.lon >= -180 && p.lon <= 180 && p.lat >= -90 && p.lat <= 90))
        throw std::invalid_argument("longitude or latitude out of range");
    if (std::abs(p.lat) == 90) return {0, 0, std::copysign(1.0, p.lat)};
    constexpr double rad = std::numbers::pi / 180.0;
    const double lon = p.lon * rad, lat = p.lat * rad;
    // sin(+/-pi) is not exactly zero. Force the same meridian even when one
    // side is constant-folded by the compiler and the other uses libm.
    if (std::abs(p.lon) == 180) return {-std::cos(lat), 0, std::sin(lat)};
    return {std::cos(lat) * std::cos(lon), std::cos(lat) * std::sin(lon), std::sin(lat)};
}

double chord2(const Point3& a, const Point3& b) noexcept {
    const auto x = a[0] - b[0], y = a[1] - b[1], z = a[2] - b[2];
    return x*x + y*y + z*z;
}

double arc_km(double squared_chord) noexcept {
    return 2 * earth_km * std::asin(std::min(1.0, 0.5 * std::sqrt(squared_chord)));
}

bool Filter::accepts(const Event& row) const noexcept {
    return row.time_ms >= from && row.time_ms < until &&
           row.value >= minimum && row.value <= maximum;
}

bool Index::Box::disjoint(Filter f) const noexcept {
    return last_ms < f.from || first_ms >= f.until ||
           max_value < f.minimum || min_value > f.maximum;
}

bool Index::Box::covered(Filter f) const noexcept {
    return first_ms >= f.from && last_ms < f.until &&
           min_value >= f.minimum && max_value <= f.maximum;
}

double Index::Box::near2(Vec p) const noexcept {
    Vec closest{};
    for (std::size_t d = 0; d < 3; ++d)
        closest[d] = std::clamp(p[d], low[d], high[d]);
    return chord2(p, closest);
}

double Index::Box::far2(Vec p) const noexcept {
    Vec farthest{};
    for (std::size_t d = 0; d < 3; ++d)
        farthest[d] = std::abs(p[d] - low[d]) > std::abs(p[d] - high[d]) ? low[d] : high[d];
    return chord2(p, farthest);
}

void Index::Box::expand(const Box& other) noexcept {
    for (std::size_t d = 0; d < 3; ++d) {
        low[d] = std::min(low[d], other.low[d]);
        high[d] = std::max(high[d], other.high[d]);
    }
    first_ms = std::min(first_ms, other.first_ms);
    last_ms = std::max(last_ms, other.last_ms);
    min_value = std::min(min_value, other.min_value);
    max_value = std::max(max_value, other.max_value);
}

Index::Box Index::bounds(const Row& row) noexcept {
    const auto& e = row.event;
    return {row.xyz, row.xyz, e.time_ms, e.time_ms, e.value, e.value};
}

Index::Index(std::vector<Event> events, Options options)
    : Index(std::move(events), options, false) {}

Index::Index(std::vector<Event> events, Options options, bool ordered) : options_(options) {
    if (events.size() > std::numeric_limits<std::uint32_t>::max() / 2)
        throw std::length_error("too many events for this format");
    if (!options.leaf_size || !std::isfinite(options.time_weight) || options.time_weight < 0)
        throw std::invalid_argument("invalid build options");

    rows_.reserve(events.size());
    std::vector<std::uint64_t> ids;
    ids.reserve(events.size());
    for (const auto& e : events) {
        if (!std::isfinite(e.value) || e.time_ms == std::numeric_limits<std::int64_t>::max())
            throw std::invalid_argument("nonfinite value or reserved timestamp");
        ids.push_back(e.id);
        rows_.push_back({e, unit_vector(e.location)});
    }
    std::sort(ids.begin(), ids.end());
    if (std::adjacent_find(ids.begin(), ids.end()) != ids.end())
        throw std::invalid_argument("duplicate event id");

    if (!rows_.empty()) {
        const auto n = static_cast<std::uint32_t>(rows_.size());
        if (ordered) restore(0, n);
        else build(0, n, nodes_);
    }
}

std::uint32_t Index::build(std::uint32_t start, std::uint32_t length,
                           std::vector<Node>& nodes, std::vector<std::uint32_t>* order) {
    const auto id = static_cast<std::uint32_t>(nodes.size());
    auto row = [&](std::uint32_t i) -> const Row& { return rows_[order ? (*order)[i] : i]; };
    Box box = bounds(row(start));
    for (auto i = start + 1; i < start + length; ++i) box.expand(bounds(row(i)));
    nodes.push_back({box, start, length, 0});
    if (length <= options_.leaf_size) return id;

    // Time competes for splits, but never changes the meaning of "nearest".
    const auto& global = nodes.front().box;
    const double total = span(global.first_ms, global.last_ms);
    // The indirect order belongs to the secondary spatial tree.
    double widest = order || total == 0 ? 0 :
        (span(box.first_ms, box.last_ms) / total) * 2.0 * options_.time_weight;
    std::size_t axis = widest > 0 ? 3 : 0;
    for (std::size_t d = 0; d < 3; ++d) {
        if (box.high[d] - box.low[d] > widest) {
            widest = box.high[d] - box.low[d];
            axis = d;
        }
    }
    auto mid = start + length / 2;
    auto less = [axis](const Row& a, const Row& b) {
        if (axis == 3) {
            if (a.event.time_ms != b.event.time_ms) return a.event.time_ms < b.event.time_ms;
        } else if (a.xyz[axis] != b.xyz[axis]) {
            return a.xyz[axis] < b.xyz[axis];
        }
        return a.event.id < b.event.id;
    };
    if (order) {
        std::nth_element(order->begin()+start, order->begin()+mid, order->begin()+start+length,
            [&](auto a, auto b) { return less(rows_[a], rows_[b]); });
    } else {
        std::nth_element(rows_.begin()+start, rows_.begin()+mid, rows_.begin()+start+length, less);
    }
    build(start, length / 2, nodes, order);
    // Recursion can reallocate nodes. Keep indices, never references, across calls.
    const auto right = build(mid, length - length / 2, nodes, order);
    nodes[id].right = right;
    return id;
}

std::size_t Index::payload_bytes() const noexcept {
    return rows_.size() * sizeof(Row) + nodes_.size() * sizeof(Node);
}

Neighbors Index::nearest(Location center, std::size_t k, Filter filter) const {
    return search(center, k, filter, nodes_, {});
}

Neighbors Index::search(Location center, std::size_t k, Filter filter,
                        std::span<const Node> tree, std::span<const std::uint32_t> order) const {
    validate_filter(filter);
    if (!k) throw std::invalid_argument("k must be positive");
    const auto q = unit_vector(center);
    Neighbors result;
    auto& w = result.work;
    if (rows_.empty()) return result;

    using Visit = std::pair<double, std::uint32_t>;
    using Candidate = std::tuple<double, std::uint64_t, std::uint32_t>;
    std::priority_queue<Visit, std::vector<Visit>, std::greater<>> frontier;
    std::priority_queue<Candidate> best;
    auto too_far = [&](double lower) {
        // Equality cannot prune. An equal-distance row with a smaller id may win.
        return best.size() == k && lower > std::get<0>(best.top());
    };
    auto enqueue = [&](std::uint32_t i) {
        const auto& n = tree[i];
        ++w.nodes_tested;
        if (n.box.disjoint(filter)) w.filtered += n.length;
        else if (auto lower = n.box.near2(q); too_far(lower)) w.outside += n.length;
        else frontier.emplace(lower, i);
    };
    auto scan = [&](std::size_t start, std::size_t length) {
        w.inspected += length;
        for (auto offset = start; offset < start + length; ++offset) {
            const auto j = order.empty() ? static_cast<std::uint32_t>(offset) : order[offset];
            const auto& row = rows_[j];
            if (!filter.accepts(row.event)) continue;
            ++w.distances;
            const Candidate hit{chord2(q, row.xyz), row.event.id, j};
            if (best.size() < k) best.push(hit);
            else if (hit < best.top()) {
                best.pop();
                best.push(hit);
            }
        }
    };
    if (tree.empty()) {
        w.filtered = size() - order.size();
        scan(0, order.size());
    } else enqueue(0);
    while (!frontier.empty()) {
        auto [lower, i] = frontier.top();
        frontier.pop();
        const auto& n = tree[i];
        if (too_far(lower)) {
            // The frontier is ordered. Remaining ranges are disjoint and all too far.
            w.outside = size() - w.filtered - w.inspected;
            break;
        }
        if (n.right) {
            enqueue(i + 1);
            enqueue(n.right);
            continue;
        }
        scan(n.start, n.length);
    }
    result.hits.reserve(best.size());
    while (!best.empty()) {
        const auto [d, id, i] = best.top();
        result.hits.push_back({rows_[i].event, arc_km(d)});
        best.pop();
    }
    std::reverse(result.hits.begin(), result.hits.end());
    return result;
}

Count Index::count(Location center, double radius_km, Filter filter) const {
    validate_filter(filter);
    if (!std::isfinite(radius_km) || radius_km < 0)
        throw std::invalid_argument("radius must be finite and nonnegative");
    const auto q = unit_vector(center);
    Count result;
    auto& w = result.work;
    if (nodes_.empty()) return result;

    // Applying the same monotone conversion at leaves and bounds makes equality
    // consistent even when a caller uses a returned neighbor distance as a radius.
    auto visit = [&](auto&& self, std::uint32_t i) -> void {
        const auto& n = nodes_[i];
        ++w.nodes_tested;
        if (n.box.disjoint(filter)) w.filtered += n.length;
        else if (arc_km(n.box.near2(q)) > radius_km) w.outside += n.length;
        else if (n.box.covered(filter) && arc_km(n.box.far2(q)) <= radius_km) {
            w.summarized += n.length;
            result.matches += n.length;
        } else if (n.right) {
            self(self, i + 1);
            self(self, n.right);
        } else {
            w.inspected += n.length;
            for (auto j = n.start; j < n.start + n.length; ++j) {
                const auto& row = rows_[j];
                if (!filter.accepts(row.event)) continue;
                ++w.distances;
                if (arc_km(chord2(q, row.xyz)) <= radius_km) ++result.matches;
            }
        }
    };
    visit(visit, 0);
    return result;
}

std::string_view name(Plan plan) noexcept {
    switch (plan) {
        case Plan::time_slice: return "time_slice";
        case Plan::hybrid: return "hybrid";
        case Plan::spatial: return "spatial";
    }
    return "unknown";
}

Catalog::Catalog(Index index, Policy policy) : index_(std::move(index)), policy_(policy) {
    if (!(policy.spatial_fraction >= 0 && policy.spatial_fraction <= 1))
        throw std::invalid_argument("spatial fraction must be in [0,1]");
    if (index_.options_.time_weight == 0)
        throw std::invalid_argument("adaptive queries need a positive time weight");
    const auto n = static_cast<Offset>(index_.size());
    if (n == 0) return;
    by_time_.resize(n);
    std::iota(by_time_.begin(), by_time_.end(), 0u);
    by_space_ = by_time_;
    auto clock_at = [&](Offset i) { return index_.rows_[i].event.time_ms; };
    std::sort(by_time_.begin(), by_time_.end(), [&](Offset a, Offset b) {
        return clock_at(a) < clock_at(b);
    });
    clocks_.reserve(n);
    for (auto i : by_time_) clocks_.push_back(clock_at(i));
    index_.build(0, n, spatial_, &by_space_);
}

Catalog::Slice Catalog::select(Filter filter) const {
    validate_filter(filter);
    const auto first = std::lower_bound(clocks_.begin(), clocks_.end(), filter.from);
    const auto end = std::lower_bound(first, clocks_.end(), filter.until);
    const auto n = static_cast<std::size_t>(end - first);
    auto plan = Plan::hybrid;
    if (n <= policy_.scan_limit) plan = Plan::time_slice;
    else if (static_cast<double>(n) >= policy_.spatial_fraction * static_cast<double>(index_.size()))
        plan = Plan::spatial;
    return {{plan, n}, static_cast<std::size_t>(first - clocks_.begin())};
}

Decision Catalog::explain(Filter filter) const { return select(filter).decision; }

Planned Catalog::nearest(Location center, std::size_t k, Filter filter) const {
    const auto [decision, start] = select(filter);
    if (decision.plan == Plan::time_slice) {
        const auto order = std::span(by_time_).subspan(start, decision.eligible_by_time);
        return {decision, index_.search(center, k, filter, {}, order)};
    }
    if (decision.plan == Plan::spatial)
        return {decision, index_.search(center, k, filter, spatial_, by_space_)};
    return {decision, index_.nearest(center, k, filter)};
}

std::size_t Catalog::payload_bytes() const noexcept {
    return index_.payload_bytes() + spatial_.size() * sizeof(Index::Node)
        + (by_time_.size() + by_space_.size()) * sizeof(Offset) + clocks_.size() * sizeof(std::int64_t);
}
} // namespace meridian
