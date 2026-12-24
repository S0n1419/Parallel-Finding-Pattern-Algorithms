#include "psearch/results/merge.hpp"
#include "psearch/bench.hpp"

namespace psearch::results {
namespace {
void add_counts(const ChunkResult& chunk, SessionReport& report) {
    if (chunk.counts.size() != report.counts.size()) throw InternalError("merge: mismatched U");
    for (u32 u = 0; u < chunk.counts.size(); ++u) {
        const u64 n = chunk.counts[u];
        if (n > std::numeric_limits<u64>::max() - report.counts[u])
            throw InternalError("merge: UID counter overflow");
        report.counts[u] += n;
    }
}
void merge_positions(ChunkResult& chunk, const PatternSet& ps, SessionReport& report,
                     MatchWriter& writer, Vec<u32>& ids, PhaseTimer& merging) {
    auto& hits = chunk.matches;
    std::sort(hits.begin(), hits.end());
    for (std::size_t i = 0; i < hits.size();) {
        const auto offset = hits[i].offset;
        ids.clear();
        // Một UID chỉ xuất hiện một lần tại cùng offset. Tổng độ dài các đoạn
        // ID của nhóm không thể vượt quá P. Không cấp phát theo tổng số dòng.
        u32 previous = no_uid;
        do {
            const auto u = hits[i++].unique_id;
            if (u >= ps.U() || previous == u || !chunk.counts[u])
                throw InternalError("merge: duplicate or invalid UID, or count underflow");
            previous = u;
            --chunk.counts[u]; // đã cộng vào report; dùng lại để kiểm từng UID
            if (offset >= report.plan.file_size || ps.len[u] > report.plan.file_size - offset)
                throw InternalError("merge: position exceeds file size");
            report.head[u].append_sorted(offset);
            for (u32 k = ps.ids_start[u]; k < ps.ids_start[u + 1]; ++k) {
                if (ids.size() >= ps.original.size()) throw InternalError("merge: too many IDs");
                ids.push_back(ps.ids[k]);
            }
        } while (i < hits.size() && hits[i].offset == offset);
        // UID 0 -> [0,2], UID 1 -> [1]: phải xuất 0,1,2 chứ không phải 0,2,1.
        if (ids.size() > 1) std::sort(ids.begin(), ids.end());
        merging.pause();
        {
            PhaseTimer writing(report.times.output);
            for (const auto id : ids)
                writer.append(id, offset);
        }
        merging.resume();
    }
    for (const auto left : chunk.counts)
        if (left) throw InternalError("merge: missing position records for a UID");
}
} // namespace

void merge_batch(BatchWork& work, const PatternSet& ps, SessionReport& report, MatchWriter* writer,
                 Vec<u32>* tmp_ids, OutputMode mode) {
    PhaseTimer merging(report.times.merge);
    const bool full = mode == OutputMode::Full;
    if (report.counts.size() != ps.U() || report.head.size() != (full ? ps.U() : 0u) ||
        (writer != nullptr) != full || (tmp_ids != nullptr) != full ||
        (full && tmp_ids->capacity() < ps.original.size()))
        throw InternalError("merge: resources do not match output mode");
    for (const auto& error : work.errors)
        if (error) throw InternalError("merge: batch has not passed error checks");
    // Thứ tự các khối chính là thứ tự các đoạn sở hữu không giao nhau.
    for (auto& chunk : work.results) {
        if (chunk.store_offsets != full || (!full && chunk.matches.capacity() != 0))
            throw InternalError("merge: incorrect position-saving policy");
        add_counts(chunk, report);
        if (full) merge_positions(chunk, ps, report, *writer, *tmp_ids, merging);
    }
}
} // namespace psearch::results