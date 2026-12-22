#include "psearch/algo/factory.hpp"
#include "psearch/algo/kmp.hpp"
#include "psearch/algo/rabin_karp.hpp"
#include "psearch/algo/aho_corasick.hpp"

namespace psearch {
namespace {
struct Entry {
    u64 bytes;
    std::unique_ptr<ISearcher> (*create)(BudgetResource&);
};
template <class T> constexpr Entry entry() {
    return {sizeof(T),
            [](BudgetResource& m) -> std::unique_ptr<ISearcher> { return std::make_unique<T>(m); }};
}
Entry find(Algo a) {
    switch (a) {
    case Algo::Kmp:
        return entry<KmpSearcher>();
    case Algo::RabinKarp:
        return entry<RabinKarpSearcher>();
    case Algo::AhoCorasick:
        return entry<AhoCorasickSearcher>();
    }
    throw UsageError("--algo: unsupported algorithm");
}
} // namespace
u64 searcher_bytes(Algo a) {
    return find(a).bytes;
}
std::unique_ptr<ISearcher> make_searcher(Algo a, BudgetResource& mem) {
    return find(a).create(mem);
}
} // namespace psearch
