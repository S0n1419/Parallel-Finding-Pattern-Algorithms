#include "psearch/results/report.hpp"
#include "psearch/names.hpp"
#include "psearch/patterns.hpp"
#include <cmath>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <locale>

namespace psearch::results {
namespace {
void escaped_byte(std::ostream& os, u8 c) {
    static constexpr char hex[] = "0123456789abcdef";
    os << "\\u00" << hex[c >> 4] << hex[c & 15];
}
bool valid_utf8(std::string_view s) noexcept {
    for (std::size_t i = 0; i < s.size();) {
        const auto c = static_cast<u8>(s[i++]);
        if (c < 0x80) continue;
        unsigned need = 0;
        u32 cp = 0;
        u32 min_cp = 0;
        if ((c & 0xe0) == 0xc0) {
            need = 1;
            cp = static_cast<u32>(c & 0x1f);
            min_cp = 0x80;
        } else if ((c & 0xf0) == 0xe0) {
            need = 2;
            cp = static_cast<u32>(c & 0x0f);
            min_cp = 0x800;
        } else if ((c & 0xf8) == 0xf0) {
            need = 3;
            cp = static_cast<u32>(c & 0x07);
            min_cp = 0x10000;
        } else {
            return false;
        }
        if (need > s.size() - i) return false;
        while (need--) {
            const auto next = static_cast<u8>(s[i++]);
            if ((next & 0xc0) != 0x80) return false;
            cp = (cp << 6) | static_cast<u32>(next & 0x3f);
        }
        if (cp < min_cp || cp > 0x10ffff || (cp >= 0xd800 && cp <= 0xdfff)) return false;
    }
    return true;
}
void json_string(std::ostream& os, std::string_view s, bool valid = true) {
    os.put('"');
    for (char ch : s) {
        const u8 c = static_cast<u8>(ch);
        if (ch == '"' || ch == '\\')
            os.put('\\').put(ch);
        else if (c < 32 || (!valid && c >= 128))
            escaped_byte(os, c);
        else
            os.put(ch);
    }
    os.put('"');
}
void table_word(std::ostream& os, std::string_view s) {
    // Không gửi byte ESC, ký tự xuống dòng, tab, C1... vào thiết bị đầu cuối.
    for (std::size_t i = 0; i < s.size(); ++i) {
        const auto c = static_cast<u8>(s[i]);
        if (c < 32 || c == 127)
            escaped_byte(os, c);
        else if (c == 0xc2 && i + 1 < s.size() && static_cast<u8>(s[i + 1]) <= 0x9f)
            escaped_byte(os, static_cast<u8>(s[++i]));
        else if (c == '\\')
            os << "\\\\";
        else
            os.put(s[i]);
    }
}
void csv_word(std::ostream& os, std::string_view s) {
    const bool quote = s.find_first_of(",\r\n\"") != std::string_view::npos;
    if (quote) os.put('"');
    for (char ch : s) {
        if (ch == '"') os.put('"');
        os.put(ch);
    }
    if (quote) os.put('"');
}
void offsets(std::ostream& os, const Head& h) {
    os.put('[');
    for (unsigned k = 0; k < h.n; ++k) {
        if (k) os.put(',');
        os << h.off[k];
    }
    os.put(']');
}
void json_records(std::ostream& os, const PatternSet& ps, const SessionReport& r, bool preview) {
    os << "[\n";
    for (std::size_t id = 0; id < ps.original.size(); ++id) {
        const u32 uid = ps.unique_of[id];
        if (id) os << ",\n";
        os << "    {\"pattern_id\":" << id << ",\"pattern\":";
        json_string(os, ps.original[id]);
        os << ",\"count\":" << r.counts[uid];
        if (preview) {
            os << ",\"offsets\":";
            offsets(os, r.head[uid]);
        }
        os << '}';
    }
    os << "\n  ]";
}
void print_rows(std::ostream& os, const PatternSet& ps, const SessionReport& r, bool csv, bool preview) {
    const char sep = csv ? ',' : '\t';
    os << "pattern_id" << sep << "pattern" << sep << "count";
    if (preview) os << sep << "offsets";
    os.put('\n');
    for (std::size_t id = 0; id < ps.original.size(); ++id) {
        const u32 uid = ps.unique_of[id];
        os << id << sep;
        if (csv)
            csv_word(os, ps.original[id]);
        else
            table_word(os, ps.original[id]);
        os << sep << r.counts[uid];
        if (preview) {
            os << sep;
            if (csv) os.put('"');
            if (!csv && !r.head[uid].n)
                os.put('-');
            else
                offsets(os, r.head[uid]);
            if (csv) os.put('"');
        }
        os.put('\n');
    }
}
} // namespace

void write_summary(const OutputTransaction& tx, const Config& c, const PatternSet& ps,
                   const SessionReport& r, u64 total) {
    const auto& t = r.times;
    for (double value : {t.init, t.io, t.compute, t.merge, t.output, t.total})
        if (!std::isfinite(value) || value < 0) throw InternalError("invalid phase time");
    if (c.count_only() && t.output != 0) throw InternalError("unexpected output time");
    std::ofstream os(tx.summary_path().c_str(), std::ios::binary | std::ios::out);
    if (!os) throw IoError(std::string(tx.summary_path()) + ": could not open temporary report");
    // Không tạo cây JSON hoặc một bản sao toàn bộ danh sách mẫu trong bộ nhớ.
    os.imbue(std::locale::classic());
    os << std::boolalpha << std::setprecision(std::numeric_limits<double>::max_digits10)
       << "{\n  \"status\": \"ok\",\n  \"config\": {\n    \"input\": ";
    json_string(os, c.input_path, valid_utf8(c.input_path));
    os << ",\n    \"file_size\": " << r.plan.file_size << ",\n    \"algo\": \"" << name(c.algo)
       << "\", \"mode\": \"" << name(c.mode) << "\""
       << ", \"threads\": " << r.threads_actual << ",\n    \"chunk_size\": " << r.plan.chunk_size
       << ", \"batch_requested\": " << r.plan.batch_requested
       << ", \"batch_effective\": " << r.plan.batch_effective << ",\n    \"schedule\": ";
    if (c.mode == Mode::Omp)
        json_string(os, name(c.schedule));
    else
        os << "null";
    os << ", \"grain_size\": ";
    if (c.mode == Mode::Omp && c.grain_size)
        os << *c.grain_size;
    else
        os << "null";
    os << ",\n    \"ignore_case\": " << c.ignore_case << ", \"max_memory\": " << c.max_memory
       << ",\n    \"count_only\": " << c.count_only() << ", \"csv_timing\": " << c.csv_timing()
       << "\n  },\n  \"times\": {\n    \"t_init\": " << t.init << ", \"t_io\": " << t.io
       << ",\n    \"t_compute\": " << t.compute << ", \"t_merge\": " << t.merge
       << ",\n    \"t_output\": " << t.output << ", \"t_total\": " << t.total
       << "\n  },\n  \"matches\": " << total << ",\n  \"patterns\": ";
    json_records(os, ps, r, false);
    os << "\n}\n";
    os.flush();
    os.close();
    if (!os) throw IoError("summary.json: error writing, flushing, or closing file");
}
void print_report(const Config& c, const PatternSet& ps, const SessionReport& r) {
    if (c.csv_timing()) throw InternalError("Timing must not print per-pattern report");
    std::cout.imbue(std::locale::classic());
    if (c.format == Format::Json) {
        json_records(std::cout, ps, r, !c.count_only());
        std::cout.put('\n');
    } else {
        print_rows(std::cout, ps, r, c.format == Format::Csv, !c.count_only());
    }
}
} // namespace psearch::results