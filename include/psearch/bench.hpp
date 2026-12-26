#pragma once
#include "psearch/psearch_data.hpp"

namespace psearch {
using Now = Clock::time_point (*)() noexcept;
// Một timer chỉ cộng những khoảng đang active vào đúng một trường thời gian.
class PhaseTimer final {
public:
    explicit PhaseTimer(double& accumulator, Now now = Clock::now) noexcept;
    ~PhaseTimer() { pause(); }
    PhaseTimer(const PhaseTimer&) = delete;
    PhaseTimer& operator=(const PhaseTimer&) = delete;
    void pause() noexcept;
    void resume() noexcept;

private:
    double& accumulator_;
    Now now_;
    Clock::time_point start_;
    bool active_ = true;
};
namespace bench {
void print_csv_timing(const SessionReport& report, u64 matches);
void print_diagnostics(const SessionReport& report, const BudgetResource& mem);
} // namespace bench
} // namespace psearch
