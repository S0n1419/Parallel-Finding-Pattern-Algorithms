#include "psearch/algo/rabin_karp.hpp"
#include "contract.hpp"
#include <numeric>

namespace psearch {
namespace {
u32 hash_pattern(std::string_view word) {
    u64 h = 0;
    for (char c : word)
        h = (h * rk_base + static_cast<u8>(c)) % rk_mod;
    return static_cast<u32>(h);
}
} // namespace

void RabinKarpSearcher::prepare(const PatternSet& ps) {
    detail::check_patterns(ps, ps_, &mem_);
    // Đếm theo độ dài rồi phân phối UID. Không sắp lại ps.unique.
    BudgetResource::Hold arrays(mem_, 2 * sizeof(Vec<u32>));
    Vec<u32> start(ps.max_len + 2, 0, &mem_);
    for (u32 m : ps.len)
        ++start[m + 1];
    std::partial_sum(start.begin(), start.end(), start.begin());
    Vec<u32> order(ps.U(), 0, &mem_);
    {
        BudgetResource::Hold next_space(mem_, sizeof(Vec<u32>));
        Vec<u32> next(start, &mem_);
        for (u32 u = 0; u < ps.U(); ++u)
            order[next[ps.len[u]]++] = u;
    }
    u32 n_groups = 0;
    for (u32 m = 1; m <= ps.max_len; ++m)
        if (start[m] != start[m + 1]) ++n_groups;
    index_.groups.reserve(n_groups);
    for (u32 m = 1; m <= ps.max_len; ++m) {
        const u32 lo = start[m], hi = start[m + 1];
        if (hi == lo) continue;
        auto& g = index_.groups.emplace_back(mem_, m, hi - lo);
        BudgetResource::Hold scatter(mem_, sizeof(Vec<RkSlot>) + sizeof(Vec<u32>));
        Vec<RkSlot> temp(&mem_);
        temp.reserve(hi - lo);
        for (u32 i = lo; i < hi; ++i) {
            const u32 u = order[i];
            const u32 hash = hash_pattern(ps.unique[u]);
            ++g.bucket_start[(hash & g.mask) + 1];
            temp.push_back({hash, u});
        }
        auto& pos = g.bucket_start;
        std::partial_sum(pos.begin(), pos.end(), pos.begin());
        Vec<u32> next(pos, &mem_);
        g.slots.resize(hi - lo);
        for (const auto slot : temp)
            g.slots[next[slot.hash & g.mask]++] = slot;
    }
    ps_ = &ps;
}

void RabinKarpSearcher::scan_group(const RkGroup& g, const ChunkView& v, ChunkResult& out) const {
    const auto& ps = *ps_;
    const u32 m = g.len;
    if (m > v.scan_len || v.owned_len == 0) return; // kiểm trước khi trừ không dấu
    const u64 n = std::min(v.owned_len, v.scan_len - m + 1);
    const auto byte = [&](u64 k) { return ps.norm[v.data[k]]; };
    u64 h = 0;
    for (u32 k = 0; k < m; ++k)
        h = (h * rk_base + byte(k)) % rk_mod;
    for (u64 j = 0; j < n; ++j) {
        const u64 bucket = h & g.mask;
        for (u32 i = g.bucket_start[bucket]; i < g.bucket_start[bucket + 1]; ++i) {
            const auto [hash, uid] = g.slots[i];
            if (hash != h) continue;
            const auto& word = ps.unique[uid];
            u32 k = 0;
            while (k < m && byte(j + k) == static_cast<u8>(word[k]))
                ++k;
            if (k == m && v.owns(j, m)) out.emit(uid, checked_add(v.base_offset, j));
        }
        // KT-15: va chạm hash không sinh kết quả nếu nội dung khác.
        if (j + 1 < n) {
            const u64 drop = (byte(j) * g.pow_high) % rk_mod;
            h = ((h + rk_mod - drop) * rk_base + byte(j + m)) % rk_mod;
        }
    }
}

void RabinKarpSearcher::search(const ChunkView& v, ChunkResult& out) const {
    detail::check_view(ps_, v, out);
    for (const auto& g : index_.groups)
        scan_group(g, v, out);
}
} // namespace psearch
