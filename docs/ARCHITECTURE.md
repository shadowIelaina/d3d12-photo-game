# 架构设计说明（v0.1.0）

本文记录「提灯者」第一版底座的技术选型、分层、数据流与关键取舍，
供四位场景作者、全栈工程师和答辩评审对照实现。

---

## 1. 目标与约束

**目标**

1. Windows + VS2022 可构建的 D3D12 灰盒程序：设备、交换链、深度、描述符堆、
   根签名、PSO、Fence、窗口 resize 齐全。
2. 零骨骼「提灯者」程序化模型 + 顶点摆动、第三人称弹簧臂、胶囊碰撞、WASD。
3. 五态玩法状态机、FOV 25–100、0.8 m/s 微调、6 米活动范围、快门冻结一帧、重拍保留机位。
4. 八步早退拍照判定、四条实时进度条、可执行提示、1–3 星。
5. ImGui HUD；灰盒里一个定点机位，闭环可走通。
6. **玩法数学与状态机必须脱离渲染**，在无 D3D12 的 Linux 上可编译、可测试。

**约束**

- 当前开发环境是 Linux，没有 D3D12 运行库，无法编译/运行 Windows 目标。
- 四人小组并行开发，后续会有四位场景作者在同一框架上加场景，接口必须稳定、低耦合。
- 不做过度设计：第一版优先“能跑通 + 好扩展”，而不是通用引擎。

---

## 2. 关键决策记录（ADR）

### ADR-1：CMake 作为唯一构建入口

- **选择**：CMake 3.20+，Windows 生成 VS2022 工程；Linux 生成测试目标。
- **理由**：同一份工程描述同时服务 Windows 渲染目标和 Linux 测试目标，
  避免维护 `.sln` 与测试脚本两套；VS2022 原生支持“打开文件夹”。
- **备选**：只提交 `.sln` + `.vcxproj`。缺点是无法在 Linux 上产出测试，
  且手写 vcxproj 容易与文件列表漂移。
- **取舍**：首次构建需要本机安装 CMake（VS2022 自带）。

### ADR-2：D3D12 裸写，不引入引擎/框架

- **选择**：直接使用 `ID3D12Device` / 交换链 / 根签名 / PSO / Fence。
- **理由**：课程要求覆盖 D3D12 基础设施；引入引擎会隐藏这些考点，
  也会让四人协作被第三方框架的抽象绑死。
- **备选**：DirectXTK12 简化网格与特效。仅作为后续可选加速，不作为底座。
- **取舍**：代码量更大，但模块边界清晰、可控。

### ADR-3：玩法核心用自研最小数学库

- **选择**：`src/core/LanternMath.h`：`Vec2/Vec3/Mat4/Aabb`，行主序 + 行向量约定。
- **理由**：DirectXMath 是 Windows 头文件，若核心层依赖它，Linux 测试就无法编译；
  玩法只需要向量、矩阵、AABB 求交，自研约 300 行足够。
- **备选**：glm（跨平台）。缺点是多一个第三方依赖，且矩阵约定需要额外对齐。
- **取舍**：自研库不含 SIMD，性能足够（判定每帧只算几十次投影）。

### ADR-4：逻辑与渲染只通过 `SessionSnapshot` 通信

- **选择**：`GameSession` 不包含任何 D3D12/ImGui 类型；渲染层只读取快照。
- **理由**：
  - Linux 测试可以直接驱动 `GameSession`，验证状态机、6 米限制、判定、评分；
  - 渲染/HUD 的崩溃不会污染玩法状态；
  - 后续换渲染后端（或做录像/回放）不需要改玩法。
- **约束**：渲染层禁止调用 `GameSession` 的写接口；HUD 的按钮通过语义化方法
  （`EnterAim/Shutter/Retake/...`）触发，不直接改状态。
- **取舍**：快照按值拷贝（含 `JudgeResult` 的 `std::string`）每帧一次，
  数据量很小（< 2 KB），可接受；如后续成为热点可改为引用 + 版本号。

### ADR-5：根常量代替常量缓冲

- **选择**：根签名两个 32 位常量参数：b0 每帧 36 个 float，b1 每物体 24 个 float。
- **理由**：省掉 CBV 描述符、256 字节对齐、每帧映射上传；
  灰盒 draw call 很少，根常量完全够用。
- **备选**：常量缓冲 + 环形上传堆。场景复杂度上来后再迁移，接口（结构体）不变。
- **取舍**：单次 `SetGraphicsRoot32BitConstants` 有 64 DWORD 上限，当前 36+24 正好够；
  新增字段需要重新规划，已用 `static_assert` 锁死大小。

