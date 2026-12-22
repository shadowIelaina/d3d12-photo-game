# 接口约定（v0.3.0 · 冻结；v0.3.1 / v0.3.2 未改玩法与场景接口）

面向：四位场景作者、全栈工程师、后续维护者。
变更本文件涉及的公开结构前，**必须**同步修改 `tests/` 与本文件，并通知全栈工程师。

> **v0.3.2 说明**：只加了排查开关（`--debug-layer` / `--no-assets`）与实现在
> `TextureLayout.h` 的上传布局规则，**玩法/场景/渲染契约仍不变**。
>
> **v0.3.1 说明**：只修了 D3D12 结构体成员大小写（`barrier.Uav` → `barrier.UAV`）
> 并加静态检查规则，**本文件描述的玩法/场景/渲染契约全部不变**。

> **v0.3.0 兼容性承诺**：`GameSession` 的公开方法、`JudgeInput`/`JudgeResult`、
> 八步判定语义、状态机转移**一律不变**。新增内容只有
> ——`SceneDefinition` 追加渲染字段、`Landmark` 追加 `visible/material`、
> 新增 `PropPlacement`、`SessionSnapshot` 追加 `actorSpeed01`；
> 渲染契约（第 4 节）整体重写为 PBR 管线。旧场景数据不改也能跑（字段都有默认值）。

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
| `ambient` | `float` | 环境光强度（无 IBL 时的兜底） |
| **v0.3.0 渲染字段** | | 以下字段都有默认值，旧场景不填也能跑 |
| `props` | `std::vector<PropPlacement>` | 道具实例列表（`.lmesh` 模型 + 实例变换） |
| `environmentMap` | `std::string` | HDRI 相对路径，如 `"env/moonless_golf_1k.hdr"`；空 = 程序化夜空 |
| `exposure` | `float` | 曝光 EV，渲染层换算成 `2^EV`；夜晚场景用 −0.3 左右 |
| `iblDiffuse` | `float` | 漫反射环境光强度（`t5` irradiance） |
| `iblSpecular` | `float` | 高光环境反射强度（`t6` prefilter） |
| `shadowStrength` | `float` | 阴影强度 0–1，写进 `FrameConstants.lightColor.w` |
| `fogDensity` | `float` | 距离雾密度，写进 `FrameConstants.skyColor.w` |
| `groundUvScale` | `float` | 地台/方块的程序化 box UV 平铺密度（次/米） |
| `groundColor` | `Vec3` | 地台/方块程序化网格的基色 |

### 1.2 `Landmark` 字段

| 字段 | 类型 | 说明 |
|---|---|---|
| `name` | `std::string` | 调试名 |
| `bounds` | `Aabb` | 世界空间包围盒 |
| `color` | `Vec3` | 顶点色（0–1） |
| `solid` | `bool` | 是否参与角色胶囊碰撞 |
| `occluder` | `bool` | 是否参与拍照遮挡射线 |
| **`visible`** | `bool` | v0.3.0：默认 `true`。道具接管观感后置 `false`，**碰撞与遮挡仍然生效** |
| **`material`** | `std::string` | v0.3.0：PBR 材质名，对应 `assets/materials/materials.lmat` 的键；空 = 默认材质 |

### 1.3 `PropPlacement` 字段（v0.3.0 新增）

| 字段 | 类型 | 说明 |
|---|---|---|
| `model` | `std::string` | 模型目录名，渲染层读 `assets/models/<model>/<model>.lmesh` |
| `part` | `std::string` | 空 = 整个模型；否则只画该 part（按 glTF 节点名匹配） |
| `position` | `Vec3` | 世界位置（模型烘焙时已原点归零，`y=0` 即贴地） |
| `yawDeg` | `float` | 绕 Y 旋转角度 |
| `scale` | `float` | 统一缩放 |
| `emissive` | `float` | >0 时覆盖材质自发光强度（火盆、灯笼） |

**道具与地标的分工**：`props` 负责"看起来是什么"，`landmarks` 负责"撞到什么、挡住什么"。
一个可见道具通常对应一条 `visible=false` 的 `Landmark`，两者位置要对齐，
否则会出现"看得见但穿过去"或"空气墙"。

