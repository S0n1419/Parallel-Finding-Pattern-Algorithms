#include "support.hpp"
#include "oracle.hpp"
#include "psearch/algo/factory.hpp"
#include "psearch/engine/session.hpp"
#include "psearch/io/batch_reader.hpp"
#include "psearch/io/geometry.hpp"
#include "psearch/results/match_writer.hpp"
#ifdef TEST_OMP
#include "psearch/engine/omp.hpp"
#endif
#include <atomic>
#include <sstream>

using namespace psearch;
namespace {
// KT-16: phát một phần kết quả hợp lệ trước khi ném lỗi. Cả lô phải bị bỏ.
class Fault final : public ISearcher {
    std::unique_ptr<ISearcher> inner_;
    int fail_count_;

public:
    mutable std::atomic<int> visits{0};
    Fault(Algo a, BudgetResource& m, int n) : inner_(make_searcher(a, m)), fail_count_(n) {}
    void prepare(const PatternSet& ps) override { inner_->prepare(ps); }
    void search(const ChunkView& v, ChunkResult& r) const override {
        inner_->search(v, r);
        if (v.base_offset == 16) {
            if (fail_count_ == -1) throw std::bad_alloc{};
            if (fail_count_ == -2) throw InternalError("fatal after search");
            if (fail_count_ == -3) throw BudgetExceeded{};
            if (++visits <= fail_count_) throw BudgetExceeded{};
        }
        // KT-18: lỗi nghiêm trọng ở khối sau phải thắng lỗi vượt trần của khối trước.
        if (v.base_offset == 20 && fail_count_ == -3) throw InternalError("fatal in same batch");
    }
};
void trial(Algo algo, Mode mode, OutputMode output, int failures) {
    test::Dir dir;
    const std::string text(40, 'a');
    const std::vector<std::string> words{"a", "aa", "aaa", "a"};
    test::put(dir.path / "input", text);
    BudgetResource mem;
    Config cfg(mem);
    cfg.mode = mode;
    cfg.threads = 2;
    cfg.output = output;
    cfg.input_path = (dir.path / "input").string();
    cfg.out_dir = dir.path.string();
    cfg.batch_chunks = 4;
    cfg.chunk_size = 4;
    const auto ps = test::patterns_of(mem, words);
    const auto fixed = mem.live();
    {
        const u64 overlap = io::overlap_bytes(3); // mẫu dài nhất "aaa" = 3
        const std::size_t batch_cap = static_cast<std::size_t>(cfg.batch_chunks * cfg.chunk_size + overlap);
        io::BatchReader reader(cfg.input_path, batch_cap, static_cast<std::size_t>(overlap));
        auto plan = initial_plan(text.size(), cfg, ps);
        SessionReport report(mem, plan, ps.U(), cfg.output);
        OutputTransaction tx(cfg, mem);
        Vec<u32> ids(&mem);
        std::optional<MatchWriter> writer;
        if (output == OutputMode::Full) {
            ids.reserve(words.size());
            writer.emplace(mem);
            writer->open(tx);
        }
        Fault f(algo, mem, failures);
        f.prepare(ps);
        int p = 1;
#ifdef TEST_OMP
        if (mode == Mode::Omp) p = engine::configure_omp(cfg);
#endif
        auto execute = [&] {
            engine::detail::process_batches(cfg, ps, mem, reader, f, report, writer ? &*writer : nullptr,
                                            writer ? &ids : nullptr, p);
        };
        if (failures == 2) {
            execute();
            REQUIRE(reader.position() == text.size());
            REQUIRE(f.visits == 3 && report.discarded_batches == 2);
            REQUIRE(report.plan.batch_requested == 4 && report.plan.batch_effective == 1);
            REQUIRE(report.matches_for_original_ids(ps) == 157);
            REQUIRE(report.counts[0] == 40 && report.counts[1] == 39 && report.counts[2] == 38);
            if (writer) {
                REQUIRE(writer->rows() == 157);
                writer->close_checked();
                std::ostringstream expected;
                expected << "pattern_id,offset\n";
                for (auto [x, id] : oracle::brute_force(text, words).rows)
                    expected << id << ',' << x << '\n';
                REQUIRE(test::get(tx.matches_path().c_str()) == expected.str());
                for (const auto& h : report.head) {
                    REQUIRE(h.n == 20);
                    for (u32 i = 0; i < 20; ++i)
                        REQUIRE(h.off[i] == i);
                }
            } else {
                REQUIRE(report.head.capacity() == 0 && tx.matches_path().empty() &&
                        report.times.output == 0);
            }
        } else {
            if (failures < 0) {
                if (failures == -1)
                    require_error<std::bad_alloc>(execute);
                else
                    require_error<InternalError>(execute);
                REQUIRE(report.discarded_batches == 0);
            } else {
                require_error<ResourceError>(execute);
                REQUIRE(report.discarded_batches == 2 && f.visits == 3);
            }
            REQUIRE(reader.current().file_offset == 16);
            REQUIRE(report.matches_for_original_ids(ps) == 64);
            if (writer) REQUIRE(writer->rows() == 64);
        }
    }
    REQUIRE(mem.live() == fixed && mem.peak() <= mem.limit());
    REQUIRE(!test::fs::exists(dir.path / "summary.json"));
    REQUIRE(!test::fs::exists(dir.path / "matches.csv"));
}
void run() {
    REQUIRE(engine::detail::min_new_bytes(0, 500, 2, 3) ==
            500 + 2 * (sizeof(ChunkView) + sizeof(ChunkResult) + sizeof(std::exception_ptr) + 24));
    REQUIRE(engine::detail::min_new_bytes(500, 500, 2, 3) + 500 ==
            engine::detail::min_new_bytes(499, 500, 2, 3));
    for (auto a : {Algo::Kmp, Algo::RabinKarp, Algo::AhoCorasick})
        for (auto o : {OutputMode::Full, OutputMode::Counts, OutputMode::Timing})
            for (int n : {2, 3, -1, -2, -3}) {
#ifdef TEST_OMP
                trial(a, Mode::Omp, o, n);
#else
                if (n != -3) trial(a, Mode::Seq, o, n);
#endif
            }
}
} // namespace
int main() {
    return test::run(run);
}