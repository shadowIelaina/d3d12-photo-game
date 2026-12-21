#pragma once
// =============================================================================
// TestFramework.h —— 极简测试框架（不引入第三方依赖，Linux 下直接编译）
// =============================================================================
#include <cmath>
#include <cstdio>
#include <string>
#include <vector>

namespace testfw {

struct TestCase {
    std::string name;
    void (*fn)();
};

inline std::vector<TestCase>& Registry() {
    static std::vector<TestCase> registry;
    return registry;
}
inline int& CaseFailures() {
    static int failures = 0;
    return failures;
}
inline int& TotalChecks() {
    static int checks = 0;
    return checks;
}
inline int& FailedChecks() {
    static int failed = 0;
    return failed;
}

struct Registrar {
    Registrar(const char* name, void (*fn)()) { Registry().push_back({name, fn}); }
};

inline void Check(bool ok, const char* expr, const char* file, int line) {
    ++TotalChecks();
    if (!ok) {
        ++CaseFailures();
        ++FailedChecks();
        std::printf("    [CHECK 失败] %s  (%s:%d)\n", expr, file, line);
    }
}

inline void CheckNear(double a, double b, double eps, const char* expr, const char* file, int line) {
    ++TotalChecks();
    if (!(std::fabs(a - b) <= eps)) {
        ++CaseFailures();
        ++FailedChecks();
        std::printf("    [NEAR 失败] %s：期望 %.5f，实际 %.5f，误差 %.5f > %.5f  (%s:%d)\n",
                    expr, b, a, std::fabs(a - b), eps, file, line);
    }
}

} // namespace testfw

#define TEST_CASE(name)                                              \
    static void name();                                              \
    static ::testfw::Registrar reg_##name(#name, name);              \
    static void name()

#define CHECK(expr) ::testfw::Check((expr), #expr, __FILE__, __LINE__)
#define CHECK_NEAR(a, b, eps) \
    ::testfw::CheckNear((a), (b), (eps), #a " ≈ " #b, __FILE__, __LINE__)
