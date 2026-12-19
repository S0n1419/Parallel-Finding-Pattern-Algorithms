#include "psearch/io/batch_reader.hpp"

#include <algorithm>
#include <cstring>
#include <limits>
#include <stdexcept>
#include <system_error>

namespace psearch::io {

namespace {

std::string describe_stamp_change(const FileStamp& before, const FileStamp& after) {
    std::string msg;
    if (before.size != after.size) {
        msg += "size " + std::to_string(before.size) + " -> " + std::to_string(after.size) + " bytes";
    } else {
        msg += "size unchanged (" + std::to_string(after.size) + " bytes)";
    }
    if (before.last_write_time != after.last_write_time) {
        msg += ", last_write_time changed";
    }
    return msg;
}

} // namespace

FileStamp BatchReader::read_stamp(const std::filesystem::path& path) {
    std::error_code ec;
    const auto sz = std::filesystem::file_size(path, ec);
    if (ec) {
        throw std::runtime_error("Cannot read file size: " + path.string() + " (" + ec.message() + ")");
    }
    const auto mtime = std::filesystem::last_write_time(path, ec);
    if (ec) {
        throw std::runtime_error("Cannot read file write time: " + path.string() + " (" + ec.message() + ")");
    }
    return FileStamp{static_cast<std::uint64_t>(sz), mtime};
}

BatchReader::BatchReader(const std::filesystem::path& path,
                         std::size_t batch_capacity,
                         std::size_t overlap_size)
    : path_(path),
      batch_capacity_(batch_capacity),
      overlap_size_(overlap_size) {
    if (batch_capacity_ == 0) {
        throw std::invalid_argument("batch_capacity must be greater than 0");
    }
    if (overlap_size_ > std::numeric_limits<std::size_t>::max() - batch_capacity_) {
        throw std::invalid_argument("overlap_size + batch_capacity overflows size_t");
    }

    std::error_code ec;
    const bool regular = std::filesystem::is_regular_file(path_, ec);
    if (ec || !regular) {
        throw std::runtime_error("Not a regular file: " + path_.string() +
                                 (ec ? " (" + ec.message() + ")" : std::string{}));
    }

    file_.open(path_, std::ios::in | std::ios::binary);
    if (!file_.is_open()) {
        throw std::runtime_error("Cannot open binary file: " + path_.string());
    }

    initial_stamp_ = read_stamp(path_);
    if (initial_stamp_.size > static_cast<std::uint64_t>(std::numeric_limits<std::streamoff>::max())) {
        throw std::runtime_error("File too large for stream offsets: " + path_.string());
    }

    // Cấp phát một lần; advance()/rewind_to()/reset() chỉ tái sử dụng vùng nhớ này.
    buffer_.resize(overlap_size_ + batch_capacity_);
}

void BatchReader::verify_unchanged() const {
    const FileStamp now = read_stamp(path_);
    if (now != initial_stamp_) {
        throw std::runtime_error("File changed while reading: " + path_.string() + " (" +
                                 describe_stamp_change(initial_stamp_, now) + ")");
    }
}

std::size_t BatchReader::read_exact_up_to(std::uint8_t* dst, std::size_t max_bytes) {
    std::size_t total = 0;
    while (total < max_bytes) {
        const std::size_t want = std::min<std::size_t>(
            max_bytes - total, static_cast<std::size_t>(std::numeric_limits<std::streamsize>::max()));
        file_.read(reinterpret_cast<char*>(dst + total), static_cast<std::streamsize>(want));
        const std::streamsize got = file_.gcount();
        if (got > 0) {
            total += static_cast<std::size_t>(got);
        }
        if (file_.bad()) {
            throw std::runtime_error("I/O error while reading: " + path_.string());
        }
        if (file_.eof() || got == 0) {
            break;
        }
    }
    return total;
}

bool BatchReader::advance() {
    verify_unchanged();

    if (eof()) {
        return false;
    }

    // Chỉ đọc trong giới hạn kích thước đã ghi nhận để lô luôn khớp với FileStamp.
    const std::uint64_t remaining = initial_stamp_.size - read_cursor_;
    const std::size_t want = static_cast<std::size_t>(
        std::min<std::uint64_t>(remaining, static_cast<std::uint64_t>(batch_capacity_)));

    // Giữ lại tối đa overlap_size_ byte cuối của lô trước làm phần giao.
    // Các byte này luôn liền kề read_cursor_ (buffer_offset_ + valid_size_ == read_cursor_).
    const std::size_t keep = std::min(overlap_size_, valid_size_);
    if (keep > 0 && keep < valid_size_) {
        std::memmove(buffer_.data(), buffer_.data() + (valid_size_ - keep), keep);
    }

    const std::size_t bytes_read = read_exact_up_to(buffer_.data() + keep, want);
    if (bytes_read != want) {
        // Tệp bị cắt ngắn giữa chừng (race với verify_unchanged): báo lỗi rõ ràng.
        file_.clear();
        throw std::runtime_error("Unexpected end of file while reading: " + path_.string() +
                                 " (expected " + std::to_string(want) + " bytes at offset " +
                                 std::to_string(read_cursor_) + ", got " +
                                 std::to_string(bytes_read) + ")");
    }

    overlap_prefix_ = keep;
    buffer_offset_ = read_cursor_ - keep;
    valid_size_ = keep + bytes_read;
    read_cursor_ += bytes_read;
    return true;
}

void BatchReader::rewind_to(std::uint64_t offset) {
    if (offset > initial_stamp_.size) {
        throw std::out_of_range("rewind_to offset " + std::to_string(offset) +
                                " exceeds file size " + std::to_string(initial_stamp_.size));
    }
    verify_unchanged();

    file_.clear();
    file_.seekg(static_cast<std::streamoff>(offset), std::ios::beg);
    if (!file_) {
        throw std::runtime_error("seekg failed on: " + path_.string() +
                                 " (offset " + std::to_string(offset) + ")");
    }

    // Không đụng tới buffer_ (không cấp phát lại), chỉ đặt lại trạng thái logic.
    valid_size_ = 0;
    overlap_prefix_ = 0;
    buffer_offset_ = offset;
    read_cursor_ = offset;
}

void BatchReader::reset() {
    rewind_to(0);
}

BatchView BatchReader::current() const noexcept {
    return BatchView{buffer_.data(), valid_size_, buffer_offset_, overlap_prefix_};
}

} // namespace psearch::io
