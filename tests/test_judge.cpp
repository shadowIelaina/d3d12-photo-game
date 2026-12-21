// =============================================================================
// test_judge.cpp —— 八步早退判定、四条进度条、1-3 星评分
// =============================================================================
#include <string>

#include "GameConfig.h"
#include "GameSession.h"
#include "PhotoJudge.h"
#include "TestFramework.h"
#include "TestUtils.h"

using namespace lantern;

namespace {

GameConfig Cfg() { return GameConfig(); }

bool Hint(const JudgeResult& result, const char* keyword) {
    return result.summary.find(keyword) != std::string::npos;
}

} // namespace

TEST_CASE(判定_理想构图通过全部八步) {
    const GameConfig cfg = Cfg();
    JudgeResult result = EvaluatePhoto(
        testutil::MakeShot(3.4f, 45.0f, 0.0f, 55.0f, testutil::PeakTime(cfg)), cfg);

    CHECK(result.success);
    CHECK(result.failedStep == -1);
    CHECK(result.stars == 3);
    CHECK(result.score > 99.0f);
    for (int i = 0; i < 8; ++i) {
        CHECK(result.steps[i].evaluated);
        CHECK(result.steps[i].passed);
    }
    CHECK_NEAR(result.bars[0], 1.0, 1e-4);
    CHECK_NEAR(result.bars[1], 1.0, 1e-4);
    CHECK_NEAR(result.bars[2], 1.0, 1e-4);
    CHECK_NEAR(result.bars[3], 1.0, 1e-4);

    const FramingMetrics framing = ComputeFraming(
        testutil::MakeShot(3.4f, 45.0f, 0.0f, 55.0f, testutil::PeakTime(cfg)));
    std::printf("    距离=3.4m 方位=45° 俯仰=0° FOV=55° 屏占比=%.3f\n", framing.coverage);
    std::printf("    分数=%.1f 星级=%d 提示=%s\n", result.score, result.stars,
                result.summary.c_str());
}

TEST_CASE(判定_距离过远在第一步早退) {
    const GameConfig cfg = Cfg();
    JudgeResult result = EvaluatePhoto(testutil::MakeShot(12.0f, 45.0f, 0.0f, 55.0f, 0.9f), cfg);
    CHECK(!result.success);
    CHECK(result.failedStep == 0);
    CHECK(result.stars == 0);
    CHECK(result.score == 0.0f);
    CHECK(!result.steps[0].hint.empty());
    CHECK(result.summary == result.steps[0].hint);
    CHECK(!result.steps[1].evaluated);  // 早退
    CHECK_NEAR(result.bars[0], 0.0, 1e-6);
    std::printf("    失败步骤=%d（%s），提示：%s\n", result.failedStep,
                result.steps[0].name, result.summary.c_str());
}

TEST_CASE(判定_距离过近在第一步早退) {
    const GameConfig cfg = Cfg();
    JudgeResult result = EvaluatePhoto(testutil::MakeShot(1.0f, 45.0f, 0.0f, 55.0f, 0.9f), cfg);
    CHECK(!result.success);
    CHECK(result.failedStep == 0);
    CHECK(Hint(result, "太近"));
    std::printf("    提示：%s\n", result.summary.c_str());
}

TEST_CASE(判定_背面在第二步早退) {
    const GameConfig cfg = Cfg();
    JudgeResult result = EvaluatePhoto(testutil::MakeShot(3.4f, 180.0f, 0.0f, 55.0f, 0.9f), cfg);
    CHECK(!result.success);
    CHECK(result.failedStep == 1);
    CHECK(result.steps[0].passed);
    CHECK(Hint(result, "背面"));
    std::printf("    方位角进度=%.2f 提示：%s\n", result.bars[1], result.summary.c_str());
}

TEST_CASE(判定_俯仰过低在第三步早退) {
    const GameConfig cfg = Cfg();
    JudgeResult result = EvaluatePhoto(testutil::MakeShot(3.4f, 45.0f, -41.0f, 55.0f, 0.9f), cfg);
    CHECK(!result.success);
    CHECK(result.failedStep == 2);
    CHECK(result.steps[0].passed);
    CHECK(result.steps[1].passed);
    CHECK(Hint(result, "俯仰"));
    std::printf("    失败步骤=%d 提示：%s\n", result.failedStep, result.summary.c_str());
}

