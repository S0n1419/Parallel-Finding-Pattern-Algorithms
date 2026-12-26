#pragma once

// Hợp đồng duy nhất dùng bởi cả hai bản dựng C++17. Không phụ thuộc OpenMP.
#include "psearch/budget.hpp"
#include <exception>
#include <filesystem>
#include <optional>
#include <unordered_map>

namespace psearch {

enum class Algo : u8 { Kmp, RabinKarp, AhoCorasick };
enum class Mode : u8 { Seq, Omp };
enum class Schedule : u8 { Static, Dynamic, Guided };
enum class Format : u8 { Table, Csv, Json };
enum class OutputMode : u8 { Full, Counts, Timing };
constexpr OutputMode resolve_output(bool count_only, bool csv_timing) noexcept {
    return csv_timing ? OutputMode::Timing : (count_only ? OutputMode::Counts : OutputMode::Full);
}
struct Config : Owner {
    Text input_path, pattern_file, out_dir;
    Vec<Text> cli_patterns;
    bool ignore_case = false;
    bool diagnostics = false; // chỉ ghi thống kê phụ lên stderr nếu được yêu cầu
    Algo algo = Algo::AhoCorasick;
    Mode mode = Mode::Omp;
    Schedule schedule = Schedule::Static;
    Format format = Format::Table;
    OutputMode output = OutputMode::Full;
    std::optional<int> threads, grain_size; // absent = mặc định, không phải CLI nhận 0
    u64 chunk_size = mib, batch_chunks = 64;
    const u64 max_memory;
    explicit Config(BudgetResource& m)
        : input_path(&m), pattern_file(&m), out_dir("./results", &m), cli_patterns(&m),
          max_memory(m.limit()) {}
    bool count_only() const noexcept { return output != OutputMode::Full; }
    bool csv_timing() const noexcept { return output == OutputMode::Timing; }
};
constexpr FoldTable norm_table(bool ignore) noexcept {
    FoldTable t{};
    for (std::size_t b = 0; b < t.size(); ++b)
        t[b] = static_cast<u8>(ignore && b >= 0x41 && b <= 0x5a ? b + 32 : b);
    return t;
}
struct PatternSet : Owner {
    Vec<Text> original, unique;
    Vec<u32> unique_of, ids_start, ids, len;
    u32 max_len = 0;
    FoldTable norm;
    PatternSet(BudgetResource& m, bool ignore)
        : original(&m), unique(&m), unique_of(&m), ids_start(&m), ids(&m), len(&m),
          norm(norm_table(ignore)) {}
    u32 U() const noexcept { return static_cast<u32>(unique.size()); }
};
// Đầu vào đã được module patterns kiểm tra UTF-8, xử lý BOM và cuối dòng.
// Hàm nhận quyền sở hữu danh sách đã ghép CLI trước, tệp sau.
inline PatternSet index_patterns(BudgetResource& m, Vec<Text>&& input, bool ignore) {
    if (input.get_allocator().resource() != &m) throw InternalError("mixed budgets");
    if (input.empty() || input.size() > max_patterns) throw UsageError("pattern count");
    PatternSet p(m, ignore);
    p.original = std::move(input);
    // Với uses_allocator, mỗi Text nhận cùng resource của vector.
    const auto P = static_cast<u32>(p.original.size());
    p.unique.reserve(P); // ổn định cả chuỗi ngắn SSO cho đến lúc hủy bảng băm
    p.unique_of.reserve(P);
    p.len.reserve(P);
    {
        BudgetResource::Hold temporaries(m, sizeof(Text) +
                                                sizeof(std::pmr::unordered_map<std::string_view, u32>));
        std::pmr::unordered_map<std::string_view, u32> by_bytes(&m);
        by_bytes.reserve(P);
        for (const Text& raw : p.original) {
            if (raw.empty() || raw.size() > max_length) throw UsageError("pattern length");
            Text key(raw.data(), raw.size(), &m);
            for (char& ch : key) {
                const auto b = static_cast<u8>(ch);
                if (p.norm[b] != b) ch = static_cast<char>(p.norm[b]);
            }
            const auto found = by_bytes.find({key.data(), key.size()});
            if (found != by_bytes.end()) {
                p.unique_of.push_back(found->second);
                continue;
            }
            const u32 uid = p.U();
            p.unique.push_back(std::move(key));
            const auto& s = p.unique.back();
            by_bytes.emplace(std::string_view(s.data(), s.size()), uid);
            p.unique_of.push_back(uid);
            p.len.push_back(static_cast<u32>(s.size()));
            p.max_len = std::max(p.max_len, p.len.back());
        }
    }
    p.ids_start.assign(p.U() + 1, 0);
    for (u32 u : p.unique_of)
        ++p.ids_start[u + 1];
    for (u32 u = 0; u < p.U(); ++u)
        p.ids_start[u + 1] += p.ids_start[u];
    BudgetResource::Hold cursor_space(m, sizeof(Vec<u32>));
    Vec<u32> cursor(p.ids_start.begin(), p.ids_start.end(), &m);
    p.ids.resize(P);
    for (u32 i = 0; i < P; ++i)
        p.ids[cursor[p.unique_of[i]]++] = i;
    return p;
}

// Chỉ khởi tạo chỉ mục của thuật toán được chọn. Sau prepare: chỉ đọc.
struct KmpIndex : Owner {
    Vec<u32> start; // U+1, offset theo PHẦN TỬ của lps_pool
    Vec<u16> lps_pool;
    explicit KmpIndex(BudgetResource& m) : start(&m), lps_pool(&m) {}
};
struct RkSlot {
    u32 hash, uid;
}; // hash sau mod q, mọi phép nhân dùng u64
struct RkGroup : Owner {
    u32 len, mask;
    u64 pow_high;
    Vec<u32> bucket_start;
    Vec<RkSlot> slots;
    RkGroup(BudgetResource& m, u32 length, u32 group_size)
        : len(length), mask(0), pow_high(1), bucket_start(&m), slots(&m) {
        if (!len || len > max_length || !group_size || group_size > max_patterns)
            throw InternalError("invalid hash group");
        u32 buckets = 1;
        while (buckets < group_size)
            buckets *= 2;
        mask = buckets - 1;
        bucket_start.resize(buckets + 1, 0);
        slots.reserve(group_size);
        for (u32 i = 1; i < len; ++i)
            pow_high = pow_high * rk_base % rk_mod;
    }
};
struct RkIndex : Owner {
    Vec<RkGroup> groups; // groups.emplace_back(m,len,count) với cùng m
    explicit RkIndex(BudgetResource& m) : groups(&m) {}
};
struct AcIndex : Owner {
    Vec<u32> fail, out_link, terminal, edge_start;
    Vec<u8> edge_byte;
    Vec<u32> edge_to;
    std::array<u32, 256> root_next{};
    explicit AcIndex(BudgetResource& m)
        : fail(&m), out_link(&m), terminal(&m), edge_start(&m), edge_byte(&m), edge_to(&m) {}
    void allocate_nodes(u32 nodes) {
        if (!nodes || nodes > u64{max_patterns} * max_length + 1) throw InternalError("trie size");
        fail.assign(nodes, 0);
        out_link.assign(nodes, 0);
        terminal.assign(nodes, no_uid);
        edge_start.assign(nodes + 1, 0);
        edge_byte.resize(nodes - 1);
        edge_to.resize(nodes - 1);
        root_next.fill(0);
    }
};
struct FileStamp {
    u64 size{};
    std::filesystem::file_time_type mtime{};
};
struct SessionPlan {
    u64 file_size{}, chunk_size{}, K{}, overlap{};
    u64 batch_requested{}, batch_effective{};
};
inline SessionPlan initial_plan(u64 n, const Config& cfg, const PatternSet& p) {
    const auto c = cfg.chunk_size, b = cfg.batch_chunks;
    if (!p.max_len || c <= p.max_len || c > 64 * mib || !b) throw UsageError("chunk or batch size");
    const u64 overlap = u64{p.max_len} - 1;
    (void)checked_add(checked_mul(b, c), overlap);
    return {n, c, n / c + (n % c != 0), overlap, b, b}; // B_eff ban đầu, chưa giảm theo ngân sách
}
struct ChunkView {
    const u8* data = nullptr; // mượn từ BatchReader cho đến lần nạp lại tiếp theo
    u64 owned_len{}, scan_len{}, base_offset{};
    bool owns(u64 j, u32 len) const noexcept {
        return len != 0 && j < owned_len && j < scan_len && len <= scan_len - j;
    }
};
struct ReaderState : Owner {
    FileStamp opened{};
    Vec<u8> buffer;
    u64 base{}, keep{}; // đầu lô và số byte chép từ lô trước
    explicit ReaderState(BudgetResource& m) : buffer(&m) {}
};
struct Batch : Owner {
    u64 first_chunk{};
    Vec<ChunkView> views;
    explicit Batch(BudgetResource& m) : views(&m) {}
    u64 chunk_count() const noexcept { return views.size(); }
};
struct Match {
    u64 offset;
    u32 unique_id;
    friend bool operator<(Match a, Match b) noexcept {
        return a.offset < b.offset || (a.offset == b.offset && a.unique_id < b.unique_id);
    }
};
struct alignas(64) ChunkResult : Owner {
    Vec<u64> counts;
    Vec<Match> matches;
    bool store_offsets;
    ChunkResult(BudgetResource& m, u32 U, OutputMode mode)
        : counts(U, 0, &m), matches(&m), store_offsets(mode == OutputMode::Full) {}
    void emit(u32 uid, u64 global_offset) {
        if (uid >= counts.size()) throw InternalError("bad unique id");
        if (counts[uid] == std::numeric_limits<u64>::max())
            throw InternalError("chunk counter overflow");
        if (store_offsets) matches.push_back({global_offset, uid});
        ++counts[uid]; // tối đa owned_len lần cho một uid
    }
};
struct BatchWork : Owner {
    Vec<ChunkResult> results;
    Vec<std::exception_ptr> errors;
    BatchWork(BudgetResource& m, std::size_t b, u32 U, OutputMode mode) : results(&m), errors(&m) {
        if (!U || U > max_patterns) throw InternalError("unique pattern count");
        results.reserve(b);
        errors.resize(b);
        for (std::size_t i = 0; i < b; ++i)
            results.emplace_back(m, U, mode);
    }
};
struct Head {
    std::array<u64, 20> off{};
    u8 n = 0;
    void append_sorted(u64 v) noexcept {
        if (n < off.size()) off[n++] = v;
    }
};
struct PhaseTimes {
    double init{}, io{}, compute{}, merge{}, output{}, total{};
};
struct SessionReport : Owner {
    SessionPlan plan;
    int threads_actual = 1;
    bool threads_stable = true;
    u64 discarded_batches = 0;
    Vec<u64> counts; // U số đếm nội bộ, không phải P
    Vec<Head> head;
    PhaseTimes times{};
    SessionReport(BudgetResource& m, SessionPlan p, u32 U, OutputMode mode)
        : plan(p), counts(U, 0, &m), head(&m) {
        if (mode == OutputMode::Full) head.resize(U);
    }
    u64 matches_for_original_ids(const PatternSet& p) const {
        if (counts.size() != p.U()) throw InternalError("count dimensions");
        u64 total = 0;
        for (u32 uid : p.unique_of) {
            const u64 c = counts.at(uid);
            if (c > std::numeric_limits<u64>::max() - total)
                throw InternalError("total match count overflow");
            total += c;
        }
        return total;
    }
};
class ISearcher {
public:
    virtual ~ISearcher() = default;
    virtual void prepare(const PatternSet&) = 0; // bảng norm nằm trong PatternSet
    virtual void search(const ChunkView&, ChunkResult&) const = 0;
};

}