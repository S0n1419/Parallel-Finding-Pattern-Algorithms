#include "psearch/bench.hpp"
#include <iomanip>
#include <iostream>
#include <locale>

namespace psearch {
PhaseTimer::PhaseTimer(double& accumulator, Now now) noexcept
    : accumulator_(accumulator), now_(now), start_(now()) {
}
void PhaseTimer::pause() noexcept {
    if (!active_) return;
    accumulator_ += seconds(start_, now_());
    active_ = false;
}
void PhaseTimer::resume() noexcept {
    if (active_) return;
    start_ = now_();
    active_ = true;
}

namespace bench {
void print_csv_timing(const SessionReport& r, u64 matches) {
    const auto& t = r.times;
    std::cout.imbue(std::locale::classic());
    std::cout << std::fixed << std::setprecision(6) << t.init << ',' << t.io << ',' << t.compute << ','
              << t.merge << ',' << t.output << ',' << t.total << ',' << matches << '\n';
}
void print_diagnostics(const SessionReport& r, const BudgetResource& m) {
    // Không thêm trường vào CSV thời gian hay summary.json của đặc tả.
    std::cerr << "{\"peak_bytes\":" << m.peak() << ",\"limit_bytes\":" << m.limit()
              << ",\"threads_stable\":" << (r.threads_stable ? "true" : "false")
              << ",\"discarded_batches\":" << r.discarded_batches << ",\"chunks\":" << r.plan.K << "}\n";
}
} // namespace bench
} // namespace psearch
