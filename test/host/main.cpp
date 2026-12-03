#include <cstdlib>
#include <ctime>
#include "harness.h"

namespace test {

Case *&registry()
{
    static Case *head = nullptr;
    return head;
}

int &failures()
{
    static int count = 0;
    return count;
}

}  // namespace test

int main()
{
    int cases = 0;
    for (test::Case *c = test::registry(); c; c = c->next) {
        const int before = test::failures();
        // Every case starts in UTC; cases that need a zone set it explicitly.
        setenv("TZ", "UTC0", 1);
        tzset();
        c->function();
        std::printf("%s %s\n", test::failures() == before ? "PASS" : "FAIL", c->name);
        ++cases;
    }
    std::printf("%d cases, %d failed checks\n", cases, test::failures());
    return test::failures() == 0 ? EXIT_SUCCESS : EXIT_FAILURE;
}
