# d3d12-photo-game
2026课设小组D3d12作业

# 提灯者 · 摄影灰盒垂直切片

> 四人小组期末项目「拍照游戏」的第一版技术底座（v0.2.0）。
> 目标是先跑通一条完整链路：**进场景 → 走到定点机位 → 进入拍照 → 出分 → 重拍**，
> 后续四位场景作者在同一套 `SceneDefinition` / `GameSession` 框架上各自扩展场景。

---

## 0. 先看验证状态（重要）

| 部分 | 状态 | 说明 |
|---|---|---|
| 纯玩法逻辑（状态机、6 米限制、八步判定、评分、碰撞、程序化模型） | **已在 Linux 用 g++ 14.2 编译并运行测试** | 52 个用例 / 741 条断言全部通过，输出见 [TEST_OUTPUT.txt](docs/TEST_OUTPUT.txt) |
| D3D12 渲染层（设备/交换链/深度/PSO/Fence/resize） | **仅做静态语法检查** | 用最小模拟 SDK 头通过 `g++ -fsyntax-only`，见 [STATIC_CHECK.txt](docs/STATIC_CHECK.txt) |
| Windows + VS2022 实机编译 / 运行 | **部分验证**：v0.1.5 起能编译；运行期问题待查 | 当前环境是 Linux，无法运行 D3D12 |
| Windows 编译闸门 | **已加入** `.github/workflows/windows-build.yml`（push 触发，真实 MSVC 编译 + 跑逻辑测试） | 见 3.3 |
| 运行期诊断 | **已有**：`build\Release\lantern.log` + 退出码 + 失败弹窗 | 窗口闪退时按第 4 节排查 |

**没有在 Windows 上编译或运行过 D3D12 部分，本文不会声称它已运行。**
渲染代码按 D3D12 常规流程编写并做了类型级静态检查，但仍可能存在真实 SDK 差异、
着色器编译错误或运行期问题，需要第一位在 Windows 上打开工程的同学按第 5 节验证。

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
| `W A S D` | 探索移动 / 拍照模式微调（可在设置面板重绑定） |
| `Shift` / `Ctrl` | 探索：冲刺 5.5 m/s / 慢走 1.6 m/s |
| `Q / E` | 拍照模式下降 / 上升 |
| 按住鼠标右键 | 转动视角（探索与拍照通用） |
| `F` | 在定点光圈内进入拍照模式 |
| `空格` | 快门 |
| `R` | 从结果页重拍 |
| `Esc` | 取消拍照 / 从结果页返回探索 |
| `P` | 暂停 / 继续 |
| 滚轮 | 探索缩放弹簧臂（2–6 m）/ 拍照调整 FOV（每格 2°，20°–100°） |
| `[` `]` | 调整右肩偏移（也可在设置面板里拖滑块） |
| `F1` | 打开 / 关闭设置面板（按键重绑定、灵敏度、Y 轴反转） |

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
│  │  ├─ LanternMath.h         # 行主序 + 行向量数学库（Vec3/Mat4/AABB）
│  │  ├─ GameConfig.h          # 所有手感/判定参数集中表
│  │  ├─ AppSettings.h/.cpp    # 键位/灵敏度 ini 序列化（v0.2.0）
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
│  │  │  ├─ Log.h/.cpp         # lantern.log 诊断日志 + 错误弹窗
│  │  │  └─ CrashDump.h/.cpp   # minidump + dbghelp 调用栈符号化
│  │  └─ shaders/Scene.hlsl    # 灰盒与角色共用着色器（顶点摆动）
│  └─ app/                     # Win32 入口、消息循环、输入
├─ tests/                      # 纯逻辑测试（Linux 可直接跑）
├─ .github/workflows/windows-build.yml  # Windows CI 编译闸门
├─ tools/
│  ├─ run_tests.sh             # 一键构建 + 运行测试
│  ├─ static_check.sh          # 模拟 SDK 语法检查 + 规则检查 + bat 结构检查
│  ├─ msg/                     # 启动脚本的中文提示（UTF-8 文本，由 type 输出）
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

- 脚本本体是**纯 ASCII**，并主动执行 `chcp 65001`；所有中文提示放在
  `tools\msg\*.txt` 里，由 `type` 原样输出，cmd 不解析任何中文文本
  （v0.1.1～v0.1.4 曾多次出现中文提示被 cmd 当成命令执行的问题，
  v0.1.5 起把中文彻底移出 bat，见 3.1.3）。
