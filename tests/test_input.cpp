#include "support.hpp"
#include "psearch/cli.hpp"
#include "psearch/patterns.hpp"
#include "psearch/engine/session.hpp"
using namespace psearch;
namespace {
struct NoDefaultPmr {
    std::pmr::memory_resource* old = std::pmr::set_default_resource(std::pmr::null_memory_resource());
    ~NoDefaultPmr() { std::pmr::set_default_resource(old); }
};
bool valid_utf8(std::string_view s) noexcept {
    for (std::size_t i = 0; i < s.size();) {
        const auto c = static_cast<u8>(s[i++]);
        if (c < 0x80) continue;
        unsigned need = 0;
        u32 cp = 0;
        u32 min_cp = 0;
        if ((c & 0xe0) == 0xc0) {
            need = 1;
            cp = static_cast<u32>(c & 0x1f);
            min_cp = 0x80;
        } else if ((c & 0xf0) == 0xe0) {
            need = 2;
            cp = static_cast<u32>(c & 0x0f);
            min_cp = 0x800;
        } else if ((c & 0xf8) == 0xf0) {
            need = 3;
            cp = static_cast<u32>(c & 0x07);
            min_cp = 0x10000;
        } else {
            return false;
        }
        if (need > s.size() - i) return false;
        while (need--) {
            const auto next = static_cast<u8>(s[i++]);
            if ((next & 0xc0) != 0x80) return false;
            cp = (cp << 6) | static_cast<u32>(next & 0x3f);
        }
        if (cp < min_cp || cp > 0x10ffff || (cp >= 0xd800 && cp <= 0xdfff)) return false;
    }
    return true;
}
void run() {
    REQUIRE(valid_utf8(u8"😀\U0010ffffĐđ"));
    REQUIRE(valid_utf8(std::string_view("A\0b", 3)));
    for (auto invalid : {"\x80", "\xc0\x80", "\xc2", "\xe0\x9f\xbf", "\xed\xa0\x80", "\xf0\x8f\xa0\xa0",
                         "\xf5\x80\x80\x80"})
        REQUIRE(!valid_utf8(invalid));
    test::Dir dir;
    auto input = (dir.path / "in").string();
    auto file = (dir.path / "words").string();
    test::put(input, "A--max-memoryA");
    test::put(file, "\xef\xbb\xbf"
                    "a\r\nA");
    // Mọi cấu trúc PMR bắt buộc phải dùng đúng ngân sách. Bản sao PMR ngầm sẽ lỗi.
    NoDefaultPmr no_default;
    for (auto algo : {"kmp", "rabin-karp", "aho-corasick"}) {
        std::vector<std::string> args{"psearch",
                                      "--input",
                                      input,
                                      "--pattern-file",
                                      file,
                                      "--mode",
                                      "seq",
                                      "-p",
                                      "--max-memory",
                                      "--pattern",
                                      "A",
                                      "--ignore-case",
                                      "--max-memory",
                                      "131072",
                                      "--threads",
                                      "4",
                                      "--output",
                                      (dir.path / algo).string(),
                                      "--algo",
                                      algo};
        std::vector<char*> argv;
        for (auto& arg : args)
            argv.push_back(arg.data());
        int argc = static_cast<int>(args.size());
        REQUIRE(cli::parse_memory_limit(argc, argv.data()) == 131072);
        BudgetResource mem(131072);
        {
            auto c = cli::parse_args(argc, argv.data(), mem);
            cli::validate_config(c);
            auto ps = patterns::load_patterns(c, mem);
            REQUIRE(ps.original.size() == 4 && ps.U() == 2);
            REQUIRE(ps.original[0] == "--max-memory" && ps.original[1] == "A");
            REQUIRE(ps.ids_start[1] == 1 && ps.ids_start[2] == 4);
            REQUIRE(ps.original[0].get_allocator().resource() == &mem);
            const auto [report, total] = engine::run_session(c, ps, mem, Clock::now());
            REQUIRE(report.threads_actual == 1);
            REQUIRE(total == 10); // 'A' ở hai đầu và 'a' trong --max-memory
            REQUIRE(report.counts.get_allocator().resource() == &mem);
        }
        REQUIRE(mem.live() == 0 && mem.peak() <= mem.limit());
    }
}
} // namespace
int main() {
    return test::run(run);
}