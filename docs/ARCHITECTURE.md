# 架构设计说明（v0.3.3）

本文记录「提灯者」的技术选型、分层、数据流与关键取舍，
供四位场景作者、全栈工程师和答辩评审对照实现。

> **v0.3.0 变更摘要**：渲染层从「根常量 + 单 HLSL + 单 PSO」升级为
> **CBV b0 + 根常量 b1 + 后处理 b2 + PBR/IBL/阴影/Bloom/ACES/FXAA + 离线烘焙资产**。
> 外部契约（`GameSession`、`SceneDefinition`、八步判定、状态机）保持兼容，只增不改。
> 本文 ADR-5 / ADR-6 已按新方案重写，ADR-9～ADR-12 为 v0.3.0 新增。
>
> **v0.3.2 补的是"资产上传路径的可验证性"**：把 mip 上传的摆放算法抽成纯算术
> `src/render/TextureLayout.h`（可在 Linux 单测），修了 `footprint.Offset` 必须 512
> 对齐这个真实违规，并新增 `--debug-layer` / `--no-assets` 与逐项上传日志。
> 详见 ADR-13。
>
> **v0.3.1 只修一处编译错误 + 补防回归检查，架构不变**：
> `D3D12_RESOURCE_BARRIER` 的联合体成员在真实 SDK 是全大写 `UAV`，
> v0.3.0 写成 `.Uav`，而 `tools/sdk_mock/d3d12.h` 也写成 `Uav`，
> 两处一致导致 Linux 模拟检查全绿、Windows 编译失败。
> 已在源码与 mock 双向修正，并在 `tools/static_check.sh` 新增"成员大小写"规则。
> 教训写进 ADR-11 的取舍段：**模拟 SDK 是手抄的，它和被检代码可能一起错**。

---

## 1. 目标与约束

**目标**

1. Windows + VS2022 可构建的 D3D12 灰盒程序：设备、交换链、深度、描述符堆、
   根签名、PSO、Fence、窗口 resize 齐全。
2. 零骨骼「提灯者」程序化模型 + 顶点摆动、第三人称弹簧臂、胶囊碰撞、WASD。
3. 五态玩法状态机、FOV 20–100、0.8 m/s 微调、6 米活动范围、快门冻结一帧、重拍保留机位。
4. 八步早退拍照判定、四条实时进度条、可执行提示、1–3 星。
5. ImGui HUD；灰盒里一个定点机位，闭环可走通。
6. **玩法数学与状态机必须脱离渲染**，在无 D3D12 的 Linux 上可编译、可测试。
7. **v0.3.0 视觉**：PBR metallic-roughness + 法线 + emissive、IBL、2048² 阴影、
   Bloom、ACES tonemap、FXAA；灰盒场景改由离线烘焙的 `.lmesh/.lmat/.dds` 资产驱动，
   1080p 目标 60 fps、显存目标 < 300 MB。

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

### ADR-5：每帧 CBV b0 + 每物体根常量 b1 + 后处理根常量 b2

> **v0.3.0 重写**：v0.1.0 曾用「两个 32 位常量参数」装下全部常量，场景变大后
> 每帧常量从 36 float 涨到 76 float，超过 `SetGraphicsRoot32BitConstants`
> 单参数 64 DWORD 的实际上限，且 PBR 需要更多空间，因此按规格改为三段式。

- **选择**（严格按 `render-spec/02-render-spec.md`）：
  - **场景根签名 `RS_Scene`**：
    - `p0` = **CBV b0**，指向 `FrameConstants`（**304 字节 / 76 float**）；
    - `p1` = **根常量 b1**，24 DWORD（`ObjectConstants`，**96 字节**）；
    - `p2` = 材质描述符表 `t0..t3`（baseColor / normal / ORM / emissive）；
    - `p3` = 全局描述符表 `t4..t7`（shadow / irradiance / prefilter / envCube）；
    - 静态采样器：`s0` 各向异性 Wrap（材质），`s1` 线性 Clamp，`s2` 比较 Clamp（PCF）。
  - **后处理根签名 `RS_Post`**：`p0` = **根常量 b0**，12 DWORD（`PostConstants`，**48 字节**）；
    `p1` = 描述符表 `t0..t3`；`s0` 线性 Clamp；`DENY_VERTEX_SHADER_ROOT_ACCESS`。
  - **IBL 根签名 `RS_Ibl`**（compute）：`p0` = 根常量 b0，8 DWORD；
    另加 UAV 表 `u0` 与 SRV 表 `t0`。
- **理由**：
  - 每帧常量超过 64 DWORD 后无法一次 `SetGraphicsRoot32BitConstants` 灌完，
    CBV 一次 `SetGraphicsRootConstantBufferView` 即可，且 3 帧环形缓冲天然规避 CPU/GPU 竞争；
  - 每物体常量只有 24 DWORD（世界矩阵 + 颜色 + 材质），根常量最省一次描述符写；
  - 后处理 pass 与场景 pass 的可见性需求完全不同（后处理不需要顶点着色器），
    拆 `RS_Post` 比在 `RS_Scene` 上加 `DENY_*` 更清晰，也避免误用 PBR 参数。
- **备选**：全部走 CBV（每物体也要 CBV，需要每帧 N 次 256 字节对齐分配）——
  draw call 少时无收益，反而多了分配器复杂度。
- **取舍**：常量布局成了跨 C++/HLSL 的硬契约，**唯一真源是
  `src/render/d3d12/D3D12Common.h`**；`Common.hlsli` 必须逐字段同步，
  两侧都加 `static_assert`，`tools/static_check.sh` 另做 `FrameCB=76 / ObjectCB=24 / PostCB=12`
  token 检查。改布局 = 改协议，必须同步通知全栈工程师。

### ADR-6：按材质/用途拆 PSO，着色器拆 5 个文件