### 1.4 必须遵守的约束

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
8. **道具不要覆盖机位**：`props` 的位置别落在 `spot.center` 或出生点上，
   `tests/test_scene_data.cpp` 会检查这一点。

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
| `bool AdjustFov(float deltaDeg)` | `Aim` | 钳制到 20–100，返回是否变化 |
| `bool ToggleCenterDebug()` | 任意 | `F3` 居中调试开关，返回是否开启 |
| `Vec2 PivotNdc()` | 任意 | 枢轴点经 View×Proj + 透视除法的 NDC（应接近 0,0） |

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
| `pivotNdc` / `showCenterDebug` | `F3` 居中调试用的枢轴 NDC 与开关状态 |
| `nearZ` / `farZ` | 渲染投影使用的近远裁面（来自 `GameConfig`） |
| `flying` / `feetHeight` | v0.3.8：是否飞行、脚底世界高度（HUD 显示） |
| `occluderAlpha` | v0.3.10：与 `BuildOccluders(scene)` 顺序一致的遮挡物不透明度（1=不透明，已淡出=0.25），渲染层按包围盒归属贴到道具上 |
| `camera` | 位置/偏航/俯仰/FOV |
| `actorPosition`, `actorYaw` | 角色姿态（用于渲染模型） |
| `inZone`, `canEnterPhoto` | 光圈判定与 F 提示 |
| `frozen` | `Shot`/`Pause` 为 true（渲染可用于表现） |
| `fov`, `aspect`, `time` | 渲染参数；`time` 在冻结状态不增长 |
| `aimAnchorDistance` | 相机距 6 米球心，HUD 显示 |
| `bars` | 四条实时进度：`distance/azimuth/framing/timing`，均 0–1 |
| `hint` | 当前状态的一句可执行提示 |
| `hasResult`, `result` | 是否处于出分页与判定结果 |
| **`actorSpeed01`** | v0.3.0：角色速度 / `sprintSpeed`，0–1；渲染层用它驱动飘带与身体摆动幅度 |

### 2.5 角色控制器（`CharacterController`，v0.3.11 签名变更）

| 方法 | 说明 |
|---|---|
| `bool Move(CharacterState&, const Vec3& displacement, const GameConfig&, float dt = 1.0f/60.0f)` | 带地形处理的位移。**v0.3.11 新增 `dt`**：脚底竖直方向按 `stepSmoothSpeed * dt` 限速靠拢目标地面高度，不再单帧吸附（旧调用点不传 `dt` 时按 60 fps 处理，行为可用） |
| `bool MoveFree(CharacterState&, const Vec3& displacement, const GameConfig&)` | 跳跃/飞行的 XZ 解算，竖直分量由调用方积分 |

`GameConfig` 新增字段：`stepSmoothSpeed`（脚底竖直限速，m/s）、`shakeEnabled` / `shakeRollDeg` /
`shakeFrequency` / `shakeDecay` / `shakeLandSpeed`（落地冲击震屏的参数与总开关）。
`camera.rollDeg` 在探索态**只有落地冲击**时才非 0。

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

## 4. 渲染契约（v0.3.0 重写，严格对齐 `render-spec/02`）

> **唯一真源**：`src/render/d3d12/D3D12Common.h`。
> HLSL 侧 `src/render/shaders/Common.hlsli` 必须逐字段同步，
> 两侧的 `static_assert` 与 `tools/static_check.sh` 的 token 检查会一起兜底。

### 4.1 根签名（3 个）

| 名称 | 用途 | 参数 |
|---|---|---|
| `RS_Scene` | 天空 / 不透明 / 透明 / 阴影 | `p0` = **CBV b0**（`FrameConstants` 304 B）；`p1` = **根常量 b1**，24 DWORD（`ObjectConstants`）；`p2` = 材质表 `t0..t3`；`p3` = 全局表 `t4..t7`；静态采样器 `s0` 各向异性 Wrap、`s1` 线性 Clamp、`s2` 比较 Clamp（PCF） |
| `RS_Post` | Bloom / Tonemap / FXAA | `p0` = 根常量 b0，12 DWORD（`PostConstants`）；`p1` = 表 `t0..t3`；`s0` 线性 Clamp；`DENY_VERTEX_SHADER_ROOT_ACCESS` |
| `RS_Ibl` | 5 个 compute kernel | `p0` = 根常量 b0，8 DWORD；UAV 表 `u0`；SRV 表 `t0`；`s0` |

### 4.2 常量布局（偏移是契约，不能改）

`FrameConstants` = **304 字节 / 76 float**：

