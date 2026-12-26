#include "psearch/patterns.hpp"
#include <fstream>

namespace psearch::patterns {
namespace {

using SV = std::string_view;

// Kiểm tra UTF-8, không giải mã hay chuẩn hóa mẫu.
bool valid_utf8(SV s) noexcept {
    std::size_t i = 0;
    while (i < s.size()) {
        const auto lead = static_cast<u8>(s[i++]);
        if (lead <= 0x7f) continue;
        unsigned rest;
        u8 low = 0x80, high = 0xbf;
        if (lead >= 0xc2 && lead <= 0xdf) {
            rest = 1;
        } else if (lead >= 0xe0 && lead <= 0xef) {
            rest = 2;
            if (lead == 0xe0) low = 0xa0;
            if (lead == 0xed) high = 0x9f;
        } else if (lead >= 0xf0 && lead <= 0xf4) {
            rest = 3;
            if (lead == 0xf0) low = 0x90;
            if (lead == 0xf4) high = 0x8f;
        } else {
            return false;
        }
        if (rest > s.size() - i) return false;
        const auto first = static_cast<u8>(s[i++]);
        if (first < low || first > high) return false;
        for (unsigned j = 1; j < rest; ++j) {
            const auto b = static_cast<u8>(s[i++]);
            if (b < 0x80 || b > 0xbf) return false;
        }
    }
    return true;
}

const char* pattern_error(SV s) noexcept {
    if (s.empty()) return "empty pattern";
    if (s.size() > max_length) return "pattern exceeds 4096 bytes";
    if (!valid_utf8(s)) return "invalid UTF-8";
    return nullptr;
}

[[noreturn]] void line_error(u64 line, const char* reason) {
    throw UsageError("--pattern-file:" + std::to_string(line) + ": " + reason);
}

// Đọc nhị phân để phân biệt CRLF với CR đứng riêng, kể cả dòng cuối.
void read_pattern_file(const Text& path, Vec<Text>& input) {
    auto* mem = dynamic_cast<BudgetResource*>(input.get_allocator().resource());
    if (!mem) throw InternalError("pattern file: missing budget");
    if (path.find('\0') != Text::npos) throw UsageError("--pattern-file: NUL in path");
    // Hạch toán đối tượng tạm ngoài PMR; chuỗi dùng cùng resource.
    BudgetResource::Hold objects(*mem, sizeof(std::filesystem::path) +
                                       sizeof(std::ifstream) + sizeof(Text));
    const auto fail = [&path](const char* reason) {
        throw IoError("--pattern-file " + std::string(path.data(), path.size()) + ": " + reason);
    };
    std::filesystem::path native;
    try {
        native = std::filesystem::u8path(path.begin(), path.end());
    } catch (const std::filesystem::filesystem_error&) {
        fail("invalid file path");
    }
    std::error_code ec;
    if (!std::filesystem::is_regular_file(native, ec) || ec) fail("not a readable regular file");
    std::ifstream file(native, std::ios::binary);
    if (!file) fail("cannot open");
    Text line(mem);
    u64 number = 1;
    const auto finish = [&](bool has_lf) {
        if (has_lf && !line.empty() && line.back() == '\r') line.pop_back();
        if (number == 1 && line.size() >= 3 &&
            static_cast<u8>(line[0]) == 0xef && static_cast<u8>(line[1]) == 0xbb &&
            static_cast<u8>(line[2]) == 0xbf) line.erase(0, 3);
        validate_pattern(SV(line.data(), line.size()), number);
        if (input.size() >= max_patterns) line_error(number, "too many patterns (maximum 10000)");
        input.emplace_back(line.data(), line.size());
        line.clear();
        ++number;
    };
    char ch;
    while (file.get(ch)) {
        if (ch == '\n') {
            finish(true);
        } else {
            // Giới hạn dòng thô: 4096 byte + BOM đầu tệp + CR tiềm năng.
            const std::size_t cap = max_length + (number == 1 ? 4u : 1u);
            if (line.size() >= cap) line_error(number, "pattern exceeds 4096 bytes");
            line.push_back(ch);
        }
    }
    if (file.bad() || !file.eof()) fail("read failed");
    if (!line.empty()) finish(false); // LF cuối không tạo mẫu rỗng giả
}

} // namespace

void validate_pattern(SV pattern, u64 line) {
    if (const char* reason = pattern_error(pattern)) {
        if (line != 0) line_error(line, reason);
        throw UsageError(std::string("--pattern: ") + reason);
    }
}

PatternSet load_patterns(Config& cfg, BudgetResource& mem) {
    if (cfg.cli_patterns.get_allocator().resource() != &mem ||
        cfg.pattern_file.get_allocator().resource() != &mem || cfg.max_memory != mem.limit())
        throw InternalError("patterns: mixed budgets");
    if (cfg.cli_patterns.size() > max_patterns) throw UsageError("--pattern: too many patterns");
    for (std::size_t i = 0; i < cfg.cli_patterns.size(); ++i) {
        const auto& s = cfg.cli_patterns[i];
        if (const char* reason = pattern_error(SV(s.data(), s.size())))
            throw UsageError("--pattern #" + std::to_string(i + 1) + ": " + reason);
    }
    BudgetResource::Hold local(mem, sizeof(Vec<Text>));
    Vec<Text> input(std::move(cfg.cli_patterns));
    if (!cfg.pattern_file.empty()) read_pattern_file(cfg.pattern_file, input);
    if (input.empty()) throw UsageError("--pattern/--pattern-file: no patterns");
    return index_patterns(mem, std::move(input), cfg.ignore_case);
}

} // namespace psearch::patterns
