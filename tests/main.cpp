// =============================================================================
// main.cpp —— 测试入口：逐个运行并统计
// =============================================================================
#include <cstdio>

#include "TestFramework.h"

int main() {
    std::printf("==================================================================\n");
    std::printf(" 提灯者 · 拍照玩法纯逻辑测试（Linux / g++，不依赖 D3D12）\n");
    std::printf("==================================================================\n\n");

    int passed = 0;
    int failed = 0;
    for (const auto& test : testfw::Registry()) {
        testfw::CaseFailures() = 0;
        const int before = testfw::FailedChecks();
        std::printf("[ 运行 ] %s\n", test.name.c_str());
        test.fn();
        if (testfw::FailedChecks() == before && testfw::CaseFailures() == 0) {
            std::printf("[ 通过 ] %s\n\n", test.name.c_str());
            ++passed;
        } else {
            std::printf("[ 失败 ] %s\n\n", test.name.c_str());
            ++failed;
        }
    }

    std::printf("------------------------------------------------------------------\n");
    std::printf("用例：%d 通过 / %d 失败；断言：%d 条，失败 %d 条\n", passed, failed,
                testfw::TotalChecks(), testfw::FailedChecks());
    std::printf("------------------------------------------------------------------\n");
    return failed == 0 ? 0 : 1;
}