> **v0.3.0 重写**：v0.1.0 是「单 HLSL + 单 PSO」，v0.3.0 引入 PBR、透明、双面、
> 阴影深度、Bloom、Tonemap、FXAA 与 5 个 compute kernel，单 PSO 已无法覆盖。

- **选择**：
  - **图形 PSO 9 个**：`Opaque`、`OpaqueTwoSided`、`Transparent`、`Shadow`、
    `BloomDown`、`BloomUp`、`Tonemap`、`Fxaa`（`Sky` 复用不透明 PSO 的深度设置）。
  - **计算 PSO 5 个**：`EquirectToCube`、`ProceduralSky`、`Prefilter`、`Irradiance`、`Downsample`。
  - **着色器 5 个文件**：`Common.hlsli`（常量 + PBR/GGX/摆动工具）、`Pbr.hlsl`
    （天空/不透明/透明/3×3 PCF）、`Shadow.hlsl`（只有 VS）、`Post.hlsl`（Bloom/ACES/FXAA）、
    `Ibl.hlsl`（5 个 kernel）。
- **理由**：
  - 不透明/透明/双面是**渲染状态**差异（混合、剔除、深度写），必须独立 PSO；
  - 阴影 pass 只需要位置，去掉 PS 可省一半带宽；
  - Bloom 下采样与上采样拓扑不同（13-tap / 9-tap tent），分开更好调参；
  - 着色器拆文件后单次 `D3DCompileFromFile` 的失败点更小，报错定位更准。
- **备选**：用根签名 + 动态分支在一个 PSO 里切材质——透明混合无法动态切换，
  且 PBR 分支会让所有像素付寄存器代价。
- **取舍**：PSO 数量从 1 涨到 14，启动期编译时间增加（实测 Linux 上 mock 检查无感，
  Windows 实机预计几百毫秒）；换来的是 pass 可逐层开关，答辩能演示"关掉 Bloom 看差别"。

### ADR-9：PBR metallic-roughness + 法线 + emissive，贴图离线压缩

- **选择**：Cook-Torrance 的 GGX + Smith-Schlick + Schlick 菲涅尔，metallic-roughness 工作流；
  材质贴图 4 张（baseColor / normal / ORM / emissive），flags 位
  `1 baseColor · 2 normal · 4 ORM · 8 emissive · 16 双面 · 32 透明` 决定采样哪几张。
- **理由**：glTF 2.0 的默认工作流就是 metallic-roughness，素材（9 组 glTF + 6 套 PBR）
  可以直接烘焙，不用手工改材质；法线贴图让灰盒道具在低模下仍有细节。
- **备选**：specular-glossiness（glTF 扩展，素材不全支持）。
- **取舍**：缺贴图时回退到 4 张 1×1 默认贴图（SRV 16..19）并清掉对应 flag，
  分支在 CPU 侧（PSO/材质块）决定，而不是像素着色器里判空。

### ADR-10：IBL 离线/启动期一次卷积，运行期只采样

- **选择**：HDRI（Radiance RGBE + RLE）→ 等距柱状 `R16G16B16A16_FLOAT` →
  envCube 128²（mip0）→ prefilter 128²×7 mip（GGX 64 samples）→ irradiance 32²（256 samples），
  全部 compute 在 `Init` 期用一次 `Immediate()` 提交；没有 HDRI 时用 `CSProceduralSky`。
- **理由**：IBL 卷积是 O(采样数 × 像素数)，绝不能每帧做；`Init` 期做一次，
  运行期只剩两次 SRV 采样（diffuse + specular），1080p 60 fps 的主要开销仍在 PBR 本身。
- **备选**：预烘焙成 DDS cube map 随包分发（更快启动，但改亮度/换 HDRI 要重烘）。
- **取舍**：启动期多几十毫秒；envCube **不生成 mip 链**（规格 S5 跳过），
  `Ibl.cpp` 保留 `CSDownsample` kernel 但未派发，理由见 README 3.6 的差异清单。

### ADR-11：资产离线烘焙，运行时不引入 glTF 解析器

- **选择**：`tools/asset_bake`（独立的可选 CMake 目标）用 cgltf + stb_image 把 glTF
  烘成自定义二进制 `.lmesh` + 文本 `.lmat` + DDS 贴图；**游戏 exe 不链接 cgltf/stb_image**。
- **理由**：用户明确要求「cgltf 只进工具，exe 不新增运行时依赖」；
  离线烘焙还能顺带做坐标转换（glTF 右手 → D3D 左手）、绕序反转、切线生成、
  mip 链和压缩，运行期只需 `memcpy` 顶点 + 一次 `CopyTextureRegion`。
- **备选**：运行期用 cgltf 直接读 glTF——多一个第三方依赖、解析耗时长、
  还要在运行期做压缩（BC7 编码在 CPU 上很慢）。
- **取舍**：改素材要重跑 `tools/bake_assets.sh`；`.lmesh/.lmat` 是自定义格式，
  必须在 `INTERFACES.md` 里写清楚（尺寸校验由 `SceneAssets.cpp` 和
  `tools/verify_assets.py` 双向把关）。
- **v0.3.1 教训**：`tools/sdk_mock/d3d12.h` 与游戏源码是"手抄 SDK"的两份代码，
  它们**可能一起写错**——v0.3.0 的 `barrier.Uav` 就是这样漏过 Linux 检查、
  直到 Windows CI 编译才炸的。防线因此改成三层：
  ① 重大结构体成员名在 `static_check.sh` 里逐字断言（`Transition`/`Aliasing`/`UAV`）；
  ② 源码与 mock 中出现 `.Uav`/`.DsV`/`.Rtv` 一类错误大小写即失败；
  ③ Windows CI 编译闸门兜底。**模拟头永远不能替代真实 SDK 编译**。

