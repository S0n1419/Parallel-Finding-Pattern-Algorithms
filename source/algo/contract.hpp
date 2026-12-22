#pragma once
#include "psearch/psearch_data.hpp"

namespace psearch::detail {
inline void check_patterns(const PatternSet& ps, const PatternSet* previous,
                           const std::pmr::memory_resource* resource) {
    if (previous) throw InternalError("prepare must be called only once");
    if (ps.unique.get_allocator().resource() != resource) throw InternalError("mixed budgets");
    if (!ps.U() || ps.U() > max_patterns || ps.len.size() != ps.U())
        throw InternalError("invalid PatternSet");
    u32 longest = 0;
    for (u32 uid = 0; uid < ps.U(); ++uid) {
        if (!ps.len[uid] || ps.len[uid] > max_length || ps.len[uid] != ps.unique[uid].size())
            throw InternalError("invalid pattern length");
        longest = std::max(longest, ps.len[uid]);
    }
    if (longest != ps.max_len) throw InternalError("invalid max_len");
}
inline void check_view(const PatternSet* ps, const ChunkView& v, const ChunkResult& out) {
    if (!ps) throw InternalError("search called before prepare");
    if (v.owned_len > v.scan_len || (v.scan_len && !v.data) || out.counts.size() != ps->U())
        throw InternalError("invalid search arguments");
    if (out.counts.get_allocator().resource() != ps->unique.get_allocator().resource())
        throw InternalError("mixed budgets");
}
} // namespace psearch::detail