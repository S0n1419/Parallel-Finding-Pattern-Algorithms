#include "psearch/bench.hpp"
#include "psearch/cli.hpp"
#include "psearch/engine/session.hpp"
#include "psearch/patterns.hpp"
#include "psearch/results/report.hpp"
#include <iostream>
#ifdef _WIN32
#include <fcntl.h>
#include <io.h>
#endif

int main(int argc, char** argv) {
    using namespace psearch;
    const auto t0 = Clock::now();
    try {
#ifdef _WIN32
        _setmode(_fileno(stdout), _O_BINARY);
#endif
        if (argc == 2 && (std::string_view(argv[1]) == "--help" || std::string_view(argv[1]) == "-h")) {
            cli::print_usage();
            return 0;
        }
        if (argc == 2 && std::string_view(argv[1]) == "--version") {
            cli::print_version();
            return 0;
        }
        BudgetResource mem(cli::parse_memory_limit(argc, argv));
        BudgetResource::Hold config_space(mem, sizeof(Config) + sizeof(BudgetResource));
        auto cfg = cli::parse_args(argc, argv, mem);
        cli::validate_config(cfg);
        BudgetResource::Hold pattern_space(mem, sizeof(PatternSet));
        const auto ps = patterns::load_patterns(cfg, mem);
        BudgetResource::Hold report_space(mem, sizeof(SessionReport));
        const auto [report, total] = engine::run_session(cfg, ps, mem, t0);
        // Không ghi bất cứ byte thành công nào trước khi summary.json được công bố.
        if (cfg.csv_timing())
            bench::print_csv_timing(report, total);
        else
            results::print_report(cfg, ps, report);
        std::cout.flush();
        if (!std::cout) throw IoError("failed to write stdout after publishing results");
        if (cfg.diagnostics)
            bench::print_diagnostics(report, mem);
        else if (!report.threads_stable)
            std::cerr << "psearch: actual thread count changed between batches\n";
        return 0;
    } catch (const PsError& e) {
        std::cerr << "psearch: " << e.what() << '\n';
        if (e.exit_code == 1) std::cerr << "Run psearch --help for usage.\n";
        return e.exit_code;
    } catch (const BudgetExceeded&) {
        std::cerr << "psearch: --max-memory exceeded in a mandatory session allocation\n";
        return 3;
    } catch (const std::bad_alloc&) {
        std::cerr << "psearch: the system refused a memory allocation\n";
        return 3;
    } catch (const std::filesystem::filesystem_error& e) {
        std::cerr << "psearch: " << e.what() << '\n';
        return 2;
    } catch (const std::ios_base::failure& e) {
        std::cerr << "psearch: " << e.what() << '\n';
        return 2;
    } catch (const std::exception& e) {
        std::cerr << "psearch: internal error: " << e.what() << '\n';
        return 4;
    } catch (...) {
        std::cerr << "psearch: unknown exception\n";
        return 4;
    }
}