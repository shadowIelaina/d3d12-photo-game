# 接口约定（v0.1.0 · 冻结）

面向：四位场景作者、全栈工程师、后续维护者。
变更本文件涉及的公开结构前，**必须**同步修改 `tests/` 与本文件，并通知全栈工程师。

---

## 1. 新增一个场景（场景作者只需要做这一件事）

1. 打开 `src/core/SceneLibrary.cpp` 的 `BuildAllScenes()`；
2. 复制一份 `SceneDefinition`，填写下列字段；
3. 用 `MakeLandmark(...)` 添加地标；
4. `scenes.push_back(你的场景)`；
5. 重新构建，逻辑测试与渲染会同时生效（可选：在 `Win32App::Initialize` 里换成你的 id）。

无需修改判定、状态机、相机、UI。

### 1.1 `SceneDefinition` 字段

| 字段 | 类型 | 说明 |
|---|---|---|
| `id` | `std::string` | 唯一 id，`FindScene()` 用 |
| `displayName` | `std::string` | HUD 显示名 |
| `author` | `std::string` | 场景作者 |
| `landmarks` | `std::vector<Landmark>` | 地台、方柱、墙等静态方块 |
| `playerStart` | `Vec3` | 玩家出生点（y 必须为 0） |
| `playerYawDeg` | `float` | 初始朝向（0 = +Z） |
| `spot.center` | `Vec3` | 定点机位光圈中心（y = 0） |
| `spot.radius` | `float` | 进入半径，默认 2 米 |
| `lightDirection` | `Vec3` | 方向光**传播方向**（着色器内取反作为入射方向） |
| `lightColor` | `Vec3` | 方向光颜色 |
| `skyColor` | `Vec3` | 天空/雾颜色 |
| `ambient` | `float` | 预留：环境光强度 |

### 1.2 `Landmark` 字段

| 字段 | 类型 | 说明 |
|---|---|---|
| `name` | `std::string` | 调试名 |
| `bounds` | `Aabb` | 世界空间包围盒 |
| `color` | `Vec3` | 顶点色（0–1） |
| `solid` | `bool` | 是否参与角色胶囊碰撞 |
| `occluder` | `bool` | 是否参与拍照遮挡射线 |

### 1.3 必须遵守的约束

1. **被摄主体就是玩家角色**：不要为“模特”另建模型；
   判定用的主体中心 = 角色脚底 + `GameConfig::subjectCenterHeight`。
2. `spot.center` 必须放在角色能站立的地面上；玩家站进光圈才能按 F。
   光圈半径决定容错，不要小于 1 米，否则很难站进去。
3. **地台不要设成 `solid = true`**：角色脚底固定贴 `y = 0`，地台参与碰撞会把人顶飞。
   地台通常 `solid = false, occluder = false`（在脚下不会挡镜头）。
4. 每个 `Landmark` 的 AABB 不要重叠得太夸张；碰撞解算按顺序推挤，
   重叠过多可能出现抖动。
5. 光照方向建议从斜上方来（例如 `(-0.45, -0.8, -0.35)`），否则灰盒缺乏体积感。
6. 单位统一为米；角色高 1.75 米，可据此判断方柱尺寸。
7. 想在场景里制造“绕到某个角度会被挡住”的玩法，把遮挡柱放在
   机位与主体连线的侧前方，并保持 `occluder = true`。

---

## 2. `GameSession` 公开接口

`src/core/GameSession.h`。逻辑层唯一入口，渲染层只读。

### 2.1 构造与推进

| 方法 | 说明 |
|---|---|
| `GameSession(const SceneDefinition&, const GameConfig& = {})` | 初始化角色、碰撞体、遮挡体、弹簧臂 |
| `void Update(float dt, const InputState&)` | 每帧推进；`dt` 会被限制在 `[0, 0.1]` |
| `void SetAspectRatio(float)` | 窗口变化时同步，影响投影与判定 |
| `void SetPlayerPosition(const Vec3&, float yaw)` | 传送（调试/测试/开场） |

### 2.2 语义化操作（HUD 与按键只调这些）

| 方法 | 合法前置状态 | 效果 |
|---|---|---|
| `bool EnterAim()` | `Explore` 且 `InShootingZone()` | 记录锚点、角色面向镜头、进入 `Aim` |
| `bool Shutter()` | `Aim` | 冻结快照、立即判定、进入 `Shot` |
| `void NotifyFrameRendered()` | `Shot` | 冻结帧呈现后进入 `Result` |
| `bool Retake()` | `Result` | 恢复快门机位/朝向，回到 `Aim` |
| `bool ReturnToExplore()` | `Aim` / `Result` | 回探索，弹簧臂复位 |
| `bool TogglePause()` | `Explore/Aim/Result` 或 `Pause` | 暂停/恢复 |
| `bool AdjustFov(float deltaDeg)` | `Aim` | 钳制到 25–100，返回是否变化 |

返回值 `false` 表示操作被拒绝，调用方不需要额外判断状态。

### 2.3 只读访问

| 方法 | 说明 |
|---|---|
| `EGameState State()` | 当前状态 |
| `bool InShootingZone()` | 角色是否在光圈内（水平距离） |
| `Vec3 AimAnchor()` | 6 米球心（首次进入拍照的相机位置） |
| `const CameraState& Camera()` | 当前相机 |
| `const CharacterState& Character()` | 当前角色 |
| `const JudgeResult& LastResult()` | 最近一次判定 |
| `SessionSnapshot BuildSnapshot()` | 渲染/HUD 用快照 |
| `JudgeInput BuildJudgeInput()` | 当前帧的判定输入（测试复用） |

### 2.4 `SessionSnapshot` 字段

