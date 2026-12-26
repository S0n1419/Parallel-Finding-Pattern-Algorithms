#pragma once

#include <new>
#include <stdexcept>
#include <string>

namespace psearch {

struct PsError : std::runtime_error {
    const int exit_code;
    PsError(int code, const std::string& why) : std::runtime_error(why), exit_code(code) {}
};
struct UsageError : PsError {
    explicit UsageError(const std::string& s) : PsError(1, s) {}
};
struct IoError : PsError {
    explicit IoError(const std::string& s) : PsError(2, s) {}
};
struct FileChangedError : IoError {
    using IoError::IoError;
};
struct ResourceError : PsError {
    explicit ResourceError(const std::string& s) : PsError(3, s) {}
};
struct InternalError : PsError {
    explicit InternalError(const std::string& s) : PsError(4, s) {}
};
// Tách chạm trần khỏi lỗi cấp phát hệ thống: chỉ thử lại lô chưa công bố.
struct BudgetExceeded final : std::bad_alloc {
    const char* what() const noexcept override { return "working memory limit reached"; }
};

} // namespace psearch
