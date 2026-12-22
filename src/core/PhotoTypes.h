#pragma once
// =============================================================================
// PhotoTypes.h —— 玩法层公共类型
// 这些结构同时被逻辑测试、D3D12 渲染层和 ImGui HUD 使用，
// 保证"判定/状态机"与"渲染"之间只有数据快照这一条通路。
// =============================================================================
#include <array>
#include <string>
#include <vector>

#include "LanternMath.h"

namespace lantern {

// 五个基础状态
enum class EGameState {
    Explore,  // 探索：第三人称弹簧臂 + WASD 走动
    Aim,      // 拍照取景：定点机位 + 微调 + FOV
    Shot,     // 快门：冻结一帧
    Result,   // 出分：显示评分/提示，可重拍或返回
    Pause     // 暂停：冻结逻辑，可回到原状态
};

const char* StateLabel(EGameState state);
bool IsPhotoState(EGameState state);  // Aim / Shot / Result

// 探索相机模式（v0.3.5）
//   Follow：默认模式。机位由人物决定，每帧对准人物包围盒中心，忽略一切手动视角输入；
//   Debug ：调试视角。保留鼠标环绕 / 滚轮变焦 / Q E 升降 / 肩偏移等手动调整能力。
enum class ECameraMode {
    Follow = 0,
    Debug
};

const char* CameraModeLabel(ECameraMode mode);  // HUD 用的中文短标签

// 每帧输入（由 Win32 层填充，逻辑层不接触任何平台 API）
struct InputState {
    float moveForward = 0.0f;  // W/S，-1..1
    float moveRight = 0.0f;    // D/A，-1..1
    float moveUp = 0.0f;       // E/Q，-1..1（拍照模式升降）
    float lookYaw = 0.0f;      // 鼠标水平增量（弧度）
    float lookPitch = 0.0f;    // 鼠标垂直增量（弧度）
    float zoomDelta = 0.0f;    // 拍照模式：滚轮 FOV 增量（度）
    float armZoom = 0.0f;      // 探索模式：滚轮弹簧臂缩放格数（正 = 拉近）
    float shoulderDelta = 0.0f;  // 右肩偏移调整量（米，[ / ] 或手柄）
    bool sprint = false;       // Shift：冲刺
    bool walk = false;         // Ctrl：慢走
};

// 八步判定的步骤顺序（前 7 步硬性早退，最后一步只加分）
enum class EJudgeStep {
    Distance = 0,
    Azimuth,
    Pitch,
    NearPlane,
    Framing,
    Corners,
    Occlusion,
    Bonus,
    Count
};

const char* JudgeStepName(EJudgeStep step);

struct JudgeStepResult {
    EJudgeStep step = EJudgeStep::Distance;
    const char* name = "";
    bool evaluated = false;
    bool passed = false;
    float progress = 0.0f;  // 0..1，用于进度条
    float value = 0.0f;     // 原始测量值
    const char* unit = "";
    std::string hint;       // 失败时给出的一句可执行提示
};

struct JudgeResult {
    bool success = false;
    int failedStep = -1;  // 0..7；-1 表示全部通过
    float score = 0.0f;
    int stars = 0;        // 0 = 未通过，1..3 星
    std::string summary;  // 结果面板的一句话
    std::array<JudgeStepResult, 8> steps{};
    // 四条实时进度条：距离 / 朝向 / 入框 / 时机
    std::array<float, 4> bars{};
};

// HUD 用的实时进度条（每帧都可计算，不需要等快门）
struct HudBars {
    float distance = 0.0f;
    float azimuth = 0.0f;
    float framing = 0.0f;
    float timing = 0.0f;
    bool timingValid = true;
};

// 逻辑层交给渲染/HUD 的只读快照
struct SessionSnapshot {
    EGameState state = EGameState::Explore;
    ECameraMode cameraMode = ECameraMode::Follow;  // 探索相机模式（默认轨道相机）
    CameraState camera;
    bool showCenterDebug = false;   // F3：居中调试覆盖层
    Vec2 pivotNdc{0.0f, 0.0f};      // 枢轴点的 NDC 坐标（应接近 0,0）
    float nearZ = 0.1f;             // 渲染用近裁面
    float farZ = 500.0f;            // 渲染用远裁面
    Vec3 actorPosition{0.0f, 0.0f, 0.0f};
    float actorYaw = 0.0f;
    bool inZone = false;
    bool frozen = false;        // Shot/Pause：冻结时间与移动
    bool canEnterPhoto = false;
    float fov = 60.0f;
    float aspect = 16.0f / 9.0f;
    float time = 0.0f;
    float aimAnchorDistance = 0.0f;
    HudBars bars;
    // v0.2.0 HUD 数值与相机状态
    float distanceToSubject = 0.0f;  // 相机到主体中心距离（米）
    float azimuthDeg = 0.0f;         // 主体朝向与"主体→相机"水平夹角（度）
    float armLength = 3.6f;          // 当前弹簧臂实际长度（含遮挡收短）
    bool armBlocked = false;         // 弹簧臂是否因遮挡被收短
    float pitchDeg = 0.0f;           // 相机俯仰（度），水平仪用
    bool flash = false;              // 快门白闪（Shot 帧）
    float actorSpeed01 = 0.0f;       // 角色速度归一化（0..1，冲刺=1），走动起伏用
    std::string hint;           // 当前可执行提示
    bool hasResult = false;
    JudgeResult result;
};

} // namespace lantern
