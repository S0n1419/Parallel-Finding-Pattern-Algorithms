#ifndef PSEARCH_KMP_HPP_INCLUDED
#define PSEARCH_KMP_HPP_INCLUDED

#include "psearch/psearch_data.hpp"

namespace psearch {

// Vòng đời: mem sống lâu hơn KmpSearcher, ps còn sống và không di chuyển
// từ prepare(ps) đến khi kết thúc mọi lượt search. Mỗi phiên chuẩn bị một lần.
class KmpSearcher final : public ISearcher {
public:
    explicit KmpSearcher(BudgetResource& mem) : index_(mem) {}
    void prepare(const PatternSet& ps) override;
    void search(const ChunkView& view, ChunkResult& result) const override;

private:
    KmpIndex index_;
    const PatternSet* ps_ = nullptr; // chỉ mượn, không cấp phát bản sao
};

} // namespace psearch
#endif