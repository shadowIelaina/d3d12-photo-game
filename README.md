# d3d12-photo-game
2026课设小组D3d12作业

# 提灯者 · 摄影灰盒垂直切片

> 四人小组期末项目「拍照游戏」的第一版技术底座（v0.1.3）。
> 目标是先跑通一条完整链路：**进场景 → 走到定点机位 → 进入拍照 → 出分 → 重拍**，
> 后续四位场景作者在同一套 `SceneDefinition` / `GameSession` 框架上各自扩展场景。

---

## 0. 先看验证状态（重要）

| 部分 | 状态 | 说明 |
|---|---|---|
| 纯玩法逻辑（状态机、6 米限制、八步判定、评分、碰撞、程序化模型） | **已在 Linux 用 g++ 14.2 编译并运行测试** | 36 个用例 / 660 条断言全部通过，输出见 [TEST_OUTPUT.txt](docs/TEST_OUTPUT.txt) |
| D3D12 渲染层（设备/交换链/深度/PSO/Fence/resize） | **仅做静态语法检查** | 用最小模拟 SDK 头通过 `g++ -fsyntax-only`，见 [STATIC_CHECK.txt](docs/STATIC_CHECK.txt) |
| Windows + VS2022 实机编译 / 运行 | **未验证** | 当前环境是 Linux，没有 D3D12 运行库，无法真实编译或截取运行画面 |

**没有在 Windows 上编译或运行过 D3D12 部分，本文不会声称它已运行。**
渲染代码按 D3D12 常规流程编写并做了类型级静态检查，但仍可能存在真实 SDK 差异、
着色器编译错误或运行期问题，需要第一位在 Windows 上打开工程的同学按第 4 节验证。

---

## 1. 玩法闭环

灰盒场景 `greybox_01`（灯下空地，30×30 米）：

1. 玩家在场景南侧 `(0, 0, -9)` 出生，第三人称弹簧臂跟随；
2. 走到中央地面光圈（定点机位，半径 2 米）内，HUD 提示「按 F 进入拍照模式」；
3. 按 `F`：相机接管到当前弹簧臂机位，角色转身面向镜头摆拍，进入 `Aim`；
4. 鼠标取景、`WASD` 以 0.8 m/s 微调（活动范围被限制在以进入点为球心的 6 米内）、
   `Q/E` 升降、滚轮调整 FOV（25°–100°）；
5. 按 `空格` 快门：`Shot` 状态**冻结一帧**（本帧渲染完成后才进入 `Result`）；
6. 八步早退判定出分，HUD 显示 1–3 星、四项进度条和一句可执行提示；
7. 按 `R` 重拍：回到 `Aim`，**机位与朝向原样保留**，6 米球心仍是首次进入点；
   按 `Esc` 返回探索。

操作总表：

| 输入 | 作用 |
|---|---|
| `W A S D` | 探索移动 / 拍照模式微调 |
| `Q / E` | 拍照模式下降 / 上升 |
| 按住鼠标右键 | 转动视角（探索与拍照通用） |
| `F` | 在定点光圈内进入拍照模式 |
| `空格` | 快门 |
| `R` | 从结果页重拍 |
| `Esc` | 取消拍照 / 从结果页返回探索 |
| `P` | 暂停 / 继续 |
| 滚轮 | 拍照模式调整 FOV（每格 2°） |

---

## 2. 目录结构

