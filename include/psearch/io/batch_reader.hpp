#pragma once

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

namespace psearch::io {

// Dấu vân tay của tệp trên đĩa (kích thước + thời điểm ghi cuối) để phát hiện thay đổi.
struct FileStamp {
    std::uint64_t size = 0;
    std::filesystem::file_time_type last_write_time{};

    bool operator==(const FileStamp& other) const noexcept {
        return size == other.size && last_write_time == other.last_write_time;
    }
    bool operator!=(const FileStamp& other) const noexcept {
        return !(*this == other);
    }
};

// Khung nhìn (mượn) vào buffer của BatchReader; hợp lệ đến lần advance()/rewind_to()/reset() kế tiếp.
// Bố cục: [0, overlap_prefix) là phần giao giữ lại từ lô trước, [overlap_prefix, size) là dữ liệu mới.
struct BatchView {
    const std::uint8_t* data = nullptr;
    std::size_t size = 0;          // Tổng số byte hiện có trong buffer (gồm overlap + dữ liệu mới)
    std::uint64_t file_offset = 0; // Vị trí byte đầu tiên của buffer trong file
    std::size_t overlap_prefix = 0;// Số byte giao được giữ lại từ lô trước
};

class BatchReader {
public:
    // Mở file nhị phân (std::ios::binary), yêu cầu là tệp thường (regular file),
    // ghi nhận FileStamp và cấp phát buffer một lần duy nhất (overlap_size + batch_capacity byte).
    // Ném std::invalid_argument nếu batch_capacity == 0, std::runtime_error nếu không mở được.
    BatchReader(const std::filesystem::path& path,
                std::size_t batch_capacity,
                std::size_t overlap_size);

    // Giữ lại tối đa overlap_size byte cuối của lô hiện tại làm phần giao rồi đọc thêm
    // tối đa batch_capacity byte mới. Trả về false nếu đã hết file (buffer giữ nguyên).
    // Ném std::runtime_error nếu tệp bị thay đổi.
    bool advance();

    // Quay lại vị trí offset bất kỳ trong [0, file_size()] (xóa nội dung lô, tái sử dụng buffer,
    // không cấp phát lại). Ném std::out_of_range nếu offset > file_size().
    void rewind_to(std::uint64_t offset);

    // Tương đương rewind_to(0).
    void reset();

    // true khi không còn byte mới nào để đọc (advance() kế tiếp sẽ trả về false).
    bool eof() const noexcept { return read_cursor_ >= initial_stamp_.size; }

    // Kiểm tra xem file trên đĩa có bị thay đổi so với lúc mở không (ném std::runtime_error nếu đổi).
    void verify_unchanged() const;

    BatchView current() const noexcept;
    FileStamp initial_stamp() const noexcept { return initial_stamp_; }
    std::uint64_t file_size() const noexcept { return initial_stamp_.size; }
    std::uint64_t position() const noexcept { return read_cursor_; }
    std::size_t batch_capacity() const noexcept { return batch_capacity_; }
    std::size_t overlap_size() const noexcept { return overlap_size_; }
    const std::filesystem::path& path() const noexcept { return path_; }

private:
    static FileStamp read_stamp(const std::filesystem::path& path);
    std::size_t read_exact_up_to(std::uint8_t* dst, std::size_t max_bytes);

    std::filesystem::path path_;
    std::ifstream file_;
    FileStamp initial_stamp_;
    std::size_t batch_capacity_;
    std::size_t overlap_size_;
    std::vector<std::uint8_t> buffer_;
    std::size_t valid_size_ = 0;
    std::size_t overlap_prefix_ = 0;
    std::uint64_t buffer_offset_ = 0;
    std::uint64_t read_cursor_ = 0;
};

} // namespace psearch::io