### ADR-6：单个 HLSL + 单个 PSO

- **选择**：`Scene.hlsl` 同时服务灰盒和角色，材质差异走 `gBaseColor/gParams`；
  关闭背面剔除以支持单面飘带。
- **理由**：第一版只有“受光纯色 + 自发光 + 雾”，没必要为每个材质建 PSO；
  合并后 draw call 与状态切换最少，也减少着色器编译失败点。
- **备选**：灰盒/角色两套 PSO。等出现描边、透明、贴图需求再拆。

### ADR-7：八步早退而不是加权打分

- **选择**：距离、方位、俯仰、近平面、投影/占比、角点、遮挡七道硬门槛顺序判定，
  失败即返回；第八步只算加分。
- **理由**：玩家能明确知道“卡在哪一条”，提示可以具体到修正方向与目标数值；
  避免“什么都差一点”导致分数不可解释。
- **取舍**：严格门槛会让新手前几张照片失败率偏高，因此四条进度条在快门前实时可见，
  且失败提示直接给目标值（如“靠近到 4.2 米左右”）。

### ADR-8：快门冻结一帧由应用层驱动

- **选择**：`Shutter()` 立即判定并进入 `Shot`；应用层在本帧 `Present` 之后调用
  `NotifyFrameRendered()`，状态机才进入 `Result`。
- **理由**：冻结的是真实呈现的一帧，而不是逻辑 tick；测试可以同步调用
  `NotifyFrameRendered()`，无需 sleep 或依赖帧率。
- **取舍**：状态机多了一个“外部通知”入口，已在 `INTERFACES.md` 标注调用时序。

---

## 3. 分层与依赖规则

```text
┌─────────────────────────────────────────────────────────────┐
│ app（Win32 + 输入 + 主循环）                                 │
│   Win32App / main                                           │
└───────────────┬───────────────────────────┬─────────────────┘
                │                           │
┌───────────────▼──────────────┐  ┌─────────▼─────────────────┐
│ render（D3D12 + ImGui）       │  │ core（纯逻辑，无平台依赖） │
│  GfxDevice / Pipeline        │  │  GameSession / FSM        │
│  GpuMesh / Renderer          │  │  PhotoJudge / CameraRig   │
│  ImGuiLayer                  │  │  CharacterController      │
└───────────────┬──────────────┘  │  SceneLibrary / MeshBuilder│
                │                 └─────────┬─────────────────┘
                │  只读 SessionSnapshot     │
                └───────────────────────────┘
                              tests（Linux g++）
```

**依赖规则**

1. `core` 只能包含标准库与自己的头文件；禁止 `<windows.h>`、`<d3d12.h>`、`imgui.h`。
2. `render` 可以依赖 `core` 的数据结构，但不得修改玩法状态。
3. `app` 负责把平台输入翻译成 `InputState`，把按键边沿翻译成语义化操作。
4. `tests` 只链接 `lantern_core`，不链接 D3D12/ImGui。

---

## 4. 帧流程（Windows）

```text
PeekMessage/Dispatch（含 WM_SIZE -> GfxDevice::Resize）
  ↓
ImGui NewFrame（Win32 + DX12 后端）
  ↓
采集输入 -> GameSession::Update(dt, InputState)
  ↓
处理按键边沿 -> EnterAim/Shutter/Retake/ReturnToExplore/TogglePause
  ↓
snapshot = GameSession::BuildSnapshot()
  ↓
GfxDevice::BeginFrame（等待该帧 Fence -> 重置分配器/命令列表
                       -> Present→RT 屏障 -> 绑定 RTV/DSV -> 清屏）
  ↓
Renderer::DrawScene（根常量 -> 灰盒 -> 光圈 -> 角色四零件）
  ↓
ImGui HUD -> ImGui_ImplDX12_RenderDrawData
  ↓
GfxDevice::EndFrame（RT→Present 屏障 -> Execute -> Present -> Signal Fence）
  ↓
GameSession::NotifyFrameRendered（Shot -> Result）
```

帧内资源：3 个命令分配器/命令列表槽位 + 3 个 Fence 值；`BeginFrame` 等待当前
back buffer 对应的上一轮 GPU 工作完成，避免 CPU 跑飞。

---

## 5. 数据模型