### ADR-12：后处理链固定顺序，每步显式屏障

- **选择**：`Shadow → Sky → Opaque → Transparent → BloomDown×5 → BloomUp×4 →
  Tonemap(ACES + gamma 2.2 + dither) → FXAA → 后台缓冲 → ImGui`。
  每一步在 RT 与 SRV 之间显式 `ResourceBarrier`，不依赖"隐式状态提升"。
- **理由**：D3D12 没有隐式状态转换，漏一个屏障在调试层是 ERROR、在 Release 是黑屏/闪烁；
  显式写出来也让答辩可以逐步解释每个 pass 的输入输出。
- **备选**：`Enhanced Barriers`（D3D12 1.7+）——最低系统要求会抬高到 Win10 1903+，
  当前用传统 `ResourceBarrier` 兼容性更好。
- **取舍**：屏障代码量大（`PostProcess.cpp` 每步 2～4 个），
  但换来 `--no-bloom` / `--no-fxaa` 能安全关掉整段。

### ADR-13：上传路径的"可验证性"优先于"能跑就行"（v0.3.2）

- **背景**：v0.3.1 在用户机器上初始化就 `Close() → E_INVALIDARG`，日志里没有任何
  单个资产的记录，只能靠猜。真正原因是 `D3D12_PLACED_SUBRESOURCE_FOOTPRINT.Offset`
  **必须 512 字节对齐**（`D3D12_TEXTURE_DATA_PLACEMENT_ALIGNMENT`），而当时按
  `rowPitch(256) × rows` 累加，小 mip（4×4 及以下）的 RowPitch 被抬到 256 后，
  后面每个 mip 都落在 256 的奇数倍上。
- **选择**：
  1. 把 mip 摆放算法抽成**不依赖 D3D12 的纯算术头** `src/render/TextureLayout.h`
     （`BuildMipPlacements`），memcpy 与 `CopyTextureRegion` 共用同一份布局；
     因为它能在 Linux 编译，`tests/test_texture_layout.cpp` 直接把对齐规则变成回归用例。
  2. 录制命令前做**显式校验**（`ValidateLayout`）：尺寸、512/256 对齐、
     文件像素段是否够、`TEXTURE_COPY_LOCATION` 类型、staging 是否装得下；
     不合法就跳过该资产 + 写明原因，不让 `Close()` 抛一个没有行号的 E_INVALIDARG。
  3. 资产上传**逐项打日志**（DDS 头、每个 mip 的 footprint、网格字节与 VB/IB 绑定），
     并新增 `--debug-layer`（InfoQueue 逐条落盘，且在 Close 之前排空）。
- **理由**：这类"结构体字段填错"在 Linux 上无法被运行验证，只能靠
  "把规则写成可测的纯函数 + 提交前断言 + 让驱动自己说话"三层防线。
- **备选**：用 `CopyTextureRegion` 之前调用 `GetCopyableFootprints` 让 D3D12 自己算布局。
  更"官方"，但把布局计算移到运行期、且无法在 Linux 单测；当前方案保留了同样的正确性，
  又多了一层可测性。**后续若要支持更多格式，建议改成 `GetCopyableFootprints` 并保留这里
  的对齐校验作为断言。**
- **取舍**：多了一个头文件与一份"重复的算术"（DXGI 块参数仍在 `FormatBlockSize` 里）。
  换来的是：这条规则从此有 CI 兜底，而不是只写在注释里。
- **v0.3.3 追加（更彻底）**：生产路径不再用手算布局，改为
  `ID3D12Device::GetCopyableFootprints` 输出 offset / RowPitch / texel 尺寸 / rows；
  手算只保留给单元测试与"交叉校验"（不一致记 WARNING 并打印两套数值）。
  提交前再断言 `Footprint.Format == 资源 Format`、`subresource < MipLevels`、
  `Width/Height ≤ 该级 texel 尺寸`、`Offset + RowPitch*rows ≤ staging`。
  这样"格式/尺寸/子资源/对齐"四类可判定错误在代码里被排除，剩下的只能由
  `--debug-layer` 的 InfoQueue 消息指出。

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

### ADR-14：相机跟随用「速度前馈的一阶解析解」，遮挡钳制作用在实际机位

- **选择**：`ThirdPersonRig::Follow` 用一阶跟随的解析解（把角色位移速度前馈进去）
  得到探索机位；平滑出的机位再沿「注视点→实际机位」做一次遮挡钳制。
  遮挡解除后按 `armReleaseDelay`（0.15 s）保持当前臂长再拉远。
- **理由**：`Lerp(cam, ideal, 1-e^(-k·dt))` 的稳态拖尾是 `v·dt·(1-a)/a`，
  帧率越低拖得越短——30 fps 比 144 fps 差 4 cm，走路时相机与角色的距离会随帧率变。
  解析解的稳态拖尾恒为 `v/springLag`（步行 0.32 m），30/60/144 fps 机位差 < 0.01 mm。
  遮挡原本只在「注视点→理想机位」射线上判断，鼠标快扫时平滑路径会把相机扫进方块；
  钳制实际机位后，绕柱/贴墙全程不穿模。迟滞则消除绕柱时逐帧「收短-拉远」的抽动。
- **取舍**：机位平滑只剩一层（原先臂长与机位各平滑一次），滚轮变焦响应约快一倍；
  想回到更黏的旧手感可把 `springLag` 从 10 降到 6~7。拖尾 `v/k` 是刻意的弹簧感，
  若要“走路时构图比例完全不变”就把 `springLag` 调大（20 时拖尾 0.16 m）。

### ADR-15（v0.3.7 已作废）：探索相机分「锁定跟随 / 调试视角」两种模式

> 自由视角/调试模式在 v0.3.7 被删除（见 ADR-17），本节只保留历史结论。

