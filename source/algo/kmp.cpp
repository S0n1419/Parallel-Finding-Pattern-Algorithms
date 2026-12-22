#include "psearch/algo/kmp.hpp"
#include "contract.hpp"

namespace psearch {
void KmpSearcher::prepare(const PatternSet& ps) {
    detail::check_patterns(ps, ps_, index_.start.get_allocator().resource());
    auto& start = index_.start;
    auto& pool = index_.lps_pool;
    start.assign(ps.U() + 1, 0);
    // Mốc theo PHẦN TỬ. Tổng <= 10 000 * 4 096, biểu diễn được bằng u32.
    for (u32 u = 0; u < ps.U(); ++u)
        start[u + 1] = start[u] + ps.len[u];
    pool.assign(start.back(), 0);
    for (u32 u = 0; u < ps.U(); ++u) {
        const auto& word = ps.unique[u];
        auto* lps = pool.data() + start[u];
        u32 q = 0;
        for (u32 t = 1; t < ps.len[u]; ++t) {
            while (q && word[q] != word[t])
                q = lps[q - 1];
            if (word[q] == word[t]) ++q;
            lps[t] = static_cast<u16>(q); // <= 4095
        }
    }
    ps_ = &ps;
}

void KmpSearcher::search(const ChunkView& v, ChunkResult& out) const {
    detail::check_view(ps_, v, out);
    const auto& ps = *ps_;
    for (u32 u = 0; u < ps.U(); ++u) {
        const u32 m = ps.len[u];
        if (m > v.scan_len) continue;
        const auto& word = ps.unique[u];
        const auto* lps = index_.lps_pool.data() + index_.start[u];
        u32 q = 0;
        for (u64 t = 0; t < v.scan_len; ++t) {
            const u8 x = ps.norm[v.data[t]];
            while (q && static_cast<u8>(word[q]) != x)
                q = lps[q - 1];
            if (static_cast<u8>(word[q]) == x) ++q;
            if (q == m) {
                const u64 j = (t + 1) - m;
                if (v.owns(j, m)) out.emit(u, checked_add(v.base_offset, j));
                q = lps[m - 1]; // giữ các lần chồng lấn, ví dụ AAA trong AAAAA
            }
        }
    }
}
} // namespace psearch