// Chỉ thử hợp đồng dữ liệu. Bộ quét vét cạn không phải ba thuật toán của sản phẩm.
#include "psearch/psearch_data.hpp"
#include <omp.h>
#include <cstring>
#include <iostream>
#include <numeric>
#include <tuple>

using namespace psearch;
#define CHECK(x)                                                                                        \
    do {                                                                                                \
        if (!(x)) throw std::logic_error(#x);                                                           \
    } while (false)
using Row = std::pair<u64, u32>; // khóa sắp xếp (offset, pattern_id), KHÔNG phải thứ tự cột CSV
struct Case {
    std::string text;
    std::vector<std::string> patterns;
    u64 C, B;
    bool ignore = false;
    u64 bias = 0; // mô phỏng vị trí đầu cửa sổ trong tệp lớn
};

// Đối chứng độc lập: so trên từng ID gốc, không gộp trùng, không phân khối.
static std::vector<Row> oracle(const Case& c) {
    auto folded = [&c](std::string x) {
        if (c.ignore)
            for (auto& ch : x)
                if ('A' <= ch && ch <= 'Z') ch = char(ch + 32);
        return x;
    };
    auto t = folded(c.text);
    std::vector<Row> out;
    for (std::size_t i = 0; i < t.size(); ++i) {
        for (u32 id = 0; id < c.patterns.size(); ++id) {
            const auto& word = c.patterns[id];
            if (t.compare(i, word.size(), folded(word)) == 0) out.emplace_back(i + c.bias, id);
        }
    }
    return out;
}

static void scan_small(const PatternSet& ps, const ChunkView& v, ChunkResult& dest) {
    // Cố ý quét toàn bộ vùng nhìn thấy theo UID, kể cả phần đọc lấn.
    for (u32 u = 0; u < ps.U(); ++u) {
        const u32 len = ps.len[u];
        if (len > v.scan_len) continue;
        for (u64 j = 0; j <= v.scan_len - len; ++j) {
            u32 k = 0;
            while (k < len && ps.norm[v.data[j + k]] == static_cast<u8>(ps.unique[u][k]))
                ++k;
            if (k == len && v.owns(j, len)) dest.emit(u, checked_add(v.base_offset, j));
        }
    }
}

static void check_case(const Case& c, int flags, bool parallel) {
    BudgetResource mem(4 * mib);
    const auto expected = oracle(c);
    std::vector<Row> actual; // thay bộ ghi tệp bằng danh sách nhỏ, chỉ có trong test
    {
        BudgetResource::Hold inline_objects(mem, sizeof(Config) + sizeof(PatternSet) +
                                                     sizeof(ReaderState) + sizeof(SessionReport));
        Config cfg(mem);
        cfg.output = resolve_output((flags & 1) != 0, (flags & 2) != 0);
        cfg.chunk_size = c.C;
        cfg.batch_chunks = c.B;
        cfg.ignore_case = c.ignore;
        cfg.mode = parallel ? Mode::Omp : Mode::Seq;
        CHECK(cfg.count_only() == (flags != 0));
        CHECK(cfg.csv_timing() == (flags >= 2));
        for (const auto& s : c.patterns)
            cfg.cli_patterns.emplace_back(s.data(), s.size());
        const auto ps = index_patterns(mem, std::move(cfg.cli_patterns), cfg.ignore_case);
        CHECK(ps.ids.size() == c.patterns.size() && ps.ids_start.front() == 0 &&
              ps.ids_start.back() == ps.ids.size());
        for (u32 u = 0; u < ps.U(); ++u) {
            for (auto k = ps.ids_start[u]; k < ps.ids_start[u + 1]; ++k) {
                CHECK(ps.unique_of[ps.ids[k]] == u);
                if (k > ps.ids_start[u]) CHECK(ps.ids[k - 1] < ps.ids[k]);
            }
        }
        SessionReport report(mem, initial_plan(c.text.size(), cfg, ps), ps.U(), cfg.output);
        CHECK(!cfg.count_only() || report.head.capacity() == 0);
        ReaderState reader(mem);
        const auto O = report.plan.overlap;
        const auto N = report.plan.file_size;
        if (N) reader.buffer.resize(checked_add(checked_mul(c.B, c.C), O));
        Vec<u32> scratch(&mem);
        if (!cfg.count_only()) scratch.reserve(ps.original.size());
        u64 cursor = 0;
        while (reader.base < N) {
            const auto s = reader.base;
            const u64 owned = std::min(c.B * c.C, N - s);
            const u64 window = owned + std::min(O, N - s - owned);
            const u64 read_new = window - reader.keep;
            CHECK(cursor == s + reader.keep);
            if (read_new)
                std::memcpy(reader.buffer.data() + reader.keep, c.text.data() + cursor, read_new);
            cursor += read_new;
            Batch batch(mem);
            batch.first_chunk = s / c.C;
            for (u64 left = 0; left < owned; left += c.C) {
                const u64 L = std::min(c.C, owned - left);
                batch.views.push_back(
                    {reader.buffer.data() + left, L, std::min(L + O, window - left), s + left + c.bias});
            }
            BatchWork work(mem, batch.views.size(), ps.U(), cfg.output);
            const auto execute = [&](std::size_t i) {
                try {
                    scan_small(ps, batch.views[i], work.results[i]);
                } catch (...) {
                    work.errors[i] = std::current_exception();
                }
            };
            if (parallel) {
                const auto n = loop_bound(batch.chunk_count());
#pragma omp parallel num_threads(4)
                {
#pragma omp single
                    report.threads_actual = omp_get_num_threads();
#pragma omp for schedule(runtime)
                    for (i64 i = 0; i < n; ++i)
                        execute(static_cast<std::size_t>(i));
                }
            } else {
                for (std::size_t i = 0; i < batch.views.size(); ++i)
                    execute(i);
            }
            for (const auto& error : work.errors)
                if (error) std::rethrow_exception(error);
            for (auto& chunk : work.results) {
                for (u32 u = 0; u < ps.U(); ++u)
                    report.counts[u] += chunk.counts[u];
                if (cfg.count_only()) {
                    CHECK(chunk.matches.capacity() == 0);
                    continue;
                }
                CHECK(chunk.matches.size() ==
                      std::accumulate(chunk.counts.begin(), chunk.counts.end(), u64{0}));
                auto& hits = chunk.matches;
                std::sort(hits.begin(), hits.end());
                for (std::size_t j = 0; j < hits.size();) {
                    const auto off = hits[j].offset;
                    scratch.clear();
                    do {
                        const u32 u = hits[j++].unique_id;
                        report.head[u].append_sorted(off);
                        for (u32 k = ps.ids_start[u]; k < ps.ids_start[u + 1]; ++k)
                            scratch.push_back(ps.ids[k]);
                    } while (j < hits.size() && hits[j].offset == off);
                    std::sort(scratch.begin(), scratch.end());
                    for (const auto id : scratch)
                        actual.emplace_back(off, id);
                }
            }
            reader.keep = window - owned;
            if (reader.keep)
                std::memmove(reader.buffer.data(), reader.buffer.data() + owned, reader.keep);
            reader.base += owned;
        }
        CHECK(cursor == N && report.matches_for_original_ids(ps) == expected.size());
        if (!cfg.count_only())
            CHECK(actual == expected);
        else
            CHECK(actual.empty() && report.head.empty());
        for (u32 id = 0; id < ps.original.size(); ++id) {
            u64 count = 0;
            const auto u = ps.unique_of[id];
            for (const auto& row : expected)
                if (row.second == id) {
                    if (!cfg.count_only() && count < 20) CHECK(report.head[u].off[count] == row.first);
                    ++count;
                }
            CHECK(count == report.counts[u]);
            if (!cfg.count_only()) CHECK(report.head[u].n == std::min<u64>(20, count));
        }
    }
    CHECK(mem.live() == 0 && mem.peak() <= mem.limit());
}

static void check_types() {
    CHECK(alignof(ChunkResult) >= 64);
    CHECK(norm_table(true)[0xff] == 0xff && norm_table(false)['A'] == 'A');
    CHECK(FileChangedError("changed").exit_code == 2 && ResourceError("limit").exit_code == 3);
    unsigned errors = 0;
    try {
        (void)checked_mul(UINT64_MAX, 2);
    } catch (const UsageError&) {
        ++errors;
    }
    try {
        (void)checked_add(UINT64_MAX, 1);
    } catch (const UsageError&) {
        ++errors;
    }
    try {
        (void)loop_bound(UINT64_MAX);
    } catch (const UsageError&) {
        ++errors;
    }
    CHECK(errors == 3);
    BudgetResource mem;
    {
        BudgetResource::Hold fixed(mem, sizeof(PatternSet) + sizeof(KmpIndex) + sizeof(RkIndex) +
                                            sizeof(AcIndex));
        Vec<Text> words(&mem);
        words.emplace_back(max_length, 'a');
        words.emplace_back(max_length, 'A');
        const auto ps = index_patterns(mem, std::move(words), true);
        CHECK(ps.U() == 1 && ps.max_len == max_length && ps.ids_start[1] == 2);
        CHECK(ps.original[0].get_allocator().resource() == &mem &&
              ps.unique[0].get_allocator().resource() == &mem);
        KmpIndex kmp(mem);
        kmp.start = {0, max_length};
        for (u32 q = 0; q < max_length; ++q)
            kmp.lps_pool.push_back(static_cast<u16>(q));
        CHECK(kmp.lps_pool.back() == 4095);
        RkIndex rk(mem);
        rk.groups.emplace_back(mem, 1, 1);
        rk.groups.emplace_back(mem, 7, 3);
        CHECK(rk.groups[0].mask == 0 && rk.groups[0].pow_high == 1);
        CHECK(rk.groups[1].mask == 3 && rk.groups[1].bucket_start.size() == 5);
        auto hash = [](std::string_view s) {
            u64 h = 0;
            for (char ch : s)
                h = (h * rk_base + static_cast<u8>(ch)) % rk_mod;
            return h;
        };
        CHECK(hash("vphqxff") == hash("obbpdlx") && hash("obbpdlx") == 18'988'699);
        AcIndex ac(mem);
        ac.allocate_nodes(3);
        ac.edge_start = {0, 1, 2, 2};
        ac.edge_to = {1, 2};
        ac.edge_byte = {'a', 'a'};
        ac.root_next['a'] = 1;
        ac.terminal[1] = 0;
        ac.terminal[2] = 1;
        ac.fail[2] = ac.out_link[2] = 1;
        CHECK(ac.terminal[0] == no_uid && ac.terminal[ac.out_link[2]] == 0 && ac.terminal[2] == 1);
        CHECK(ac.edge_start.back() == ac.edge_to.size());
    }
    CHECK(mem.live() == 0);
    BudgetResource small(1024);
    {
        Vec<u8> bytes(&small);
        bytes.resize(600);
        const auto live = small.live();
        bool stopped = false;
        try {
            bytes.reserve(800);
        } catch (const BudgetExceeded&) {
            stopped = true;
        }
        CHECK(stopped && small.live() == live && bytes.size() == 600);
        bytes.clear();
        CHECK(small.live() == live);
    }
    CHECK(small.live() == 0);
}

static int check_concurrent_budget() {
    BudgetResource mem(2048);
    int attempts = 0, accepted = 0, unexpected = 0;
#pragma omp parallel num_threads(4) reduction(+ : attempts, accepted, unexpected)
    {
        ++attempts;
        void* p = nullptr;
        try {
            p = mem.allocate(1024);
            ++accepted;
        } catch (const BudgetExceeded&) {
        } catch (...) {
            ++unexpected;
        }
#pragma omp barrier
        if (p) mem.deallocate(p, 1024);
    }
    CHECK(!unexpected && accepted == std::min(2, attempts));
    CHECK(mem.live() == 0 && mem.peak() == u64(accepted) * 1024 && mem.peak() <= mem.limit());
    std::cout << "PMR: threads=" << attempts << ", accepted=" << accepted << ", peak=" << mem.peak()
              << "/2048 B\n";
    return attempts;
}

int main() {
    try {
        omp_set_dynamic(0);
        check_types();
        check_concurrent_budget();
        const std::vector<Case> cases = {
            {"ab", {"a", "ab", "a"}, 4, 1},
            {"Ab", {"A", "ab", "a"}, 4, 1, true},
            {"xxabc", {"abc", "c"}, 4, 1},
            {std::string(25, 'a'), {"a", "z", "aa"}, 4, 2},
            {std::string("A\0a\r\nA", 6), {"a", std::string("\0a", 2), "\r\n"}, 4, 2, true},
            {"", {"XY"}, 3, 2},
            {"ushers", {"he", "she", "hers"}, 5, 1},
            {"abababa", {"aba", "a"}, 4, 4, false, (u64{1} << 32) + 107},
            {u8"ĐđA", {u8"đ", u8"Đ", "a"}, 3, 1, true},
            {"AAAAA", {"AAA", "AAAAAA"}, 7, 5},
            {"abcd", {"q", "p"}, 2, 2},
            {"ababababababababababababababababababab", {"ab", "b", "a", "ab"}, 3, 8}};
        std::size_t passed = 0;
        for (const auto& c : cases)
            for (int flags = 0; flags < 4; ++flags) {
                check_case(c, flags, false);
                ++passed;
                for (auto sched : {omp_sched_static, omp_sched_dynamic, omp_sched_guided}) {
                    omp_set_schedule(sched, 1);
                    check_case(c, flags, true);
                    ++passed;
                }
            }
        std::cout << "Data checks: " << passed << '/' << cases.size() * 4 * 4 << " OK\n";
        std::cout << "sizeof (bytes): Match=" << sizeof(Match) << ", RkSlot=" << sizeof(RkSlot)
                  << ", ChunkView=" << sizeof(ChunkView) << ", Head=" << sizeof(Head)
                  << ", ChunkResult=" << sizeof(ChunkResult)
                  << ", alignof(ChunkResult)=" << alignof(ChunkResult)
                  << ", PhaseTimes=" << sizeof(PhaseTimes)
                  << ", exception_ptr=" << sizeof(std::exception_ptr)
                  << ", Vec<u64>=" << sizeof(Vec<u64>) << ", Text=" << sizeof(Text) << '\n';
        return 0;
    } catch (const std::exception& e) {
        std::cerr << "FAIL: " << e.what() << '\n';
        return 1;
    }
}