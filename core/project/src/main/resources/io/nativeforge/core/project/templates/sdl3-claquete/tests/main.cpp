#include <cstdlib>
#include <string_view>

#include "check.h"

// Runs every test, or only those whose name contains the first argument.
int main(int argc, char* argv[]) {
    std::cout << std::unitbuf;  // a crash shows how far it came
    const std::string_view filter = argc > 1 ? argv[1] : "";
    int ran = 0;
    for (const check::Test& test : check::registry()) {
        if (std::string_view(test.name).find(filter) == std::string_view::npos) continue;
        const int failuresBefore = check::failureCount();
        test.run();
        std::cout << (check::failureCount() == failuresBefore ? "PASS " : "FAIL ") << test.name << '\n';
        ++ran;
    }
    std::cout << ran << " tests, " << check::failureCount() << " failed checks\n";
    return check::failureCount() == 0 ? EXIT_SUCCESS : EXIT_FAILURE;
}
