#pragma once
#include "check.hpp"
#include "psearch/psearch_data.hpp"
#include <fstream>
#include <iostream>
#include <random>

namespace test {
namespace fs = std::filesystem;
using namespace psearch;
struct Dir {
    fs::path path;
    Dir() {
        std::random_device seed;
        for (int i = 0; i < 64; ++i) {
            path = fs::temp_directory_path() / ("ps-test-" + std::to_string(seed()));
            if (fs::create_directory(path)) return;
        }
        throw std::runtime_error("could not create temp test directory");
    }
    ~Dir() {
        std::error_code ec;
        fs::remove_all(path, ec);
    }
    Dir(const Dir&) = delete;
    Dir& operator=(const Dir&) = delete;
};
inline void put(const fs::path& path, const std::string& data) {
    std::ofstream f(path, std::ios::binary);
    f.write(data.data(), static_cast<std::streamsize>(data.size()));
    f.close();
    REQUIRE(f.good());
}
inline std::string get(const fs::path& path) {
    std::ifstream f(path, std::ios::binary);
    REQUIRE(f.good());
    return std::string(std::istreambuf_iterator<char>(f), std::istreambuf_iterator<char>());
}
inline PatternSet patterns_of(BudgetResource& mem, const std::vector<std::string>& words,
                              bool ignore = false) {
    Vec<Text> raw(&mem);
    for (const auto& word : words)
        raw.emplace_back(word.data(), word.size());
    return index_patterns(mem, std::move(raw), ignore);
}
inline int run(void (*f)()) {
    try {
        f();
        return 0;
    } catch (const std::exception& e) {
        std::cerr << e.what() << '\n';
        return 1;
    }
}
} // namespace test