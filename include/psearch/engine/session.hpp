#pragma once
#include "psearch/psearch_data.hpp"

namespace psearch {
namespace io {
class BatchReader;
}
class MatchWriter;
namespace engine {
// SearchSession trong sơ đồ ngữ cảnh là vai trò điều khiển của hàm này.
// cfg, ps và mem vẫn thuộc bên gọi, phải sống tới khi in báo cáo xong.
std::pair<SessionReport, u64> run_session(const Config& cfg, const PatternSet& ps, BudgetResource& mem,
                                          Clock::time_point t0);
namespace detail {
u64 min_new_bytes(u64 capacity, u64 window, u64 b, u32 unique_count);
// Ranh giới tiêm ISearcher để kiểm thử lỗi mà không cài cờ thử lỗi vào CLI.
void process_batches(const Config& cfg, const PatternSet& ps, BudgetResource& mem,
                     io::BatchReader& reader, const ISearcher& s, SessionReport& report,
                     MatchWriter* writer, Vec<u32>* tmp_ids, int p_req);
} // namespace detail
} // namespace engine
} // namespace psearch