#pragma once

#include "psearch/psearch_data.hpp"

namespace psearch::patterns {

// line là số dòng vật lý (từ 1); 0 dùng cho mẫu CLI.
void validate_pattern(std::string_view pattern, u64 line);

// Chuyển quyền sở hữu cli_patterns; không dùng lại Config để nạp mẫu sau lỗi.
// Caller dùng initial_plan sau khi biết kích thước tệp và max_len.
PatternSet load_patterns(Config& cfg, BudgetResource& mem);

} // namespace psearch::patterns
