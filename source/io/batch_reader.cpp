#include "psearch/io/batch_reader.hpp"

#include <algorithm>
#include <cstring>
#include <stdexcept>

namespace psearch::io {

FileStamp BatchReader::read_stamp(const std::filesystem::path& path) {
    std::error_code ec;
    const auto sz = std::filesystem::file_size(path, ec);
    if (ec) {
        throw std::runtime_error("Cannot read file size: " + path.string());
    }
    const auto mtime = std::filesystem::last_write_time(path, ec);
    if (ec) {
        throw std::runtime_error("Cannot read file write time: " + path.string());
    }
    return FileStamp{static_cast<std::uint64_t>(sz), mtime};
}

BatchReader::BatchReader(const std::filesystem::path& path,
                         std::size_t batch_capacity,
                         std::size_t overlap_size)
    : path_(path),
      file_(path, std::ios::binary),
      batch_capacity_(batch_capacity),
      overlap_size_(overlap_size) {
    if (!file_.is_open()) {
        throw std::runtime_error("Cannot open binary file: " + path_.string());
    }
    if (batch_capacity_ == 0) {
        throw std::invalid_argument("batch_capacity must be greater than 0");
    }
    initial_stamp_ = read_stamp(path_);
    buffer_.resize(overlap_size_ + batch_capacity_);
}

void BatchReader::verify_unchanged() const {
    const FileStamp now = read_stamp(path_);
    if (now != initial_stamp_) {
        throw std::runtime_error("File changed while reading: " + path_.string());
    }
}

std::size_t BatchReader::read_exact_up_to(std::uint8_t* dst, std::size_t max_bytes) {
    std::size_t total = 0;
    while (total < max_bytes) {
        file_.read(reinterpret_cast<char*>(dst + total),
                   static_cast<std::streamsize>(max_bytes - total));
        const std::streamsize got = file_.gcount();
        if (got > 0) {
            total += static_cast<std::size_t>(got);
        }
        if (file_.eof()) {
            break;
        }
        if (file_.bad()) {
            throw std::runtime_error("I/O error while reading: " + path_.string());
        }
        if (got == 0) {
            break;
        }
    }
    return total;
}

bool BatchReader::advance() {
    verify_unchanged();

    if (read_cursor_ >= initial_stamp_.size) {
        return false;
    }

    // Giữ lại tối đa overlap_size_ byte cuối của lô trước làm phần giao
    const std::size_t keep = std::min(overlap_size_, valid_size_);
    if (keep > 0) {
        std::memmove(buffer_.data(), buffer_.data() + (valid_size_ - keep), keep);
    }

    const std::size_t bytes_read = read_exact_up_to(buffer_.data() + keep, batch_capacity_);
    if (bytes_read == 0) {
        return false;
    }

    overlap_prefix_ = keep;
    buffer_offset_ = read_cursor_ - keep;
    valid_size_ = keep + bytes_read;
    read_cursor_ += bytes_read;
    return true;
}

void BatchReader::rewind_to(std::uint64_t offset) {
    verify_unchanged();

    if (offset > initial_stamp_.size) {
        throw std::out_of_range("rewind_to offset exceeds file size");
    }

    file_.clear();
    file_.seekg(static_cast<std::streamoff>(offset), std::ios::beg);
    if (!file_) {
        throw std::runtime_error("seekg failed on: " + path_.string());
    }

    valid_size_ = 0;
    overlap_prefix_ = 0;
    buffer_offset_ = offset;
    read_cursor_ = offset;
}

BatchView BatchReader::current() const noexcept {
    return BatchView{buffer_.data(), valid_size_, buffer_offset_, overlap_prefix_};
}

} // namespace psearch::io