```text
lantern-photographer/
├─ CMakeLists.txt              # Windows D3D12 目标 + 跨平台逻辑测试目标
├─ 启动游戏.bat                # 双击：检测 VS2022/CMake → 首次构建 → 启动 exe
├─ README.md
├─ docs/
│  ├─ ARCHITECTURE.md          # 技术选型、架构决策、风险与上线方案
│  ├─ INTERFACES.md            # 给场景作者/全栈工程师的接口约定
│  ├─ TEST_OUTPUT.txt          # Linux 实际测试输出
│  └─ STATIC_CHECK.txt         # D3D12 静态检查实际输出
├─ src/
│  ├─ core/                    # 纯逻辑，无任何平台头文件
│  │  ├─ Math.h                # 行主序 + 行向量数学库（Vec3/Mat4/AABB）
│  │  ├─ GameConfig.h          # 所有手感/判定参数集中表
│  │  ├─ SceneTypes.h          # 场景与地标数据结构
│  │  ├─ SceneLibrary.cpp      # 内置灰盒场景注册表
│  │  ├─ MeshBuilder.h/.cpp    # 球体/倒锥/环/飘带 + 灰盒方块
│  │  ├─ PhotoTypes.h          # 状态、输入、判定、HUD 快照类型
│  │  ├─ StateMachine.h/.cpp   # Explore/Aim/Shot/Result/Pause 转移表
│  │  ├─ PhotoJudge.h/.cpp     # 八步早退判定 + 评分
│  │  ├─ CharacterController.h/.cpp  # 胶囊 vs AABB 碰撞
│  │  ├─ CameraRig.h/.cpp      # 第三人称弹簧臂
│  │  └─ GameSession.h/.cpp    # 玩法总装（渲染无关的门面）
│  ├─ render/
│  │  ├─ d3d12/                # 设备/交换链/PSO/网格/ImGui 层
│  │  └─ shaders/Scene.hlsl    # 灰盒与角色共用着色器（顶点摆动）
│  └─ app/                     # Win32 入口、消息循环、输入
├─ tests/                      # 纯逻辑测试（Linux 可直接跑）
├─ tools/
│  ├─ run_tests.sh             # 一键构建 + 运行测试
│  ├─ static_check.sh          # 模拟 SDK 语法检查 + 规则检查
│  └─ sdk_mock/                # 仅用于语法检查的假 SDK 头
├─ third_party/imgui/          # Dear ImGui 1.91.9b（含 DX12/Win32 后端）
└─ build/linux-tests/          # Linux 测试构建产物（打包时排除）
```

---

## 3. 构建

### 3.1 Windows + VS2022 / Build Tools 2022（D3D12 可执行程序）

要求：Windows 10 1809+ / Windows 11、VS2022 或 VS Build Tools 2022 的
「使用 C++ 的桌面开发」/「C++ 生成工具」组件、Windows 10/11 SDK、CMake 3.20+。

```powershell
# 在工程根目录
cmake -S . -B build -G "Visual Studio 17 2022" -A x64
cmake --build build --config Release
.\build\Release\LanternPhotographer.exe
```

也可以直接用 VS2022「打开本地文件夹」，CMake 集成会自动识别 `CMakeLists.txt`。
Debug 构建会尝试启用 D3D12 调试层（需要安装「图形工具」可选功能；Release 不需要）。

说明：

- HLSL 在运行时用 `D3DCompileFromFile` 编译，`shaders/` 会由 CMake 复制到 exe 同级；
  因此**必须在 exe 所在目录运行**，或自行保证 `shaders/Scene.hlsl` 可被找到。
- `d3dcompiler_47.dll` 是 Windows 10/11 系统组件，通常无需额外部署。
- 源码是 UTF-8（含中文注释与 HUD 文本），CMake 已为 MSVC 打开 `/utf-8`。

#### 3.1.1 双击启动（推荐给非开发同学）

工程根目录提供了 `启动游戏.bat`，不需要手敲命令：

1. 双击脚本后先检测 **VS2022 / Build Tools 2022** 的 C++ 工具链：
   用 `vswhere -products * -version [17.0,18.0) -requires VC.Tools.x86.x64`
   查询安装路径，并兼容 `Program Files` 与 `Program Files (x86)` 下的
   Community / Professional / Enterprise / BuildTools；只有 Build Tools 也能构建；
   构建工具**优先使用 VS 自带的 CMake**
   （`Common7\IDE\CommonExtensions\Microsoft\CMake\CMake\bin\cmake.exe`），
   找不到时才查询系统 `PATH`；
2. **首次运行**会在工程根目录自动执行
   `cmake -S . -B build -G "Visual Studio 17 2022" -A x64`
   和 `cmake --build build --config Release --parallel`，成功后启动 exe；
3. 如果 `build\Release\LanternPhotographer.exe` 已存在，则**跳过构建直接启动**；
4. 缺少工具链或 CMake、配置失败或编译失败时，窗口会**停住**并显示中文错误提示，
   按任意键才关闭，方便截图反馈；
5. 想强制重新构建时，删除根目录的 `build` 文件夹再双击即可。

注意：

- 脚本使用 UTF-8 编码并主动执行 `chcp 65001`；所有提示行统一使用 `echo(` 形式，
  文本中不出现未转义的 `& | < > ( ) %` 等 cmd 特殊字符，避免提示被当成命令执行。
  v0.1.1 曾在 Windows 实机上出现「未检测到 CMake」与中文提示被当成命令的问题，
  v0.1.2 修正了提示行与 CMake 查找顺序，v0.1.3 进一步兼容只安装
  VS Build Tools 2022 的情况（用 `vswhere -products *` 查找 BuildTools 实例）。