- 提示文本文件随包分发，**不要只拷 `启动游戏.bat`**；缺 `tools\msg` 时脚本会提示重新解压。
- 首次构建需要联网吗？不需要，依赖只有 VS2022、Windows SDK 和已随包附带的 ImGui。
- 本脚本与 D3D12 程序一样，尚未在 Windows 实机上完整走通构建与启动流程
  （当前开发环境为 Linux），需要 Windows 同学再双击确认一次。

#### 3.1.2 v0.1.4 修过的问题（记录用）

**① 编译 `GameSession.cpp` 时在一堆 `<algorithm>` 内部报 C2988 / C2065(`_Pocma`) / C3646(`_NODISCARD`)**

根因不是状态机代码，而是**头文件重名**：数学库原来叫 `src/core/Math.h`，
而 CMake 把 `src/core` 加进了 include 路径（`/I src\core`）。
Windows 文件系统大小写不敏感，MSVC 的 `<cmath>` 内部会 `#include <math.h>`，
于是**命中的是项目里的 `Math.h` 而不是 CRT 的 `math.h`**：

- CRT 的 `math.h` 被跳过 → `<cmath>`/STL 里大量数学声明缺失；
- 项目 `Math.h` 又反过来 `#include <algorithm>`，在标准库还没铺好的状态下递归回来；
- 最终报错位置全部落在标准库内部，看起来和玩法代码毫无关系。

这种错误在 Linux 上永远复现不了（大小写敏感，`Math.h` ≠ `math.h`），
所以 v0.1.3 的 36 个 Linux 测试全绿也照样在 Windows 上炸。

修复：数学库改名为 `src/core/LanternMath.h`，全部 `#include` 同步更新；
`GameSession.cpp` 补充显式 `#include <algorithm>`。
**约定：项目里任何头文件都不要叫 `Math.h` / `String.h` / `Time.h` 这类 CRT 已有名字。**

**② 编译失败分支里有一行被 cmd 当成命令执行（`' 不是内部或外部命令`）**

`启动游戏.bat` 全量重写提示区：

- 每个提示都是**一整行 `echo(` 文本**，`echo(` 位于行首，文本紧跟其后，
  不带前导空格、不以引号开头；
- 文本中不出现 `& | < > ( ) % ^ !` 等需要转义的字符；
- 只有真正调用 exe 的行（`"%CMAKE%" ...`、`"%VSWHERE%" ...`）才以引号开头；
- 每行一条短提示，避免长行在 UTF-8 代码页下被拆分；
- `vswhere` 输出改用 `for /f "usebackq delims="` 读取，
  避免 `set /p` 残留行尾回车导致路径失效。

这些规则现在由 `tools/static_check.sh` 的第 3 步自动检查
（无 BOM、全 CRLF、每行都是已知命令形式、echo 文本无特殊字符）。

**③ 语言标准对齐**：`CMakeLists.txt` 的 `CMAKE_CXX_STANDARD 17` 之外，
额外给 MSVC 显式加 `/std:c++17`，防止工具链把标准落回 C++14
（MSVC 14.40 起的 STL 已不再支持 C++14）。

#### 3.1.3 v0.1.5 修的两个 Windows 实机问题

**① `D3DCompileFromFile` 报 C2664：`L"VSMain"` 无法转成 `LPCSTR`**

真实 SDK 的签名是宽窄混用的：

```c
HRESULT D3DCompileFromFile(LPCWSTR pFileName, ..., LPCSTR pEntrypoint, LPCSTR pTarget, ...);
```

文件名是宽字符，**入口点和 profile 是窄字符**。v0.1.4 把四个都传成了 `L"..."`，
于是在第 4、5 个参数上撞 C2664。修复：

- `CompileShader` 的形参改为 `const char* entryPoint, const char* target`；
- 调用点改为 `"VSMain"` / `"vs_5_1"` 与 `"PSMain"` / `"ps_5_1"`（Shader Model 5.1，D3D12 常规选择）；
- 文件名 `shaderPath.c_str()` 仍保持 `const wchar_t*` 不变；
- 顺带把错误对话框里的路径显示改成 `WideCharToMultiByte(CP_ACP, ...)`，
  不再靠 `static_cast<char>` 逐字符截断（中文路径原本会显示成乱码）。

