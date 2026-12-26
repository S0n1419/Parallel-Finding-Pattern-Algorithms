#ifndef PSEARCH_SMALL_ORACLE_HPP_INCLUDED
#define PSEARCH_SMALL_ORACLE_HPP_INCLUDED

// Chỉ cho dữ liệu nhỏ trong kiểm thử. Không dùng psearch_data.hpp, PMR,
// PatternSet, norm_table, ChunkView, gộp UID, LPS hay logic chia chunk.
#include <cstddef>
#include <cstdint>
#include <limits>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

namespace oracle {
using Row = std::pair<std::uint64_t, std::uint32_t>; // (offset, ID gốc)
struct Answer {
    std::vector<std::uint64_t> counts;
    std::vector<Row> rows;
};
inline unsigned char fold(char c, bool ignore) noexcept {
    const auto b = static_cast<unsigned char>(c);
    return static_cast<unsigned char>(ignore && b >= 65 && b <= 90 ? b + 32 : b);
}
inline Answer brute_force(const std::string& text, const std::vector<std::string>& originals,
                          bool ignore = false, std::uint64_t base = 0) {
    if (originals.empty() || originals.size() > 10'000)
        throw std::invalid_argument("oracle: invalid number of patterns");
    for (const auto& w : originals)
        if (w.empty()) throw std::invalid_argument("oracle: empty pattern");
    if (!text.empty() && text.size() - 1 > std::numeric_limits<std::uint64_t>::max() - base)
        throw std::invalid_argument("oracle: offset overflow");
    Answer out;
    out.counts.assign(originals.size(), 0);
    for (std::size_t pos = 0; pos < text.size(); ++pos) {
        for (std::size_t id = 0; id < originals.size(); ++id) {
            const auto& word = originals[id];
            if (word.size() > text.size() - pos) continue;
            std::size_t i = 0;
            while (i < word.size() && fold(text[pos + i], ignore) == fold(word[i], ignore))
                ++i;
            if (i == word.size()) {
                ++out.counts[id];
                out.rows.emplace_back(base + pos, static_cast<std::uint32_t>(id));
            }
        }
    }
    return out;
}
} // namespace oracle
#endif