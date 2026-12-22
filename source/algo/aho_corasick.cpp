#include "psearch/algo/aho_corasick.hpp"
#include "contract.hpp"
#include <numeric>

namespace psearch {
namespace {
struct Range {
    u32 lo, hi;
};
struct Task {
    u32 lo, hi, depth;
};

// MSD radix, khóa 0 = hết mẫu, 1..256 = 1 + byte. Không đệ quy sâu 4096 mức.
// Tại mọi thời điểm các đoạn chờ xử lý không giao nhau.
void radix_order(const PatternSet& ps, Vec<u32>& order, BudgetResource& mem) {
    std::iota(order.begin(), order.end(), 0u);
    if (order.size() < 2) return;
    BudgetResource::Hold radix_space(mem, 2 * sizeof(Vec<u32>) + sizeof(Vec<Task>));
    Vec<u32> aux(order.size(), 0, &mem);
    Vec<Task> tasks(&mem);
    Vec<u32> cursor(257, 0, &mem);
    tasks.push_back({0, ps.U(), 0});
    while (!tasks.empty()) {
        const auto task = tasks.back();
        const u32 lo = task.lo;
        const u32 hi = task.hi;
        u32 depth = task.depth;
        tasks.pop_back();
        const auto digit = [&](u32 uid) -> u32 {
            return ps.len[uid] == depth ? 0u : 1u + static_cast<u8>(ps.unique[uid][depth]);
        };
        // Nén chuỗi tiền tố chung trước khi chia nhánh.
        for (;;) {
            const u32 first = digit(order[lo]);
            u32 k = lo + 1;
            while (k < hi && digit(order[k]) == first)
                ++k;
            if (k != hi) break;
            if (!first) throw InternalError("duplicate unique pattern in AC");
            ++depth;
        }
        std::fill(cursor.begin(), cursor.end(), 0);
        for (u32 i = lo; i < hi; ++i)
            ++cursor[digit(order[i])];
        u32 pos = lo;
        for (u32 key = 0; key < cursor.size(); ++key) {
            const u32 count = cursor[key];
            if (key && count > 1) tasks.push_back({pos, pos + count, depth + 1});
            cursor[key] = pos;
            pos += count;
        }
        for (u32 i = lo; i < hi; ++i)
            aux[cursor[digit(order[i])]++] = order[i];
        std::copy(aux.begin() + lo, aux.begin() + hi, order.begin() + lo);
    }
}

u32 node_count(const PatternSet& ps, const Vec<u32>& order) {
    // Với thứ tự từ điển, tiền tố đã tạo dài nhất là LCP với từ liền trước.
    u32 nodes = 1;
    std::string_view previous;
    for (u32 u : order) {
        const std::string_view word = ps.unique[u];
        u32 lcp = 0;
        while (lcp < word.size() && lcp < previous.size() && word[lcp] == previous[lcp])
            ++lcp;
        nodes += ps.len[u] - lcp;
        previous = word;
    }
    return nodes;
}
} // namespace

void AhoCorasickSearcher::build_trie(const PatternSet& ps, const Vec<u32>& order) {
    auto& a = index_;
    const u32 nodes = node_count(ps, order);
    a.allocate_nodes(nodes);
    // Chỉ giữ hai tầng, không có cây con trỏ hay hàng đợi V nút song song với CSR.
    BudgetResource::Hold levels(mem_, 2 * sizeof(Vec<Range>));
    Vec<Range> level(&mem_), next(&mem_);
    level.push_back({0, ps.U()});
    u32 v = 0, edge = 0, depth = 0;
    while (!level.empty()) {
        next.clear();
        for (auto [lo, hi] : level) {
            if (v >= nodes) throw InternalError("AC: inconsistent node count");
            a.edge_start[v] = edge;
            if (ps.len[order[lo]] == depth) a.terminal[v] = order[lo++];
            while (lo < hi) {
                const u8 x = static_cast<u8>(ps.unique[order[lo]][depth]);
                u32 end = lo + 1;
                while (end < hi && static_cast<u8>(ps.unique[order[end]][depth]) == x)
                    ++end;
                if (edge >= nodes - 1) throw InternalError("AC: inconsistent edge count");
                a.edge_byte[edge] = x;
                a.edge_to[edge] = edge + 1;
                if (v == 0) a.root_next[x] = edge + 1;
                next.push_back({lo, end});
                lo = end;
                ++edge;
            }
            ++v;
        }
        level.swap(next);
        ++depth;
    }
    if (v != nodes || edge + 1 != nodes) throw InternalError("AC: invalid trie dimensions");
    a.edge_start[nodes] = edge;
}

u32 AhoCorasickSearcher::step(u32 state, u8 x) const noexcept {
    const auto& a = index_;
    while (state) {
        const auto first = a.edge_byte.begin() + a.edge_start[state];
        const auto last = a.edge_byte.begin() + a.edge_start[state + 1];
        const auto it = std::lower_bound(first, last, x);
        if (it != last && *it == x) return a.edge_to[static_cast<std::size_t>(it - a.edge_byte.begin())];
        state = a.fail[state];
    }
    return a.root_next[x];
}

void AhoCorasickSearcher::build_failure_links() {
    auto& a = index_;
    // Số thứ tự BFS: liên kết của tầng nông hơn đã sẵn sàng. Con gốc giữ fail=0.
    for (u32 v = 1; v < a.fail.size(); ++v) {
        for (u32 edge = a.edge_start[v]; edge < a.edge_start[v + 1]; ++edge) {
            const u32 child = a.edge_to[edge];
            const u32 fallback = step(a.fail[v], a.edge_byte[edge]);
            a.fail[child] = fallback;
            a.out_link[child] = a.terminal[fallback] != no_uid ? fallback : a.out_link[fallback];
        }
    }
}

void AhoCorasickSearcher::prepare(const PatternSet& ps) {
    detail::check_patterns(ps, ps_, &mem_);
    {
        BudgetResource::Hold order_space(mem_, sizeof(Vec<u32>));
        Vec<u32> order(ps.U(), 0, &mem_);
        radix_order(ps, order, mem_);
        build_trie(ps, order);
    }
    build_failure_links();
    ps_ = &ps;
}

void AhoCorasickSearcher::search(const ChunkView& v, ChunkResult& out) const {
    detail::check_view(ps_, v, out);
    const auto& ps = *ps_;
    u32 state = 0;
    for (u64 t = 0; t < v.scan_len; ++t) {
        const u8 x = ps.norm[v.data[t]];
        state = state ? step(state, x) : index_.root_next[x];
        // Duyệt hậu tố bằng biến riêng: sau 'she' vẫn phải đi tiếp được tới 'hers'.
        for (u32 node = state; node != 0; node = index_.out_link[node]) {
            const u32 u = index_.terminal[node];
            if (u == no_uid) continue;
            const u32 m = ps.len[u];
            if (m > t + 1) throw InternalError("AC: invalid output link");
            const u64 j = t + 1 - m;
            if (v.owns(j, m)) out.emit(u, checked_add(v.base_offset, j));
        }
    }
}
} // namespace psearch