| 字段 | 说明 |
|---|---|
| `state` | 当前状态 |
| `camera` | 位置/偏航/俯仰/FOV |
| `actorPosition`, `actorYaw` | 角色姿态（用于渲染模型） |
| `inZone`, `canEnterPhoto` | 光圈判定与 F 提示 |
| `frozen` | `Shot`/`Pause` 为 true（渲染可用于表现） |
| `fov`, `aspect`, `time` | 渲染参数；`time` 在冻结状态不增长 |
| `aimAnchorDistance` | 相机距 6 米球心，HUD 显示 |
| `bars` | 四条实时进度：`distance/azimuth/framing/timing`，均 0–1 |
| `hint` | 当前状态的一句可执行提示 |
| `hasResult`, `result` | 是否处于出分页与判定结果 |

---

## 3. 判定接口

### 3.1 输入 `JudgeInput`

| 字段 | 说明 |
|---|---|
| `camera` | 快门瞬间的相机 |
| `aspectRatio`, `nearZ`, `farZ` | 投影参数（近 0.05 / 远 200） |
| `subjectCenter`, `subjectExtents` | 主体包围盒 |
| `subjectYaw` | 主体朝向（用于方位角） |
| `timeSeconds` | 冻结时刻（用于时机脉动） |
| `occluders` | 遮挡 AABB 列表 |

### 3.2 输出 `JudgeResult`

| 字段 | 说明 |
|---|---|
| `success`, `failedStep` | 是否通过；失败步骤 0–6，`-1` 全过 |
| `score`, `stars` | 分数 0–100；星级 0–3（失败为 0） |
| `summary` | 一句话结果；失败时等于该步提示 |
| `steps[8]` | `evaluated/passed/progress/value/unit/hint` |
| `bars[4]` | 冻结瞬间的四条进度，顺序固定：距离/朝向/入框/时机 |

`bars` 顺序是 HUD 契约，不要重排。

---

## 4. 渲染契约

| 约定 | 值 |
|---|---|
| 顶点结构 | `MeshVertex` 44 字节，字段顺序 position/normal/color/sway |
| 输入布局 | POSITION → NORMAL → COLOR → TEXCOORD0（sway.xy） |
| 根签名 | b0 = 36 个 32 位常量；b1 = 24 个 32 位常量 |
| FrameCB | viewProj(16) + cameraPos(4) + lightDir(4) + time(4) + skyColor(4) + lightColor(4) |
| ObjectCB | world(16) + baseColor(4) + params(4)；params.x = 自发光 |
| 矩阵 | 行主序 + 行向量；HLSL 用 `row_major`，`mul(v, M)` |
| 世界/相机 | 左手系，+Z 前，NDC 深度 [0,1] |
| 网格上传 | 目前常驻 UPLOAD 堆（启动期同步拷贝） |
| 着色器 | 运行时 `D3DCompileFromFile`，`assets` 路径由 CMake 复制到 exe 同级 `shaders/` |

新增渲染内容时：

- 不要改 `MeshVertex` 字段顺序而不改 `SceneInputLayout()` 与 HLSL；
- 新增常量字段必须同时改 `D3D12Common.h`、`Scene.hlsl`、`kFrameConstantCount`；
- 根常量总大小不能超过 64 DWORD。

---

## 5. 输入契约

`InputState`（由平台层填写，逻辑层不接触 Win32）：

| 字段 | 范围 | 说明 |
|---|---|---|
| `moveForward` | −1..1 | W/S |
| `moveRight` | −1..1 | D/A |
| `moveUp` | −1..1 | E/Q（仅拍照模式使用） |
| `lookYaw`, `lookPitch` | 弧度增量 | 鼠标，每帧累加 |
| `zoomDelta` | 度 | 滚轮，仅 `Aim` 生效 |

斜向输入在逻辑层归一化，保证 0.8 m/s 不会变成 1.13 m/s。

---

## 6. 变更同步清单（改接口前逐条确认）

- [ ] `src/core/PhotoTypes.h` / `JudgeResult` / `SessionSnapshot` 是否新增字段？
- [ ] `tests/` 是否覆盖新字段与新分支？
- [ ] `docs/INTERFACES.md` 与 `README.md` 是否更新？
- [ ] HUD（`ImGuiLayer.cpp`）是否仍能编译并正确显示？
- [ ] 是否通知了全栈工程师与四位场景作者？
- [ ] 运行 `./tools/run_tests.sh` 与 `./tools/static_check.sh` 是否仍全绿？

---

## 7. 已预留的扩展点

| 扩展 | 建议改动位置 | 不需要改动 |
|---|---|---|
| 新场景 | `SceneLibrary.cpp` | 判定/状态机/UI |
| 新判定维度 | `PhotoJudge.cpp` 末尾追加第 9 步 | 相机/角色/场景数据 |
| 多拍摄目标 | 把 `JudgeInput` 的主体参数变成列表 | 渲染层（只需多画一个 Actor） |
| 弹簧臂避障 | `CameraRig::Update` 内做球体射线 | `GameSession` 公开接口 |
| 离线编译着色器 | CMake 增加 FXC 自定义命令 | `Pipeline` 的加载接口 |
| 存档/回放 | 序列化 `SceneDefinition id + 操作序列` | 判定与评分 |

---

## 8. 测试即合同

`tests/` 里的 36 个用例是当前接口的行为合同，尤其是：

- `状态机_合法转移链` / `状态机_非法转移被拒绝`；
- `拍照微调_六米活动范围钳制` / `拍照微调_重拍后仍以原进入点为球心`；
- `判定_*在第一步/第二步/...早退`；
- `评分_三星二星一星`。

如果新需求要让这些测试失败，说明接口语义变了——先改文档、再改测试、最后改实现，
不要静默改实现让测试“消失”。