- **选择**：`ECameraMode` 两态，默认 `Follow`。`Follow` 下 `UpdateExplore` 把
  `lookYaw/lookPitch/armZoom/shoulderDelta/moveUp` 全部清零，再在
  `SyncCameraFromRig` 里把相机朝向改成“看向主体包围盒中心”（`subjectCenterHeight`）；
  `Debug` 下保持 v0.2.0 的全部手动能力，并新增 `Q/E` 升降（`CameraRig::heightOffset`）。
  开关是新增动作 `EAction::ToggleCameraMode`（默认 `V`），只在 `Explore` 生效。
- **理由**：玩家一进场景最需要的是“看得到人物、知道往哪走”，不是调机位；
  把视角输入收进一个显式模式后，默认视角 100% 由人物决定（进场景首帧即对准，
  实测对准误差 0.02°），也避免鼠标一动就把镜头甩到地面/空处。
  运动方向一直相对弹簧臂 yaw，所以两种模式下 WASD 手感一致。
- **取舍**：`Follow` 下方位角恒等于“人物背后”，HUD 的方位角进度条在探索态无法改善，
  必须进拍照态用自由机位取 3/4 侧前方构图——这与“定点摄影”的玩法设计一致；
  调试视角的升降偏移在 `SnapTo`（传送/返回探索）时清零，不会把默认机位带歪。

### ADR-16：探索相机改为轨道相机，「枢轴恒在画面中心」

- **选择**：`ThirdPersonRig` 重写为轨道相机。每帧顺序固定为
  `yaw/pitch → 真实枢轴（人物脚底 + orbitPivotHeight，不平滑）→ 弹簧臂射线求允许臂长
  → 只平滑臂长（收短 k=30 / 伸张 k=4，留缝 0.2 m）→ 机位 = 枢轴 + 偏移
  → camera.lookAt = 真实枢轴`。`CameraState` 增加 `lookAtValid/lookAt/rollDeg`，
  `ViewMatrix()` 在 `lookAtValid` 时走 LookAt 分支；震屏是绕"相机→视点"轴滚转，
  枢轴在轴上所以投影坐标不动。
- **理由**：验收口径是"枢轴 NDC ≈ 0"，只有 LookAt 真实枢轴能做到数学上的 0；
  若沿用"yaw/pitch 朝向 + 位置平滑"，枢轴会随速度/平滑量漂到画面一侧。
  平滑只留在臂长上，既保留弹簧臂手感，又不让枢轴离开中心。
  肩偏移、速度前馈、平滑枢轴看向目标全部移除（规格禁止）。
  v0.3.7 起连"自由视角（V）"一起删除，探索只有轨道相机一种机位。
- **取舍**：轨道相机固定在人物背后，探索态的 HUD 方位角恒偏低分，
  3/4 侧前方构图仍要进拍照态用自由机位——与"定点摄影"玩法一致。
- **顺带修掉的底层缺陷**：`LookToLH` 以前把 r/u/f 基向量写成矩阵的"行"，
  而 HLSL 是 `row_major float4x4` + `mul(float4(pos,1), M)`，即按"列"消费，
  两者互为转置。于是 yaw≠0（或俯仰+偏航组合）时画面 x/z 反号：
  深度为负的几何被整片裁掉（表现为全黑/像对着空处），枢轴也投影不到中心。
  现在 `ViewFromBasis` 把基向量写成列，`LookToLH / LookAtLH / CameraState` 共用它，
  阴影相机（`ShadowMap`）一并纠正。

### ADR-17：臂长硬下限 + 遮挡过滤 + 收短限速；删除自由视角

- **现象**：转视角时相机突然"变大"，HUD 出现 `臂长 0.35 m 被遮挡已收短`、`距离 0.48 m`，
  整屏被角色身体填满。
- **根因（三个叠加）**：
  1. `AllowedArmLength` 的下限写死成 `0.35f`，没有用 `armMinLength`（0.8 m）——
     规格要求 0.8 的硬约束在代码里根本不存在；
  2. 遮挡射线只做 AABB 求交，没有"起点在盒内"的过滤：角色自身碰撞体、
     把人物整个包住的贴身道具都会被当成遮挡，射线从内部出发直接得到 0.1~0.4 米的命中；
  3. 收短用 k=30 的指数平滑，30 fps 下一帧就能从 3.5 m 掉到 0.8 m，
     视觉上就是"突然变大"。
- **修复**：
  1. `Clamp(allowed, cfg.armMinLength, cfg.armMaxLength)`，臂长任何情况不低于 0.8 m；
  2. 枢轴落在盒内（`ContainsPoint(pivot, 0)`）的盒子直接跳过；其余盒子先用
     "无缝隙"射线求交，再退回 `armCollisionPadding`（0.2 m）间隙，
     贴墙近到一个间隙以内时得到的就是 0.8 m 下限，而不是"当作没遮挡"；
  3. 收短在指数平滑之外再加 `armShrinkMaxSpeed = 10 m/s` 限速：30 fps 下单帧最多收短
     0.33 m，60 fps 下 0.167 m，画面不再跳；伸张仍用 k=4。
- **取舍**：遮挡物近到 0.8 m 以内时，相机允许与它重叠（visible 背面），
  优先保证"不贴到人物身上"这条硬约束——规格里 0.8 m 是下限，墙面距离不是。
- **同时删除自由视角**：`V` 键、`EAction::ToggleCameraMode`、`ECameraMode`、
  `CameraModeLabel`、肩偏移（设置项 / ini 键 `ShoulderOffset` / `[ ]` 键位 / 滑块）、
  Q/E 在探索态的升降全部移除；拍照态的定点机位与 `F3` 居中调试保留。

### ADR-18：跳跃 / 飞行，垂直位置由逻辑层积分，相机只跟随枢轴

