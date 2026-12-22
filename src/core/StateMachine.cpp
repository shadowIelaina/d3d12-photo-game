// =============================================================================
// StateMachine.cpp —— 状态机转移表
// =============================================================================
#include "StateMachine.h"

namespace lantern {

namespace {
const char* kStateNames[] = {"Explore", "Aim", "Shot", "Result", "Pause"};
}

const char* StateLabel(EGameState state) {
    const int idx = static_cast<int>(state);
    if (idx < 0 || idx >= 5) return "Unknown";
    return kStateNames[idx];
}

bool IsPhotoState(EGameState state) {
    return state == EGameState::Aim || state == EGameState::Shot ||
           state == EGameState::Result;
}

const char* CameraModeLabel(ECameraMode mode) {
    return mode == ECameraMode::Debug ? "自由视角" : "轨道相机";
}

const char* JudgeStepName(EJudgeStep step) {
    switch (step) {
        case EJudgeStep::Distance: return "距离";
        case EJudgeStep::Azimuth: return "方位角";
        case EJudgeStep::Pitch: return "相机俯仰";
        case EJudgeStep::NearPlane: return "近平面";
        case EJudgeStep::Framing: return "屏幕投影";
        case EJudgeStep::Corners: return "目标角点";
        case EJudgeStep::Occlusion: return "遮挡射线";
        case EJudgeStep::Bonus: return "加分项";
        default: return "未知";
    }
}

bool PhotoStateMachine::CanTransition(EGameState to) const {
    const EGameState from = state_;
    if (to == from) return false;

    // 暂停是一个"挂起"状态：只能回到挂起前的状态
    if (from == EGameState::Pause) {
        return to == resumeState_;
    }
    if (to == EGameState::Pause) {
        // 快门帧是瞬时冻结，不允许在其上叠加暂停
        return from == EGameState::Explore || from == EGameState::Aim ||
               from == EGameState::Result;
    }

    switch (to) {
        case EGameState::Aim:
            return from == EGameState::Explore || from == EGameState::Result;
        case EGameState::Shot:
            return from == EGameState::Aim;
        case EGameState::Result:
            return from == EGameState::Shot;
        case EGameState::Explore:
            return from == EGameState::Aim || from == EGameState::Result;
        default:
            return false;
    }
}

bool PhotoStateMachine::TransitionTo(EGameState to) {
    if (!CanTransition(to)) return false;
    if (to == EGameState::Pause) {
        resumeState_ = state_;
    }
    state_ = to;
    history_.push_back(to);
    return true;
}

bool PhotoStateMachine::TogglePause() {
    if (state_ == EGameState::Pause) {
        return TransitionTo(resumeState_);
    }
    return TransitionTo(EGameState::Pause);
}

} // namespace lantern
