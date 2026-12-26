#include "psearch/io/batch_reader.hpp"
#include "psearch/io/geometry.hpp"

#include <algorithm>
#include <chrono>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <functional>
#include <iostream>
#include <set>
#include <stdexcept>
#include <string>
#include <vector>

namespace {

int g_passed = 0;
int g_failed = 0;

void check(bool cond, const std::string& msg) {
    if (!cond) {
        std::cerr << "[FAIL] " << msg << '\n';
        ++g_failed;
    } else {
        std::cout << "[PASS] " << msg << '\n';
        ++g_passed;
    }
}

// Kiểm tra fn ném đúng loại ngoại lệ E (ngoại lệ khác loại hoặc không ném đều là FAIL).
template <typename E>
void check_throws(const std::function<void()>& fn, const std::string& msg) {
    bool ok = false;
    try {
        fn();
    } catch (const E&) {
        ok = true;
    } catch (...) {
        ok = false;
    }
    check(ok, msg);
}

void check_no_throw(const std::function<void()>& fn, const std::string& msg) {
    bool ok = true;
    try {
        fn();
    } catch (const std::exception& e) {
        std::cerr << "        unexpected exception: " << e.what() << '\n';
        ok = false;
    } catch (...) {
        ok = false;
    }
    check(ok, msg);
}

std::filesystem::path write_temp_file(const std::string& name, const std::string& content) {
    auto p = std::filesystem::temp_directory_path() / name;
    std::ofstream out(p, std::ios::binary | std::ios::trunc);
    out.write(content.data(), static_cast<std::streamsize>(content.size()));
    out.close();
    return p;
}

void remove_quietly(const std::filesystem::path& p) {
    std::error_code ec;
    std::filesystem::remove(p, ec);
}

std::string view_str(const psearch::io::BatchView& v) {
    return std::string(reinterpret_cast<const char*>(v.data), v.size);
}

// Vị trí tuyệt đối của mọi lần xuất hiện needle trong haystack (tìm ngây thơ, cho phép chồng lấn).
std::set<std::uint64_t> naive_find_all(const std::string& haystack, const std::string& needle) {
    std::set<std::uint64_t> out;
    if (needle.empty() || needle.size() > haystack.size()) {
        return out;
    }
    for (std::size_t i = 0; i + needle.size() <= haystack.size(); ++i) {
        if (haystack.compare(i, needle.size(), needle) == 0) {
            out.insert(static_cast<std::uint64_t>(i));
        }
    }
    return out;
}

// Quét toàn bộ tệp qua BatchReader (overlap = |needle| - 1), gom vị trí khớp tuyệt đối.
// Đồng thời kiểm tra bất biến: phần giao đúng bằng đuôi lô trước và các lô liền mạch.
std::set<std::uint64_t> scan_with_reader(const std::filesystem::path& path,
                                         const std::string& needle,
                                         std::size_t batch_capacity,
                                         bool& invariants_ok,
                                         std::size_t& batches) {
    using namespace psearch::io;
    std::set<std::uint64_t> out;
    invariants_ok = true;
    batches = 0;
    const std::size_t overlap = needle.empty() ? 0 : needle.size() - 1;
    BatchReader reader(path, batch_capacity, overlap);
    std::string prev;
    std::uint64_t prev_end = 0;
    while (reader.advance()) {
        ++batches;
        const BatchView v = reader.current();
        const std::string s = view_str(v);
        // Lô mới bắt đầu tại prev_end - overlap_prefix và phần giao = đuôi lô trước.
        if (v.file_offset + v.overlap_prefix != prev_end) invariants_ok = false;
        if (v.overlap_prefix > prev.size()) invariants_ok = false;
        else if (s.compare(0, v.overlap_prefix, prev, prev.size() - v.overlap_prefix,
                           v.overlap_prefix) != 0) invariants_ok = false;
        for (std::uint64_t pos : naive_find_all(s, needle)) {
            out.insert(v.file_offset + pos);
        }
        prev = s;
        prev_end = v.file_offset + v.size;
    }
    if (prev_end != reader.file_size() || !reader.eof()) invariants_ok = false;
    return out;
}

void test_geometry() {
    using namespace psearch::io;
    constexpr std::uint64_t max_u64 = UINT64_MAX;

    // --- Các test gốc ---
    auto empty = compute_chunk_geometry(0, 0, 16, 4);
    check(empty.owner_begin == 0 && empty.owner_end == 0 && empty.read_end == 0,
          "geometry empty file");

    auto short_tail = compute_chunk_geometry(10, 6, 8, 4);
    check(short_tail.owner_begin == 6 && short_tail.owner_end == 10 && short_tail.read_end == 10,
          "geometry short tail");

    auto near_max = compute_chunk_geometry(max_u64, max_u64 - 5, 100, 4);
    check(near_max.owner_begin == max_u64 - 5 && near_max.owner_end == max_u64 &&
              near_max.read_end == max_u64,
          "geometry near u64 max");

    // --- Ràng buộc C > L ---
    check_throws<std::invalid_argument>([] { compute_chunk_geometry(100, 0, 4, 4); },
                                        "geometry throws when C == L");
    check_throws<std::invalid_argument>([] { compute_chunk_geometry(100, 0, 3, 4); },
                                        "geometry throws when C < L");
    check_throws<std::invalid_argument>([] { compute_chunk_geometry(0, 0, 0, 0); },
                                        "geometry throws when C == 0 (even for empty file)");
    check_no_throw([] { compute_chunk_geometry(100, 0, 5, 4); }, "geometry accepts C == L + 1");

    // --- L == 0: không có overlap ---
    auto l0 = compute_chunk_geometry(100, 10, 8, 0);
    check(l0.owner_begin == 10 && l0.owner_end == 18 && l0.read_begin == 10 && l0.read_end == 18,
          "geometry L == 0 has no overlap");
    auto l1 = compute_chunk_geometry(100, 10, 8, 1);
    check(l1.read_end == 18, "geometry L == 1 has no overlap");

    // --- Khối giữa có overlap đầy đủ, khối gần cuối bị kẹp ---
    auto mid = compute_chunk_geometry(100, 16, 16, 5);
    check(mid.owner_begin == 16 && mid.owner_end == 32 && mid.read_end == 36,
          "geometry middle chunk reads L - 1 extra bytes");
    auto clamp = compute_chunk_geometry(34, 16, 16, 5);
    check(clamp.owner_end == 32 && clamp.read_end == 34,
          "geometry overlap clamped to N");
    auto exact = compute_chunk_geometry(32, 16, 16, 5);
    check(exact.owner_end == 32 && exact.read_end == 32 && exact.owner_size() == 16,
          "geometry last chunk exactly C bytes, no overlap");

    // --- s >= N ---
    auto past = compute_chunk_geometry(10, 10, 8, 4);
    check(past.empty() && past.owner_begin == 10 && past.read_end == 10,
          "geometry start == N gives empty chunk");
    auto beyond = compute_chunk_geometry(10, 1000, 8, 4);
    check(beyond.empty() && beyond.owner_begin == 10 && beyond.read_end == 10,
          "geometry start > N gives empty chunk clamped to N");

    // --- Biên u64 ---
    auto huge_c = compute_chunk_geometry(max_u64, 1, max_u64, 3);
    check(huge_c.owner_begin == 1 && huge_c.owner_end == max_u64 && huge_c.read_end == max_u64,
          "geometry C == UINT64_MAX does not overflow");
    auto huge_l = compute_chunk_geometry(max_u64, 0, max_u64, max_u64 - 1);
    check(huge_l.owner_end == max_u64 && huge_l.read_end == max_u64,
          "geometry L == UINT64_MAX - 1 does not overflow");
    auto huge_ov = compute_chunk_geometry(max_u64, max_u64 - 20, 10, 9);
    check(huge_ov.owner_end == max_u64 - 10 && huge_ov.read_end == max_u64 - 2,
          "geometry overlap near u64 max");
    auto last_byte = compute_chunk_geometry(max_u64, max_u64 - 1, 2, 1);
    check(last_byte.owner_begin == max_u64 - 1 && last_byte.owner_end == max_u64 &&
              last_byte.owner_size() == 1,
          "geometry single last byte at u64 max");

    // --- count_chunks ---
    check(count_chunks(0, 8) == 0, "count_chunks N == 0");
    check(count_chunks(1, 8) == 1, "count_chunks N == 1");
    check(count_chunks(16, 8) == 2, "count_chunks N multiple of C");
    check(count_chunks(17, 8) == 3, "count_chunks N not multiple of C");
    check(count_chunks(max_u64, max_u64) == 1, "count_chunks N == C == UINT64_MAX");
    check(count_chunks(max_u64, 2) == max_u64 / 2 + 1, "count_chunks near u64 max no overflow");
    check(count_chunks(max_u64, 1) == max_u64, "count_chunks C == 1");
    check_throws<std::invalid_argument>([] { count_chunks(10, 0); }, "count_chunks throws on C == 0");

    // --- compute_chunk_geometry_at ---
    auto at = compute_chunk_geometry_at(100, 2, 16, 5);
    check(at.owner_begin == 32 && at.owner_end == 48 && at.read_end == 52,
          "geometry_at chunk index 2");
    check_throws<std::out_of_range>([] { compute_chunk_geometry_at(max_u64, max_u64, 2, 1); },
                                    "geometry_at throws when index * C overflows");

    // --- Phủ kín và không chồng lấn: các khoảng sở hữu ghép lại đúng [0, N) ---
    bool cover_ok = true;
    for (std::uint64_t N = 0; N <= 40 && cover_ok; ++N) {
        for (std::uint64_t C = 1; C <= 9 && cover_ok; ++C) {
            for (std::uint64_t L = 0; L < C && cover_ok; ++L) {
                const std::uint64_t k = count_chunks(N, C);
                std::uint64_t expect_begin = 0;
                for (std::uint64_t i = 0; i < k; ++i) {
                    const auto g = compute_chunk_geometry_at(N, i, C, L);
                    const std::uint64_t ov = (L > 0) ? L - 1 : 0;
                    const std::uint64_t want_read_end = std::min<std::uint64_t>(g.owner_end + ov, N);
                    if (g.owner_begin != expect_begin || g.owner_end <= g.owner_begin ||
                        g.owner_end > N || g.read_begin != g.owner_begin ||
                        g.read_end != want_read_end) {
                        cover_ok = false;
                        break;
                    }
                    expect_begin = g.owner_end;
                }
                if (expect_begin != N) cover_ok = false;
                if (!compute_chunk_geometry_at(N, k, C, L).empty()) cover_ok = false;
            }
        }
    }
    check(cover_ok, "geometry owner ranges tile [0, N) exactly for N<=40, C<=9, L<C");
}

void test_reader_basic() {
    using namespace psearch::io;

    // Test gốc: lô một khối với mẫu cắt biên + advance + overlap
    const auto path = write_temp_file("psearch_test_io.bin", "0123ABCD89");
    {
        // pattern "ABCD" dài 4 => overlap = 3; batch_capacity = 6
        BatchReader reader(path, 6, 3);
        check(!reader.eof(), "reader not eof right after open");
        check(reader.advance(), "batch 1 advance");
        auto b1 = reader.current();
        std::string s1 = view_str(b1);
        check(s1 == "0123AB" && b1.file_offset == 0 && b1.overlap_prefix == 0,
              "batch 1 content");

        check(reader.advance(), "batch 2 advance");
        auto b2 = reader.current();
        std::string s2 = view_str(b2);
        check(s2 == "3ABCD89" && b2.file_offset == 3 && b2.overlap_prefix == 3,
              "batch 2 keeps overlap");
        check(s2.find("ABCD") != std::string::npos,
              "pattern crossing boundary found in batch 2");
        check(reader.eof(), "reader eof after last batch");

        check(!reader.advance(), "batch 3 eof");
        check(view_str(reader.current()) == "3ABCD89",
              "buffer unchanged after advance() returns false");

        // rewind_to
        const std::uint8_t* buf_before = reader.current().data;
        reader.rewind_to(4);
        check(reader.current().size == 0 && reader.current().file_offset == 4,
              "rewind_to(4) clears batch");
        check(reader.advance(), "advance after rewind_to(4)");
        auto b3 = reader.current();
        std::string s3 = view_str(b3);
        check(s3 == "ABCD89" && b3.file_offset == 4 && b3.overlap_prefix == 0,
              "rewind_to reads from offset 4");
        check(b3.data == buf_before, "rewind_to reuses buffer (no reallocation)");

        // rewind_to(0)
        reader.rewind_to(0);
        check(!reader.eof() && reader.position() == 0, "rewind_to(0) resets position");
        check(reader.advance() && view_str(reader.current()) == "0123AB" &&
                  reader.current().overlap_prefix == 0,
              "advance after rewind_to(0) reads first batch again");
        check(reader.current().data == buf_before, "rewind_to(0) reuses buffer");

        // rewind_to(file_size)
        reader.rewind_to(reader.file_size());
        check(reader.eof() && reader.current().size == 0 &&
                  reader.current().file_offset == reader.file_size(),
              "rewind_to(file_size) is eof with empty batch");
        check(!reader.advance(), "advance after rewind_to(file_size) returns false");

        // rewind_to vượt quá kích thước tệp
        check_throws<std::out_of_range>([&] { reader.rewind_to(reader.file_size() + 1); },
                                        "rewind_to(file_size + 1) throws out_of_range");
        check_throws<std::out_of_range>([&] { reader.rewind_to(UINT64_MAX); },
                                        "rewind_to(UINT64_MAX) throws out_of_range");

        // reset()
        reader.reset();
        check(reader.position() == 0 && reader.current().size == 0, "reset() returns to offset 0");
        check(reader.advance() && view_str(reader.current()) == "0123AB",
              "advance after reset() reads first batch");
        check(reader.current().data == buf_before, "reset() reuses buffer");
    }
    remove_quietly(path);
}

void test_reader_edge_files() {
    using namespace psearch::io;

    // Tệp 0 byte
    const auto p0 = write_temp_file("psearch_test_io_empty.bin", "");
    {
        BatchReader reader(p0, 8, 3);
        check(reader.file_size() == 0, "empty file: file_size == 0");
        check(reader.eof(), "empty file: eof right after open");
        check(!reader.advance(), "empty file: advance returns false");
        check(reader.current().size == 0 && reader.current().overlap_prefix == 0,
              "empty file: current() is empty");
        check_no_throw([&] { reader.rewind_to(0); }, "empty file: rewind_to(0) ok");
        check_throws<std::out_of_range>([&] { reader.rewind_to(1); },
                                        "empty file: rewind_to(1) throws out_of_range");
        check_no_throw([&] { reader.reset(); }, "empty file: reset() ok");
        check(!reader.advance(), "empty file: advance after reset still false");
    }
    remove_quietly(p0);

    // Tệp 1 byte
    const auto p1 = write_temp_file("psearch_test_io_one.bin", "Z");
    {
        BatchReader reader(p1, 4, 3);
        check(reader.file_size() == 1, "1-byte file: file_size == 1");
        check(reader.advance(), "1-byte file: first advance");
        auto v = reader.current();
        check(view_str(v) == "Z" && v.file_offset == 0 && v.overlap_prefix == 0,
              "1-byte file: content");
        check(reader.eof() && !reader.advance(), "1-byte file: second advance is eof");
        reader.rewind_to(1);
        check(!reader.advance(), "1-byte file: rewind_to(1) then advance is eof");
        check_throws<std::out_of_range>([&] { reader.rewind_to(2); },
                                        "1-byte file: rewind_to(2) throws out_of_range");
    }
    {
        // batch_capacity == 1, overlap lớn hơn dữ liệu
        BatchReader reader(p1, 1, 10);
        check(reader.advance() && view_str(reader.current()) == "Z",
              "1-byte file: capacity 1 with large overlap");
        check(!reader.advance(), "1-byte file: capacity 1 then eof");
    }
    remove_quietly(p1);

    // Tham số / đường dẫn không hợp lệ
    const auto missing = std::filesystem::temp_directory_path() / "psearch_test_io_missing.bin";
    remove_quietly(missing);
    check_throws<std::runtime_error>([&] { BatchReader r(missing, 4, 1); },
                                     "open missing file throws runtime_error");
    check_throws<std::runtime_error>(
        [] { BatchReader r(std::filesystem::temp_directory_path(), 4, 1); },
        "open directory throws runtime_error (not a regular file)");
    const auto pz = write_temp_file("psearch_test_io_zero.bin", "abc");
    check_throws<std::invalid_argument>([&] { BatchReader r(pz, 0, 1); },
                                        "batch_capacity == 0 throws invalid_argument");
    remove_quietly(pz);
}

void test_reader_pattern_positions() {
    using namespace psearch::io;

    struct Case {
        std::string name;
        std::string content;
        std::string needle;
        std::size_t capacity;
    };

    std::string long_text;
    for (int i = 0; i < 50; ++i) long_text += "xyzPATTERNab";
    long_text = "PATTERN" + long_text + "PATTERN";

    const std::vector<Case> cases = {
        {"pattern at file start", "ABCDxxxxxxxxxxxx", "ABCD", 5},
        {"pattern at file end", "xxxxxxxxxxxxABCD", "ABCD", 5},
        {"pattern at start and end", "ABCDxxxxxxxxABCD", "ABCD", 6},
        {"whole file is pattern", "ABCD", "ABCD", 5},
        {"pattern spans many batches (capacity 2 < L)", "..HELLOWORLD..", "HELLOWORLD", 2},
        {"pattern spans many batches (capacity 1)", "aHELLOb", "HELLO", 1},
        {"overlapping matches across boundaries", "aaaaaaaaaaaaaaaaaaaaa", "aaa", 4},
        {"repeated pattern, small batches", long_text, "PATTERN", 5},
        {"repeated pattern, batch == L", long_text, "PATTERN", 7},
        {"repeated pattern, large batch", long_text, "PATTERN", 4096},
        {"single-byte pattern (overlap 0)", "abcabcabca", "a", 3},
    };

    int idx = 0;
    for (const auto& c : cases) {
        const auto p = write_temp_file("psearch_test_io_pat_" + std::to_string(idx++) + ".bin",
                                       c.content);
        bool inv = false;
        std::size_t batches = 0;
        const auto expected = naive_find_all(c.content, c.needle);
        const auto got = scan_with_reader(p, c.needle, c.capacity, inv, batches);
        check(got == expected && !expected.empty(),
              c.name + ": all " + std::to_string(expected.size()) + " matches found (" +
                  std::to_string(batches) + " batches)");
        check(inv, c.name + ": overlap invariants hold");
        remove_quietly(p);
    }

    // Kiểm tra chi tiết: mẫu vắt qua 3+ lô liên tiếp
    {
        const auto p = write_temp_file("psearch_test_io_span.bin", "..HELLOWORLD..");
        BatchReader reader(p, 3, 9); // L = 10 => overlap 9, capacity 3
        std::vector<std::string> windows;
        while (reader.advance()) windows.push_back(view_str(reader.current()));
        // HELLOWORLD nằm ở [2, 12): cần ít nhất 4 lô (12 / 3) trước khi thấy đủ mẫu.
        std::size_t first_seen = windows.size();
        for (std::size_t i = 0; i < windows.size(); ++i) {
            if (windows[i].find("HELLOWORLD") != std::string::npos) {
                first_seen = i;
                break;
            }
        }
        check(windows.size() == 5 && first_seen == 3,
              "pattern spanning 4 consecutive batches is visible once accumulated");
        check(!windows.empty() && windows.back() == "ELLOWORLD..",
              "last window = overlap_size (9) tail + short final read (2)");
        remove_quietly(p);
    }
}

void test_file_stamp() {
    using namespace psearch::io;

    // Test gốc: append làm thay đổi kích thước
    const auto path = write_temp_file("psearch_test_io_stamp.bin", "0123ABCD89");
    {
        BatchReader reader(path, 4, 2);
        const FileStamp s0 = reader.initial_stamp();
        check(s0.size == 10, "FileStamp records initial size");
        check_no_throw([&] { reader.verify_unchanged(); }, "verify_unchanged passes on untouched file");
        check(reader.advance(), "advance before modification");
        {
            std::ofstream mutate(path, std::ios::binary | std::ios::app);
            mutate << "X";
        }
        bool threw = false;
        std::string what;
        try {
            reader.verify_unchanged();
        } catch (const std::runtime_error& e) {
            threw = true;
            what = e.what();
        }
        check(threw, "detect file modification via FileStamp");
        check(what.find("10") != std::string::npos && what.find("11") != std::string::npos,
              "change message reports old/new size (" + what + ")");
        check_throws<std::runtime_error>([&] { reader.advance(); },
                                         "advance throws after file grew");
        check_throws<std::runtime_error>([&] { reader.rewind_to(0); },
                                         "rewind_to throws after file grew");
        check_throws<std::out_of_range>([&] { reader.rewind_to(1000); },
                                        "rewind_to out of range still reports out_of_range");
        check(reader.initial_stamp() == s0, "initial_stamp is immutable");
    }
    remove_quietly(path);

    // Cắt ngắn tệp
    const auto p2 = write_temp_file("psearch_test_io_stamp2.bin", "0123456789");
    {
        BatchReader reader(p2, 4, 1);
        { std::ofstream trunc(p2, std::ios::binary | std::ios::trunc); trunc << "01"; }
        check_throws<std::runtime_error>([&] { reader.advance(); },
                                         "advance throws after file truncated");
    }
    remove_quietly(p2);

    // Cùng kích thước, chỉ đổi last_write_time (đặt tường minh, không phụ thuộc độ phân giải mtime)
    const auto p3 = write_temp_file("psearch_test_io_stamp3.bin", "abcdef");
    {
        BatchReader reader(p3, 4, 1);
        std::error_code ec;
        const auto t = std::filesystem::last_write_time(p3, ec);
        if (!ec) std::filesystem::last_write_time(p3, t + std::chrono::hours(1), ec);
        if (ec) {
            std::cout << "[SKIP] cannot set last_write_time: " << ec.message() << '\n';
        } else {
            bool threw = false;
            std::string what;
            try {
                reader.verify_unchanged();
            } catch (const std::runtime_error& e) {
                threw = true;
                what = e.what();
            }
            check(threw && what.find("last_write_time") != std::string::npos,
                  "detect same-size change via last_write_time");
        }
        FileStamp a{6, t};
        FileStamp b{6, t};
        FileStamp c{7, t};
        check(a == b && !(a != b) && a != c, "FileStamp equality operators");
    }
    remove_quietly(p3);
}

} // namespace

int main() {
    try {
        test_geometry();
        test_reader_basic();
        test_reader_edge_files();
        test_reader_pattern_positions();
        test_file_stamp();
    } catch (const std::exception& e) {
        std::cerr << "[FAIL] unexpected exception: " << e.what() << '\n';
        ++g_failed;
    } catch (...) {
        std::cerr << "[FAIL] unexpected unknown exception\n";
        ++g_failed;
    }

    std::cout << "\n==== test_io summary: " << g_passed << " passed, " << g_failed
              << " failed, " << (g_passed + g_failed) << " total ====\n";
    std::cout << (g_failed == 0 ? "[PASS] ALL TESTS PASSED" : "[FAIL] SOME TESTS FAILED") << '\n';
    return (g_failed == 0) ? 0 : 1;
}
