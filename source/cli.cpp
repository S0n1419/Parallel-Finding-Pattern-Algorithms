#include "psearch/cli.hpp"
#include "psearch/build_info.hpp"
#include "psearch/names.hpp"
#include <charconv>
#include <iostream>

namespace psearch::cli {
namespace {

using SV = std::string_view;
enum class Flag {
    Input, Pattern, PatternFile, IgnoreCase, Algo, Mode, Threads,
    ChunkSize, BatchChunks, Schedule, GrainSize, Output, Format,
    CountOnly, CsvTiming, MaxMemory, Diagnostics
};
struct Option { SV name; Flag flag; bool takes_value; };
constexpr Option options[] = {
    {"--input", Flag::Input, true}, {"-p", Flag::Pattern, true},
    {"--pattern", Flag::Pattern, true}, {"--pattern-file", Flag::PatternFile, true},
    {"--ignore-case", Flag::IgnoreCase, false}, {"--algo", Flag::Algo, true},
    {"--mode", Flag::Mode, true}, {"--threads", Flag::Threads, true},
    {"--chunk-size", Flag::ChunkSize, true}, {"--batch-chunks", Flag::BatchChunks, true},
    {"--schedule", Flag::Schedule, true}, {"--grain-size", Flag::GrainSize, true},
    {"--output", Flag::Output, true}, {"--format", Flag::Format, true},
    {"--count-only", Flag::CountOnly, false}, {"--csv-timing", Flag::CsvTiming, false},
    {"--max-memory", Flag::MaxMemory, true}, {"--diagnostics", Flag::Diagnostics, false}
};

[[noreturn]] void invalid(SV flag, SV reason) {
    throw UsageError(std::string(flag) + ": " + std::string(reason));
}

// Hai lượt đọc dùng chung quy tắc tiêu thụ đối số. Giá trị sau -p
// luôn là mẫu, kể cả khi giá trị đó bắt đầu bằng dấu gạch ngang.
template<class F>
void walk(int argc, char** argv, F&& visit) {
    std::array<bool, std::size(options)> seen{};
    for (int i = 1; i < argc; ++i) {
        const SV token(argv[i]);
        const auto eq = token.find('=');
        const SV arg = token.substr(0, eq);
        const auto it = std::find_if(std::begin(options), std::end(options),
                                     [arg](const Option& o) { return o.name == arg; });
        if (it == std::end(options)) invalid(arg, "unknown option");
        const auto index = static_cast<std::size_t>(it - std::begin(options));
        if (seen[index] && it->flag != Flag::Pattern) invalid(arg, "option may not be repeated");
        seen[index] = true;
        SV value;
        if (eq != SV::npos) {
            if (!it->takes_value) invalid(arg, "this option does not take a value");
            value = token.substr(eq + 1);
        } else if (it->takes_value) {
            if (i == argc - 1) invalid(arg, "missing value");
            value = argv[++i];
        }
        visit(*it, value);
    }
}

u64 positive(SV value, SV flag) {
    u64 n = 0;
    if (value.empty()) invalid(flag, "expected positive decimal integer");
    const auto result = std::from_chars(value.data(), value.data() + value.size(), n, 10);
    if (result.ec != std::errc{} || result.ptr != value.data() + value.size() || n == 0)
        invalid(flag, "expected positive decimal integer");
    return n;
}
int positive_int(SV value, SV flag) {
    const auto n = positive(value, flag);
    if (n > static_cast<u64>(std::numeric_limits<int>::max())) invalid(flag, "exceeds int range");
    return static_cast<int>(n);
}
template<class E, std::size_t N>
E named(SV value, SV flag, const std::array<SV, N>& names) {
    const auto it = std::find(names.begin(), names.end(), value);
    if (it == names.end()) invalid(flag, "invalid value");
    return static_cast<E>(it - names.begin());
}
void path_value(Text& path, SV value, SV flag) {
    if (value.empty()) invalid(flag, "empty path");
    path.assign(value.data(), value.size());
}

} // namespace

bool handle_info_request(int argc, char** argv) {
    if (argc != 2) return false;
    const SV arg(argv[1]);
    if (arg == "--help") {
        print_usage();
        return true;
    }
    if (arg == "--version") {
        print_version();
        return true;
    }
    return false;
}

u64 parse_memory_limit(int argc, char** argv) {
    u64 limit = default_memory;
    walk(argc, argv, [&](const Option& o, SV value) {
        if (o.flag == Flag::MaxMemory) limit = positive(value, o.name);
    });
    return limit;
}

void validate_config(const Config& cfg) {
    if (cfg.input_path.empty()) invalid("--input", "required");
    if (cfg.cli_patterns.empty() && cfg.pattern_file.empty())
        invalid("--pattern/--pattern-file", "at least one source required");
    if (cfg.out_dir.empty()) invalid("--output", "empty path");
    if (!cfg.chunk_size || cfg.chunk_size > 64 * mib) invalid("--chunk-size", "expected 1..67108864 bytes");
    if (!cfg.batch_chunks) invalid("--batch-chunks", "must be positive");
    if (!cfg.max_memory) invalid("--max-memory", "must be positive");
    if (cfg.threads && *cfg.threads <= 0) invalid("--threads", "must be positive");
    if (cfg.grain_size && *cfg.grain_size <= 0) invalid("--grain-size", "must be positive");
    if (cfg.mode == Mode::Seq && cfg.grain_size) invalid("--grain-size", "requires omp mode");
    if (cfg.mode == Mode::Seq && cfg.schedule != Schedule::Static) invalid("--schedule", "requires omp mode");
#ifdef PSEARCH_SEQ_ONLY
    if (cfg.mode != Mode::Seq) invalid("--mode", "sequential build supports seq only");
#endif
    // Kiểm C > Mmax và B*C + Mmax-1 sau khi đã có PatternSet (initial_plan).
    // Kiểm mở tệp và đích ghi tại mô-đun io/results, không mở tệp tại đây.
}

Config parse_args(int argc, char** argv, BudgetResource& mem) {
    // Tài nguyên phiên phải được tạo bằng kết quả parse_memory_limit trước đó.
    Config cfg(mem);
    u64 parsed_limit = default_memory;
#ifdef PSEARCH_SEQ_ONLY
    cfg.mode = Mode::Seq;
#endif
    bool schedule_seen = false, grain_seen = false;
    bool count_only = false, csv_timing = false;
    walk(argc, argv, [&](const Option& o, SV value) {
        switch (o.flag) {
        case Flag::Input: path_value(cfg.input_path, value, o.name); break;
        case Flag::Pattern:
            if (value.empty() || value.size() > max_length) invalid(o.name, "pattern length must be 1..4096 bytes");
            if (cfg.cli_patterns.size() >= max_patterns) invalid(o.name, "too many patterns");
            cfg.cli_patterns.emplace_back(value.data(), value.size());
            break;
        case Flag::PatternFile: path_value(cfg.pattern_file, value, o.name); break;
        case Flag::IgnoreCase: cfg.ignore_case = true; break;
        case Flag::Algo: cfg.algo = named<Algo>(value, o.name, algo_names); break;
        case Flag::Mode: cfg.mode = named<Mode>(value, o.name, mode_names); break;
        case Flag::Threads: cfg.threads = positive_int(value, o.name); break;
        case Flag::ChunkSize:
            cfg.chunk_size = positive(value, o.name);
            if (cfg.chunk_size > 64 * mib) invalid(o.name, "exceeds 64 MiB");
            break;
        case Flag::BatchChunks: cfg.batch_chunks = positive(value, o.name); break;
        case Flag::Schedule:
            cfg.schedule = named<Schedule>(value, o.name, schedule_names); schedule_seen = true; break;
        case Flag::GrainSize: cfg.grain_size = positive_int(value, o.name); grain_seen = true; break;
        case Flag::Output: path_value(cfg.out_dir, value, o.name); break;
        case Flag::Format: cfg.format = named<Format>(value, o.name, format_names); break;
        case Flag::CountOnly: count_only = true; break;
        case Flag::CsvTiming: csv_timing = true; break;
        case Flag::MaxMemory: parsed_limit = positive(value, o.name); break;
        case Flag::Diagnostics: cfg.diagnostics = true; break;
        }
    });
    if (parsed_limit != mem.limit())
        throw InternalError("--max-memory: inconsistent memory resource");
    cfg.output = resolve_output(count_only, csv_timing);
    if (cfg.mode == Mode::Seq) {
        if (schedule_seen) invalid("--schedule", "requires omp mode");
        if (grain_seen) invalid("--grain-size", "requires omp mode");
    }
    validate_config(cfg);
    return cfg;
}

void print_usage() {
    std::cout << "Usage: psearch --input FILE [-p PATTERN ...] [--pattern-file FILE] [OPTIONS]\n"
                 "  --ignore-case --algo kmp|rabin-karp|aho-corasick\n"
#ifdef PSEARCH_SEQ_ONLY
                 "  --mode seq (sequential build) --threads N\n"
#else
                 "  --mode seq|omp --threads N --schedule static|dynamic|guided --grain-size N\n"
#endif
                 "  --chunk-size BYTES --batch-chunks N --max-memory BYTES\n"
                 "  --output DIR --format table|csv|json --count-only --csv-timing --diagnostics\n"
                 "  psearch --help | psearch --version (standalone)\n";
}
void print_version() {
    std::cout << "psearch " << build::version << '\n'
              << "compiler: " << build::compiler << '\n'
              << "flags: " << build::flags << '\n'
#ifdef PSEARCH_SEQ_ONLY
              << "mode: seq-only\n";
#else
              << "OpenMP build info: " << build::openmp << '\n';
#endif
}

} // namespace psearch::cli