- **选择**：`CharacterState` 增加 `verticalVelocity / onGround / flying`；
  `CharacterController::MoveFree` 只解 XZ 穿墙、不吸附地面（原 `Move` 每帧把 y 钉在
  `GroundHeightAt`，直接导致"跳不起来"）。`GameSession::UpdateExplore` 负责竖直积分：
  跳跃走 `v += g·dt; y += v·dt`，落地判据 `y ≤ GroundHeightAt(当前 y)`；
  飞行时清空竖直速度、`y` 钳制到 `[地面, flyMaxHeight]`。
- **相机零改动**：`ThirdPersonRig::PivotPoint` 本来就是"当帧人物位置 + 1.1 m"，
  人物 y 一变，枢轴与机位自动同步抬起，臂长/遮挡/居中逻辑完全不动。
  这是把"相机跟随"建立在"真实枢轴"上的直接收益。
- **按键**：跳跃 `J`、飞行开关 `G`、升降沿用已有的 `Rise/Lower`（`E`/`Q`）。
  刻意避开空格（拍照态快门）与 `F`（进拍照），探索态不会误触拍照流程。
- **取舍**：空中水平控制沿用地面加速度（未做 air control 折扣），飞行也未做速度惯性；
  参数集中在 `GameConfig`（`jumpSpeed / gravity / flyVerticalSpeed / flyMaxHeight / flyEnabled`），
  后续要调手感只改数值。

### ADR-19（v0.3.10 已作废）：遮挡时先在枢轴球面上找机位（抬高 → 横移），最后才收臂

> 遮挡方案最终改为"淡出遮挡物、机位不动"（ADR-20），本节只保留历史结论。

- **原选择**：`ThirdPersonRig::SearchAvoid` 在"枢轴为球心、臂长为半径"的球面上按固定步长
  采样候选机位：先把俯仰往抬高方向推（每步 4°，上限 40°），再在当前高度左右偏转
  （每步 6°，单侧上限 60°），最后在抬高上限处再左右扫一遍；全部命中遮挡才退回
  `AllowedArmLength` 收臂（保留 0.8 m 下限与 10 m/s 收短限速）。
- **方向约定坑**：机位 = 枢轴 − forward(pitch)·臂长，所以"把相机抬高"对应 pitch **变小**
  （更负，下限 `springPitchMin`），一开始写成 `pitch + 步长` 会让相机往下钻。
- **平滑与让位**：规避角（`avoidPitch/avoidYaw`）是独立状态，用 `avoidSmoothK` 指数平滑，
  并再按 `avoidMaxSpeedDeg`（120°/s）限速，保证单帧变化有上限；
  一旦检测到鼠标输入（`|lookYaw|+|lookPitch| > 0`），目标立刻归零并按
  `avoidUserBoost` 倍率快速收敛 —— 输入优先，不跟玩家抢控制。
- **居中不受影响**：无论机位挪到球面哪一点，`View` 仍然 `LookAt` 真实枢轴，
  所以 F3 的 NDC 恒为 0（实测 3e-7）。
- **取舍**：抬高的代价是构图俯角变陡（会看到更多地面），横向偏转会短暂偏离玩家要求的方位；
  两者都比"把人物拉大"更符合拍照游戏的观感，所以排序是抬高 → 横移 → 收臂。

### ADR-20：遮挡物淡出（screen-door），相机保持臂长与角度

- **选择**：机位不再因遮挡改变。`ThirdPersonRig::UpdateFade` 每帧用"枢轴→机位"的加粗线段
  （半径 `fadeRayRadius = 0.22 m`）与每个遮挡物 AABB 求交，命中的物体目标透明度降到
  `fadeMinAlpha = 0.25`，其余回到 1.0；透明度用 `fadeSpeed = 9` 的指数平滑 + `fadeMaxStepPerSec = 4`
  限速，进出都渐变。0.8 m 收臂只在 `CameraInsideSolid`（相机真的落在实体内部）时作为极端兜底。
- **渲染方案取舍**：选 **screen-door（Bayer 4×4 + discard）** 而不是 alpha 混合。理由：
  遮挡物都是不透明道具，混合需要单独的透明队列 + 按视距排序（项目里已有 `kMatTransparent`
  那把透明队列给灯笼玻璃用），并且透明物体互相遮挡时排序会出错、也还要处理自遮挡；
  screen-door 只要在 `PSOpaque` 里按像素丢弃，保持写深度、零排序、零额外 draw call，
  代价是淡出期间有抖动噪点——对"临时遮挡补偿"这种短时视觉效果可以接受。
- **数据通路**：逻辑层 `snapshot.occluderAlpha`（与 `BuildOccluders` 顺序一致）→
  渲染层道具构建时用包围盒归属算出 `RenderItem::fadeIndex` → 每帧把 alpha 贴到 `item.fade`
  → `ObjectConstants.baseColor[3]` → `PSOpaque` 的 `fadeAlpha`。
- **排除项**：人物、地面、天空不在 `BuildOccluders` 里（只取 `landmark.occluder == true` 的道具），
  所以永远不会淡出；枢轴落在盒内的盒子也不参与（贴着道具站时不会把自己脚下那块淡掉）。
- **取舍**：淡出的是整个道具实例而不是被挡的那一小块，靠道具 AABB 归属到 `PropPlacement`，
  一个模型只有一个实例时精确；同一模型多次摆放也能各自独立淡出。

### ADR-21：走路不抖 —— 震屏只留落地冲击，台阶竖直位移限速

> v0.3.11 修复"人物移动时镜头抖"。抖动不是时序问题（帧序、快照、LookAt 都已核对），
> 而是两条独立的"逐帧跳变"混进了枢轴和滚转角。