TEST_CASE(判定_近平面在第四步早退) {
    const GameConfig cfg = Cfg();
    JudgeInput shot = testutil::MakeShot(1.85f, 45.0f, 0.0f, 55.0f, 0.9f);
    JudgeResult result = EvaluatePhoto(shot, cfg);
    CHECK(!result.success);
    CHECK(result.failedStep == 3);
    CHECK(result.steps[0].passed);
    CHECK(result.steps[1].passed);
    CHECK(result.steps[2].passed);
    CHECK(Hint(result, "近平面"));
    std::printf("    表面最近距离=%.2f 米（门槛 %.2f）提示：%s\n", result.steps[3].value,
                cfg.judgeNearMargin, result.summary.c_str());
}

TEST_CASE(判定_屏占比过小在第五步早退) {
    const GameConfig cfg = Cfg();
    JudgeResult result = EvaluatePhoto(testutil::MakeShot(8.5f, 45.0f, 0.0f, 100.0f, 0.9f), cfg);
    CHECK(!result.success);
    CHECK(result.failedStep == 4);
    CHECK(Hint(result, "太小"));
    std::printf("    屏占比=%.3f 提示：%s\n", result.steps[4].value, result.summary.c_str());
}

TEST_CASE(判定_屏占比过大在第五步早退) {
    const GameConfig cfg = Cfg();
    JudgeResult result = EvaluatePhoto(testutil::MakeShot(2.6f, 45.0f, 0.0f, 25.0f, 0.9f), cfg);
    CHECK(!result.success);
    CHECK(result.failedStep == 4);
    CHECK(Hint(result, "太满"));
    std::printf("    屏占比=%.3f 提示：%s\n", result.steps[4].value, result.summary.c_str());
}

TEST_CASE(判定_角点出框在第六步早退) {
    const GameConfig cfg = Cfg();
    JudgeInput shot = testutil::MakeShot(3.4f, 45.0f, 0.0f, 55.0f, 0.9f);
    shot.camera.pitch += Deg2Rad(15.0f);  // 主体中心仍在框内，但头顶出框
    JudgeResult result = EvaluatePhoto(shot, cfg);
    CHECK(!result.success);
    CHECK(result.failedStep == 5);
    CHECK(result.steps[4].passed);
    CHECK(Hint(result, "出框"));
    std::printf("    失败步骤=%d（%s）提示：%s\n", result.failedStep, result.steps[5].name,
                result.summary.c_str());
}

TEST_CASE(判定_遮挡射线在第七步早退) {
    const GameConfig cfg = Cfg();
    JudgeInput shot = testutil::MakeShot(3.4f, 45.0f, 0.0f, 55.0f, 0.9f);
    const Vec3 mid = (shot.camera.position + shot.subjectCenter) * 0.5f;
    shot.occluders.push_back(Aabb::FromCenterExtents(mid, Vec3(0.4f, 1.2f, 0.4f)));

    JudgeResult result = EvaluatePhoto(shot, cfg);
    CHECK(!result.success);
    CHECK(result.failedStep == 6);
    CHECK(result.steps[0].passed);
    CHECK(result.steps[5].passed);
    CHECK(Hint(result, "挡住"));
    std::printf("    被挡射线=%d 条，提示：%s\n",
                static_cast<int>(result.steps[6].value), result.summary.c_str());
}

TEST_CASE(判定_最先失败的步骤优先早退) {
    const GameConfig cfg = Cfg();
    JudgeInput shot = testutil::MakeShot(12.0f, 180.0f, -60.0f, 55.0f, 0.9f);
    const Vec3 mid = (shot.camera.position + shot.subjectCenter) * 0.5f;
    shot.occluders.push_back(Aabb::FromCenterExtents(mid, Vec3(0.4f, 1.2f, 0.4f)));
    JudgeResult result = EvaluatePhoto(shot, cfg);
    CHECK(result.failedStep == 0);
    for (int i = 1; i < 7; ++i) CHECK(!result.steps[i].evaluated);
    std::printf("    同时违反多条时只报告第 %d 步（%s）\n", result.failedStep + 1,
                result.steps[0].name);
}

TEST_CASE(判定_四条进度条实时更新) {
    const GameConfig cfg = Cfg();
    const JudgeInput good = testutil::MakeShot(3.4f, 45.0f, 0.0f, 55.0f, testutil::PeakTime(cfg));
    HudBars bars = ComputeLiveBars(good, cfg);
    CHECK_NEAR(bars.distance, 1.0, 1e-4);
    CHECK_NEAR(bars.azimuth, 1.0, 1e-4);
    CHECK_NEAR(bars.framing, 1.0, 1e-4);
    CHECK_NEAR(bars.timing, 1.0, 1e-4);

    const JudgeInput far = testutil::MakeShot(12.0f, 180.0f, 0.0f, 55.0f, 0.0f);
    bars = ComputeLiveBars(far, cfg);
    CHECK_NEAR(bars.distance, 0.0, 1e-6);
    CHECK_NEAR(bars.azimuth, 0.0, 1e-6);
    CHECK_NEAR(bars.timing, 0.0, 1e-6);
    std::printf("    理想：距离=%.2f 朝向=%.2f 入框=%.2f 时机=%.2f\n", 1.0, 1.0, 1.0, 1.0);
    std::printf("    过远+背面+时机谷底：距离=%.2f 朝向=%.2f 入框=%.2f 时机=%.2f\n",
                bars.distance, bars.azimuth, bars.framing, bars.timing);
}