| 结构 | 位置 | 职责 |
|---|---|---|
| `GameConfig` | `core/GameConfig.h` | 所有手感/判定/评分参数，唯一数值源 |
| `SceneDefinition` | `core/SceneTypes.h` | 静态场景：地标、光照、玩家出生点、定点机位 |
| `Landmark` | `core/SceneTypes.h` | 带颜色 AABB，同时是碰撞体与遮挡体 |
| `ShootingSpot` | `core/SceneTypes.h` | 定点机位光圈中心与半径 |
| `CharacterState` | `core/CharacterController.h` | 角色位置与朝向（无骨骼，姿态由着色器摆动） |
| `CameraState` | `core/LanternMath.h` | 位置/偏航/俯仰/FOV，探索与拍照共用 |
| `JudgeInput` | `core/PhotoJudge.h` | 一次判定的完整输入（相机、主体、时间、遮挡体） |
| `JudgeResult` | `core/PhotoTypes.h` | 八步明细、四条进度条、分数、星级、提示 |
| `SessionSnapshot` | `core/PhotoTypes.h` | 渲染/HUD 的只读帧快照 |
| `MeshVertex` | `core/MeshBuilder.h` | 44 字节顶点：位置/法线/颜色/摆动权重 |

**不变量**

- 主体中心 = 角色脚底 + `GameConfig::subjectCenterHeight`；
- 主体包围盒半尺寸 = `GameConfig::subjectHalfExtents`；
- 定点机位光圈只决定“能否进入拍照”，不直接决定相机位置；
- 进入拍照时 `aimAnchor = 当前相机位置`，之后所有位置钳制都以它为中心。

---

## 6. 坐标与矩阵约定（必须遵守）

- 世界：**左手系**，`+X` 右、`+Y` 上、`+Z` 前；偏航 `yaw` 绕 Y，俯仰 `pitch` 抬头为正。
- 矩阵：**行主序存储 + 行向量约定**，`v' = v * M`；组合顺序 `world * view * proj`。
- HLSL：常量声明 `row_major float4x4`，顶点变换写 `mul(float4(pos,1), gWorld)`，
  与 CPU 端无需转置。
- 投影：左手系，NDC 深度 `[0,1]`，与 D3D 一致；近平面 0.05，远平面 200。
- 单位：米、秒、弧度（配置里的角度字段以 `Deg` 结尾，使用前换算）。
- 顶点布局（44 字节）：`POSITION`(0) → `NORMAL`(12) → `COLOR`(24) → `TEXCOORD`(36, x=摆动权重, y=相位)。

---

## 7. 判定流水线细节

### 7.1 质量函数

所有进度条都用梯形隶属度：

```text
value 在 [goodMin, goodMax] 内 → 1
value 在 [min, goodMin) / (goodMax, max] → 线性降到 0
value 在 [min, max] 外 → 0
```

屏占比（coverage）定义为**主体包围球在画面高度方向的直径占比**：

```text
coverage = maxExtent / (distance * tan(fovY / 2))
```

不用 AABB 投影包围盒，是因为近处角点会被透视放大，导致“稍微靠近就爆表”，
玩家难以从进度条判断距离。实际是否完整入框由第 6 步的 8 角点检查兜底。

### 7.2 早退与提示

- 前 7 步按固定顺序求值，失败立即 `return`，后续步骤标记 `evaluated = false`；
- 每条失败提示都包含**方向 + 目标值 + 当前值**，例如：
  `“太远了：向前靠近到 4.2 米左右（当前 12.0 米）”`；
- `result.summary` 与失败步骤的 `hint` 完全一致，HUD 只显示一句。

### 7.3 评分

```text
score = 30 + 10*distanceQ + 15*azimuthQ + 20*coverageQ + 20*timingQ + 5*centerQ
```

- `timingQ = 0.5 - 0.5*cos(2π * t / 1.8)`，峰值 = 最佳快门时机；
- 星级阈值 85 / 65；失败时分数与星级均为 0，避免“失败也有分”的误导。

---

## 8. 状态机与 6 米语义

转移表见 README 第 6 节。两个容易产生歧义的决策：

1. **重拍保留什么**
   恢复快门瞬间的相机位置、偏航、俯仰、FOV、角色姿态与时间相位，
   让画面从“拍摄那一刻”继续，方便复现同一构图；
   **不恢复** 6 米锚点（锚点仍是首次进入点），防止反复重拍把活动范围越挪越大。
2. **进入点如何确定**
   `EnterAim` 时把当前弹簧臂机位记为 `aimAnchor`，而不是把光圈中心当球心。
   原因是玩家从不同方向走进光圈，相机已经在角色身后 3.6 米处；
   直接以相机为球心不会产生“瞬移感”，也符合“以进入点为中心 6 米”的字面要求。

