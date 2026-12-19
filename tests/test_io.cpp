#include "psearch/io/batch_reader.hpp"
#include "psearch/io/geometry.hpp"

#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <stdexcept>
#include <string>

namespace {

int g_failed = 0;

void check(bool cond, const std::string& msg) {
    if (!cond) {
        std::cerr << "[FAIL] " << msg << '\n';
        ++g_failed;
    } else {
        std::cout << "[PASS] " << msg << '\n';
    }
}

std::filesystem::path write_temp_file(const std::string& name, const std::string& content) {
    auto p = std::filesystem::temp_directory_path() / name;
    std::ofstream out(p, std::ios::binary | std::ios::trunc);
    out.write(content.data(), static_cast<std::streamsize>(content.size()));
    out.close();
    return p;
}

} // namespace

int main() {
    using namespace psearch::io;

    // 1. Kiểm tra geometry: tệp rỗng, khối cuối ngắn và tránh tràn số u64
    {
        auto empty = compute_chunk_geometry(0, 0, 16, 4);
        check(empty.owner_begin == 0 && empty.owner_end == 0 && empty.read_end == 0,
              "geometry empty file");

        auto short_tail = compute_chunk_geometry(10, 6, 8, 4);
        check(short_tail.owner_begin == 6 && short_tail.owner_end == 10 && short_tail.read_end == 10,
              "geometry short tail");

        constexpr std::uint64_t max_u64 = UINT64_MAX;
        auto near_max = compute_chunk_geometry(max_u64, max_u64 - 5, 100, 4);
        check(near_max.owner_begin == max_u64 - 5 && near_max.owner_end == max_u64 && near_max.read_end == max_u64,
              "geometry near u64 max");
    }

    // 2. Kiểm tra BatchReader: lô một khối với mẫu cắt biên + advance + overlap
    const auto path = write_temp_file("psearch_test_io.bin", "0123ABCD89");
    {
        // pattern "ABCD" dài 4 => overlap = 3; batch_capacity = 6
        BatchReader reader(path, 6, 3);
        check(reader.advance(), "batch 1 advance");
        auto b1 = reader.current();
        std::string s1(reinterpret_cast<const char*>(b1.data), b1.size);
        check(s1 == "0123AB" && b1.file_offset == 0 && b1.overlap_prefix == 0,
              "batch 1 content");

        check(reader.advance(), "batch 2 advance");
        auto b2 = reader.current();
        std::string s2(reinterpret_cast<const char*>(b2.data), b2.size);
        check(s2 == "3ABCD89" && b2.file_offset == 3 && b2.overlap_prefix == 3,
              "batch 2 keeps overlap");
        check(s2.find("ABCD") != std::string::npos,
              "pattern crossing boundary found in batch 2");

        check(!reader.advance(), "batch 3 eof");

        // 3. Kiểm tra rewind_to
        reader.rewind_to(4);
        check(reader.advance(), "advance after rewind_to(4)");
        auto b3 = reader.current();
        std::string s3(reinterpret_cast<const char*>(b3.data), b3.size);
        check(s3 == "ABCD89" && b3.file_offset == 4 && b3.overlap_prefix == 0,
              "rewind_to reads from offset 4");
    }

    // 4. Kiểm tra phát hiện tệp thay đổi qua FileStamp
    {
        BatchReader reader(path, 4, 2);
        {
            std::ofstream mutate(path, std::ios::binary | std::ios::app);
            mutate << "X";
        }
        bool threw = false;
        try {
            reader.verify_unchanged();
        } catch (const std::runtime_error&) {
            threw = true;
        }
        check(threw, "detect file modification via FileStamp");
    }

    std::error_code ec;
    std::filesystem::remove(path, ec);

    return (g_failed == 0) ? 0 : 1;
}