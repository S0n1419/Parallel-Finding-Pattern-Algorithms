#include "psearch/results/output_tx.hpp"
#include <cstdio>
#include <cstdlib>
#include <random>
#ifndef _WIN32
#include <sys/stat.h>
#include <unistd.h>
#endif

namespace psearch {
namespace {
namespace fs = std::filesystem;
void join(Text& dest, const Text& dir, std::string_view child) {
    dest.assign(dir);
    if (dest.empty() || dest.back() != '/') dest.push_back('/');
    dest.append(child.data(), child.size());
}
void require_unused(const Text& path) {
    // symlink_status phát hiện cả liên kết tượng trưng có đích đã mất.
    std::error_code ec;
    const auto status = fs::symlink_status(path.c_str(), ec);
    if (status.type() != fs::file_type::not_found)
        throw IoError(std::string(path) +
                      (ec ? ": could not check destination name" : ": already exists; not overwriting"));
}
void make_private_directory(Text& dir, const Text& parent) {
#ifndef _WIN32
    join(dir, parent, ".psearch-XXXXXX");
    if (!::mkdtemp(dir.data())) throw IoError(std::string(parent) + ": could not create temporary directory");
#else
    std::random_device rng;
    for (int retry = 0; retry < 64; ++retry) {
        join(dir, parent, ".psearch-");
        for (int i = 0; i < 16; ++i)
            dir.push_back("0123456789abcdef"[rng() & 15u]);
        std::error_code ec;
        if (fs::create_directory(dir.c_str(), ec)) return;
        if (ec && ec != std::errc::file_exists) break;
    }
    throw IoError(std::string(parent) + ": could not create temporary directory");
#endif
}

void publish_file(const Text& temp, const Text& dest) {
    std::error_code ec;
    if (fs::symlink_status(temp.c_str(), ec).type() != fs::file_type::regular)
        throw IoError(std::string(temp) + ": missing temporary file to publish");
    // link tạo tên mới theo nguyên tắc create-if-absent. Không có cửa sổ
    // exists()+rename() có thể làm mất tệp vừa xuất hiện. Giữ tên cũ để rollback.
    fs::create_hard_link(temp.c_str(), dest.c_str(), ec);
    if (ec) throw IoError(std::string(dest) + ": could not publish (hard link): " + ec.message());
}
bool same_regular_file(const Text& a, const Text& b) noexcept {
#ifndef _WIN32
    struct stat x{}, y{};
    return ::lstat(a.c_str(), &x) == 0 && ::lstat(b.c_str(), &y) == 0 && S_ISREG(x.st_mode) &&
           S_ISREG(y.st_mode) && x.st_dev == y.st_dev && x.st_ino == y.st_ino;
#else
    try {
        return fs::symlink_status(a.c_str()).type() == fs::file_type::regular &&
               fs::symlink_status(b.c_str()).type() == fs::file_type::regular &&
               fs::equivalent(a.c_str(), b.c_str());
    } catch (...) {
        return false;
    }
#endif
}
} // namespace

OutputTransaction::OutputTransaction(const Config& cfg, BudgetResource& mem)
    : out_dir_(cfg.out_dir, &mem), stage_(&mem), summary_tmp_(&mem), matches_tmp_(&mem),
      summary_dest_(&mem), matches_dest_(&mem), mode_(cfg.output) {
    std::error_code ec;
    fs::create_directories(out_dir_.c_str(), ec);
    if (ec || !fs::is_directory(out_dir_.c_str(), ec))
        throw IoError(std::string(out_dir_) + ": could not create or open results directory");
    join(summary_dest_, out_dir_, "summary.json");
    require_unused(summary_dest_);
    if (mode_ == OutputMode::Full) {
        join(matches_dest_, out_dir_, "matches.csv");
        require_unused(matches_dest_);
    }
    make_private_directory(stage_, out_dir_);
    try {
        join(summary_tmp_, stage_, "summary.json");
        if (mode_ == OutputMode::Full) join(matches_tmp_, stage_, "matches.csv");
    } catch (...) {
        // Constructor chưa hoàn tất: destructor sẽ không được gọi tự động.
        remove_temporary();
        throw;
    }
}
void OutputTransaction::publish() {
    if (committed_ || csv_published_) throw InternalError("double publication");
    if (mode_ == OutputMode::Full) {
        publish_file(matches_tmp_, matches_dest_);
        csv_published_ = true;
    }
    publish_file(summary_tmp_, summary_dest_);
    committed_ = true;
}
void OutputTransaction::rollback() noexcept {
    if (csv_published_ && same_regular_file(matches_tmp_, matches_dest_))
        std::remove(matches_dest_.c_str());
}
void OutputTransaction::remove_temporary() noexcept {
    // Xóa đích danh các tệp của mình, không dùng remove_all trên đường dẫn người dùng.
    if (!matches_tmp_.empty()) std::remove(matches_tmp_.c_str());
    if (!summary_tmp_.empty()) std::remove(summary_tmp_.c_str());
#ifndef _WIN32
    ::rmdir(stage_.c_str());
#else
    try {
        std::error_code ec;
        fs::remove(stage_.c_str(), ec);
    } catch (...) {
    }
#endif
}
OutputTransaction::~OutputTransaction() noexcept {
    if (!committed_) rollback();
    remove_temporary();
}
} // namespace psearch