- 首次构建需要联网吗？不需要，依赖只有 VS2022、Windows SDK 和已随包附带的 ImGui。
- 本脚本与 D3D12 程序一样，尚未在 Windows 实机上完整走通构建与启动流程
  （当前开发环境为 Linux），需要 Windows 同学再双击确认一次。

### 3.2 Linux 纯逻辑测试（无需 D3D12）

```bash
sudo apt-get install -y g++ cmake ninja-build
./tools/run_tests.sh
# 或手动：
cmake -S . -B build/linux-tests -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build/linux-tests
./build/linux-tests/lantern_logic_tests
```

退出码 0 表示全部通过。

---

## 4. 实测结果

Linux（Debian 13，g++ 14.2.0）实际运行：

```text
用例：36 通过 / 0 失败；断言：660 条，失败 0 条
```

覆盖内容：

- **状态机**：初始状态、全部合法转移链、非法转移拒绝、暂停挂起/恢复、
  快门帧禁止叠加暂停、重拍后机位/朝向逐分量一致、6 米球心不漂移。
- **6 米限制**：前进/斜向/上升 30 秒后距锚点精确为 6.0000 米；
  WASD 速度 0.8 m/s；斜向不会叠成 1.6 m/s；重拍后仍以原进入点为球心。
- **八步判定**：理想构图 100 分 3 星；距离过远/过近、背面、俯仰、近平面、
  屏占比过小/过大、角点出框、遮挡射线分别在第 1–7 步早退，
  且每条失败都给出一句带数值的可执行提示；多条同时违反时只报告最靠前的步骤。
- **评分**：满分 100、时机谷底 80（2 星）、勉强通过 52.8（1 星）；
  失败结果星级 0、分数 0。
- **碰撞与模型**：胶囊撞墙停在 `x = 2.0 - 0.35 = 1.650`，擦边可滑过；
  角色模型 4 个零件、1388 顶点、2388 三角形，飘带摆幅权重 1.0，身体 0.1。

完整输出见 [docs/TEST_OUTPUT.txt](docs/TEST_OUTPUT.txt)。

### 4.1 D3D12 静态检查

```bash
./tools/static_check.sh
```

实际结果（详见 [docs/STATIC_CHECK.txt](docs/STATIC_CHECK.txt)）：

- `GfxDevice.cpp`、`Pipeline.cpp`、`GpuMesh.cpp`、`Renderer.cpp`、`ImGuiLayer.cpp`
  在 `-D_WIN32` + 模拟 SDK 头下通过 `g++ -fsyntax-only`；
- 46 个源码文件通过 UTF-8、include 存在性、花括号平衡、无 TODO 检查；
- 交换链、深度缓冲、描述符堆、根签名、PSO、Fence、resize 关键词齐备；
- 八步判定顺序正确；
- HLSL 与 C++ 常量数量一致（FrameCB = 36 个 float，ObjectCB = 24 个 float）。

**该检查不能替代 Windows 实机编译**：`Win32App.cpp`、ImGui 的 DX12/Win32 后端、
真实 SDK 的枚举/宏差异、HLSL 编译与 GPU 运行行为都未覆盖。

---

## 5. 判定与评分数值

八步顺序固定，前 7 步任一失败立即早退，第 8 步只加分：

| 步骤 | 判定 | 阈值（默认） | 失败提示示例 |
|---|---|---|---|
| 1 距离 | 相机到主体中心 | 1.8–9.0 m，理想 3.0–4.2 m | “太远了：向前靠近到 4.2 米左右（当前 12.0 米）” |
| 2 方位角 | 主体朝向与「主体→相机」水平夹角 | 15°–85°，理想 30°–60° | “拍到背面了：绕到角色正面 3/4 角度” |
| 3 相机俯仰 | 相机俯仰角 | −20°–25°，理想 −8°–2° | “俯仰不合适：把镜头抬平到 0 度左右” |
| 4 近平面 | 相机到主体包围盒表面距离 | ≥ 1.2 m | “离得太近，近平面切到主体了：先后退至少一米再拍” |
| 5 投影/屏占比 | 主体中心在 NDC、屏高占比 | 中心 \|x\|,\|y\| ≤ 0.95；占比 0.10–0.68，理想 0.25–0.55 | “角色太小：靠近一点或收窄 FOV” |
| 6 目标角点 | 包围盒 8 个角点 | 全部落在 NDC ±0.98 内 | “有身体部位出框了：退后一点留出边距” |
| 7 遮挡射线 | 相机到中心+四个边缘采样点 | 5 条射线均不被方块挡住 | “被方块挡住了：向左或向右移动” |
| 8 加分项 | 距离/方位/占比/时机/居中程度 | 加权，永不淘汰 | — |