TEST_CASE(判定_时机脉动相位) {
    const GameConfig cfg = Cfg();
    const float peak = testutil::PeakTime(cfg);
    CHECK_NEAR(ComputeLiveBars(testutil::MakeShot(3.4f, 45.0f, 0.0f, 55.0f, 0.0f), cfg).timing,
               0.0, 1e-5);
    CHECK_NEAR(ComputeLiveBars(testutil::MakeShot(3.4f, 45.0f, 0.0f, 55.0f, peak), cfg).timing,
               1.0, 1e-5);
    CHECK_NEAR(
        ComputeLiveBars(testutil::MakeShot(3.4f, 45.0f, 0.0f, 55.0f, cfg.timingPeriod * 0.25f), cfg)
            .timing,
        0.5, 1e-5);
    std::printf("    周期 %.1f 秒：t=0 -> 0，t=%.2f -> 0.5，t=%.2f -> 1\n", cfg.timingPeriod,
                cfg.timingPeriod * 0.25f, peak);
}

TEST_CASE(评分_三星二星一星) {
    const GameConfig cfg = Cfg();

    // 满分：理想构图 + 时机峰值
    JudgeResult best = EvaluatePhoto(
        testutil::MakeShot(3.4f, 45.0f, 0.0f, 55.0f, testutil::PeakTime(cfg)), cfg);
    CHECK(best.success);
    CHECK(best.stars == 3);
    CHECK(best.score > 99.0f);

    // 同一构图但在脉动谷底按快门：少 20 分 -> 80 分，2 星
    JudgeResult mid = EvaluatePhoto(testutil::MakeShot(3.4f, 45.0f, 0.0f, 55.0f, 0.0f), cfg);
    CHECK(mid.success);
    CHECK_NEAR(mid.score, 80.0, 0.5);
    CHECK(mid.stars == 2);

    // 勉强通过：远、偏、且时机谷底 -> 1 星
    JudgeResult weak = EvaluatePhoto(testutil::MakeShot(8.5f, 80.0f, 0.0f, 55.0f, 0.0f), cfg);
    CHECK(weak.success);
    CHECK(weak.score < 65.0f);
    CHECK(weak.score >= 30.0f);
    CHECK(weak.stars == 1);

    std::printf("    满分=%.1f(%d星)  谷底=%.1f(%d星)  勉强=%.1f(%d星)\n", best.score, best.stars,
                mid.score, mid.stars, weak.score, weak.stars);
}

TEST_CASE(判定_失败结果不产生星级) {
    const GameConfig cfg = Cfg();
    JudgeResult result = EvaluatePhoto(testutil::MakeShot(12.0f, 45.0f, 0.0f, 55.0f, 0.9f), cfg);
    CHECK(!result.success);
    CHECK(result.stars == 0);
    CHECK(result.score == 0.0f);
    CHECK(!result.summary.empty());
    std::printf("    失败结果：星级=%d 分数=%.1f 提示=%s\n", result.stars, result.score,
                result.summary.c_str());
}

TEST_CASE(判定_会话内的实时提示与进度条) {
    GameSession session(*FindScene("greybox_01"));
    session.SetPlayerPosition(Vec3(0.0f, 0.0f, 0.0f), 0.0f);
    CHECK(session.EnterAim());

    const SessionSnapshot snap = session.BuildSnapshot();
    CHECK(snap.state == EGameState::Aim);
    CHECK(!snap.hasResult);
    CHECK(!snap.hint.empty());
    const float bars[4] = {snap.bars.distance, snap.bars.azimuth, snap.bars.framing,
                           snap.bars.timing};
    for (int i = 0; i < 4; ++i) {
        CHECK(bars[i] >= 0.0f && bars[i] <= 1.0f);
    }
    // 刚进入时角色面向镜头，方位角为 0，朝向条应接近 0
    CHECK(snap.bars.azimuth < 0.05f);
    CHECK(snap.bars.distance > 0.9f);
    std::printf("    进入机位时实时条：距离=%.2f 朝向=%.2f 入框=%.2f 时机=%.2f\n",
                snap.bars.distance, snap.bars.azimuth, snap.bars.framing, snap.bars.timing);
    std::printf("    HUD 提示：%s\n", snap.hint.c_str());
}
