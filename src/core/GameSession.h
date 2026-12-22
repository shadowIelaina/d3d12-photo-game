#pragma once
// =============================================================================
// GameSession.h —— 玩法总装（渲染无关）
// 把角色、弹簧臂、状态机、判定、HUD 快照组装成一个可以脱离 D3D12 驱动的东西：
//   - Windows 端：Win32 主循环 -> Update(dt, input) -> 渲染 Snapshot()
//   - Linux 端：测试代码直接调方法 + Update，验证状态机/6 米限制/八步判定
// =============================================================================
#include <string>
#include <vector>

#include "CameraRig.h"
#include "CharacterController.h"
#include "GameConfig.h"
#include "PhotoJudge.h"
#include "PhotoTypes.h"
#include "SceneTypes.h"
#include "StateMachine.h"

namespace lantern {

class GameSession {
public:
    GameSession(const SceneDefinition& scene, const GameConfig& cfg = GameConfig());

    // 每帧推进（dt 会被限制在 [0, 0.1]，避免切窗口后瞬移）
    void Update(float dt, const InputState& input);

    // ---- 状态机语义操作，返回是否被接受 ----
    bool EnterAim();          // Explore -> Aim（必须在定点光圈内）
    bool Shutter();           // Aim -> Shot（冻结并立即判定）
    void NotifyFrameRendered();  // Shot 冻结帧渲染完成后 -> Result
    bool Retake();            // Result -> Aim，机位/朝向原样恢复
    bool ReturnToExplore();   // Aim/Result -> Explore
    bool TogglePause();       // Explore/Aim/Result <-> Pause
    bool AdjustFov(float deltaDegrees);  // 仅拍照模式，钳制到 photoFovMin..photoFovMax（20..100）

    // ---- 探索相机模式（v0.3.6）----
    // 默认 Follow = 轨道相机：鼠标环绕 / 滚轮 0.8..5 m，枢轴点始终在画面正中心；
    // Debug = 自由相机：额外允许 Q/E 升降、肩偏移，按 yaw/pitch 朝向、不强制居中。
    bool ToggleCameraMode();
    ECameraMode CameraMode() const { return cameraMode_; }

    // 居中调试开关（F3）：在 HUD 上输出枢轴的 NDC 坐标
    bool ToggleCenterDebug();
    bool CenterDebugOn() const { return centerDebug_; }
    // 枢轴点经 View×Proj + 透视除法后的 NDC 坐标（x/y 应接近 0）
    Vec2 PivotNdc() const;

    // ---- 外部环境 / 设置 ----
    void SetAspectRatio(float aspect);
    // 设置面板 / ini：弹簧臂长度与右肩偏移
    void SetArmLength(float length);
    void SetShoulderOffset(float offset);
    void SetPlayerPosition(const Vec3& position, float yaw);

    // ---- 只读访问 ----
    EGameState State() const { return fsm_.State(); }
    bool InShootingZone() const;
    bool HasResult() const { return hasResult_; }
    const JudgeResult& LastResult() const { return result_; }
    Vec3 AimAnchor() const { return aimAnchor_; }
    float Time() const { return time_; }
    float AspectRatio() const { return aspect_; }
    const CharacterState& Character() const { return actor_; }
    const CameraState& Camera() const { return camera_; }
    const SceneDefinition& Scene() const { return scene_; }
    const GameConfig& Config() const { return cfg_; }
    const std::vector<Aabb>& Occluders() const { return occluders_; }

    // 渲染/HUD 的只读快照
    SessionSnapshot BuildSnapshot() const;

    // 判定输入（测试可复用，验证 HUD 实时进度条）
    JudgeInput BuildJudgeInput() const;

private:
    void UpdateExplore(float dt, const InputState& input);
    void UpdateAim(float dt, const InputState& input);
    // 把弹簧臂机位同步到 camera_
    void SyncCameraFromRig();
    void AimAtSubject();
    void ClampAimCamera();
    Vec3 SubjectCenter() const;
    Vec3 PivotPoint() const;
    float ShakeRollDeg() const;

    struct ShotSnapshot {
        CameraState camera;
        CharacterState actor;
        float time = 0.0f;
    };

    SceneDefinition scene_;
    GameConfig cfg_;
    PhotoStateMachine fsm_;
    CharacterController controller_;
    ThirdPersonRig rig_;
    CharacterState actor_;
    CameraState camera_;
    Vec3 aimAnchor_{0.0f, 0.0f, 0.0f};
    ECameraMode cameraMode_ = ECameraMode::Follow;  // 默认轨道相机
    bool centerDebug_ = false;                      // F3 居中调试覆盖层
    float photoFov_ = 45.0f;
    float time_ = 0.0f;
    float aspect_ = 16.0f / 9.0f;
    std::vector<Aabb> occluders_;

    JudgeResult result_;
    bool hasResult_ = false;

    ShotSnapshot shot_;
    int freezeFrames_ = 0;
};

} // namespace lantern
