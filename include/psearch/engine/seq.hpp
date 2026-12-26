#pragma once
#include "psearch/psearch_data.hpp"

namespace psearch::engine {
int search_batch_seq(const ISearcher& searcher, const Batch& batch, BatchWork& work);
} // namespace psearch::engine