| 偏移 | 字段 | 含义 |
|---|---|---|
| 0 | `viewProj[16]` | view × proj（行主序，行向量） |
| 64 | `shadowViewProj[16]` | 光源 view × proj（已含 XY 偏置到 [0,1]） |
| 128 | `cameraPos[4]` | xyz + w=1 |
| 144 | `cameraRight[4]` | xyz |
| 160 | `cameraUp[4]` | xyz |
| 176 | `cameraForward[4]` | xyz + w = `tan(fovY/2)` |
| 192 | `lightDir[4]` | xyz=传播方向 + w=强度 |
| 208 | `lightColor[4]` | rgb=线性颜色 + w=阴影强度 |
| 224 | `skyColor[4]` | rgb=雾/天空基色 + w=雾密度 |
| 240 | `iblParams[4]` | x=环境光 y=高光 z=曝光EV w=时间 |
| 256 | `screenParams[4]` | x=1/宽 y=1/高 z=near w=far |
| 272 | `shadowParams[4]` | x=1/边长 y=法线偏移 z=启用 w=保留 |
| 288 | `fogParams[4]` | x=雾起点 y=雾终点 z=高度衰减 w=保留 |

`ObjectConstants` = **96 字节 / 24 DWORD**：`world[16]`(0) → `baseColor[4]`(64，rgb 线性 + w=alpha)
→ `material[4]`(80，x=metallic y=roughness z=emissive w=标志位)。

`PostConstants` = **48 字节 / 12 DWORD**：`texel[2]`(0)、`threshold`(8)、`knee`(12)、
`exposure`(16)、`bloomStrength`(20)、`bloomMipCount`(24)、`fxaaSubpix`(28)、
`fxaaEdge`(32)、`unused[3]`(36)。

`IblConstants` = 32 字节 / 8 DWORD。

### 4.3 描述符堆

| 堆 | 大小 | 分配 |
|---|---|---|
| SRV / CBV / UAV | **512** | `0..15` ImGui 字体；`16..19` 默认材质块；`20..271` 材质块（每材质 **4 连**，共 63 套）；`272..279` 全局 `t4..t7`（272 阴影 / 273 irradiance / 274 prefilter / 275 envCube）；`280..287` 目标（280 HDR / 281 LDR / 282..286 Bloom / 287 equirect）；`296..310` IBL UAV；`320..343` 后处理输入块 |
| RTV | **16** | `0..2` 后台缓冲、`3` HDR、`4` LDR、`5..9` Bloom |
| DSV | **2** | `0` 场景深度、`1` 阴影图 |

### 4.4 顶点与材质

| 约定 | 值 |
|---|---|
| GPU 顶点 `PbrVertex` | **68 字节**：position(0) / normal(12) / tangent+手性(24) / uv(40) / color(48) / sway(60) |
| 程序化顶点 `MeshVertex` | 44 字节（逻辑层），`GpuMesh::ConvertProceduralMesh` 升格为 `PbrVertex` |
| 材质 flags | `1` baseColor · `2` normal · `4` ORM · `8` emissive · `16` 双面 · `32` 透明 |
| 缺贴图 | 回退 SRV 16..19 的 1×1 默认贴图并**清掉对应 flag** |
| 矩阵 | 行主序 + 行向量；HLSL `row_major`，`mul(v, M)` |
| 世界/相机 | 左手系，+Z 前，NDC 深度 [0,1] |

### 4.5 pass 顺序（固定）

```text
Shadow → Sky → Opaque → Transparent → BloomDown×5 → BloomUp×4
       → Tonemap(ACES + gamma2.2 + dither) → FXAA → 后台缓冲 → ImGui
```

每步在 RT 与 SRV 之间**显式** `ResourceBarrier`。`Renderer::Options{ibl, shadow, bloom, fxaa}`
可逐层关闭（命令行 `--no-*` 或 ImGui 面板）。

### 4.6 离线资产格式

| 文件 | 格式 |
|---|---|
| `<model>.lmesh` | 48 B 头（magic/版本/part 数/顶点数/索引数/包围盒）+ 104 B/part（名字/材质索引/顶点偏移/索引偏移/索引数）+ 68 B 顶点数组 + `uint32` 索引数组；尺寸严格校验，不符直接报错 |
| `<model>.lmat` / `materials.lmat` | UTF-8 文本键值对：`material <名字>` 开头，随后 `baseColor 0.8 0.8 0.8`、`metallic 0.0`、`roughness 0.6`、`emissive 0.0`、`baseColorTex textures/x.dds`、`normalTex …`、`ormTex …`、`emissiveTex …`、`doubleSided 1`、`transparent 0` |
| 贴图 | DDS（DX10 头）。颜色 BC1_sRGB / 法线 BC1 / ORM BC4；烘焙工具限制尺寸（color/normal 1024、ORM 512、透明基色 512） |
| 上传布局 | **v0.3.3**：footprint 由 `ID3D12Device::GetCopyableFootprints` 生成（`RowPitch` 256 对齐、`Offset` 512 对齐），提交前逐字段校验；`src/render/TextureLayout.h` 的纯算术实现只用于单测与交叉校验（不一致记 WARNING） |