- **根因 1（主因，滚转角）**：`GameSession::ShakeRollDeg()` 旧实现是
  `shakeRollDeg * Clamp01(speed / walkSpeed) * sin(frequency * time)`，只要在走，滚转角就
  逐帧变化（约 0.25° 量级、随加减速忽大忽小）。相机滚转绕视线，不改变枢轴 NDC，
  所以 F3 居中一直是好的，掩盖了这个抖动。现在改成**只有落地冲击**才震：
  - `landImpact_`（成员，0..1）在"下落中触地"那一帧按落速写入 `Clamp01(fallSpeed / shakeLandSpeed)`，
    之后每帧 `*= exp(-shakeDecay * dt)`（帧率无关，约 0.5 s 归零）；
  - `ShakeRollDeg() = shakeEnabled ? shakeRollDeg * landImpact_ * sin(2π·f·t) : 0`；
  - 站立、正常行走、跳跃上升/下落、飞行时 `landImpact_` 恒为 0，滚转角恒为 0（实测 0.000000°）。
  - 开关：`shakeEnabled`（总开关）、`shakeRollDeg`（幅度上限）、`shakeFrequency`、`shakeDecay`、
    `shakeLandSpeed`（落速达到该值算满冲击）。
- **根因 2（次因，枢轴高度）**：`CharacterController::Move` 旧实现最后一句是
  `position.y = groundY`，迈上/走下 0.25 m 台阶时脚底**单帧**跳 0.25 m；`PivotPoint` 又严格取
  当帧真实位置（ADR 规格要求不平滑），所以相机跟着单帧弹 0.25 m。现在竖直方向按
  `stepSmoothSpeed`（2.5 m/s，60 fps = 每帧 4.2 cm）限速靠拢目标地面高度，
  0.25 m 台阶分 6 帧迈上去；XZ 解算与坡度判定仍然用原始值，不受影响。
  水平方向的 `ResolvePenetration`、`GroundHeightAt` 本身没有取整或重复吸附，平地行走 `y` 恒为 0。
- **配套修正**：`GameSession::UpdateExplore` 的落地结算原来无条件
  `if (position.y <= landY) position.y = landY`，会把刚被限速抬起的脚底又吸回目标高度，
  让限速失效。现在只在"真的在空中（`onGround == false`）且已触地"时结算；
  另外走出台面边缘时，落差超过 `stepHeight` 才转为重力下落，落差在台阶高度以内交给限速平滑。
- **排除的怀疑点**（复核结论，不改代码）：
  - 帧序：`UpdateSessionInput`（含 `session_->Update`）→ `BuildSnapshot` → `DrawScene`，
    `rig_.Update` + `SyncCameraFromRig` 每帧各一次，不存在一帧延迟；
  - `ThirdPersonRig::Update` 里 `camera.position = pivot + direction * armLength` 是纯代数关系，
    没有位置滞后；臂长平滑（`armShrinkK/armGrowK`）只改标量，不混入位移；
  - 淡出只改 `occluderAlpha`，与机位无关；
  - `camera_.rollDeg` 在 `SyncCameraFromRig` 之后赋值，不覆盖机位。
- **回归测试**（`tests/test_movement.cpp`）：`相机_匀速行走逐帧差分连续无跳变`（120 帧匀速，
  逐帧位移二阶差分 < 1e-5 m、步长一致、滚转 0、NDC < 1e-5）、
  `相机_上下台阶不闪且枢轴仍居中`（临时加一级 0.25 m 台阶，单帧竖直变化 ≤ 限速、NDC < 1e-5）、
  `相机_震屏只在落地冲击时触发`（站立/行走/空中 0，落地 > 0 且 ≤ 上限，`shakeEnabled=false` 恒 0）。

---

## 3. 分层与依赖规则

```text
┌─────────────────────────────────────────────────────────────┐
│ app（Win32 + 输入 + 主循环 + 命令行开关）                     │
│   Win32App / main                                           │
└───────────────┬───────────────────────────┬─────────────────┘
                │                           │
┌───────────────▼──────────────┐  ┌─────────▼─────────────────┐
│ render（D3D12 + ImGui）       │  │ core（纯逻辑，无平台依赖） │
│  GfxDevice（堆/交换链/CB 环） │  │  GameSession / FSM        │
│  Pipeline（3 签名 + 14 PSO）  │  │  PhotoJudge / CameraRig   │
│  TextureLoader / Material     │  │  CharacterController      │
│  SceneAssets（.lmesh/.lmat）  │  │  SceneLibrary / MeshBuilder│
│  GpuMesh / Ibl / ShadowMap    │  └─────────┬─────────────────┘
│  PostProcess / Renderer       │            │
│  ImGuiLayer / Log / CrashDump │            │
└───────────────┬──────────────┘            │
                │  只读 SessionSnapshot       │
                └────────────────────────────┘
                              tests（Linux g++）

┌─────────────────────────────────────────────────────────────┐
│ tools/asset_bake（独立可选目标，产物 assets/ 随包分发）        │
│   cgltf + stb_image → .lmesh / .lmat / .dds                  │
│   ⚠️ exe 不链接 cgltf/stb_image，运行时零额外依赖             │
└─────────────────────────────────────────────────────────────┘
```

**依赖规则**

1. `core` 只能包含标准库与自己的头文件；禁止 `<windows.h>`、`<d3d12.h>`、`imgui.h`。
2. `render` 可以依赖 `core` 的数据结构，但不得修改玩法状态。
3. `app` 负责把平台输入翻译成 `InputState`，把按键边沿翻译成语义化操作。
4. `tests` 只链接 `lantern_core`，不链接 D3D12/ImGui。
5. `tools/asset_bake` 是**唯一**允许出现 `cgltf.h` / `stb_image.h` 的地方
   （`static_check.sh` 会检查这一点）；它的输出 `assets/` 是游戏运行时的输入。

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
                       -> Present→RT 屏障；不清屏、不绑 RTV）
  ↓