**同时修了让这类错误逃过检查的原因**：`tools/sdk_mock/d3d12.h` 里
`D3DCompileFromFile` 以前把入口点/profile 也声明成了 `const wchar_t*`，
所以 Linux 静态检查对这种错误是瞎的。现在 mock 头按真实 SDK 的
`LPCWSTR` / `LPCSTR` 混用签名重写，静态检查会在 Linux 上就报出同类错误
（已用一段 `L"VSMain"` 的样例代码自检确认能拦下），
`static_check.sh` 另加了一条“不得把 `L"vs_*"` / `L"ps_*"` 传给 `D3DCompileFromFile`”的文本规则。

**② 编译失败分支仍有一行被 cmd 当成命令执行**

v0.1.4 的提示行已经全是 `echo(` 且不含特殊字符，实机上仍被误解析。
说明问题不在字符转义，而在**cmd 解析含中文的批处理行本身**：
只要中文出现在 bat 里，就有被拆成命令的风险。所以 v0.1.5 换了思路：

- **`启动游戏.bat` 现在是纯 ASCII**（`tools/static_check.sh` 会检查每一个字节 `< 128`）；
- 所有中文提示搬到 `tools/msg/*.txt`（UTF-8 + CRLF，无 BOM），
  由 `:say` 子程序用 `type` 原样输出——`type` 只把字节流写到控制台，cmd 完全不解析内容；
- bat 里只剩 `call :say xxx.txt` 这类 ASCII 行，中文再也不可能变成命令；
- 若 `tools/msg` 缺失，会打印两行 ASCII 提示要求重新解压，不会静默失败。

`tools/static_check.sh` 第 3 步会把**五个错误分支的实际文本逐行打印出来**
（`err_toolchain` / `err_cmake` / `err_configure` / `err_build` / `err_noexe`），
并逐行检查编码、行尾、首尾空白与特殊字符，方便直接核对。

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

### 3.3 Windows CI 编译闸门（GitHub Actions）

`.github/workflows/windows-build.yml` 把"Windows 能不能编译"变成硬性门禁，
不会再出现"Linux 静态检查通过、Windows 编译报 C2039"这种包交到用户手里：

- 触发：`push` 与 `workflow_dispatch`（可手动跑）；
- 运行环境：**`windows-2022`**。不能用 `windows-latest`：它已迁到 Windows Server 2025 + VS2026，
  机器上没有 VS2022，`-G "Visual Studio 17 2022"` 会直接在配置阶段报"找不到实例"；
- 「检查工具链」步骤会打印 `cmake --version`、`vswhere -all -products * -format json` 的
  全部 VS 实例、带 `VC.Tools.x86.x64` 的实例路径，并确认 cmake 认识
  `Visual Studio 17 2022` 生成器，任一项缺失就立即失败（而不是等到配置阶段）；
