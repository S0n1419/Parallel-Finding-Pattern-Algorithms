#pragma once
#include "psearch/psearch_data.hpp"

namespace psearch::engine {
int configure_omp(const Config& cfg);
int search_batch_omp(const ISearcher& searcher, const Batch& batch, BatchWork& work, int p_req);
void check_batch_errors(const BatchWork& work);
} // namespace psearch::engine
