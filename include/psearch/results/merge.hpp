#pragma once
#include "psearch/results/match_writer.hpp"

namespace psearch::results {
// Tiêu thụ kết quả của lô thành công; chỉ Full nhận writer và tmp_ids.
void merge_batch(BatchWork& work, const PatternSet& ps, SessionReport& report, MatchWriter* writer,
                 Vec<u32>* tmp_ids, OutputMode mode);
} // namespace psearch::results