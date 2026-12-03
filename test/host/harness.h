#pragma once

// Minimal dependency-free test harness for host-side unit tests.

#include <cstdio>
#include <cstdlib>

namespace test {

using Function = void (*)();

struct Case {
    const char *name;
    Function function;
    Case *next;
};

Case *&registry();
int &failures();

struct Registrar {
    Case entry;
    Registrar(const char *name, Function function) : entry{name, function, registry()} { registry() = &entry; }
};

inline void fail(const char *file, int line, const char *expression)
{
    std::fprintf(stderr, "%s:%d: CHECK failed: %s\n", file, line, expression);
    ++failures();
}

}  // namespace test

#define TEST_CASE(name)                                         \
    static void name();                                         \
    static test::Registrar name##_registrar(#name, name);       \
    static void name()

#define CHECK(expression)                                                     \
    do {                                                                      \
        if (!(expression)) test::fail(__FILE__, __LINE__, #expression);       \
    } while (0)