- 步骤：`cmake -S . -B build -G "Visual Studio 17 2022" -A x64` →
  `cmake --build build --config Release --parallel`（构建全部目标）→
  自动查找 `lantern_logic_tests.exe`（VS 生成器下在 `build\Release\`）并运行，
  **非零退出码直接让 CI 变红**；
- 构建后还会确认 `build\Release\LanternPhotographer.exe` 与
  `shaders\Scene.hlsl` 存在（防止 POST_BUILD 复制失效）；
- `configure.log`、`build.log`、`test_output.txt` 以 artifact
  `windows-build-logs` 上传（`if: always()`），失败时先看这个 artifact；
- 工程若在仓库子目录，工作流会自动向下找 `CMakeLists.txt` 并切到该目录。

本地等价命令（第 3.1 节已经列过）：

```powershell
cmake -S . -B build -G "Visual Studio 17 2022" -A x64
cmake --build build --config Release --parallel
.\build\Release\lantern_logic_tests.exe
```

### 3.4 v0.2.0 操控与相机参数

| 项目 | 数值 / 行为 | 位置 |
|---|---|---|
| 步行 / 冲刺 / 慢走 | 3.2 / 5.5 / 1.6 m/s | `GameConfig::walkSpeed/sprintSpeed/slowWalkSpeed` |
| 加速 / 减速 | 12 / 16 m/s²，松手按减速度滑停 | `accel` / `decel` |
| 转向 | 朝向按实际速度方向指数平滑（`turnSmooth`） | `GameSession::UpdateExplore` |
| 移动方向 | 相对相机（弹簧臂 yaw），斜向不叠加成 1.41 倍 | 同上 |
| 台阶 / 坡度 | 可直接迈上 0.3 m；抬升超过台阶高度时按 45° 规则否决 | `CharacterController` |
| 弹簧臂 | 滚轮 2–6 m，指数平滑跟随 | `ThirdPersonRig` |
| 遮挡 | 注视点→机位线段 vs AABB，命中即收短（带 0.25 m 间隙），收短快、恢复慢 | `AllowedArmLength` |
| 右肩偏移 | 作用在注视点上，范围 −1.0…1.2 m，不污染臂长 | `FocusPoint` |
| 俯仰 | −60°…70° | `springPitchMin/Max` |
| 鼠标 | 灵敏度与 Y 轴反转可在设置面板调 | `AppSettings` |
| 拍照 FOV | 20°–100°，滚轮每格 2° | `photoFovMin/Max` |
| 取景辅助 | 三分线、水平仪（|俯仰| ≤ 2° 变绿）、快门白闪 + 冻结帧、评分明细 | `ImGuiLayer` |
| 设置持久化 | 退出时写 `build\Release\lantern.ini`（键位 + 视图参数），下次启动读回 | `Win32App::LoadSettings/SaveSettings` |

**灰盒没有斜面**：45° 坡度规则目前是守卫函数（`CharacterController::SlopeAllowed`），
灰盒里只有台阶会触发台阶高度分支；真斜面/地形接入时直接复用同一个判定。
测试里用 `SlopeAllowed(0.3,0.3)=true`、`SlopeAllowed(0.5,0.3)=false` 覆盖规则本身。

**手柄（XInput）未做**：时间不够，v0.2.0 只保证键鼠可演示；
`InputState` 已经是纯数值结构，后续接 XInput 只需在 `Win32App::UpdateSessionInput`
里把摇杆量填进 `moveForward/moveRight/lookYaw`，玩法层不用改。

## 4. 出问题先看 lantern.log 与退出码

程序会在 **exe 同目录**（`build\Release\lantern.log`）写一份覆盖式的运行日志，
每行带毫秒时间戳、逐行 flush：即使进程崩溃，最后一行也已经落盘。

日志会记录：

| 阶段 | 记录内容 |
|---|---|
| 启动 | 日志路径、工作目录、构建类型 |
| 图形初始化 | 创建设备 / 调试层 / 命令队列 / 交换链 / 描述符堆 / RTV / 深度缓冲 / Fence |
| 渲染初始化 | 着色器编译（含 profile 与字节数）、根签名、PSO、网格上传（顶点/索引数）、ImGui 与中文字体 |
| 首帧 | 首帧上屏那一条 |
| 运行中 | 每 60 帧一条心跳：帧号、玩法状态、dt、FPS、相机坐标 |
| 退出 | 退出原因（`WM_QUIT` / 窗口销毁 / 渲染循环异常 / 设备移除）与退出码 |

出错时**不再静默退出**：所有 `HRESULT` 失败点（`ThrowIfFailed`）都会
写一行 `ERROR`（带 `0x887A0005` 这类十六进制 + 中文说明）并弹出置顶对话框；
C++ 异常、以及访问冲突这类 SEH 崩溃，也都会先写日志再弹窗。

排查顺序：

1. 双击 `启动游戏.bat`，窗口关闭后控制台会**停住**并打印
   `Game exited with exit code N` 与日志路径；
2. 打开 `build\Release\lantern.log`，从下往上找**最后一条 `[ERROR]`**，
   那就是失败步骤；
3. 对照退出码：

| 退出码 | 含义 |
|---|---|
| `0` | 正常退出（关窗口） |
| `1` | 窗口创建失败 |
| `2` | 初始化失败（具体步骤看日志最后一条 ERROR） |
| `6` | 渲染循环异常（常见是设备移除 / Present 失败） |
| `-3` / `-4` | 未捕获的 C++ 异常 / 未知异常（日志里有 `error.what()`） |
| 其它非零 | 系统直接终止进程：优先看日志最后一行与「程序崩溃」弹窗 |

### 4.1 崩溃转储与调用栈（v0.1.9 起）

进程因访问冲突（`0xC0000005`）等 SEH 异常终止时，`SetUnhandledExceptionFilter`
里会依次做三件事，然后再弹窗：

1. 写 **`build\Release\lantern.dmp`**（`MiniDumpWriteDump`，`MiniDumpNormal`）；
   双击可用 Visual Studio 打开，直接看崩溃线程的调用栈；
2. 用 `dbghelp` 把**异常地址 + 调用栈**符号化写进 `lantern.log`：

```text
---- 崩溃调用栈（PDB 位于 exe 同目录 build\Release）----
符号化 异常地址 未处理的 SEH 异常：
  栈 #00 00007FFBB9DA8FBA  nvwgf2umx+0x2A8FBA  <no pdb symbol>
  栈 #01 00007FFB...        LanternPhotographer+0x1F3A  lantern::gfx::ImGuiLayer::Draw+0x1A  (src/render/d3d12/ImGuiLayer.cpp:161)
  ...