Renderer::DrawScene（pass 顺序固定，每步显式屏障）
  1 Shadow      2048² 正交阴影图（只用 VS）
  2 Sky         程序化夜空/地平线
  3 Opaque      PBR 不透明（含道具、地标、角色）
  4 Transparent PBR 透明（alpha 混合）
  5 BloomDown×5 13-tap 降采样
  6 BloomUp×4   9-tap tent 升采样
  7 Tonemap     ACES Hill + gamma 2.2 + dither -> LDR
  8 FXAA        3.11 -> 后台缓冲
  ↓
ImGui HUD -> ImGui_ImplDX12_RenderDrawData
  ↓
GfxDevice::EndFrame（RT→Present 屏障 -> Execute -> Present -> Signal Fence）
  ↓
GameSession::NotifyFrameRendered（Shot -> Result）
```

帧内资源：3 个命令分配器/命令列表槽位 + 3 个 Fence 值；
每帧常量走 3×64 KB 的 CB 环形缓冲（`AllocConstants`），
`BeginFrame` 等待当前 back buffer 对应的上一轮 GPU 工作完成，避免 CPU 跑飞。

`Renderer::Options{ibl, shadow, bloom, fxaa}` 由命令行 `--no-ibl` 等开关和
ImGui「渲染管线（答辩可逐层拆）」共同驱动，关掉某层就跳过对应 pass 与分配。

---

## 5. 数据模型

| 结构 | 位置 | 职责 |
|---|---|---|
| `GameConfig` | `core/GameConfig.h` | 所有手感/判定/评分参数，唯一数值源 |
| `SceneDefinition` | `core/SceneTypes.h` | 静态场景：地标、光照、玩家出生点、定点机位、道具列表、环境/曝光/IBL/阴影/雾参数 |
| `Landmark` | `core/SceneTypes.h` | 带颜色 AABB，同时是碰撞体与遮挡体；v0.3.0 增 `visible`（交接给道具）与 `material` |
| `PropPlacement` | `core/SceneTypes.h` | v0.3.0：`.lmesh` 素材实例（模型名/部件/位置/偏航/缩放/自发光） |
| `ShootingSpot` | `core/SceneTypes.h` | 定点机位光圈中心与半径 |
| `CharacterState` | `core/CharacterController.h` | 角色位置与朝向（无骨骼，姿态由着色器摆动） |
| `CameraState` | `core/LanternMath.h` | 位置/偏航/俯仰/FOV，探索与拍照共用 |
| `JudgeInput` | `core/PhotoJudge.h` | 一次判定的完整输入（相机、主体、时间、遮挡体） |
| `JudgeResult` | `core/PhotoTypes.h` | 八步明细、四条进度条、分数、星级、提示 |
| `SessionSnapshot` | `core/PhotoTypes.h` | 渲染/HUD 的只读帧快照（v0.3.0 增 `actorSpeed01` 驱动摆动幅度） |
| `MeshVertex` | `core/MeshBuilder.h` | 44 字节程序化顶点：位置/法线/颜色/摆动权重 |
| `PbrVertex` | `render/d3d12/GpuMesh.h` | **68 字节** GPU 顶点：位置(0)/法线(12)/切线+手性(24)/UV(40)/颜色(48)/摆动(60) |
| `FrameConstants` / `ObjectConstants` / `PostConstants` | `render/d3d12/D3D12Common.h` | 304 B / 96 B / 48 B，C++ 与 HLSL 的唯一契约 |
| `Material` / `MaterialTable` | `render/d3d12/Material.h` | 每材质 4 连描述符块（t0..t3），缺图回退默认块 |
| `LmeshData` / `LmatLibrary` | `render/d3d12/SceneAssets.h` | `.lmesh` 头/部件/顶点/索引 + `.lmat` 键值对材质库 |
| `RenderItem` / `RenderStats` / `RenderToggles` | `render/d3d12/Renderer.h` | 绘制项（网格+材质+世界矩阵）、draw call/显存统计、逐层开关 |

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
- 顶点布局（v0.3.0 GPU 侧 68 字节）：`POSITION`(0) → `NORMAL`(12) → `TANGENT`(24, xyz + w 手性)
  → `TEXCOORD`(40) → `COLOR`(48) → `SWAY`(60, x=权重, y=相位)。
  程序化网格仍用 44 字节 `MeshVertex`，`GpuMesh::ConvertProceduralMesh` 在 CPU 侧补切线与 UV。
- **glTF 坐标转换**（只在烘焙工具里做）：glTF 是右手系，D3D 是左手系，
  转换规则为 **Z 取反 + 三角形环绕反转 + `tangent.w` 取反**；
  否则法线贴图的绿色通道与背面剔除会同时出错。
- 阴影矩阵：`view * proj * ShadowBiasMatrix()`，其中 bias 矩阵
  `m[0]=0.5, m[5]=-0.5, m[12]=0.5, m[13]=0.5`（`LanternRenderMath.h::ShadowBiasMatrix`）。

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
  可见地标由渲染层按材质合并，新增地标不显著增加 draw call；
  需要精细模型时填 `props`（`.lmesh` 实例），不需要改任何渲染代码。
- **材质扩展**：`assets/materials/materials.lmat` 加一段键值对即可被
  `MaterialTable` 分配描述符块；贴图缺失会自动回退默认块并清 flag，不会崩。
- **数值调整**：`GameConfig` 集中所有阈值，测试直接读取同一份配置，
  改数值不会出现“测试和游戏两套参数”。
- **接口稳定**：`GameSession` 的公开方法只增不改；判定输入/输出结构变更
  必须同步 `tests/` 与 `docs/INTERFACES.md`。
- **可测试性**：核心层无单例、无全局状态、无平台调用；每个测试用例独立构造
  `GameSession`，避免用例间污染。
- **渲染可拆**：`Renderer::Options` + ImGui 面板能逐层开关 IBL/阴影/Bloom/FXAA，
  答辩时可现场演示每一层的作用，也方便实机排查是哪一层出问题。

---

## 10. 风险评估与降级方案

| 风险 | 触发条件 | 影响 | 降级方案 |
|---|---|---|---|
| **新管线未在 Windows 实机验证** | 开发环境是 Linux，无 D3D12 | 首次实机可能编译失败或黑屏 | 静态检查已锁死常量/描述符/pass 顺序；按编译器与调试层报错逐个修，玩法逻辑零依赖 |
| D3D12 实机编译失败 | 真实 SDK 与模拟头有差异 | 无法出画面 | 按编译器报错修 API；核心逻辑不受影响，测试仍可跑 |
| HLSL 编译失败 | 寄存器/常量布局不一致 | 黑屏 | 用 `D3DCompile` 错误信息定位；必要时退回离线 FXC 编译 |
| **描述符状态/屏障写错** | Bloom/IBL 的 RT↔SRV 转换漏了一步 | 黑屏、闪烁或调试层报错 | 每步显式屏障（见 ADR-12）；用 `--no-bloom`/`--no-ibl` 逐层排除 |
| **IBL 亮度不对** | HDRI 曝光/强度参数未校准 | 画面过亮/过暗 | 用 `SceneDefinition::exposure`（EV）与 `RenderToggles` 现场调，不必重编译 |
| **BC1 压缩画质下降** | Linux 无 `texconv.exe`，工具内置 BC1/BC4 | 颜色块状、法线有噪点 | Windows 侧换 DirectXTex/texconv 出 BC7，游戏端读 DDS 代码不用改 |
| 中文字体缺失 | 精简版 Windows 无 msyh.ttc | HUD 方块字 | 回退默认字体并在 HUD 提示；后续随包带字体 |
| 弹簧臂穿墙 | 角色贴近方柱 | 画面穿模 | 在 `CameraRig` 加球体射线裁剪；接口已隔离 |
| 判定过严 | 玩家总在第二步失败 | 挫败感 | 只改 `GameConfig` 阈值，并用测试回归星级分布 |
| 场景作者误改核心 | 直接改 `PhotoJudge` | 规则不一致 | Code Review + 接口文档 + 测试作为合同 |
| **性能不足 60 fps** | 1080p 下 PBR + 7 mip prefilter 采样过重 | 掉帧 | 先关 Bloom/FXAA；再降阴影图 2048→1024、减 prefilter mip 数；最后才动分辨率缩放 |
| **显存超 300 MB** | 道具/材质继续增加 | 低端卡爆显存 | 烘焙工具已限制单图尺寸（color/normal 1024、ORM 512），`verify_assets.py` 会在越预算时报错 |

---

## 11. 上线（交付）方案

课程演示用 Windows 桌面程序，v0.3.0 的交付流程：

1. **构建产物**：`cmake --build build --config Release` 生成 `LanternPhotographer.exe`；
   `POST_BUILD` 会把整个 `shaders/`（5 个文件）与 `assets/`（约 38 MB）复制到 exe 同级，
   **三者必须一起分发**，只拷 exe 会退回灰盒兜底。
2. **运行检查清单**
   - 启动后能看到夜空 + 6 个烘焙道具（铁门、路灯、树桩×2、枯树干、火盆 + 木灯笼）、
     地台与台阶贴图、提灯者发光呼吸，`lantern.log` 无 ERROR；
   - ImGui 渲染面板能逐个关掉 IBL / 阴影 / Bloom / FXAA，画面有可见差异且不崩；
   - 走到光圈内出现 F 提示，按 F 后 HUD 切到 Aim，四条进度条实时变化；
   - 滚轮能把 FOV 拉到 20/100 并被钳制；
   - 空格后画面冻结一帧并进入 Result，分数/星级/提示正确；
   - R 重拍后机位与朝向不变；Esc 能回到探索；
   - 拖动窗口边缘改变大小，HDR/LDR/Bloom 目标随之重建，画面不拉伸、不崩溃；
   - 故意删掉 `assets/` 再启动，应退回纯灰盒且不崩溃（`RenderStats::greyboxFallback`）。
3. **配置与依赖**：Windows 10 1809+、VC++ 运行库（VS2022 默认）、系统 `d3dcompiler_47.dll`；
   无需安装 DirectX SDK，**运行时不需要 cgltf/stb_image**。
4. **日志与诊断**：`lantern.log` 记录启动/设备/资产/每帧阶段；
   未捕获异常写 `lantern.dmp` 并用 dbghelp 把调用栈符号化追加到日志；
   失败弹窗给出 HRESULT 与着色器行列号。`--no-imgui` 可在 ImGui 崩溃时排除 UI。
5. **版本管理**：交付包命名 `lantern-photographer-v0.3.3.zip`，源码目录保留 `docs/`；
   `build/` 不入包。按要求**未推送任何远程仓库**。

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
| **7 P0 渲染地基** | `D3D12Common.h`、`Pipeline`、`Pbr.hlsl`、`Ibl`、`ShadowMap`、`PostProcess` | 常量对齐/描述符索引/pass 顺序静态检查；**画面需实机确认** |
| **8 P1 离线资产** | `tools/asset_bake`、`SceneAssets`、`Material`、`TextureLoader` | `verify_assets.py`：6 模型 / 140k 三角形 / 21 draw call / 115.8 MB |
| **9 P2 角色升级** | `MeshBuilder`、`Renderer`（光环自转 + 呼吸） | `test_character` 与 `test_scene_data` 覆盖零件/发光参数 |
