#pragma once

#include <cstdint>

namespace psearch::io {

// Hình học của một khối (chunk) trong tệp kích thước N:
//   - Khoảng sở hữu:  [owner_begin, owner_end) = [s, min(s + C, N))
//   - Khoảng cần đọc: [read_begin,  read_end)  = [s, min(owner_end + (L - 1), N))
// Mỗi vị trí bắt đầu khớp mẫu thuộc về đúng một khối (khối sở hữu vị trí đó);
// phần đọc thêm tối đa L - 1 byte bên phải đủ để xác nhận mọi mẫu dài <= L
// bắt đầu trong khoảng sở hữu.
struct ChunkGeometry {
    std::uint64_t owner_begin;  // s
    std::uint64_t owner_end;    // min(s + C, N)
    std::uint64_t read_begin;   // s
    std::uint64_t read_end;     // min(owner_end + (L - 1), N)

    std::uint64_t owner_size() const noexcept { return owner_end - owner_begin; }
    std::uint64_t read_size() const noexcept { return read_end - read_begin; }
    bool empty() const noexcept { return owner_end == owner_begin; }
};

// Số byte giao tối đa bên phải cho mẫu dài nhất L: L - 1 (bằng 0 khi L == 0).
constexpr std::uint64_t overlap_bytes(std::uint64_t max_pattern_len_L) noexcept {
    return (max_pattern_len_L > 0) ? (max_pattern_len_L - 1) : 0;
}

// Số khối kích thước C phủ kín tệp N byte: ceil(N / C), không tràn số u64.
// Ném std::invalid_argument nếu C == 0. Trả về 0 khi N == 0.
std::uint64_t count_chunks(std::uint64_t file_size_N, std::uint64_t chunk_size_C);

// Tính ranh giới sở hữu [s, min(s + C, N)) và phần đọc thêm tối đa L - 1 byte bên phải.
// Yêu cầu C > L (ném std::invalid_argument nếu vi phạm).
// Tệp rỗng hoặc s >= N trả về khối rỗng {N, N, N, N}.
// Mọi phép tính đều dùng hiệu số còn lại nên không tràn số u64 ở bất kỳ biên nào.
ChunkGeometry compute_chunk_geometry(std::uint64_t file_size_N,
                                     std::uint64_t start_s,
                                     std::uint64_t chunk_size_C,
                                     std::uint64_t max_pattern_len_L);

// Tiện ích: hình học của khối thứ chunk_index (s = chunk_index * C), kiểm tra tràn số.
// Ném std::invalid_argument nếu C <= L, std::out_of_range nếu chunk_index * C tràn u64.
ChunkGeometry compute_chunk_geometry_at(std::uint64_t file_size_N,
                                        std::uint64_t chunk_index,
                                        std::uint64_t chunk_size_C,
                                        std::uint64_t max_pattern_len_L);

} // namespace psearch::io
