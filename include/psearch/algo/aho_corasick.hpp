#pragma once
#include "psearch/psearch_data.hpp"

namespace psearch {
class AhoCorasickSearcher final : public ISearcher {
public:
    explicit AhoCorasickSearcher(BudgetResource& mem) : mem_(mem), index_(mem) {}
    void prepare(const PatternSet& ps) override;
    void search(const ChunkView& view, ChunkResult& result) const override;

private:
    void build_trie(const PatternSet& ps, const Vec<u32>& order);
    void build_failure_links();
    u32 step(u32 state, u8 byte) const noexcept;
    BudgetResource& mem_;
    AcIndex index_;
    const PatternSet* ps_ = nullptr;
};
} // namespace psearch
