#include "psearch/engine/session.hpp"
#include "psearch/engine/finish.hpp"
#include "psearch/engine/seq.hpp"
#ifndef PSEARCH_SEQ_ONLY
#include "psearch/engine/omp.hpp"
#endif
#include "psearch/algo/factory.hpp"
#include "psearch/io/batch_reader.hpp"
#include "psearch/io/geometry.hpp"
#include "psearch/results/merge.hpp"
#include "psearch/results/report.hpp"
#include <algorithm>
#include <filesystem>

namespace psearch::engine {
namespace {
u64 max_pattern_length(const PatternSet& ps) noexcept {
    u64 max_len = 0;
    for (u32 len : ps.len)
        max_len = std::max<u64>(max_len, len);
    return max_len;
}
} // namespace

namespace detail {
u64 min_new_bytes(u64 capacity, u64 window, u64 b, u32 unique_count) {
    const u64 unit = sizeof(ChunkView) + sizeof(ChunkResult) + sizeof(std::exception_ptr) +
                     sizeof(u64) * static_cast<u64>(unique_count);
    // Nếu tăng sức chứa, vùng mới và vùng cũ có thể cùng tồn tại.
    return checked_add(checked_mul(b, unit), capacity < window ? window : 0);
}

void process_batches(const Config& c, const PatternSet& ps, BudgetResource& mem,
                     io::BatchReader& reader, const ISearcher& s, SessionReport& report,
                     MatchWriter* writer, Vec<u32>* tmp_ids, int p_req) {
#ifdef PSEARCH_SEQ_ONLY
    (void)p_req;
#endif
    auto& plan = report.plan;
    const u64 max_len = max_pattern_length(ps);
    BudgetResource::Hold batch_descriptors(mem, sizeof(Batch) + sizeof(BatchWork));
    int previous_threads = 0;
    // Bất biến: khối [0,first) đã gộp đúng một lần. Mọi khối sau đó chưa đóng góp.
    for (u64 first = 0; first < plan.K;) {
        const u64 b = std::min(plan.batch_effective, plan.K - first);
        const auto first_geom =
            io::compute_chunk_geometry_at(plan.file_size, first, plan.chunk_size, max_len);
        const auto last_geom =
            io::compute_chunk_geometry_at(plan.file_size, first + b - 1, plan.chunk_size, max_len);
        const u64 window_start = first_geom.read_begin;
        const u64 window_scan_len = last_geom.read_end - window_start;

        std::optional<Batch> batch;
        std::optional<BatchWork> work;
        int used = 1;
        try {
            if (min_new_bytes(reader.batch_capacity(), window_scan_len, b, ps.U()) >
                mem.limit() - mem.live())
                throw BudgetExceeded{};
            work.emplace(mem, b, ps.U(), c.output);
            batch.emplace(mem);
            {
                PhaseTimer io_time(report.times.io);
                reader.rewind_to(window_start);
                if (!reader.advance()) throw IoError("unexpected EOF while loading batch");
                const auto view = reader.current();
                if (view.file_offset != window_start || view.size < window_scan_len)
                    throw IoError("short read while loading batch");
                batch->first_chunk = first;
                batch->views.reserve(b);
                for (u64 i = 0; i < b; ++i) {
                    const auto cg = io::compute_chunk_geometry_at(
                        plan.file_size, first + i, plan.chunk_size, max_len);
                    const u64 rel = cg.read_begin - window_start;
                    batch->views.push_back(
                        ChunkView{view.data + rel, cg.owner_size(), cg.read_size(), cg.read_begin});
                }
            }
            {
                PhaseTimer compute(report.times.compute);
                if (c.mode == Mode::Seq) used = search_batch_seq(s, *batch, *work);
#ifndef PSEARCH_SEQ_ONLY
                else
                    used = search_batch_omp(s, *batch, *work, p_req);
#else
                else
                    throw UsageError("--mode omp: this build only supports seq");
#endif
            }
            if (previous_threads != 0 && previous_threads != used) report.threads_stable = false;
            previous_threads = used;
#ifndef PSEARCH_SEQ_ONLY
            if (c.mode == Mode::Omp) check_batch_errors(*work);
#endif
        } catch (const BudgetExceeded&) {
            // Chỉ thu nhỏ phần theo lô, sau hàng rào và TRƯỚC thao tác gộp.
            work.reset();
            batch.reset();
            if (plan.batch_effective == 1)
                throw ResourceError("--max-memory: still insufficient for one chunk at byte " +
                                    std::to_string(window_start));
            plan.batch_effective = std::max<u64>(1, b / 2);
            ++report.discarded_batches;
            PhaseTimer io_time(report.times.io);
            reader.rewind_to(window_start);
            continue;
        }
        report.threads_actual = used;
        // Từ đây có thể đã thay đổi tổng và CSV tạm: không bao giờ thử lại.
        results::merge_batch(*work, ps, report, writer, tmp_ids, c.output);
        work.reset();
        batch.reset();
        first += b;
    }
}
} // namespace detail

std::pair<SessionReport, u64> run_session(const Config& c, const PatternSet& ps, BudgetResource& mem,
                                          Clock::time_point t0) {
    if (c.input_path.get_allocator().resource() != &mem || ps.unique.get_allocator().resource() != &mem)
        throw InternalError("run_session: mixed budgets");
#ifdef PSEARCH_SEQ_ONLY
    if (c.mode != Mode::Seq) throw UsageError("--mode omp: this build only supports seq");
#endif
    const std::filesystem::path input_path(std::string(c.input_path));
    const u64 file_size = static_cast<u64>(std::filesystem::file_size(input_path));
    const auto plan = initial_plan(file_size, c, ps);
    const bool full = c.output == OutputMode::Full;
    BudgetResource::Hold tx_space(mem, sizeof(OutputTransaction));
    OutputTransaction tx(c, mem);
    SessionReport report(mem, plan, ps.U(), c.output);
    std::optional<BudgetResource::Hold> fixed;
    fixed.emplace(mem, (full ? sizeof(Vec<u32>) + sizeof(MatchWriter) : 0) +
                           (plan.K ? sizeof(io::BatchReader) + searcher_bytes(c.algo) : 0));
    std::optional<MatchWriter> writer;
    std::optional<Vec<u32>> tmp_ids;
    std::unique_ptr<ISearcher> searcher;
    std::optional<io::BatchReader> reader;
    int p_req = 1;
    if (full) {
        tmp_ids.emplace(&mem);
        tmp_ids->reserve(ps.original.size());
        writer.emplace(mem);
    }
    if (plan.K) {
        const u64 max_len = max_pattern_length(ps);
        const u64 overlap = io::overlap_bytes(max_len);
        const u64 wanted = checked_add(checked_mul(plan.batch_effective, plan.chunk_size), overlap);
        const std::size_t batch_cap =
            static_cast<std::size_t>(std::max<u64>(1, std::min<u64>(file_size, wanted)));
        searcher = make_searcher(c.algo, mem);
        searcher->prepare(ps);
        reader.emplace(input_path, batch_cap, static_cast<std::size_t>(overlap));
#ifndef PSEARCH_SEQ_ONLY
        if (c.mode == Mode::Omp) p_req = configure_omp(c);
#endif
    }
    report.times.init = seconds(t0, Clock::now());
    if (writer) {
        PhaseTimer output(report.times.output);
        writer->open(tx);
    }
    if (plan.K)
        detail::process_batches(c, ps, mem, *reader, *searcher, report, writer ? &*writer : nullptr,
                                tmp_ids ? &*tmp_ids : nullptr, p_req);
    u64 total;
    {
        PhaseTimer merge(report.times.merge);
        total = report.matches_for_original_ids(ps);
        if (writer && writer->rows() != total) throw InternalError("CSV row count != matches");
    }
    detail::finish_session(
        report.times, t0, full, [&] { writer->close_checked(); },
        [&] {
            if (reader) reader->verify_unchanged();
            reader.reset();
            searcher.reset();
            writer.reset();
            tmp_ids.reset();
            fixed.reset();
        },
        [&] { results::write_summary(tx, c, ps, report, total); }, [&] { tx.publish(); });
    return {std::move(report), total};
}
} // namespace psearch::engine