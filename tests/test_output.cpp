#include "support.hpp"
#include "psearch/results/merge.hpp"
#include "psearch/results/report.hpp"
#include "psearch/engine/session.hpp"
#include "psearch/algo/factory.hpp"

using namespace psearch;
namespace {
void late_conflict(bool conflict_on_csv) {
    test::Dir dir;
    BudgetResource m;
    Config c(m);
    c.out_dir = dir.path.string();
    const auto csv = dir.path / "matches.csv", summary = dir.path / "summary.json";
    const auto foreign = conflict_on_csv ? csv : summary;
    {
        OutputTransaction tx(c, m);
        test::put(tx.matches_path().c_str(), "mine");
        test::put(tx.summary_path().c_str(), "mine");
        test::put(foreign, "foreign");
        require_error<IoError>([&] { tx.publish(); });
        if (!conflict_on_csv) REQUIRE(test::get(csv) == "mine");
    }
    REQUIRE(test::get(foreign) == "foreign");
    REQUIRE(!test::fs::exists(conflict_on_csv ? summary : csv));
    REQUIRE(std::distance(test::fs::directory_iterator(dir.path), test::fs::directory_iterator{}) == 1);
}
void replaced_csv() {
    test::Dir d;
    BudgetResource m;
    Config c(m);
    c.out_dir = d.path.string();
    {
        OutputTransaction tx(c, m);
        test::put(tx.matches_path().c_str(), "mine");
        // Không có summary tạm -> CSV đã công bố nhưng bước sau lỗi.
        require_error<IoError>([&] { tx.publish(); });
        REQUIRE(test::fs::remove(d.path / "matches.csv"));
        test::put(d.path / "matches.csv", "replacement");
    }
    REQUIRE(test::get(d.path / "matches.csv") == "replacement");
}
void output_contract() {
    test::Dir dir;
    BudgetResource mem;
    Config c(mem);
    c.out_dir = dir.path.string();
    const auto ps = test::patterns_of(mem, {"a", "ab", "a"});
    constexpr u64 big = (1ULL << 54) + 13;
    SessionReport r(mem, initial_plan(big + 9, c, ps), ps.U(), OutputMode::Full);
    {
        OutputTransaction tx(c, mem);
        MatchWriter csv(mem);
        csv.open(tx);
        BatchWork w(mem, 2, ps.U(), c.output);
        w.results[0].emit(0, big + 2);
        w.results[0].emit(1, big);
        w.results[0].emit(0, big);
        w.results[1].emit(1, big + 5);
        Vec<u32> ids(&mem);
        ids.reserve(3);
        results::merge_batch(w, ps, r, &csv, &ids, c.output);
        REQUIRE(csv.rows() == 6 && csv.rows() == r.matches_for_original_ids(ps));
        REQUIRE(r.head[0].off[0] == big && r.head[0].off[1] == big + 2);
        require_error<InternalError>([&] { csv.append(0, big); });
        csv.close_checked();
        results::write_summary(tx, c, ps, r, 6);
        tx.publish();
    }
    const auto actual = test::get(dir.path / "matches.csv");
    const auto n = std::to_string(big), a = std::to_string(big + 2), b = std::to_string(big + 5);
    REQUIRE(actual == "pattern_id,offset\n0," + n + "\n1," + n + "\n2," + n + "\n0," + a + "\n2," + a +
                          "\n1," + b + "\n");
    REQUIRE(test::get(dir.path / "summary.json").find(std::to_string(big + 9)) != std::string::npos);
    r.counts[0] = UINT64_MAX;
    require_error<InternalError>([&] { r.matches_for_original_ids(ps); });
}
void real_session() {
    test::Dir dir;
    BudgetResource m(1024 * 1024);
    Config c(m);
    c.mode = Mode::Seq;
    c.chunk_size = 3;
    c.batch_chunks = 1;
    c.input_path = (dir.path / "in").string();
    c.out_dir = (dir.path / "out").string();
    test::put(c.input_path.c_str(), "AbAB");
    c.ignore_case = true;
    auto ps = test::patterns_of(m, {"A", "ab", "a"}, true);
    const auto [r, total] = engine::run_session(c, ps, m, Clock::now());
    REQUIRE(total == 6 && r.threads_actual == 1);
    REQUIRE(r.counts[0] == 2 && r.counts[1] == 2);
    REQUIRE(test::get(dir.path / "out" / "matches.csv") ==
            "pattern_id,offset\n0,0\n1,0\n2,0\n0,2\n1,2\n2,2\n");
    require_error<IoError>([&] { engine::run_session(c, ps, m, Clock::now()); });
}
void run() {
    late_conflict(false);
    late_conflict(true);
    replaced_csv();
    output_contract();
    real_session();
}
} // namespace
int main() {
    return test::run(run);
}