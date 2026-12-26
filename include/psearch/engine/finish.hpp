#pragma once
#include "psearch/bench.hpp"

namespace psearch::engine::detail {
// Trình tự duy nhất để chốt đồng hồ. Các thao tác được truyền vào để thử với
// đồng hồ giả mà không thay Clock toàn cục hoặc phải chèn sleep trong test.
template <class Close, class Verify, class WriteSummary, class Publish>
void finish_session(PhaseTimes& t, Clock::time_point t0, bool full, Close close, Verify verify,
                    WriteSummary write_summary, Publish publish, Now now = Clock::now) {
    if (full) {
        PhaseTimer output(t.output, now);
        close();
    }
    verify();
    t.total = seconds(t0, now());
    write_summary();
    publish();
}
} // namespace psearch::engine::detail