---- 崩溃调用栈结束 ----
```

模块名 + 偏移恒有；函数名与源码行需要 PDB（`LanternPhotographer.pdb` 默认在
`build\Release`，与 exe 同目录，静态符号搜索路径就是 exe 目录）。
**用自己的代码编出来的帧会显示函数名与行号，驱动/系统模块只会显示 `模块+偏移`。**

### 4.2 前 3 帧的阶段日志

崩溃发生在"首帧 Present 之后"，所以帧循环被拆成可对照的阶段，**只在前 3 帧打印**：

```text
帧 2 阶段：消息泵（PeekMessage/DispatchMessage）
帧 2 阶段 1/6：游戏更新（输入 + 状态机）
帧 2 阶段 2/6：ImGui NewFrame
帧 2 阶段 3/6：GfxDevice::BeginFrame（WaitFence/Reset/清屏）
  BeginFrame[1]：等待 Fence（frameIndex=1，等待值 0）
  BeginFrame[1]：Reset 分配器与命令列表
  BeginFrame[1]：设置 RTV/DSV/视口并清屏
帧 2 阶段 4/6：场景渲染（根常量 + draw）
帧 2 阶段 5/6：ImGui Render（HUD + 取景框）
帧 2 阶段 6/6：GfxDevice::EndFrame（提交/Present/Signal）
  EndFrame：Close 命令列表 + ExecuteCommandLists
  EndFrame：Present（vsync=1，frameIndex=1）
  EndFrame：Present 成功，Signal 帧 Fence
```

最后一条阶段日志之后的动作就是崩的那一步。

### 4.3 `--no-imgui` 开关

```powershell
.\build\Release\LanternPhotographer.exe --no-imgui
```

跳过 `ImGui::CreateContext`、两个后端初始化、以及每帧的 `NewFrame / Render / RenderDrawData`，
窗口、D3D12 场景、玩法输入全部保留。用来把嫌疑隔离：

- `--no-imgui` 不崩、正常跑 → 问题在 ImGui 路径（描述符堆/字体/后端状态）；
- `--no-imgui` 也崩 → 问题在我们的 D3D12 帧循环或玩法代码。

### 4.4 v0.1.9 代码审查结论（诚实版）

围绕"第一帧正常、第二帧前后 AV"逐个查了五项，结论如下：

| 检查项 | 结论 |
|---|---|
| ImGui DX12 后端是否替我们绑定描述符堆 | **发现的确定问题**：1.91.x 后端的 `ImGui_ImplDX12_RenderDrawData` 里**没有任何 `SetDescriptorHeaps`**（旧版本有），而 `example_win32_directx12` 要求调用方自己绑。我们之前没绑 → `SetGraphicsRootDescriptorTable(1, 字体SRV)` 指向未绑定的堆。**这与截图里"场景正常但 HUD 完全不见"完全吻合**；已修为每帧 `SetDescriptorHeaps(1, &srvHeap)` |
| ImGui 字体 SRV 是否被场景描述符覆盖 | **排除**：全项目只有 ImGui 调用 `AllocateSrv`，字体用 0 号槽，场景/角色只用根常量，不占 SRV |
| `WndProc` 的 `GWLP_USERDATA` 在创建/显示阶段是否为空 | **排除**：`WM_NCCREATE` 里就写入，且 `nullptr` 时一律落到 `DefWindowProc`；另外 `ImGui` 消息转发已加 `uiReady_ && GetCurrentContext()` 守卫 |
| resize 是否在第一帧后意外触发 | **排除**：`WM_SIZE` 只在 `initialized_` 为真时才 `ResizeBuffers`，创建期间的尺寸变化被忽略；日志里也没有 resize 记录 |
| 每帧描述符堆与根签名切换 | 场景 pass 每次 `BeginFrame` 都重设视口/RT/PSO/根签名；ImGui pass 自己设根签名与 PSO。**堆绑定是唯一缺失的环** |

**但必须说清楚**：以上第 1 条是确定的 API 误用，能解释 HUD 不见，也能解释"驱动在提交非法描述符后崩溃"；
**我无法证明 `00007FFBB9DA8FBA` 就落在这里**（没有 dump 与模块名）。所以 v0.1.9 的重心是：
把转储、符号化、阶段日志、`--no-imgui` 做齐，用这些手段**证实或证伪**，而不是宣布已修复。

## 5. 实测结果

Linux（Debian 13，g++ 14.2.0）实际运行：

```text
用例：52 通过 / 0 失败；断言：741 条，失败 0 条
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
- **v0.2.0 移动**：起步第一帧位移 < 全速一帧；1 秒后速度收敛到 3.2 m/s；
  松手后按 16 m/s² 滑停（约 0.2 秒 / 0.32 米）；Shift 5.5 m/s、Ctrl 1.6 m/s；斜向不叠加。
