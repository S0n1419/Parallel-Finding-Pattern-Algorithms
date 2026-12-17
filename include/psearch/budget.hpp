#pragma once

#include "psearch/common.hpp"
#include <cassert>
#include <mutex>

namespace psearch {

// Chỉ khóa lúc xin/trả khối bộ nhớ, không khóa mỗi lần tăng bộ đếm.
class BudgetResource final : public std::pmr::memory_resource {
    const u64 limit_;
    u64 live_ = 0, peak_ = 0;
    mutable std::mutex gate_;
    void take(u64 n) {
        std::lock_guard<std::mutex> lock(gate_);
        if (n > limit_ - live_) throw BudgetExceeded{};
        live_ += n;
        peak_ = std::max(peak_, live_);
    }
    void give(u64 n) noexcept {
        std::lock_guard<std::mutex> lock(gate_);
        assert(live_ >= n);
        live_ -= n;
    }
    void* do_allocate(std::size_t n, std::size_t align) override {
        take(n);
        try {
            return std::pmr::new_delete_resource()->allocate(n, align);
        } catch (...) {
            give(n);
            throw;
        }
    }
    void do_deallocate(void* ptr, std::size_t n, std::size_t align) override {
        std::pmr::new_delete_resource()->deallocate(ptr, n, align);
        give(n);
    }
    bool do_is_equal(const std::pmr::memory_resource& r) const noexcept override { return this == &r; }

public:
    explicit BudgetResource(u64 cap = default_memory) : limit_(cap) {
        if (!cap) throw UsageError("zero memory budget");
    }
    u64 limit() const noexcept { return limit_; }
    u64 live() const {
        std::lock_guard<std::mutex> l(gate_);
        return live_;
    }
    u64 peak() const {
        std::lock_guard<std::mutex> l(gate_);
        return peak_;
    }
    // Dành cho vùng do ứng dụng quản lý nhưng không đi qua PMR. Không tính lại
    // vùng inline/vùng con nếu vùng bao ngoài đã được tính. Tạo trước vùng đó.
    class Hold {
        BudgetResource& mem_;
        const u64 bytes_;

    public:
        Hold(BudgetResource& m, u64 n) : mem_(m), bytes_(n) { mem_.take(n); }
        ~Hold() { mem_.give(bytes_); }
        Hold(const Hold&) = delete;
        Hold& operator=(const Hold&) = delete;
    };
};

} // namespace psearch
