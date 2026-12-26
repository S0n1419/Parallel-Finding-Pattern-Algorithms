#pragma once
#include "psearch/results/output_tx.hpp"

namespace psearch::results {
void write_summary(const OutputTransaction& tx, const Config& cfg, const PatternSet& ps,
                   const SessionReport& report, u64 total);
void print_report(const Config& cfg, const PatternSet& ps, const SessionReport& report);
} // namespace psearch::results