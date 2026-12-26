#pragma once
#include "psearch/results/output_tx.hpp"
#include <fstream>

namespace psearch {
class MatchWriter final : public Owner {
public:
    explicit MatchWriter(BudgetResource& mem);
    void open(const OutputTransaction& tx);
    void append(u32 pattern_id, u64 offset);
    u64 rows() const noexcept { return rows_; }
    void close_checked();

private:
    void flush();
    std::ofstream file_;
    Vec<char> buffer_;
    std::size_t used_ = 0;
    u64 rows_ = 0, previous_offset_ = 0;
    u32 previous_id_ = 0;
    bool started_ = false;
};
} // namespace psearch