位置钳制顺序：先抬到最低眼高 0.45 米，再做球面投影；水平/垂直/斜向统一按
欧氏距离限制，所以向上顶也会停在半径 6 米的球壳上。

---

## 9. 扩展性与可维护性

- **场景扩展**：`SceneDefinition` 是纯数据，四位作者各加一条注册即可；
  渲染层会把所有地标合并成一个网格，新增地标不增加 draw call。
- **数值调整**：`GameConfig` 集中所有阈值，测试直接读取同一份配置，
  改数值不会出现“测试和游戏两套参数”。
- **接口稳定**：`GameSession` 的公开方法只增不改；判定输入/输出结构变更
  必须同步 `tests/` 与 `docs/INTERFACES.md`。
- **可测试性**：核心层无单例、无全局状态、无平台调用；每个测试用例独立构造
  `GameSession`，避免用例间污染。

---

## 10. 风险评估与降级方案

| 风险 | 触发条件 | 影响 | 降级方案 |
|---|---|---|---|
| D3D12 实机编译失败 | 真实 SDK 与模拟头有差异 | 无法出画面 | 按编译器报错修 API；核心逻辑不受影响，测试仍可跑 |
| HLSL 编译失败 | 寄存器/常量布局不一致 | 黑屏 | 用 `D3DCompile` 错误信息定位；必要时退回离线 FXC 编译 |
| 中文字体缺失 | 精简版 Windows 无 msyh.ttc | HUD 方块字 | 回退默认字体并在 HUD 提示；后续随包带字体 |
| 弹簧臂穿墙 | 角色贴近方柱 | 画面穿模 | 在 `CameraRig` 加球体射线裁剪；接口已隔离 |
| 判定过严 | 玩家总在第二步失败 | 挫败感 | 只改 `GameConfig` 阈值，并用测试回归星级分布 |
| 场景作者误改核心 | 直接改 `PhotoJudge` | 规则不一致 | Code Review + 接口文档 + 测试作为合同 |
| 性能不足 | 场景作者堆大量地标 | 帧率下降 | 合并网格已做；再不行改 DEFAULT 堆 + 实例化 |

---

## 11. 上线（交付）方案

第一版是课程演示用 Windows 桌面程序，交付流程：

1. **构建产物**：`cmake --build build --config Release` 生成 `LanternPhotographer.exe`
   与 `shaders/Scene.hlsl`；两者必须同目录。
2. **运行检查清单**
   - 程序启动后能看到灰盒地台、方柱、地面光圈与提灯者；
   - 走到光圈内出现 F 提示，按 F 后 HUD 切到 Aim，四条进度条实时变化；
   - 滚轮能把 FOV 拉到 25/100 并被钳制；
   - 空格后画面冻结一帧并进入 Result，分数/星级/提示正确；
   - R 重拍后机位与朝向不变；Esc 能回到探索；
   - 拖动窗口边缘改变大小，画面不拉伸、不崩溃。
3. **配置与依赖**：Windows 10 1809+、VC++ 运行库（VS2022 默认）、系统 `d3dcompiler_47.dll`；
   无需安装 DirectX SDK。
4. **日志与诊断**：当前用 `MessageBox` 弹出 HRESULT/着色器错误；
   后续接 `OutputDebugString` + 文件日志，便于收集同学机器上的失败信息。
5. **版本管理**：交付包命名 `lantern-photographer-v0.1.0.zip`，源码目录保留 `docs/`；
   `build/` 不入包。按要求未推送任何远程仓库。

---

## 12. 需求验收映射

| 需求 | 实现位置 | 验证方式 |
|---|---|---|
| 1 工程与基础设施 | `render/d3d12/*`、`CMakeLists.txt` | 静态检查 + Windows 实机清单 |
| 2 提灯者模型/弹簧臂/碰撞/WASD | `MeshBuilder`、`CameraRig`、`CharacterController` | 模型与碰撞测试、弹簧臂测试 |
| 3 五态状态机/FOV/6 米/冻结/重拍 | `StateMachine`、`GameSession` | 状态机与 6 米测试 |
| 4 八步判定/四条进度条/提示/星级 | `PhotoJudge`、`PhotoTypes` | 判定与评分测试（10 个失败分支） |
| 5 ImGui HUD | `ImGuiLayer` | 静态检查 + Windows 实机清单 |
| 6 固定拍摄点闭环 | `SceneLibrary`、`Win32App` | 逻辑测试覆盖流程；画面需实机确认 |
