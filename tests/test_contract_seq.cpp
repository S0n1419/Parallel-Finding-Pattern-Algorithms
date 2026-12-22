#include "psearch/psearch_data.hpp"
#include "check.hpp"
#include "oracle.hpp"

using namespace psearch;

int main() {
    try {
        const auto golden = oracle::brute_force("AbAB", {"A", "ab", "a"}, true);
        const std::vector<oracle::Row> expected = {{0, 0}, {0, 1}, {0, 2}, {2, 0}, {2, 1}, {2, 2}};
        REQUIRE(golden.rows == expected);
        REQUIRE((golden.counts == std::vector<u64>{2, 2, 2}));
        REQUIRE((oracle::brute_force("AAAAA", {"AAA"}).rows ==
                 std::vector<oracle::Row>{{0, 0}, {1, 0}, {2, 0}}));
        BudgetResource mem(mib);
        {
            BudgetResource::Hold objects(mem,
                                         sizeof(Config) + sizeof(PatternSet) + sizeof(SessionReport));
            Config cfg(mem);
            // Cấu hình tường minh của ca thử, không sửa mặc định của sản phẩm.
            cfg.mode = Mode::Seq;
            cfg.algo = Algo::Kmp;
            cfg.ignore_case = true;
            cfg.chunk_size = 3;
            cfg.batch_chunks = 1;
            for (const auto* w : {"A", "ab", "a"})
                cfg.cli_patterns.emplace_back(w);
            const auto ps = index_patterns(mem, std::move(cfg.cli_patterns), cfg.ignore_case);
            REQUIRE(ps.U() == 2 && ps.max_len == 2);
            REQUIRE(ps.unique[0] == "a" && ps.unique[1] == "ab" && ps.original[0] == "A");
            REQUIRE(ps.unique_of[0] == 0 && ps.unique_of[1] == 1 && ps.unique_of[2] == 0);
            REQUIRE(ps.ids_start[0] == 0 && ps.ids_start[1] == 2 && ps.ids_start[2] == 3);
            REQUIRE(ps.ids[0] == 0 && ps.ids[1] == 2 && ps.ids[2] == 1);
            const auto plan = initial_plan(4, cfg, ps);
            REQUIRE(plan.K == 2 && plan.overlap == 1);
            REQUIRE(initial_plan(0, cfg, ps).K == 0);
            const u8 raw[] = {'A', 'b', 'A', 'B'};
            const ChunkView view{raw, 3, 4, 0};
            REQUIRE(view.owns(2, 2));
            REQUIRE(!view.owns(3, 1));
            REQUIRE(!view.owns(2, 3));
            SessionReport r(mem, plan, ps.U(), OutputMode::Counts);
            r.counts[0] = 2;
            r.counts[1] = 2;
            REQUIRE(r.matches_for_original_ids(ps) == 6);
            REQUIRE(r.head.capacity() == 0);
            REQUIRE(resolve_output(true, true) == OutputMode::Timing);
            cfg.chunk_size = ps.max_len;
            require_error<UsageError>([&] { (void)initial_plan(4, cfg, ps); });
            require_error<BudgetExceeded>([&] { BudgetResource::Hold large(mem, mem.limit()); });
        }
        REQUIRE(mem.live() == 0 && mem.peak() <= mem.limit());
        std::cout << "OK: data contract + independent oracle. No searcher in this test.\n";
        return 0;
    } catch (const std::exception& ex) {
        std::cerr << ex.what() << '\n';
        return 1;
    }
}