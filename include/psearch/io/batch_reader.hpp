#pragma once

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

namespace psearch::io {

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

struct BatchView {
    const std::uint8_t* data = nullptr;
    std::size_t size = 0;          // Tổng số byte hiện có trong buffer (gồm overlap + dữ liệu mới)
    std::uint64_t file_offset = 0; // Vị trí byte đầu tiên của buffer trong file
    std::size_t overlap_prefix = 0;// Số byte giao được giữ lại từ lô trước
};

class BatchReader {
public:
    // Mở file nhị phân, ghi nhận FileStamp và khởi tạo buffer đọc theo lô
    BatchReader(const std::filesystem::path& path,
                std::size_t batch_capacity,
                std::size_t overlap_size);

    // Đọc thêm dữ liệu mới sau phần giao hiện tại. Trả về false nếu đã hết file.
    bool advance();

    // Quay lại vị trí offset bất kỳ trong file (xóa buffer cũ, giữ kiểm tra FileStamp)
    void rewind_to(std::uint64_t offset);

    // Kiểm tra xem file trên đĩa có bị thay đổi so với lúc mở không (ném lỗi nếu đổi)
    void verify_unchanged() const;

    BatchView current() const noexcept;
    FileStamp initial_stamp() const noexcept { return initial_stamp_; }
    std::uint64_t file_size() const noexcept { return initial_stamp_.size; }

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