评分（通过全部硬性判定后）：

```text
分数 = 30（基础分）
     + 10 × 距离质量
     + 15 × 方位质量
     + 20 × 屏占比质量
     + 20 × 时机质量（1.8 秒脉动，峰值最佳）
     +  5 × 居中质量
星级：≥85 → 3 星；≥65 → 2 星；其余 → 1 星；任一步失败 → 0 星、0 分
```

HUD 四条实时进度条：**距离 / 朝向 / 入框 / 时机**，与上表使用同一套质量函数，
所以玩家在按快门前就能看到差距；失败时提示直接告诉玩家“往哪改、改到多少”。

---

## 6. 状态机

```text
Explore --F(在光圈内)--> Aim --空格--> Shot --冻结帧渲染完成--> Result
   ^                       |                                   |  |
   |                       +------------- Esc ----------------+  |
   |                                                              |
   +-------------------------- Esc ------------------------------+
                              Result --R--> Aim（机位/朝向保留）
Explore/Aim/Result --P--> Pause --P--> 回到挂起前的状态
```

- `Shot` 只持续一帧：应用层在 `Present` 之后调用 `NotifyFrameRendered()` 才进入 `Result`，
  因此“快门冻结一帧”是真实的**渲染帧**冻结，而不是逻辑上的延时。
- `Retake` 恢复的是快门瞬间的 `CameraState`（位置/偏航/俯仰/FOV）与角色姿态；
  6 米球心 `aimAnchor` 不重置，防止通过反复重拍“蹭”出活动范围。
- `Pause` 记录 `resumeState`，暂停期间时间、移动、判定全部冻结。

---

## 7. 给后续开发者的入口

- **新增场景**：只改 `src/core/SceneLibrary.cpp`，按 `SceneDefinition` 填数据并注册；
  不要改判定/状态机。字段说明见 [docs/INTERFACES.md](docs/INTERFACES.md)。
- **调手感/难度**：只改 `src/core/GameConfig.h`，所有阈值都在这里。
- **改渲染**：只读 `SessionSnapshot`，不要反向改玩法状态；HLSL 常量布局在
  `D3D12Common.h` 与 `Scene.hlsl` 两侧必须同步。
- **改接口/数据结构**：必须同步更新 `tests/` 和 `docs/INTERFACES.md`，并通知全栈工程师。

---

## 8. 已知限制与风险

| 风险 | 现状 | 后续方案 |
|---|---|---|
| 未在 Windows 编译运行 | 仅静态检查 | 第一位有 Windows 环境的同学先跑第 3.1 节，优先检查着色器编译与字体加载 |
| 启动游戏.bat 未实机验证 | Linux 无法执行 cmd 脚本 | Windows 同学首次双击确认错误提示与构建流程 |
| 弹簧臂不避障 | 相机会穿过方柱 | 在 `CameraRig` 里对地形做球体射线裁剪（接口已隔离，改动小） |
| 无骨骼/无贴图/无阴影 | 程序化纯色网格 + 方向光 | 保持零骨骼风格，后续可加描边、灯光贴图 |
| ImGui 中文字体依赖系统字体 | 依次尝试 msyh/simhei/simsun | 可把字体文件放进 `assets/` 随包分发 |
| 网格常驻 UPLOAD 堆 | 启动期同步上传，代码最简 | 场景资源变大后改成 DEFAULT 堆 + 上传堆一次性拷贝 |
| 判定用 AABB 近似角色 | 角色是球+锥+环，AABB 略保守 | 可按部件做多包围盒，但接口不变 |
| 未做 DPI 缩放 | 1600×900 逻辑像素 | 接 `WM_DPICHANGED` 与 ImGui DPI 缩放 |

---

## 9. 交付说明

- 源码目录：`lantern-photographer/`
- 压缩包：`lantern-photographer-v0.1.3.zip`（含 `启动游戏.bat`，不包含 `build/` 产物）
- 按任务要求**没有尝试推送任何仓库**（当前团队仓库地址不可用）。
- 构建、测试、静态检查的全部命令与真实输出都在本 README 与 `docs/` 中。
