#include "meridian/index.hpp"
#include "csv.hpp"

#include <iomanip>
#include <iostream>
#include <sstream>
#include <optional>
#include <utility>
#include <stdexcept>
#include <string_view>

namespace {
using namespace meridian;
using io::number;
using Args = std::vector<std::string_view>;

constexpr auto usage = R"(meridian | spherical point queries with time and value filters
  meridian build input.csv index.mri [leaf_size [time_weight]]
  meridian info index.mri
  meridian knn index.mri lon lat k [from_ms until_ms [min_value max_value]]
  meridian count index.mri lon lat radius_km [from_ms until_ms [min_value max_value]]
  meridian batch index.mri   # one query per line on stdin, omit executable name and file
  meridian auto index.mri    # same batch protocol, select a plan for each knn
Time ranges are [from_ms, until_ms). Value and radius bounds are inclusive.
Batch example: knn 179.9 0 3 0 100
)";

void info(const Index& idx) {
    std::cout << "{\"rows\":" << idx.size() << ",\"nodes\":" << idx.node_count()
              << ",\"payload_bytes\":" << idx.payload_bytes()
              << ",\"leaf_size\":" << idx.options().leaf_size
              << ",\"time_weight\":" << idx.options().time_weight << "}\n";
}

void finish(const Work& w) {
    std::cout << ",\"work\":{\"nodes_tested\":" << w.nodes_tested
              << ",\"filtered\":" << w.filtered << ",\"outside\":" << w.outside
              << ",\"summarized\":" << w.summarized << ",\"inspected\":" << w.inspected
              << ",\"distances\":" << w.distances << "}}\n";
}

void query(const Index& idx, const Args& args, const Catalog* catalog = nullptr) {
    if (args.size() != 4 && args.size() != 6 && args.size() != 8)
        throw std::invalid_argument("wrong number of query fields");
    Location p{number<double>(args[1]), number<double>(args[2])};
    Filter f;
    if (args.size() >= 6) {
        f.from = number<std::int64_t>(args[4]);
        f.until = number<std::int64_t>(args[5]);
    }
    if (args.size() == 8) {
        f.minimum = number<double>(args[6]);
        f.maximum = number<double>(args[7]);
    }
    if (args[0] == "count") {
        const auto result = idx.count(p, number<double>(args[3]), f);
        std::cout << "{\"matches\":" << result.matches;
        finish(result.work);
    } else if (args[0] == "knn") {
        const auto k = number<std::size_t>(args[3]);
        Neighbors result;
        if (catalog) {
            auto planned = catalog->nearest(p, k, f);
            std::cout << "{\"plan\":\"" << name(planned.decision.plan)
                      << "\",\"eligible_by_time\":" << planned.decision.eligible_by_time << ',';
            result = std::move(planned.result);
        } else {
            result = idx.nearest(p, k, f);
            std::cout << '{';
        }
        std::cout << "\"hits\":[";
        bool first = true;
        for (const auto& [e, d] : result.hits) {
            if (!first) std::cout << ',';
            first = false;
            // Strings preserve all 64 bits in JavaScript clients.
            std::cout << "{\"id\":\"" << e.id << "\",\"time_ms\":\"" << e.time_ms
                      << "\",\"lon\":" << e.location.lon << ",\"lat\":" << e.location.lat
                      << ",\"value\":" << e.value << ",\"km\":" << d << '}';
        }
        std::cout << ']';
        finish(result.work);
    } else throw std::invalid_argument("unknown query");
}
} // namespace

int main(int argc, char** argv) {
    std::cout << std::setprecision(17);
    try {
        if (argc == 2 && std::string_view(argv[1]) == "--help") {
            std::cout << usage;
            return 0;
        }
        if (argc < 3) throw std::invalid_argument(usage);
        const std::string_view cmd = argv[1];
        if (cmd == "build") {
            if (argc < 4 || argc > 6) throw std::invalid_argument(usage);
            Options options;
            if (argc >= 5) options.leaf_size = number<std::uint32_t>(argv[4]);
            if (argc == 6) options.time_weight = number<double>(argv[5]);
            if (std::filesystem::exists(argv[3]))
                throw std::invalid_argument("output exists; choose a new snapshot path");
            Index idx(io::read_csv(argv[2]), options);
            idx.save(argv[3]);
            info(idx);
            return 0;
        }
        auto idx = Index::load(argv[2]);
        if (cmd == "info" && argc == 3) info(idx);
        else if ((cmd == "batch" || cmd == "auto") && argc == 3) {
            std::optional<Catalog> catalog;
            if (cmd == "auto") catalog.emplace(std::move(idx));
            std::string line;
            while (std::getline(std::cin, line)) {
                std::istringstream input(line);
                std::vector<std::string> fields;
                for (std::string tok; input >> tok;) fields.push_back(tok);
                if (!fields.empty()) {
                    const auto& source = catalog ? catalog->primary() : idx;
                    query(source, Args(fields.begin(), fields.end()), catalog ? &*catalog : nullptr);
                }
            }
        } else {
            Args args{cmd};
            for (int i = 3; i < argc; ++i) args.emplace_back(argv[i]);
            query(idx, args);
        }
        return 0;
    } catch (const std::exception& error) {
        std::cerr << "meridian: " << error.what() << '\n';
        return 2;
    }
}
