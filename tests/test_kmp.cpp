#include "psearch/algo/kmp.hpp"
#include "check.hpp"
#include "oracle.hpp"

#include <algorithm>
#include <array>
#include <numeric>
#include <string_view>

using namespace psearch;
namespace {
struct Case {
    std::string text;
    std::vector<std::string> original;
    u64 chunk_size;
    bool ignore = false;
    u64 base = 0; // offset giả lập của đầu vùng RAM, không phải thử tệp lớn
};

// Chỉ để cô lập thuật toán: các view được dựng thẳng trên chuỗi có sẵn.
// Không gọi bộ đọc, engine, bộ gộp hay hàm hình học của chương trình.
void verify(const Case& c, OutputMode mode, const oracle::Answer& expected) {
    BudgetResource mem(4 * mib);
    {
        BudgetResource::Hold fixed(mem, sizeof(PatternSet) + sizeof(KmpSearcher) + sizeof(Vec<Text>) +
                                            sizeof(ChunkResult) + sizeof(ChunkView));
        Vec<Text> originals(&mem);
        u64 longest = 0;
        for (const auto& word : c.original) {
            originals.emplace_back(word.data(), word.size());
            longest = std::max(longest, static_cast<u64>(word.size()));
        }
        const auto ps = index_patterns(mem, std::move(originals), c.ignore);
        REQUIRE(ps.max_len == longest && c.chunk_size > longest);
        // Tệp rỗng trong phiên thật không tạo searcher. Test ở đây chỉ cho 0 view.
        KmpSearcher kmp(mem);
        ISearcher& alg = kmp;
        if (!c.text.empty()) alg.prepare(ps);
        std::vector<u64> totals(c.original.size()); // toàn bộ các vector std ở đây chỉ thuộc test
        std::vector<oracle::Row> actual;
        const auto* bytes = reinterpret_cast<const u8*>(c.text.data());
        const u64 n = c.text.size();
        for (u64 pos = 0; pos < n; pos += c.chunk_size) {
            const auto owned = std::min(c.chunk_size, n - pos);
            const auto scan = std::min(c.chunk_size + longest - 1, n - pos);
            const auto begin = c.base + pos;
            const ChunkView view{bytes + pos, owned, scan, begin};
            ChunkResult part(mem, ps.U(), mode);
            alg.search(view, part);
            REQUIRE(part.counts.size() == ps.U());
            std::vector<u64> per_id(c.original.size());
            for (const auto& row : expected.rows)
                if (row.first >= begin && row.first - begin < owned) ++per_id[row.second];
            for (std::size_t id = 0; id < c.original.size(); ++id) {
                const auto u = ps.unique_of[id];
                REQUIRE(part.counts[u] == per_id[id]);
                totals[id] += part.counts[u];
            }
            if (mode != OutputMode::Full) {
                REQUIRE(part.matches.capacity() == 0);
                continue;
            }
            REQUIRE(std::accumulate(part.counts.begin(), part.counts.end(), u64{0}) ==
                    part.matches.size());
            for (const Match& hit : part.matches) {
                REQUIRE(hit.unique_id < ps.U());
                REQUIRE(hit.offset >= begin && hit.offset - begin < owned);
                REQUIRE(ps.len[hit.unique_id] <= scan - (hit.offset - begin));
                // Mở rộng theo ID gốc bằng vòng lặp đơn giản, không dùng code gộp CSV.
                for (u32 id = 0; id < ps.unique_of.size(); ++id)
                    if (ps.unique_of[id] == hit.unique_id) actual.emplace_back(hit.offset, id);
            }
        }
        REQUIRE(totals == expected.counts);
        if (mode == OutputMode::Full) {
            // Kết quả THÔ của KMP chưa có nghĩa vụ sắp xếp theo offset.
            // Khi kiểm matches.csv trong test đầu cuối, tuyệt đối không sắp lại tệp thực tế.
            std::sort(actual.begin(), actual.end());
            REQUIRE(actual == expected.rows);
        }
    }
    REQUIRE(mem.live() == 0 && mem.peak() <= mem.limit());
}

void verify_all(const Case& c, std::size_t& count) {
    const auto expected = oracle::brute_force(c.text, c.original, c.ignore, c.base);
    for (auto mode : {OutputMode::Full, OutputMode::Counts, OutputMode::Timing}) {
        try {
            verify(c, mode, expected);
        } catch (const std::exception& ex) {
            std::cerr << "case=" << count / 3 << " bytes=" << c.text.size() << " C=" << c.chunk_size
                      << " ignore=" << c.ignore << " output=" << static_cast<int>(mode) << '\n';
            throw;
        }
        ++count;
    }
}

void examples() {
    const std::vector<Case> cases = {{"AAAAA", {"AAA"}, 8},
                                     {"abababa", {"aba"}, 4},
                                     {"ushers", {"he", "she", "hers"}, 5},
                                     {"xxabcdxx", {"abc"}, 4},
                                     {"xxabc", {"abc", "c"}, 4},
                                     {"AbC", {"abc"}, 4},
                                     {"AbC", {"abc"}, 4, true},
                                     {"AbAB", {"A", "ab", "a"}, 3, true},
                                     {"ab", {"a", "ab", "a"}, 3},
                                     {std::string("A\0a\r\nA", 6), {"a", "\r\n", "\nA"}, 3, true},
                                     {u8"ĐđA", {u8"đ", u8"Đ", "a"}, 3, true},
                                     {"ab", {"abc"}, 4},
                                     {"", {"x", "a"}, 2},
                                     {"xxabc", {"abc"}, 4, false, (u64{1} << 32) + 105},
                                     {"ababcababd", {"ababd", "aba", "bab", "z"}, 6},
                                     {std::string(4097, 'a'), {std::string(4096, 'a')}, 4097}};
    std::size_t count = 0;
    for (const auto& c : cases)
        verify_all(c, count);
    std::cout << "OK: " << cases.size() << " examples x 3 output modes = " << count << " checks\n";
}

std::string bits(u32 length, u32 mask) {
    std::string word(length, 'a');
    for (u32 i = 0; i < length; ++i)
        if ((mask >> i) & 1u) word[i] = 'b';
    return word;
}

void exhaustive() {
    std::size_t count = 0;
    for (u32 m = 1; m <= 3; ++m) {
        std::vector<std::string> words;
        for (u32 len = 1; len <= m; ++len)
            for (u32 j = 0; j < (1u << len); ++j)
                words.push_back(bits(len, j));
        words.emplace_back("a"); // ID trùng, không nằm cạnh ID ban đầu
        for (u32 n = 0; n <= 7; ++n)
            for (u32 v = 0; v < (1u << n); ++v)
                for (u32 C : {m + 1, m + 2})
                    verify_all({bits(n, v), words, C}, count);
    }
    REQUIRE(count == 255u * 3u * 2u * 3u);
    std::cout << "OK: 255 texts x 3 pattern sets x 2 chunk sizes x 3 output modes = " << count
              << " checks\n";
}

void budget() {
    BudgetResource mem(mib);
    {
        BudgetResource::Hold fixed(mem, sizeof(PatternSet) + sizeof(Vec<Text>) + sizeof(KmpSearcher) +
                                            sizeof(ChunkResult) + sizeof(ChunkView));
        Vec<Text> raw(&mem);
        raw.emplace_back("aa");
        const auto ps = index_patterns(mem, std::move(raw), false);
        {
            KmpSearcher no_space(mem);
            BudgetResource::Hold block(mem, mem.limit() - mem.live());
            require_error<BudgetExceeded>([&] { no_space.prepare(ps); });
        }
        KmpSearcher kmp(mem);
        kmp.prepare(ps);
        const std::array<u8, 4> data{{'a', 'a', 'a', 'a'}};
        const ChunkView v{data.data(), 4, 4, 0};
        // Khóa phần ngân sách còn lại SAU KHI cấp bộ đếm. KMP chỉ đếm không cần heap mới.
        for (auto mode : {OutputMode::Counts, OutputMode::Timing}) {
            ChunkResult r(mem, ps.U(), mode);
            BudgetResource::Hold block(mem, mem.limit() - mem.live());
            kmp.search(v, r);
            REQUIRE(r.counts[0] == 3 && r.matches.capacity() == 0);
        }
        {
            ChunkResult r(mem, ps.U(), OutputMode::Full);
            BudgetResource::Hold block(mem, mem.limit() - mem.live());
            require_error<BudgetExceeded>([&] { kmp.search(v, r); });
        }
        // Sau khi hủy lần thử không đủ chỗ, cùng chỉ mục vẫn dùng được.
        ChunkResult fresh(mem, ps.U(), OutputMode::Full);
        kmp.search(v, fresh);
        REQUIRE(fresh.counts[0] == 3 && fresh.matches.size() == 3);
    }
    REQUIRE(mem.live() == 0 && mem.peak() <= mem.limit());
    std::cout << "OK: PMR index, count modes, Full allocation failure, fresh result\n";
}
} // namespace

int main(int argc, char** argv) {
    try {
        if (argc != 2) throw std::logic_error("expected: examples | exhaustive | budget");
        const std::string_view suite(argv[1]);
        if (suite == "examples")
            examples();
        else if (suite == "exhaustive")
            exhaustive();
        else if (suite == "budget")
            budget();
        else
            throw std::logic_error("unknown suite");
        return 0;
    } catch (const std::exception& ex) {
        std::cerr << ex.what() << '\n';
        return 1;
    }
}