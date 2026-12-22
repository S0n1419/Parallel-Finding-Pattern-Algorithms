#pragma once

#include "psearch/psearch_data.hpp"

namespace psearch::cli {

// main gọi trước parse_memory_limit. true: đã in thông tin, kết thúc mã 0.
// Chỉ nhận --help hoặc --version khi là đối số duy nhất.
bool handle_info_request(int argc, char** argv);

u64 parse_memory_limit(int argc, char** argv);
// mem phải được tạo từ parse_memory_limit(argc, argv), kể cả khi dùng mặc định.
Config parse_args(int argc, char** argv, BudgetResource& mem);
void validate_config(const Config& cfg);
void print_usage();
void print_version();

} // namespace psearch::cli
