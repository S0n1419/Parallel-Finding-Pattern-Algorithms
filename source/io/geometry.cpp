#include "psearch/io/geometry.hpp"

#include <algorithm>
#include <limits>
#include <stdexcept>
#include <string>

namespace psearch::io {

namespace {

void require_valid_sizes(std::uint64_t chunk_size_C, std::uint64_t max_pattern_len_L) {
    if (chunk_size_C <= max_pattern_len_L) {
        throw std::invalid_argument(
            "Chunk size C must be greater than max pattern length L (C > L); got C = " +
            std::to_string(chunk_size_C) + ", L = " + std::to_string(max_pattern_len_L));
    }
}

} // namespace

std::uint64_t count_chunks(std::uint64_t file_size_N, std::uint64_t chunk_size_C) {
    if (chunk_size_C == 0) {
        throw std::invalid_argument("count_chunks: chunk size C must be greater than 0");
    }
    // ceil(N / C) mà không tính N + C - 1 (có thể tràn số).
    return file_size_N / chunk_size_C + ((file_size_N % chunk_size_C) != 0 ? 1u : 0u);
}

ChunkGeometry compute_chunk_geometry(std::uint64_t file_size_N,
                                     std::uint64_t start_s,
                                     std::uint64_t chunk_size_C,
                                     std::uint64_t max_pattern_len_L) {
    require_valid_sizes(chunk_size_C, max_pattern_len_L);

    // Tệp rỗng hoặc vị trí bắt đầu đã ở cuối/vượt quá tệp: khối rỗng.
    if (file_size_N == 0 || start_s >= file_size_N) {
        return ChunkGeometry{file_size_N, file_size_N, file_size_N, file_size_N};
    }

    // min(s + C, N) tính qua phần còn lại N - s (> 0) để không bao giờ tràn u64.
    const std::uint64_t remaining = file_size_N - start_s;
    const std::uint64_t owner_end = start_s + std::min(chunk_size_C, remaining);

    // Đọc thêm tối đa L - 1 byte bên phải, kẹp trần theo N (N - owner_end >= 0).
    const std::uint64_t read_extra =
        std::min(overlap_bytes(max_pattern_len_L), file_size_N - owner_end);
    const std::uint64_t read_end = owner_end + read_extra;

    return ChunkGeometry{start_s, owner_end, start_s, read_end};
}

ChunkGeometry compute_chunk_geometry_at(std::uint64_t file_size_N,
                                        std::uint64_t chunk_index,
                                        std::uint64_t chunk_size_C,
                                        std::uint64_t max_pattern_len_L) {
    require_valid_sizes(chunk_size_C, max_pattern_len_L);
    if (chunk_index > std::numeric_limits<std::uint64_t>::max() / chunk_size_C) {
        throw std::out_of_range("compute_chunk_geometry_at: chunk_index * C overflows uint64_t");
    }
    return compute_chunk_geometry(file_size_N, chunk_index * chunk_size_C,
                                  chunk_size_C, max_pattern_len_L);
}

} // namespace psearch::io
