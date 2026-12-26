#include "support.hpp"
#include "psearch/engine/omp.hpp"
#include <atomic>

using namespace psearch;
namespace {
class ErrorSearcher final : public ISearcher {
public:
    mutable std::atomic<int> completed{0};
    bool fatal = false;
    void prepare(const PatternSet&) override {}
    void search(const ChunkView& v, ChunkResult& result) const override {
        result.emit(0, v.base_offset);
        ++completed;
        if (v.base_offset == 0) throw BudgetExceeded{};
        if (fatal && v.base_offset == 1) throw InternalError("first internal error");
        if (fatal && v.base_offset == 2) throw ResourceError("later error");
    }
};
void run() {
    BudgetResource mem;
    Config cfg(mem);
    cfg.mode = Mode::Omp;
    cfg.threads = 2;
    cfg.grain_size = 1;
    ErrorSearcher faults;
    const u8 x = 'x';
    Batch batch(mem);
    for (u64 i = 0; i < 8; ++i)
        batch.views.push_back({&x, 1, 1, i});
    for (auto schedule : {Schedule::Static, Schedule::Dynamic, Schedule::Guided}) {
        cfg.schedule = schedule;
        int p = engine::configure_omp(cfg);
        for (int it = 0; it < 12; ++it) {
            BatchWork w(mem, batch.views.size(), 1, OutputMode::Full);
            faults.fatal = (it % 2) != 0;
            faults.completed = 0;
            REQUIRE(engine::search_batch_omp(faults, batch, w, p) == p);
            REQUIRE(faults.completed == 8);
            for (u64 i = 0; i < 8; ++i) {
                REQUIRE(w.results[i].counts[0] == 1);
                REQUIRE(w.results[i].matches.at(0).offset == i);
            }
            if (faults.fatal)
                require_error<InternalError>([&] { engine::check_batch_errors(w); });
            else
                require_error<BudgetExceeded>([&] { engine::check_batch_errors(w); });
        }
    }
    BatchWork w(mem, 1, 1, OutputMode::Counts);
    require_error<InternalError>([&] { engine::search_batch_omp(faults, batch, w, 1); });
}
} // namespace
int main() {
    return test::run(run);
}
