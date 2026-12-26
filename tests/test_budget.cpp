#include "psearch/budget.hpp"
#include <limits>

int main() {
    using namespace psearch;
    BudgetResource mem(16);
    void* p = mem.allocate(16);
    bool rejected = false;
    try {
        void* q = mem.allocate(1);
        mem.deallocate(q, 1);
    } catch (const BudgetExceeded&) { rejected = true; }
    mem.deallocate(p, 16);
    if (!rejected || mem.live() != 0 || mem.peak() != 16) return 1;
    const auto max = std::numeric_limits<u64>::max();
    try { checked_add(max, 1); return 2; } catch (const UsageError&) {}
    try { checked_mul(max, 2); return 3; } catch (const UsageError&) {}
    return 0;
}
