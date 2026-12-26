#pragma once
#include "psearch/psearch_data.hpp"

namespace psearch {
// Một thư mục tạm độc quyền trong thư mục đích. JSON là mốc công bố cuối.
class OutputTransaction final {
public:
    OutputTransaction(const Config& cfg, BudgetResource& mem);
    ~OutputTransaction() noexcept;
    OutputTransaction(const OutputTransaction&) = delete;
    OutputTransaction& operator=(const OutputTransaction&) = delete;
    const Text& summary_path() const noexcept { return summary_tmp_; }
    const Text& matches_path() const noexcept { return matches_tmp_; }
    void publish();

private:
    void rollback() noexcept;
    void remove_temporary() noexcept;
    Text out_dir_, stage_, summary_tmp_, matches_tmp_, summary_dest_, matches_dest_;
    OutputMode mode_;
    bool csv_published_ = false;
    bool committed_ = false;
};
} // namespace psearch
