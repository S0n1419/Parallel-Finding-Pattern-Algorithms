#include "psearch/engine/seq.hpp"

namespace psearch::engine {
int search_batch_seq(const ISearcher& s, const Batch& batch, BatchWork& work) {
    if (batch.views.empty() || batch.views.size() != work.results.size() ||
        batch.views.size() != work.errors.size())
        throw InternalError("invalid sequential batch");
    for (std::size_t k = 0; k < batch.views.size(); ++k)
        s.search(batch.views[k], work.results[k]);
    return 1;
}
} // namespace psearch::engine
