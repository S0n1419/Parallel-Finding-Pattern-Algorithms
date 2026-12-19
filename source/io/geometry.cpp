#include "psearch/io/geometry.hpp"

#include <algorithm>
#include <stdexcept>

namespace psearch::io {

ChunkGeometry compute_chunk_geometry(std::uint64_t file_size_N,
                                     std::uint64_t start_s,
                                     std::uint64_t chunk_size_C,
                                     std::uint64_t max_pattern_len_L) {
    if (chunk_size_C <= max_pattern_len_L) {
        throw std::invalid_argument("Chunk size C must be greater than max pattern length L (C > L).");
    }

    // Tệp rỗng hoặc vị trí bắt đầu đã ở cuối/vượt quá tệp
    if (file_size_N == 0 || start_s >= file_size_N) {
        return ChunkGeometry{file_size_N, file_size_N, file_size_N, file_size_N};
    }

    // Tránh tràn số u64 khi tính min(s + C, N)
    const std::uint64_t remaining = file_size_N - start_s;
    const std::uint64_t owner_len = std::min(chunk_size_C, remaining);
    const std::uint64_t owner_end = start_s + owner_len;

    // Đọc thêm tối đa L - 1 byte bên phải (kẹp trần theo N)
    const std::uint64_t overlap = (max_pattern_len_L > 0) ? (max_pattern_len_L - 1) : 0;
    const std::uint64_t remaining_after_owner = file_size_N - owner_end;
    const std::uint64_t read_extra = std::min(overlap, remaining_after_owner);
    const std::uint64_t read_end = owner_end + read_extra;

    return ChunkGeometry{start_s, owner_end, start_s, read_end};
}

} // namespace psearch::io