- **v0.2.0 台阶坡度**：0.25 米台面可迈上并站住（y=0.25），走到边缘回落到 0；
  0.8 米台面仍当墙推开（x 停在 1.65）；`SlopeAllowed` 45° 通过 / 59° 拒绝 / 垂直拒绝 / 下坡通过。
- **v0.2.0 相机**：滚轮钳制 2.0–6.0 米；俯仰钳制 −60°…70°；
  方柱挡住时臂长自动收短到 0.75 米，移开遮挡后恢复到 3.6 米；
  右肩偏移 1.0 米时相机 x≈1.0 且臂长仍为 3.6 米。
- **v0.2.0 设置**：12 个动作重绑定、非法键码拒绝、ini 往返一致、
  越界值钳制（灵敏度 0.02 / 肩偏移 −1.0 / 臂长 6.0）、坏行忽略。
- **碰撞与模型**：胶囊撞墙停在 `x = 2.0 - 0.35 = 1.650`，擦边可滑过；
  角色模型 4 个零件、1388 顶点、2388 三角形，飘带摆幅权重 1.0，身体 0.1。

完整输出见 [docs/TEST_OUTPUT.txt](docs/TEST_OUTPUT.txt)。

### 5.1 D3D12 静态检查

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

## 6. 判定与评分数值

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

## 7. 状态机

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

## 8. 给后续开发者的入口

- **新增场景**：只改 `src/core/SceneLibrary.cpp`，按 `SceneDefinition` 填数据并注册；
  不要改判定/状态机。字段说明见 [docs/INTERFACES.md](docs/INTERFACES.md)。
- **调手感/难度**：只改 `src/core/GameConfig.h`，所有阈值都在这里。
- **改渲染**：只读 `SessionSnapshot`，不要反向改玩法状态；HLSL 常量布局在
  `D3D12Common.h` 与 `Scene.hlsl` 两侧必须同步。
- **改接口/数据结构**：必须同步更新 `tests/` 和 `docs/INTERFACES.md`，并通知全栈工程师。

---

## 9. 已知限制与风险

| 风险 | 现状 | 后续方案 |
|---|---|---|
| 未在 Windows 编译运行 | 仅静态检查；v0.1.4 修 `Math.h` 重名，v0.1.5 修 `D3DCompileFromFile` 宽窄字符串 | 第一位有 Windows 环境的同学先跑第 3.1 节，优先检查着色器编译与字体加载 |
| 启动游戏.bat 未实机验证 | 中文已移出 bat，bat 为纯 ASCII；结构检查通过，但 Linux 无法执行 cmd | Windows 同学双击确认错误提示与构建流程 |
| 弹簧臂不避障 | 相机会穿过方柱 | 在 `CameraRig` 里对地形做球体射线裁剪（接口已隔离，改动小） |
| 无骨骼/无贴图/无阴影 | 程序化纯色网格 + 方向光 | 保持零骨骼风格，后续可加描边、灯光贴图 |
| ImGui 中文字体依赖系统字体 | 依次尝试 msyh/simhei/simsun | 可把字体文件放进 `assets/` 随包分发 |
| 网格常驻 UPLOAD 堆 | 启动期同步上传，代码最简 | 场景资源变大后改成 DEFAULT 堆 + 上传堆一次性拷贝 |
| 判定用 AABB 近似角色 | 角色是球+锥+环，AABB 略保守 | 可按部件做多包围盒，但接口不变 |
| 未做 DPI 缩放 | 1600×900 逻辑像素 | 接 `WM_DPICHANGED` 与 ImGui DPI 缩放 |

---

## 10. 交付说明

- 源码目录：`lantern-photographer/`
- 压缩包：`lantern-photographer-v0.2.0.zip`（含 `启动游戏.bat`，不包含 `build/` 产物）
- 按任务要求**没有尝试推送任何仓库**（当前团队仓库地址不可用）。
- 构建、测试、静态检查的全部命令与真实输出都在本 README 与 `docs/` 中。
