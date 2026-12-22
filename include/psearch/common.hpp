#pragma once

#include "psearch/errors.hpp"
#include <algorithm>
#include <array>
#include <chrono>
#include <climits>
#include <cstddef>
#include <cstdint>
#include <ios>
#include <iterator>
#include <limits>
#include <memory_resource>
#include <string_view>
#include <utility>
#include <vector>

namespace psearch {

using u8 = std::uint8_t;
using u16 = std::uint16_t;
using u32 = std::uint32_t;
using u64 = std::uint64_t;
using i64 = std::int64_t;
using Text = std::pmr::string;
template <class T> using Vec = std::pmr::vector<T>;
using FoldTable = std::array<u8, 256>;
using Clock = std::chrono::steady_clock;
constexpr u32 max_patterns = 10'000, max_length = 4'096;
constexpr u32 no_uid = std::numeric_limits<u32>::max();
constexpr u64 mib = u64{1} << 20, default_memory = u64{2} << 30;
constexpr u64 rk_base = 257, rk_mod = 1'000'000'007;
static_assert(CHAR_BIT == 8 && sizeof(void*) == 8 && sizeof(std::size_t) == 8);
static_assert(std::numeric_limits<std::streamoff>::digits >= 63);
static_assert(u64{max_patterns} * max_length + 1 < no_uid);
static_assert(max_length - 1 <= std::numeric_limits<u16>::max());
static_assert(rk_mod - 1 <= std::numeric_limits<u32>::max());

inline u64 checked_add(u64 a, u64 b) {
    if (b > std::numeric_limits<u64>::max() - a) throw UsageError("size addition overflow");
    return a + b;
}
inline u64 checked_mul(u64 a, u64 b) {
    if (a && b > std::numeric_limits<u64>::max() / a) throw UsageError("size product overflow");
    return a * b;
}
inline i64 loop_bound(u64 n) {
    if (n > static_cast<u64>(std::numeric_limits<i64>::max())) throw UsageError("loop bound");
    return static_cast<i64>(n);
}
inline double seconds(Clock::time_point a, Clock::time_point b) {
    return std::chrono::duration<double>(b - a).count();
}

// Cấm bản sao ngầm của các chủ sở hữu: PMR có thể dùng resource mặc định khi sao chép.
struct Owner {
    Owner() = default;
    Owner(Owner&&) = default;
    Owner& operator=(Owner&&) = default;
    Owner(const Owner&) = delete;
    Owner& operator=(const Owner&) = delete;
};

} // namespace psearch
