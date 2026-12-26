#ifndef PSEARCH_SEQ_TEST_CHECK_HPP_INCLUDED
#define PSEARCH_SEQ_TEST_CHECK_HPP_INCLUDED
#include <iostream>
#include <stdexcept>
#include <string>

// Không dùng assert() cho test: đây là kiểm tra cả khi NDEBUG được định nghĩa.
#define REQUIRE(cond)                                                                                   \
    do {                                                                                                \
        if (!(cond))                                                                                    \
            throw std::logic_error(std::string(__FILE__) + ":" + std::to_string(__LINE__) + ": " +      \
                                   #cond);                                                              \
    } while (false)

template <class E, class F> void require_error(F&& action) {
    try {
        action();
    } catch (const E&) {
        return;
    }
    throw std::logic_error("expected an exception");
}
#endif