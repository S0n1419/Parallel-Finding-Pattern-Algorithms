#pragma once
#include "psearch/psearch_data.hpp"

namespace psearch {
class RabinKarpSearcher final : public ISearcher {
public:
    explicit RabinKarpSearcher(BudgetResource& mem) : mem_(mem), index_(mem) {}
    void prepare(const PatternSet& ps) override;
    void search(const ChunkView& view, ChunkResult& result) const override;

private:
    void scan_group(const RkGroup& g, const ChunkView& view, ChunkResult& result) const;
    BudgetResource& mem_;
    RkIndex index_;
    const PatternSet* ps_ = nullptr;
};
} // namespace psearch
