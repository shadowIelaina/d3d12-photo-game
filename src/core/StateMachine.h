#pragma once
// =============================================================================
// StateMachine.h —— 基础玩法状态机
// 只负责"哪些转移合法"，不负责相机/判定等副作用，方便单独测试。
// 合法转移：
//   Explore -> Aim            （站在定点光圈内）
//   Aim     -> Shot           （快门）
//   Shot    -> Result         （冻结一帧后自动）
//   Result  -> Aim            （重拍，机位/朝向保留）
//   Aim/Result -> Explore     （取消 / 返回）
//   Explore/Aim/Result -> Pause，Pause -> 原状态
// =============================================================================
#include <vector>

#include "PhotoTypes.h"

namespace lantern {

class PhotoStateMachine {
public:
    EGameState State() const { return state_; }
    bool CanTransition(EGameState to) const;
    bool TransitionTo(EGameState to);

    // 语义化封装：返回值 = 本次操作是否被接受。
    // 注意：不能只按目标状态判断，否则 Explore->Aim 会被 Retake 误用。
    bool EnterAim() { return state_ == EGameState::Explore && TransitionTo(EGameState::Aim); }
    bool Shutter() { return state_ == EGameState::Aim && TransitionTo(EGameState::Shot); }
    bool FinishShot() { return state_ == EGameState::Shot && TransitionTo(EGameState::Result); }
    bool Retake() { return state_ == EGameState::Result && TransitionTo(EGameState::Aim); }
    bool ReturnToExplore() {
        return (state_ == EGameState::Aim || state_ == EGameState::Result) &&
               TransitionTo(EGameState::Explore);
    }
    bool TogglePause();

    bool IsPaused() const { return state_ == EGameState::Pause; }
    EGameState ResumeState() const { return resumeState_; }
    int TransitionCount() const { return static_cast<int>(history_.size()); }

private:
    EGameState state_ = EGameState::Explore;
    EGameState resumeState_ = EGameState::Explore;
    std::vector<EGameState> history_;
};

} // namespace lantern
