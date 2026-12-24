#include "psearch/results/match_writer.hpp"
#include <charconv>

namespace psearch {
MatchWriter::MatchWriter(BudgetResource& mem) : buffer_(&mem) {
    // Ít nhất một dòng luôn vừa; giảm bộ đệm ở các phiên có trần nhỏ.
    buffer_.resize(std::clamp<u64>(mem.limit() / 32, 256, 64 * 1024));
}
void MatchWriter::open(const OutputTransaction& tx) {
    if (started_ || tx.matches_path().empty()) throw InternalError("invalid MatchWriter::open");
    started_ = true;
    file_.open(tx.matches_path().c_str(), std::ios::binary | std::ios::out);
    if (!file_) throw IoError(std::string(tx.matches_path()) + ": error opening temporary CSV");
    constexpr std::string_view header = "pattern_id,offset\n";
    file_.write(header.data(), static_cast<std::streamsize>(header.size()));
    if (!file_) throw IoError("matches.csv: error writing header");
}
void MatchWriter::flush() {
    if (used_) file_.write(buffer_.data(), static_cast<std::streamsize>(used_));
    if (!file_) throw IoError("matches.csv: error writing data");
    used_ = 0;
}
void MatchWriter::append(u32 id, u64 offset) {
    if (!file_.is_open() || id >= max_patterns) throw InternalError("bad CSV record");
    if (rows_ && (offset < previous_offset_ || (offset == previous_offset_ && id <= previous_id_)))
        throw InternalError("matches.csv: (offset,id) key is not strictly increasing");
    if (rows_ == std::numeric_limits<u64>::max()) throw InternalError("CSV row counter overflow");
    // ID lớn nhất 9999, offset tối đa 20 chữ số. Không định dạng qua double.
    static_assert(max_patterns <= 10'000, "update CSV buffer bound and wire format");
    if (buffer_.size() - used_ < 26) flush();
    char* const end = buffer_.data() + buffer_.size();
    char* p = std::to_chars(buffer_.data() + used_, end, id).ptr;
    *p++ = ',';
    p = std::to_chars(p, end, offset).ptr;
    *p++ = '\n';
    used_ = static_cast<std::size_t>(p - buffer_.data());
    previous_id_ = id;
    previous_offset_ = offset;
    ++rows_;
}
void MatchWriter::close_checked() {
    if (!file_.is_open()) throw InternalError("matches.csv not open");
    flush();
    file_.flush();
    file_.close();
    if (!file_) throw IoError("matches.csv: error flushing or closing file");
}
} // namespace psearch
