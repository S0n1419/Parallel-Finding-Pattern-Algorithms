#pragma once
#include "psearch/psearch_data.hpp"
#include <memory>

namespace psearch {
// Lớp điều phối giữ Hold(searcher_bytes(a)) trước khi tạo và đến sau khi hủy.
// Phần tử động trong chỉ mục được chính PMR tính, không cộng lần hai.
u64 searcher_bytes(Algo a);
std::unique_ptr<ISearcher> make_searcher(Algo a, BudgetResource& mem);
} // namespace psearch
