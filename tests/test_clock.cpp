#include "support.hpp"
#include "psearch/engine/finish.hpp"
#include <cmath>
using namespace psearch;
namespace {
Clock::time_point instant{};
Clock::time_point fake_now() noexcept {
    return instant;
}
void tick(int ms) {
    instant += std::chrono::milliseconds(ms);
}
bool near(double a, double b) {
    return std::abs(a - b) < 1e-10;
}
void exercise(bool full, bool fail_json) {
    const auto begin = fake_now();
    PhaseTimes t;
    {
        PhaseTimer merging(t.merge, fake_now);
        tick(12);
        merging.pause();
        merging.pause();
        tick(6);
        merging.resume();
        merging.resume();
        tick(7);
    }
    REQUIRE(near(t.merge, 0.019));
    bool verified = false, written = false, published = false;
    auto finish = [&] {
        engine::detail::finish_session(
            t, begin, full, [&] { tick(31); },
            [&] {
                tick(8);
                verified = true;
            },
            [&] {
                REQUIRE(verified);
                tick(500);
                if (fail_json) throw IoError("write summary");
                written = true;
            },
            [&] {
                REQUIRE(written);
                tick(250);
                published = true;
            },
            fake_now);
    };
    if (fail_json)
        require_error<IoError>(finish);
    else
        finish();
    REQUIRE(published == !fail_json);
    if (published) tick(125); // in màn hình
    REQUIRE(near(t.output, full ? .031 : 0.0));
    REQUIRE(near(t.total, full ? .064 : .033));
}
void run() {
    for (bool full : {false, true})
        for (bool fail : {false, true})
            exercise(full, fail);
}
} // namespace
int main() {
    return test::run(run);
}
