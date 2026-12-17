#pragma once
#include "psearch/psearch_data.hpp"

namespace psearch {
// Tên bên ngoài là giao thức: không chuyển enum thành số thứ tự.
inline constexpr std::array<std::string_view, 3> algo_names = {"kmp", "rabin-karp", "aho-corasick"};
inline constexpr std::array<std::string_view, 2> mode_names = {"seq", "omp"};
inline constexpr std::array<std::string_view, 3> schedule_names = {"static", "dynamic", "guided"};
inline constexpr std::array<std::string_view, 3> format_names = {"table", "csv", "json"};
inline std::string_view name(Algo a) {
    return algo_names.at(static_cast<u8>(a));
}
inline std::string_view name(Mode m) {
    return mode_names.at(static_cast<u8>(m));
}
inline std::string_view name(Schedule s) {
    return schedule_names.at(static_cast<u8>(s));
}
}