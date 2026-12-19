#pragma once

#include <cstdint>

namespace psearch::io {

struct ChunkGeometry {
    std::uint64_t owner_begin;  // s
    std::uint64_t owner_end;    // min(s + C, N)
    std::uint64_t read_begin;   // s
    std::uint64_t read_end;     // min(owner_end + (L - 1), N)
};

// Tính ranh giới sở hữu [s, min(s + C, N)) và phần đọc thêm tối đa L - 1 byte bên phải.
// Yêu cầu C > L. Xử lý an toàn tệp rỗng, khối cuối ngắn và tránh tràn số u64.
ChunkGeometry compute_chunk_geometry(std::uint64_t file_size_N,
                                     std::uint64_t start_s,
                                     std::uint64_t chunk_size_C,
                                     std::uint64_t max_pattern_len_L);

} // namespace psearch::io