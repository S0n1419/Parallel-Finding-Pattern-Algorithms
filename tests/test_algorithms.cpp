#include "support.hpp"
#include "oracle.hpp"
#include "psearch/algo/factory.hpp"
#include "psearch/io/geometry.hpp"
#include "psearch/names.hpp"
#include <numeric>

using namespace psearch;
namespace {
std::string bits(u32 n, u32 mask) {
    std::string s(n, 'a');
    for (u32 j = 0; j < n; ++j)
        if (mask & (1u << j)) s[j] = 'b';
    return s;
}
void compare(Algo algo, const std::vector<std::string>& words, const std::string& data, u64 chunk,
             bool fold, u64 bias) {
    BudgetResource mem(4 * mib);
    const auto expected = oracle::brute_force(data, words, fold, bias);
    {
        const auto ps = test::patterns_of(mem, words, fold);
        Config cfg(mem);
        cfg.chunk_size = chunk;
        const auto plan = initial_plan(data.size(), cfg, ps);
        const auto searcher = make_searcher(algo, mem);
        searcher->prepare(ps);
        const auto unchanging = mem.live();
        for (auto mode : {OutputMode::Full, OutputMode::Counts, OutputMode::Timing}) {
            std::vector<oracle::Row> actual;
            std::vector<u64> counts(words.size());
            for (u64 i = 0; i < plan.K; ++i) {
                const auto geometry = io::compute_chunk_geometry_at(
                    data.size(), i, chunk, ps.max_len);

                const u64 start = geometry.owner_begin;
                const u64 owned = geometry.owner_size();
                const u64 scan = geometry.read_size();
                ChunkView view{reinterpret_cast<const u8*>(data.data()) + start, owned, scan,
                               bias + start};
                ChunkResult part(mem, ps.U(), mode);
                if (mode == OutputMode::Full)
                    searcher->search(view, part);
                else {
                    // Không còn chỗ: quét chỉ đếm không được cấp phát.
                    BudgetResource::Hold block(mem, mem.limit() - mem.live());
                    searcher->search(view, part);
                    REQUIRE(part.matches.capacity() == 0);
                }
                for (u32 id = 0; id < words.size(); ++id) {
                    const u32 u = ps.unique_of[id];
                    counts[id] += part.counts[u];
                }
                for (auto hit : part.matches) {
                    const auto u = hit.unique_id;
                    REQUIRE(u < ps.U());
                    REQUIRE(hit.offset >= view.base_offset && hit.offset - view.base_offset < owned);
                    for (u32 k = ps.ids_start[u]; k < ps.ids_start[u + 1]; ++k)
                        actual.emplace_back(hit.offset, ps.ids[k]);
                }
            }
            REQUIRE(counts == expected.counts);
            if (mode == OutputMode::Full) {
                // Chỉ thứ tự nội bộ của lõi không được quy định. CSV trong e2e không sắp lại.
                std::sort(actual.begin(), actual.end());
                REQUIRE(actual == expected.rows);
            }
            REQUIRE(mem.live() == unchanging);
        }
    }
    REQUIRE(mem.live() == 0);
}
void invalid(Algo a) {
    BudgetResource m;
    auto ps = test::patterns_of(m, {"AAA"});
    auto s = make_searcher(a, m);
    ChunkResult out(m, 1, OutputMode::Counts);
    require_error<InternalError>([&] { s->search({}, out); });
    {
        auto fail = make_searcher(a, m);
        BudgetResource::Hold block(m, m.limit() - m.live());
        require_error<BudgetExceeded>([&] { fail->prepare(ps); });
    }
    s->prepare(ps);
    require_error<InternalError>([&] { s->prepare(ps); });
    require_error<InternalError>([&] { s->search({nullptr, 1, 1, 0}, out); });
    BudgetResource other;
    auto bad = make_searcher(a, other);
    require_error<InternalError>([&] { bad->prepare(ps); });
}
void suite(Algo a) {
    invalid(a);
    constexpr u64 big = (1ULL << 32) + 107;
    compare(a, {"A", "ab", "a"}, "AbAB", 3, true, big);
    compare(a, {"A", "aa", "aAa"}, "AAAAA", 4, true, big);
    compare(a, {"obbpdlx", "vphqxff"}, "vvphQxfF", 8, true, big);
    compare(a, {"he", "she", "hers", "ers", "s"}, "ushershershe", 5, false, big);
    compare(a, {u8"đ", u8"Đ", "a", u8"é", u8"é", "a"}, u8"ĐđAéé", 4, true, big);
    compare(a, {std::string("\0", 1), "AB", std::string("a\0", 2), std::string("\0b", 2)},
            std::string("\xff"
                        "A\0b\0AB\0",
                        8),
            3, true, big);
    compare(a, {std::string(4096, 'a'), std::string(4095, 'a'), "a"}, std::string(4098, 'a'), 4097,
            false, big);
    compare(a, {"abc"}, "abc", 4, false, UINT64_MAX - 2);
    std::size_t calls = 0;
    for (u32 m = 1; m <= 3; ++m) {
        std::vector<std::string> words;
        for (u32 k = 1; k <= m; ++k)
            for (u32 mask = 0; mask < (1u << k); ++mask)
                words.push_back(bits(k, mask));
        words.emplace_back("a");
        for (u32 n = 0; n <= 8; ++n) {
            for (u32 mask = 0; mask < (1u << n); ++mask) {
                for (u32 c : {m + 1, m + 2}) {
                    compare(a, words, bits(n, mask), c, false, big);
                    calls += 3;
                }
            }
        }
    }
    REQUIRE(calls == 9198);
    std::cout << name(a) << ": 9198 exhaustive comparisons + edge cases OK\n";
}
} // namespace
int main(int argc, char** argv) {
    try {
        if (argc == 2)
            for (Algo a : {Algo::Kmp, Algo::RabinKarp, Algo::AhoCorasick}) {
                if (name(a) == argv[1]) {
                    suite(a);
                    return 0;
                }
            }
        return 1;
    } catch (const std::exception& e) {
        std::cerr << e.what() << '\n';
        return 1;
    }
}