### 4.7 命令行开关（v0.3.2 全量）

| 开关 | 作用 |
|---|---|
| `--no-imgui` | 跳过全部 ImGui（v0.2.0 起） |
| `--no-ibl` / `--no-shadow` / `--no-bloom` / `--no-fxaa` | 逐层拆渲染管线 |
| `--assets <dir>` | 指定资源根目录（默认 exe 同级 `assets`） |
| `--debug-layer` | **v0.3.2**：设备创建前启用 D3D12 调试层，InfoQueue 每条消息带 ID 写日志（默认关） |
| `--no-assets` | **v0.3.2**：完全不读 `assets/`（材质库/道具/HDRI），程序化灰盒跑完整帧 |

新增/修改渲染内容时：

- 改 `PbrVertex` 必须同步 `PbrInputLayout()` 与 `Common.hlsli` 的 `VSInput`；
- 新增 `FrameConstants` 字段必须同时改 `D3D12Common.h`、`Common.hlsli`，
  并让 `static_assert(sizeof(...) == 304)` 与 `static_check.sh` 的 `FrameCB=76` 检查继续通过；
- 新增材质块不要越界 `kSrvMaterialBase + kSrvMaterialStride * kSrvMaterialCount`；
- 后处理新增源不要再 `CopyDescriptors`，用 `kSrvPostBlockBase` 之后的 4 连块。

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
- [ ] `src/core/SceneTypes.h` 的 `SceneDefinition` / `Landmark` / `PropPlacement` 是否新增字段？
- [ ] `tests/` 是否覆盖新字段与新分支？
- [ ] `docs/INTERFACES.md` 与 `README.md` 是否更新？
- [ ] 是否改了渲染常量？→ `D3D12Common.h` 与 `Common.hlsli` 双侧同步，
      `static_assert` 与 `static_check.sh` 的 `FrameCB=76 / ObjectCB=24 / PostCB=12` 仍通过；
- [ ] 是否动了描述符索引？→ 检查 `kSrv*` 常量不越界 512，且不与 ImGui 的 `0..15` 冲突；
- [ ] HUD（`ImGuiLayer.cpp`）是否仍能编译并正确显示？
- [ ] 是否通知了全栈工程师与四位场景作者？
- [ ] 运行 `./tools/run_tests.sh`、`./tools/static_check.sh`、`python3 tools/verify_assets.py` 是否仍全绿？

---

## 7. 已预留的扩展点

| 扩展 | 建议改动位置 | 不需要改动 |
|---|---|---|
| 新场景 | `SceneLibrary.cpp` | 判定/状态机/UI |
| 新道具 | `tools/bake_assets.sh` 加一条 → `SceneDefinition::props` 加一条 | 渲染代码 |
| 新材质 | `assets/materials/materials.lmat` 加一段键值对 | 渲染代码（`MaterialTable` 自动分配块） |
| 新判定维度 | `PhotoJudge.cpp` 末尾追加第 9 步 | 相机/角色/场景数据 |
| 多拍摄目标 | 把 `JudgeInput` 的主体参数变成列表 | 渲染层（只需多画一个 Actor） |
| 弹簧臂避障 | `CameraRig::Update` 内做球体射线 | `GameSession` 公开接口 |
| 彩色自发光 | 把 `MaterialDesc::emissive` 改成 `Vec3`（`ObjectConstants.material.z` 已占位） | 场景数据 |
| BC7 贴图 | 换 `asset_bake` 的压缩后端为 texconv | 游戏端 DDS 读取 |
| envCube mip 链 | `Ibl.cpp` 补 `CSDownsample` 派发 + 逐子资源屏障 | 根签名与描述符表 |
| 存档/回放 | 序列化 `SceneDefinition id + 操作序列` | 判定与评分 |

---

## 8. 测试即合同

`tests/` 里的 **57 个用例 / 812 条断言**是当前接口的行为合同，尤其是：

- `状态机_合法转移链` / `状态机_非法转移被拒绝`；
- `拍照微调_六米活动范围钳制` / `拍照微调_重拍后仍以原进入点为球心`；
- `判定_*在第一步/第二步/...早退`；
- `评分_三星二星一星`。

如果新需求要让这些测试失败，说明接口语义变了——先改文档、再改测试、最后改实现，
不要静默改实现让测试“消失”。
