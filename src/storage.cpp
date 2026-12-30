#include "meridian/index.hpp"

#include <array>
#include <bit>
#include <algorithm>
#include <type_traits>
#include <fstream>
#include <stdexcept>
#include <utility>

namespace meridian {
namespace {
// The snapshot persists the partition order. Recomputing bounds avoids trusting
// child offsets or floating-point summaries produced by another implementation.
constexpr std::array<char, 8> magic{'M', 'R', 'D', 'N', '0', '0', '0', '1'};
static_assert(sizeof(double) == 8 && std::numeric_limits<double>::is_iec559);

constexpr auto crc_table = [] {
    std::array<std::uint32_t, 256> table{};
    for (std::uint32_t i = 0; i < table.size(); ++i) {
        auto x = i;
        for (int k = 0; k < 8; ++k) x = (x >> 1) ^ ((x & 1) ? 0xedb88320u : 0u);
        table[i] = x;
    }
    return table;
}();

struct Checksum {
    std::uint32_t state = 0xffffffff;
    void feed(unsigned char c) { state = crc_table[(state ^ c) & 255u] ^ (state >> 8); }
    std::uint32_t value() const { return ~state; }
};

struct Encoder {
    std::ostream& out;
    Checksum crc{};
    template<class T> void write(T value) {
        using U = std::conditional_t<sizeof(T) == 4, std::uint32_t, std::uint64_t>;
        U bits = std::bit_cast<U>(value);
        std::array<unsigned char, sizeof(T)> buffer{};
        for (auto& c : buffer) {
            c = static_cast<unsigned char>(bits & 255);
            crc.feed(c);
            bits >>= 8;
        }
        out.write(reinterpret_cast<const char*>(buffer.data()), buffer.size());
    }
};

struct Decoder {
    std::istream& in;
    Checksum crc{};
    template<class T> T read() {
        using U = std::conditional_t<sizeof(T) == 4, std::uint32_t, std::uint64_t>;
        std::array<unsigned char, sizeof(T)> buffer{};
        in.read(reinterpret_cast<char*>(buffer.data()), buffer.size());
        U bits = 0;
        for (unsigned i = 0; i < buffer.size(); ++i) {
            crc.feed(buffer[i]);
            bits |= static_cast<U>(buffer[i]) << (8 * i);
        }
        return std::bit_cast<T>(bits);
    }
};
} // namespace

void Index::save(const std::filesystem::path& path) const {
    std::ofstream out(path, std::ios::binary);
    out.exceptions(std::ios::failbit | std::ios::badbit);
    out.write(magic.data(), magic.size());
    Encoder codec{out};
    codec.write(static_cast<std::uint32_t>(rows_.size()));
    codec.write(options_.leaf_size);
    codec.write(options_.time_weight);
    for (const auto& row : rows_) {
        const auto& e = row.event;
        codec.write(e.id);
        codec.write(e.time_ms);
        codec.write(e.location.lon);
        codec.write(e.location.lat);
        codec.write(e.value);
    }
    codec.write(codec.crc.value());
    out.close();
}

Index Index::load(const std::filesystem::path& path) {
    std::ifstream in(path, std::ios::binary | std::ios::ate);
    if (!in) throw std::runtime_error("cannot open snapshot");
    in.exceptions(std::ios::failbit | std::ios::badbit);
    const auto size = static_cast<std::streamoff>(in.tellg());
    if (size < 28) throw std::runtime_error("truncated snapshot header");
    in.seekg(0);
    char header[8]{};
    in.read(header, 8);
    if (!std::equal(magic.begin(), magic.end(), header))
        throw std::runtime_error("unknown snapshot format");

    Decoder codec{in};
    const auto n = codec.read<std::uint32_t>();
    if (n > std::numeric_limits<std::uint32_t>::max() / 2 || size != 28LL + 40LL*n)
        throw std::runtime_error("invalid snapshot length");
    Options options{codec.read<std::uint32_t>(), codec.read<double>()};
    std::vector<Event> events;
    events.reserve(n);
    for (std::uint32_t i = 0; i < n; ++i) {
        events.push_back({codec.read<std::uint64_t>(), codec.read<std::int64_t>(),
                          {codec.read<double>(), codec.read<double>()}, codec.read<double>()});
    }
    const auto actual = codec.crc.value();
    if (codec.read<std::uint32_t>() != actual) throw std::runtime_error("CRC32 mismatch");
    return Index(std::move(events), options, true);
}

std::uint32_t Index::restore(std::uint32_t start, std::uint32_t length) {
    const auto id = static_cast<std::uint32_t>(nodes_.size());
    nodes_.push_back({bounds(rows_[start]), start, length, 0});
    if (length <= options_.leaf_size) {
        for (auto i = start + 1; i < start + length; ++i) nodes_[id].box.expand(bounds(rows_[i]));
    } else {
        const auto left = restore(start, length / 2);
        const auto right = restore(start + length / 2, length - length / 2);
        nodes_[id].right = right;
        nodes_[id].box = nodes_[left].box;
        nodes_[id].box.expand(nodes_[right].box);
    }
    return id;
}
} // namespace meridian
