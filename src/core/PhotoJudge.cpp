// =============================================================================
// PhotoJudge.cpp —— 八步早退判定实现
// 所有阈值来自 GameConfig，场景作者可以按场景调，但流程顺序固定。
// =============================================================================
#include "PhotoJudge.h"

#include <cmath>
#include <cstdio>

namespace lantern {
namespace {

// 梯形隶属度：good 区间内为 1，向 lo/hi 线性衰减，区间外为 0
float TrapezoidQuality(float value, float goodLo, float goodHi, float lo, float hi) {
    if (value < lo || value > hi) return 0.0f;
    if (value < goodLo) {
        const float denom = std::max(goodLo - lo, 1e-4f);
        return Clamp01((value - lo) / denom);
    }
    if (value > goodHi) {
        const float denom = std::max(hi - goodHi, 1e-4f);
        return Clamp01((hi - value) / denom);
    }
    return 1.0f;
}

bool ProjectPoint(const Mat4& viewProj, const Vec3& p, Vec3& ndc) {
    const float cx = p.x * viewProj.m[0] + p.y * viewProj.m[4] + p.z * viewProj.m[8] + viewProj.m[12];
    const float cy = p.x * viewProj.m[1] + p.y * viewProj.m[5] + p.z * viewProj.m[9] + viewProj.m[13];
    const float cz = p.x * viewProj.m[2] + p.y * viewProj.m[6] + p.z * viewProj.m[10] + viewProj.m[14];
    const float cw = p.x * viewProj.m[3] + p.y * viewProj.m[7] + p.z * viewProj.m[11] + viewProj.m[15];
    if (cw <= 1e-4f) return false;  // 在相机后方
    ndc = Vec3(cx / cw, cy / cw, cz / cw);
    return true;
}

// 提灯脉动：0..1，1 = 灯最亮、姿态最稳，是按下快门的最佳时机
float TimingPulse(float timeSeconds, float period) {
    if (period <= 1e-3f) return 1.0f;
    const float phase = 2.0f * kPi * timeSeconds / period;
    return 0.5f - 0.5f * std::cos(phase);
}

float AzimuthDegrees(const JudgeInput& input) {
    Vec3 toCam = input.camera.position - input.subjectCenter;
    toCam.y = 0.0f;
    const float len = toCam.Length();
    if (len < 1e-4f) return 0.0f;
    toCam = toCam / len;
    const Vec3 facing(std::sin(input.subjectYaw), 0.0f, std::cos(input.subjectYaw));
    const float cosAngle = Clamp(Dot(facing, toCam), -1.0f, 1.0f);
    return Rad2Deg(std::acos(cosAngle));
}

char* FormatHint(char* buffer, size_t size, const char* fmt, double a = 0.0, double b = 0.0,
                 int c = 0) {
    std::snprintf(buffer, size, fmt, a, b, c);
    return buffer;
}

} // namespace

FramingMetrics ComputeFraming(const JudgeInput& input) {
    FramingMetrics metrics;
    const Mat4 view = input.camera.ViewMatrix();
    const Mat4 proj = input.camera.ProjMatrix(input.aspectRatio, input.nearZ, input.farZ);
    const Mat4 viewProj = view * proj;

    Vec3 centerNdc;
    if (ProjectPoint(viewProj, input.subjectCenter, centerNdc)) {
        metrics.centerProjected = true;
        metrics.centerNdc = centerNdc;
        metrics.centerOffset = std::sqrt(centerNdc.x * centerNdc.x + centerNdc.y * centerNdc.y);
    }

    // 屏占比：用主体包围球在画面高度方向上的直径占比。
    // 不用 AABB 投影包围盒，避免"近处角点被透视放大"导致构图稍近就爆表。
    const float distance = (input.camera.position - input.subjectCenter).Length();
    const float maxExtent = std::max(input.subjectExtents.x,
                                     std::max(input.subjectExtents.y, input.subjectExtents.z));
    const float tanHalf = std::tan(Deg2Rad(input.camera.fovY * 0.5f));
    if (distance > 1e-4f && tanHalf > 1e-5f) {
        metrics.coverage = maxExtent / (distance * tanHalf);
    }

    // 8 个角点是否都在相机前方（第 6 步会逐点检查边界）
    const Aabb box = Aabb::FromCenterExtents(input.subjectCenter, input.subjectExtents);
    for (int i = 0; i < 8; ++i) {
        const Vec3 corner((i & 1) ? box.max.x : box.min.x,
                          (i & 2) ? box.max.y : box.min.y,
                          (i & 4) ? box.max.z : box.min.z);
        Vec3 ndc;
        if (!ProjectPoint(viewProj, corner, ndc)) {
            metrics.anyCornerBehind = true;
            break;
        }
    }
    return metrics;
}

HudBars ComputeLiveBars(const JudgeInput& input, const GameConfig& cfg) {
    HudBars bars;
    const float distance = (input.camera.position - input.subjectCenter).Length();
    const float azimuth = AzimuthDegrees(input);
    const FramingMetrics framing = ComputeFraming(input);

    bars.distance = TrapezoidQuality(distance, cfg.judgeDistanceGoodMin, cfg.judgeDistanceGoodMax,
                                     cfg.judgeDistanceMin, cfg.judgeDistanceMax);
    bars.azimuth = TrapezoidQuality(azimuth, cfg.judgeAzimuthGoodMin, cfg.judgeAzimuthGoodMax,
                                    cfg.judgeAzimuthMin, cfg.judgeAzimuthMax);
    const float coverageQ = TrapezoidQuality(framing.coverage, cfg.judgeCoverageGoodMin,
                                             cfg.judgeCoverageGoodMax, cfg.judgeCoverageMin,
                                             cfg.judgeCoverageMax);
    float centerQ = 0.0f;
    if (framing.centerProjected) {
        centerQ = Clamp01(1.0f - framing.centerOffset / 0.6f);
    }
    bars.framing = std::min(coverageQ, centerQ);
    bars.timing = TimingPulse(input.timeSeconds, cfg.timingPeriod);
    bars.timingValid = true;
    return bars;
}

JudgeResult EvaluatePhoto(const JudgeInput& input, const GameConfig& cfg) {
    JudgeResult result;
    for (int i = 0; i < 8; ++i) {
        result.steps[i].step = static_cast<EJudgeStep>(i);
        result.steps[i].name = JudgeStepName(static_cast<EJudgeStep>(i));
    }

    const Vec3 subjectBoxCenter = input.subjectCenter;
    const Aabb subjectBox = Aabb::FromCenterExtents(subjectBoxCenter, input.subjectExtents);
    const float distance = (input.camera.position - subjectBoxCenter).Length();
    const float azimuth = AzimuthDegrees(input);
    const float pitchDeg = Rad2Deg(input.camera.pitch);
    const float nearest = DistancePointAabb(input.camera.position, subjectBox);
    const FramingMetrics framing = ComputeFraming(input);
    const float timing = TimingPulse(input.timeSeconds, cfg.timingPeriod);

    const HudBars bars = ComputeLiveBars(input, cfg);
    result.bars[0] = bars.distance;
    result.bars[1] = bars.azimuth;
    result.bars[2] = bars.framing;
    result.bars[3] = bars.timing;

    const float nearLimit = std::max(cfg.judgeNearMargin, cfg.judgeNearPlane * 2.0f);
    const float coverage = framing.coverage;
    const float centerLimit = cfg.judgeCenterLimit;

    char hint[256] = {0};
    int failed = -1;

    // ---- 第 1 步：距离 ----
    {
        JudgeStepResult& step = result.steps[0];
        step.evaluated = true;
        step.value = distance;
        step.unit = "m";
        step.progress = bars.distance;
        step.passed = distance >= cfg.judgeDistanceMin && distance <= cfg.judgeDistanceMax;
        if (!step.passed) {
            if (distance < cfg.judgeDistanceMin) {
                step.hint = FormatHint(hint, sizeof(hint),
                                       "太近了：后退到 %.1f 米以外（当前 %.1f 米）",
                                       static_cast<double>(cfg.judgeDistanceMin),
                                       static_cast<double>(distance));
            } else {
                step.hint = FormatHint(hint, sizeof(hint),
                                       "太远了：向前靠近到 %.1f 米左右（当前 %.1f 米）",
                                       static_cast<double>(cfg.judgeDistanceGoodMax),
                                       static_cast<double>(distance));
            }
            failed = 0;
        }
    }

    // ---- 第 2 步：方位角 ----
    if (failed < 0) {
        JudgeStepResult& step = result.steps[1];
        step.evaluated = true;
        step.value = azimuth;
        step.unit = "deg";
        step.progress = bars.azimuth;
        step.passed = azimuth >= cfg.judgeAzimuthMin && azimuth <= cfg.judgeAzimuthMax;
        if (!step.passed) {
            if (azimuth < cfg.judgeAzimuthMin) {
                step.hint = FormatHint(hint, sizeof(hint),
                                       "太正了：向左或向右横移，绕到侧前方约 %.0f 度（当前 %.0f 度）",
                                       static_cast<double>(cfg.judgeAzimuthGoodMax),
                                       static_cast<double>(azimuth));
            } else {
                step.hint = FormatHint(hint, sizeof(hint),
                                       "拍到背面了：绕到角色正面 3/4 角度（当前 %.0f 度）",
                                       static_cast<double>(azimuth));
            }
            failed = 1;
        }
    }

    // ---- 第 3 步：相机俯仰 ----
    if (failed < 0) {
        JudgeStepResult& step = result.steps[2];
        step.evaluated = true;
        step.value = pitchDeg;
        step.unit = "deg";
        step.progress = TrapezoidQuality(pitchDeg, cfg.judgePitchGoodMin, cfg.judgePitchGoodMax,
                                         cfg.judgePitchMin, cfg.judgePitchMax);
        step.passed = pitchDeg >= cfg.judgePitchMin && pitchDeg <= cfg.judgePitchMax;
        if (!step.passed) {
            step.hint = FormatHint(hint, sizeof(hint),
                                   "俯仰不合适：把镜头抬平到 %.0f 度左右（当前 %.0f 度）",
                                   0.0, static_cast<double>(pitchDeg));
            failed = 2;
        }
    }

    // ---- 第 4 步：近平面 ----
    if (failed < 0) {
        JudgeStepResult& step = result.steps[3];
        step.evaluated = true;
        step.value = nearest;
        step.unit = "m";
        step.progress = nearest >= nearLimit ? 1.0f : Clamp01(nearest / nearLimit);
        step.passed = nearest >= nearLimit;
        if (!step.passed) {
            step.hint = "离得太近，近平面切到主体了：先后退至少一米再拍";
            failed = 3;
        }
    }

    // ---- 第 5 步：屏幕投影与屏占比 ----
    if (failed < 0) {
        JudgeStepResult& step = result.steps[4];
        step.evaluated = true;
        step.value = coverage;
        step.unit = "ratio";
        step.progress = bars.framing;
        const bool centerOk = framing.centerProjected &&
                              std::fabs(framing.centerNdc.x) <= centerLimit &&
                              std::fabs(framing.centerNdc.y) <= centerLimit;
        const bool coverageOk = coverage >= cfg.judgeCoverageMin && coverage <= cfg.judgeCoverageMax;
        step.passed = centerOk && coverageOk;
        if (!step.passed) {
            if (!centerOk) {
                step.hint = FormatHint(hint, sizeof(hint),
                                       "主体出画了：把角色挪回取景框中央（当前偏移 %.2f）",
                                       static_cast<double>(framing.centerOffset));
            } else if (coverage < cfg.judgeCoverageMin) {
                step.hint = FormatHint(hint, sizeof(hint),
                                       "角色太小：靠近一点或收窄 FOV（当前占屏 %.0f%%）",
                                       static_cast<double>(coverage * 100.0f));
            } else {
                step.hint = FormatHint(hint, sizeof(hint),
                                       "构图太满：后退一点或放宽 FOV（当前占屏 %.0f%%）",
                                       static_cast<double>(coverage * 100.0f));
            }
            failed = 4;
        }
    }

    // ---- 第 6 步：目标角点全部在安全边距内 ----
    if (failed < 0) {
        JudgeStepResult& step = result.steps[5];
        const Mat4 viewProj = input.camera.ViewMatrix() *
                              input.camera.ProjMatrix(input.aspectRatio, input.nearZ, input.farZ);
        int inside = 0;
        for (int i = 0; i < 8; ++i) {
            const Vec3 corner((i & 1) ? subjectBox.max.x : subjectBox.min.x,
                              (i & 2) ? subjectBox.max.y : subjectBox.min.y,
                              (i & 4) ? subjectBox.max.z : subjectBox.min.z);
            Vec3 ndc;
            if (!ProjectPoint(viewProj, corner, ndc)) continue;
            if (std::fabs(ndc.x) <= cfg.judgeCornerMargin &&
                std::fabs(ndc.y) <= cfg.judgeCornerMargin) {
                ++inside;
            }
        }
        step.evaluated = true;
        step.value = static_cast<float>(inside);
        step.unit = "corners";
        step.progress = static_cast<float>(inside) / 8.0f;
        step.passed = inside == 8;
        if (!step.passed) {
            step.hint = FormatHint(hint, sizeof(hint),
                                   "有身体部位出框了：退后一点留出边距（%d/8 个角点在框内）", 0.0,
                                   0.0, inside);
            failed = 5;
        }
    }

    // ---- 第 7 步：遮挡射线 ----
    if (failed < 0) {
        JudgeStepResult& step = result.steps[6];
        const Vec3 samples[5] = {
            subjectBoxCenter,
            subjectBoxCenter + Vec3(input.subjectExtents.x * 0.7f, 0.0f, 0.0f),
            subjectBoxCenter - Vec3(input.subjectExtents.x * 0.7f, 0.0f, 0.0f),
            subjectBoxCenter + Vec3(0.0f, input.subjectExtents.y * 0.7f, 0.0f),
            subjectBoxCenter - Vec3(0.0f, input.subjectExtents.y * 0.7f, 0.0f),
        };
        int blocked = 0;
        for (const Vec3& sample : samples) {
            const Vec3 delta = sample - input.camera.position;
            for (const Aabb& box : input.occluders) {
                float tEnter = 0.0f;
                if (box.IntersectRay(input.camera.position, delta, 0.999f, tEnter) &&
                    tEnter > 0.001f) {
                    ++blocked;
                    break;
                }
            }
        }
        step.evaluated = true;
        step.value = static_cast<float>(blocked);
        step.unit = "rays";
        step.progress = 1.0f - static_cast<float>(blocked) / 5.0f;
        step.passed = blocked == 0;
        if (!step.passed) {
            step.hint = FormatHint(hint, sizeof(hint),
                                   "被方块挡住了：向左或向右移动，让视线绕过障碍（%d 条射线被挡）",
                                   0.0, 0.0, blocked);
            failed = 6;
        }
    }

    // ---- 第 8 步：加分项（永不淘汰） ----
    {
        JudgeStepResult& step = result.steps[7];
        // 前面有硬性失败时不结算加分项，HUD 显示"未执行"
        step.evaluated = (failed < 0);
        const float coverageQ = TrapezoidQuality(coverage, cfg.judgeCoverageGoodMin,
                                                 cfg.judgeCoverageGoodMax, cfg.judgeCoverageMin,
                                                 cfg.judgeCoverageMax);
        const float centerQ = framing.centerProjected ? Clamp01(1.0f - framing.centerOffset / 0.6f)
                                                      : 0.0f;
        step.progress = (bars.distance + bars.azimuth + coverageQ + timing + centerQ) / 5.0f;
        step.passed = (failed < 0);
        step.value = step.progress;
        step.unit = "bonus";
    }

    // ---- 汇总 ----
    if (failed >= 0) {
        result.success = false;
        result.failedStep = failed;
        result.summary = result.steps[failed].hint;
        result.score = 0.0f;
        result.stars = 0;
        return result;
    }

    const float coverageQ = TrapezoidQuality(coverage, cfg.judgeCoverageGoodMin,
                                             cfg.judgeCoverageGoodMax, cfg.judgeCoverageMin,
                                             cfg.judgeCoverageMax);
    const float centerQ = framing.centerProjected ? Clamp01(1.0f - framing.centerOffset / 0.6f)
                                                  : 0.0f;
    float score = cfg.scoreBase;
    score += cfg.scoreDistance * bars.distance;
    score += cfg.scoreAzimuth * bars.azimuth;
    score += cfg.scoreCoverage * coverageQ;
    score += cfg.scoreTiming * timing;
    score += cfg.scoreCentering * centerQ;
    score = Clamp(score, 0.0f, 100.0f);

    int stars = 1;
    if (score >= cfg.star3Threshold) {
        stars = 3;
    } else if (score >= cfg.star2Threshold) {
        stars = 2;
    }

    result.success = true;
    result.failedStep = -1;
    result.score = score;
    result.stars = stars;
    result.steps[7].progress = Clamp01((score - cfg.scoreBase) /
                                       std::max(100.0f - cfg.scoreBase, 1.0f));
    result.steps[7].value = score;

    char summary[256] = {0};
    std::snprintf(summary, sizeof(summary), "构图通过：距离 %.1f 米、方位 %.0f 度、占屏 %.0f%%。",
                  static_cast<double>(distance), static_cast<double>(azimuth),
                  static_cast<double>(coverage * 100.0f));
    result.summary = summary;
    return result;
}

} // namespace lantern
