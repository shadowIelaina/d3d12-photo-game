# d3d12-photo-game
2026课设小组D3d12作业

# 提灯者 · 摄影灰盒垂直切片

> 四人小组期末项目「拍照游戏」的 v0.3.3：玩法闭环 + **PBR/IBL/阴影/Bloom/ACES/FXAA 渲染管线**
> + 离线烘焙的 glTF 资产。目标是先跑通一条完整链路：
> **进场景 → 走到定点机位 → 进入拍照 → 出分 → 重拍**，
> 后续四位场景作者在同一套 `SceneDefinition` / `GameSession` 框架上各自扩展场景。
>
> **版本脉络**：
> - v0.3.3 按用户要求把 footprint 计算改成 `ID3D12Device::GetCopyableFootprints`，
>   运行期逐字段比对 + 校验 Format/MipLevels/子资源/对齐，见 4.5 节；
>   **仍属"待实机确认"，但格式/尺寸/子资源三者的一致性已在代码层被强制**；
> - v0.3.1 修 `barrier.Uav` → `barrier.UAV`（Windows CI 抓到的编译错误），见 3.7 节；
> - v0.3.2 定位用户机器上初始化 `CommandList::Close → E_INVALIDARG`：资产上传里
>   **mip 的 `footprint.Offset` 没做 512 字节对齐**，同时补 `--debug-layer`、`--no-assets`、
>   逐项上传日志和录制前校验，见 3.8 节。玩法与渲染设计未改。
>
> **实机验证边界照旧**：修复依据是规格与资产字节推导，**没有 GPU 实机确认**。

---

## 0. 先看验证状态（重要）

| 部分 | 状态 | 说明 |
|---|---|---|
| 纯玩法逻辑（状态机、6 米限制、八步判定、评分、碰撞、程序化模型、场景渲染数据、贴图上传布局、相机跟随、视角模式、镜头抖动回归） | **已在 Linux 用 clang 20（zig c++，C++17）编译并运行测试** | 88 个用例 / 1428 条断言全部通过（含香波地场景/边界/圆岛绕序用例），输出见 [TEST_OUTPUT.txt](docs/TEST_OUTPUT.txt) |
| P0 渲染地基（CBV b0 + 根常量 b1 + 后处理 b2、PBR、IBL、阴影、Bloom/ACES/FXAA） | **代码完成，仅通过模拟 SDK 语法 + 常量对齐检查** | 15 个渲染/入口文件通过 `g++ -fsyntax-only`，见 [STATIC_CHECK.txt](docs/STATIC_CHECK.txt) |
| P1 资产管线（离线烘焙 cgltf → .lmesh/.lmat/.dds，6 个道具 + 3 套材质接入） | **工具在本机实际跑通**，产物做格式与预算校验 | `tools/verify_assets.py` 通过：140k 三角形、21 draw call、显存估算 115.8 MB |
| P2 程序化提灯者升级（造型 + 发光呼吸 + 光环自转，仍为零骨骼） | **已完成并由测试覆盖** | 4 个零件、名字与摆幅权重不变，只改造型参数与渲染侧脉动 |
| Windows + VS2022 实机编译 / 运行 | **CI 抓到过 1 个编译错误（v0.3.1 已修）**；**初始化跑不起来**：用户机器上资产上传的 `Close()` 返回 `E_INVALIDARG`，v0.3.2 已定位并修（3.8 节），**待用户用 `--debug-layer` 复跑确认** | 本机是 Linux，没有 GPU 跑过 D3D12 |
| 运行期诊断 | **保留并加强**：`lantern.log` + 退出码 + 失败弹窗 + `lantern.dmp` + `--debug-layer` 调试层消息 | 窗口闪退时按第 4 节排查 |

**实机验证边界（如实写）**：
- 本机是 Linux，**没有任何一块 GPU 跑过新管线**；PBR 着色、IBL 卷积、阴影 bias、
  Bloom 阈值、FXAA 边缘判断都只做过"能不能编译成合法 HLSL/PSO/屏障"的静态推演。
- 静态检查证明了：根签名参数类型与寄存器 100% 对齐规格、常量布局 C++/HLSL 双向一致、
  描述符索引不越界、pass 顺序与规格一致；**证明不了**画面正确、帧率达标、显存占用如估算。
- 1080p 60 fps 是**设计目标**（预算见 3.5 节），不是实测结论；显存 115.8 MB 是
  CPU 侧口径的估算值（贴图 + 网格 + 离屏目标 + 后台缓冲），不是 `GetVideoMemoryInfo` 读数。

---

## 1. 玩法闭环

灰盒场景 `greybox_01`（灯下空地，30×30 米）：

1. 玩家在场景南侧 `(0, 0, -9)` 出生，第三人称**轨道相机**绕提灯者运转：
   枢轴点取人物脚底上方 1.1 米、臂长 3.5 米（滚轮 0.8–5 米），每帧用 `LookAtLH`
   把真实枢轴放在画面正中心（NDC 0,0），进场景第一帧就能看到人；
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
| `Q / E` | 飞行时下降 / 上升（拍照模式同样是下降 / 上升） |
| `J` | 探索：跳跃（有初速与重力，落地才能再跳） |
| `G` | 探索：飞行开关（开启后不受重力，`Q`/`E` 升降，上限 12 m） |
| 按住鼠标右键 | 环绕视角（轨道相机与拍照模式通用） |
| `F` | 在定点光圈内进入拍照模式 |
| `空格` | 快门 |
| `R` | 从结果页重拍 |
| `Esc` | 取消拍照 / 从结果页返回探索 |
| `P` | 暂停 / 继续 |
| 滚轮 | 探索缩放臂长（0.8–5 m）/ 拍照调整 FOV（每格 2°，20°–100°，进拍照默认 45°） |
| `F1` | 打开 / 关闭设置面板（按键重绑定、灵敏度、Y 轴反转） |
| `F3` | 居中调试：HUD 输出枢轴点的 NDC 坐标（x/y 应接近 0） |
| `F5 / F6` | 在已注册场景之间循环切换（灰盒 ↔ 香波地群岛） |

### 1.1 香波地群岛场景（v0.4.0）

独立场景 id：`sabaody_01`。海上世界：四周 4 km 海面、中央半径 30 m 的圆岛地板，
明亮热带晴空 HDRI + 太阳直射、程序化海浪反射/波光/岸边泡沫、22 个漂浮泡泡，
地面使用程序化烘焙的珊瑚沙 + 红树林根系 PBR 材质。**这一版没有任何建筑**，
岛上只有一块地板，可活动范围限制在岛心 28 m 内。

```bat
:: 方式一：先双击 启动游戏.bat 完成构建，再到 build\Release 下带参数启动
LanternPhotographer.exe --scene sabaody_01

:: 方式二：直接双击启动默认灰盒场景，进入后按 F5 / F6 循环切换
```

不传 `--scene` 时仍默认 `greybox_01`，原有灰盒场景的玩法与判定完全不受影响。


---

## 2. 目录结构

```text
lantern-photographer/
├─ CMakeLists.txt              # Windows D3D12 目标 + 跨平台逻辑测试目标 + 烘焙工具目标（可选）
├─ 启动游戏.bat                # 双击：检测 VS2022/CMake → 每次增量构建 → 启动 exe
├─ README.md
├─ assets/                     # 离线烘焙产物（随包分发，运行时从 exe 同级读取）
│  ├─ models/<道具>/            # .lmesh（顶点/索引）+ .lmat（材质）+ textures/*.dds
│  ├─ materials/materials.lmat # 地台/方柱/石块 + 香波地岛屿地面 4 套 PBR 材质
│  └─ env/                     # IBL HDRI（moonless 夜空 / sabaody 热带晴空；缺失时退程序化夜空）
├─ docs/
│  ├─ ARCHITECTURE.md          # 技术选型、架构决策、风险与上线方案
│  ├─ INTERFACES.md            # 给场景作者/全栈工程师的接口约定
│  ├─ TEST_OUTPUT.txt          # Linux 实际测试输出
│  └─ STATIC_CHECK.txt         # D3D12 静态检查实际输出
├─ src/
│  ├─ core/                    # 纯逻辑，无任何平台头文件
│  │  ├─ LanternMath.h         # 行主序 + 行向量数学库（Vec3/Mat4/AABB/CameraState）
│  │  ├─ GameConfig.h          # 所有手感/判定参数集中表
│  │  ├─ AppSettings.h/.cpp    # 键位/灵敏度 ini 序列化（v0.2.0）
│  │  ├─ SceneTypes.h          # 场景/地标/道具实例数据结构（v0.3.0 扩展）
│  │  ├─ SceneLibrary.cpp      # 内置场景注册表（greybox_01 + sabaody_01）
│  │  ├─ MeshBuilder.h/.cpp    # 球体/倒锥/环/飘带 + 灰盒方块
│  │  ├─ PhotoTypes.h          # 状态、输入、判定、HUD 快照类型
│  │  ├─ StateMachine.h/.cpp   # Explore/Aim/Shot/Result/Pause 转移表
│  │  ├─ PhotoJudge.h/.cpp     # 八步早退判定 + 评分
│  │  ├─ CharacterController.h/.cpp  # 胶囊 vs AABB 碰撞
│  │  ├─ CameraRig.h/.cpp      # 第三人称弹簧臂
│  │  └─ GameSession.h/.cpp    # 玩法总装（渲染无关的门面）
│  ├─ render/
│  │  ├─ d3d12/                # v0.3.0 渲染层
│  │  │  ├─ D3D12Common.h      # 常量布局/描述符堆规划/材质标志位（规格常量唯一真源）
│  │  │  ├─ LanternRenderMath.h# 正交投影 + 阴影偏置矩阵
│  │  │  ├─ GfxDevice.h/.cpp   # 设备/交换链/HDR/LDR/Bloom/阴影图/CB 环/Fence/resize
│  │  │  ├─ Pipeline.h/.cpp    # RS_Scene / RS_Post / RS_Ibl + 11 图形 PSO + 5 计算 PSO
│  │  │  ├─ GpuMesh.h/.cpp     # PbrVertex(68B) + DEFAULT 堆 + 一次性 staging 上传
│  │  │  ├─ TextureLoader.h/.cpp # DDS(DX10 头) + Radiance HDR 解码
│  │  │  ├─ Material.h/.cpp    # 每材质 4 连描述符块
│  │  │  ├─ SceneAssets.h/.cpp # .lmesh/.lmat 读取 + 材质库
│  │  │  ├─ Ibl.h/.cpp         # 等距柱状→cube、GGX 预过滤、irradiance
│  │  │  ├─ ShadowMap.h/.cpp   # 2048² 正交阴影 + 状态切换
│  │  │  ├─ PostProcess.h/.cpp # Bloom 下/上采样、ACES、FXAA
│  │  │  ├─ Renderer.h/.cpp    # pass 编排 + 绘制列表 + 场景资产接线
│  │  │  ├─ ImGuiLayer.h/.cpp  # HUD、取景辅助、设置面板、渲染调试面板
│  │  │  ├─ Log.h/.cpp         # lantern.log 诊断日志 + 错误弹窗
│  │  │  └─ CrashDump.h/.cpp   # minidump + dbghelp 调用栈符号化
│  │  └─ shaders/
│  │     ├─ Common.hlsli       # 帧/物体常量 + PBR/GGX/摆动工具函数
│  │     ├─ Pbr.hlsl           # 天空 + 不透明 + 透明 + 3×3 PCF 阴影
│  │     ├─ Shadow.hlsl        # 深度 pass（无 PS）
│  │     ├─ Post.hlsl          # Bloom / ACES / FXAA
│  │     └─ Ibl.hlsl           # 5 个 compute kernel
│  └─ app/                     # Win32 入口、消息循环、输入、命令行开关
├─ tests/                      # 纯逻辑测试（Linux 可直接跑）
├─ .github/workflows/windows-build.yml  # Linux 静态检查/测试/资产 + Windows 编译闸门
├─ tools/
│  ├─ run_tests.sh             # 一键构建 + 运行测试
│  ├─ static_check.sh          # 模拟 SDK 语法检查 + 常量对齐 + 规则检查 + bat 结构检查
│  ├─ verify_assets.py         # 资产自洽校验（.lmesh/.lmat/.dds + 预算）
│  ├─ bake_assets.sh           # 离线烘焙驱动（glTF/贴图 → .lmesh/.lmat/.dds）
│  ├─ asset_bake/              # 烘焙工具源码（cgltf/stb_image 只在这里，exe 不依赖）
│  ├─ msg/                     # 启动脚本的中文提示（UTF-8 文本，由 type 输出）
│  └─ sdk_mock/                # 仅用于语法检查的假 SDK 头
├─ third_party/imgui/          # Dear ImGui 1.91.9b（含 DX12/Win32 后端）
└─ build/                      # 构建产物（打包时排除）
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
  因此**必须在 exe 所在目录运行**，或自行保证 `shaders/`（`Common.hlsli` / `Pbr.hlsl` /
  `Shadow.hlsl` / `Post.hlsl` / `Ibl.hlsl`）可被找到。`Pbr.hlsl`、`Post.hlsl`、`Ibl.hlsl`
  都 `#include "Common.hlsli"`，**五个文件缺一不可**。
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
2. **首次运行**（没有 `build\CMakeCache.txt`）会先配置
   `cmake -S . -B build -G "Visual Studio 17 2022" -A x64`；
3. **每次启动都先做一次增量构建**：`cmake --build build --config Release --parallel`。
   源码没有改动时 CMake 只比对时间戳，几秒内返回；拉取代码后**不需要再手动删除
   `build` 目录**，也不会再出现"改了代码却启动了旧 exe"的情况；
   构建失败时窗口会停住并显示明确错误，**不会**回退去启动旧的 exe；
4. 缺少工具链或 CMake、配置失败或编译失败时，窗口会**停住**并显示中文错误提示，
   按任意键才关闭，方便截图反馈；
5. 只有在 `build` 缓存本身坏了（例如换过 CMake 生成器、挪过工程目录）时才需要
   删除根目录的 `build` 文件夹再双击。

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

离线资产校验（不启动 D3D12，只校验烘焙产物是否自洽）：

```bash
python3 tools/verify_assets.py
# 输出：每个模型的 part/三角形/字节、贴图总字节、显存估算、draw call 估算
# 退出码 0 全过；1 有硬错误；2 仅有警告
```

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
- 构建后还会确认 `build\Release\LanternPhotographer.exe`、`shaders\` 下 5 个着色器
  （`Common.hlsli` / `Pbr.hlsl` / `Shadow.hlsl` / `Post.hlsl` / `Ibl.hlsl`）与
  `assets\materials\materials.lmat` 都存在（防止 POST_BUILD 复制失效）；
- `configure.log`、`build.log`、`test_output.txt` 以 artifact
  `windows-build-logs` 上传（`if: always()`），失败时先看这个 artifact；
- 另有 `ubuntu-latest` 上的 `static-and-tests` 作业：静态检查 → CMake 逻辑测试 →
  `tools/verify_assets.py` 资产校验，三者任一失败都会让 CI 变红；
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
| 台阶竖直平滑 | 脚底以 `stepSmoothSpeed = 2.5 m/s` 靠拢目标地面高度（0.25 m 台阶约 6 帧），不再单帧吸附；落差超过 `stepHeight` 才转为重力下落 | `CharacterController::Move(dt)` |
| 震屏 | **只有落地冲击**才滚转：`landImpact_` 由落速 / `shakeLandSpeed` 归一化后 `exp(-shakeDecay·dt)` 衰减，幅度上限 `shakeRollDeg = 0.35°`、频率 11 Hz；站立/行走/跳跃/飞行恒为 0，`shakeEnabled` 可整组关掉；滚转绕视线，不影响枢轴居中 | `GameSession::ShakeRollDeg` |
| 轨道枢轴 | 人物脚底 + 1.1 m，**每帧取真实位置、不做平滑**，`LookAtLH` 直接看向它；跳跃/飞行时脚底升高，枢轴与相机同步抬起 | `ThirdPersonRig::PivotPoint` |
| 跳跃 / 飞行 | 跳跃初速 4.2 m/s、重力 −14 m/s²（约 0.6 m 高、0.6 s 滞空）；飞行升降 2.6 m/s、上限 12 m、`flyEnabled` 可关 | `GameSession::UpdateExplore` |
| 臂长 | 默认 3.5 m，滚轮 0.8–5 m；遮挡不再收臂（改为淡出遮挡物），只有相机真落在实体内部才兜底收短（0.8 m 下限、限速 10 m/s） | `ThirdPersonRig` |
| 遮挡过滤 | 枢轴落在盒内（角色自身 / 包住人的道具）不参与判定 | `ThirdPersonRig::CameraInsideSolid` |
| 遮挡淡出 | 机位不动：用"枢轴→机位"的加粗线段（半径 0.22 m）挑出挡在中间的道具，把它淡出到 0.25（k=9、限速 4/s），离开后平滑恢复；渲染用 screen-door（Bayer 4×4 + discard），不进透明队列 | `ThirdPersonRig::UpdateFade` + `Pbr.hlsl` |
| 相机跟随 | 一阶跟随解析解，拖尾 = 角色速度/`springLag`（步行 0.32 m），与帧率无关 | `ThirdPersonRig::Follow` |
| 遮挡 | 注视点→机位线段 vs AABB，命中即收短（带 0.25 m 间隙），收短快、恢复慢，解除后先保持 0.15 s | `AllowedArmLength` / `armReleaseDelay` |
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

### 3.5 v0.3.0 渲染管线（P0）

严格按 `render-spec/02-render-spec.md` 实现，常量与描述符索引唯一真源是
[src/render/d3d12/D3D12Common.h](src/render/d3d12/D3D12Common.h)：

| 项 | 值 / 行为 |
|---|---|
| 帧常量 b0 | **CBV**，`FrameConstants` = 304 B（76 float）：viewProj / shadowViewProj / 相机基与 `tanHalfFov` / 光方向强度 / 光照色与阴影强度 / 天空色与雾密度 / IBL 与环境 / 屏幕参数 / 阴影参数 / 雾参数 |
| 物体常量 b1 | 根常量 24 DWORD = 96 B（world / baseColor+alpha / metallic+roughness+emissive+flags） |
| 后处理 b2 | 独立根签名 `RS_Post` 的根常量 b0 = 12 DWORD = 48 B（规格把"后处理 b2"落成独立根签名，避免和场景签名混用） |
| 根签名 | `RS_Scene`：CBV b0 + 根常量 b1 + 材质表 t0..t3 + 全局表 t4..t7 + 静态采样器 s0 各向异性 Wrap / s1 线性 Clamp / s2 比较 Clamp；`RS_Post`：根常量 + t0..t3 + 线性 Clamp；`RS_Ibl`：根常量 + UAV u0 + SRV t0 |
| 描述符堆 | SRV 512（0..15 ImGui 字体、16..19 默认材质、20..271 材质块每块 4 连、272..279 全局、280..287 目标、296..310 IBL UAV、320..343 后处理输入块）；RTV 16；DSV 2 |
| 顶点格式 | `PbrVertex` 68 B：position / normal / tangent(+手性) / uv / color / sway |
| 材质 | metallic-roughness：baseColor(sRGB) + normal + ORM(R=AO,G=rough,B=metal) + emissive；双面/透明由 PSO + flags 决定；压缩格式见 3.6 的差异清单（当前 BC1/BC4，非规格的 BC7） |
| IBL | HDRI（`assets/env/*.hdr`）→ 等距柱状 → envCube 128² → GGX 预过滤 7 级 + irradiance 32²，全部 compute 在 Init 期一次提交；无 HDRI 时用程序化夜空 kernel（规格 7.5） |
| 阴影 | 2048² D32，正交 36×36 m，深度偏置 + 斜率偏置，3×3 PCF（`SampleCmpLevelZero`） |
| 后处理 | HDR(R16G16B16A16_FLOAT) → Bloom 13-tap 下采样 5 级 → 9-tap 帐篷上采样（加法混合）→ ACES(Hill 拟合) → gamma 2.2 + 抖动 → LDR → FXAA 3.11 → 后台缓冲 → ImGui |
| pass 顺序 | Shadow → Sky → Opaque → Transparent → BloomDown×5 → BloomUp×4 → Tonemap → FXAA → ImGui |
| 调试开关 | `--no-ibl / --no-shadow / --no-bloom / --no-fxaa`，设置面板（F1）里也能实时勾选，HUD 显示 draw call / 三角形 / 材质 / 显存估算；v0.3.2 追加 `--debug-layer`（调试层 + InfoQueue 逐条日志）与 `--no-assets`（完全跳过 assets/ 跑灰盒） |

相机、移动、判定、状态机、`--no-imgui`、崩溃转储全部保持 v0.2.0 行为不变
（回归测试 62 用例 964 断言全过）。

### 3.6 P1 资产烘焙与「与规格的差异」清单

烘焙流程（本机已实际跑通，产物随包）：

```bash
# 1. 编译工具（cgltf + stb_image 只进工具，游戏 exe 不新增任何依赖）
g++ -std=c++17 -O2 -o tools/asset_bake/build/asset_bake tools/asset_bake/main.cpp
# 或：cmake -S . -B build -DLANTERN_BUILD_BAKE_TOOL=ON && cmake --build build

# 2. 烘焙 6 个道具 + 3 套材质 + HDRI → assets/
tools/bake_assets.sh /home/trae/assets/d3d12-photo-game

# 3. 校验（格式自洽 + 预算）
python3 tools/verify_assets.py
```

烘焙做了什么：glTF 解析（cgltf）→ 节点世界矩阵烘进顶点 → **Z 取反 + 三角形环绕反转**
（glTF 右手系 → D3D 左手系）→ 缺切线时用 Lengyel 方法生成 → 合并成单个顶点/索引缓冲 →
贴图解码（stb_image）→ 2×2 box filter 生成完整 mip 链 → BC 编码 → 写 DX10 头 DDS；
同时输出 `.lmesh`（48 B 头 + 104 B/part 描述 + PbrVertex×N + uint32×M）与
`.lmat`（键值对纯文本，可手改）。

**与规格不一致的地方（都是主动取舍，不是遗漏）**：

| 规格要求 | 实际做法 | 原因 |
|---|---|---|
| baseColor/ORM 用 **BC7** | 用 **BC1**（有 texconv 时可直接换回 BC7，游戏端零改动） | 构建机是 Linux，没有 `texconv.exe`；工具内置了 BC1/BC4 基线编码器保证"离线压缩 + mip 链"这条链路真的成立。BC1 的 B 通道只有 5 位，ORM 的 metallic 精度会下降，已在工具输出里明确标注 |
| envCube 生成 7 级 mip（S5） | 只生成 mip0 | 天空背景与预过滤都只采样 mip0，省掉一整类"逐 mip 子资源 UAV/SRV 屏障"，风险与显存都更低；`CSDownsample` kernel 保留备用 |
| `.lmat` 建议 JSON | 键值对纯文本 | 规格允许"纯文本或 JSON"，纯文本不需要引入 JSON 解析器，手改更省事 |
| 材质自发光是 `float3` | 运行时只有标量强度（`material.z`）+ 贴图 | `ObjectConstants` 只有 4 个 DWORD 的材质位；无贴图时按 albedo 着色，灯火/灯笼的暖色靠 albedo + 强度表达 |
| 接 4-6 个道具 | 接了 **6 个**：large_iron_gate / street_lamp_01 / tree_stump_01 ×2 / dead_quiver_trunk / stone_fire_pit / wooden_lantern_01 | 7 个实例、21 draw call（含地标合并、光圈、角色 4 件） |
| 材质 2-3 套 | 3 套：PavingStones070 / Wood051 / Rock030 | 地台、方柱、台阶各一套 |

### 3.7 v0.3.1 修的真实编译错误：`barrier.Uav` → `barrier.UAV`

**现象**：CI 的 Windows 编译阶段（`windows-2022` + VS2022）在
`src/render/d3d12/D3D12Common.h(128)` 报成员不存在。

**根因**：`D3D12_RESOURCE_BARRIER` 是一个带匿名联合体的结构体，
真实 Windows SDK 的三个联合体成员是
`Transition` / `Aliasing` / **`UAV`** —— 只有 UAV 是全大写，因为它是缩写。
v0.3.0 按"驼峰"习惯写成了 `barrier.Uav.pResource`。

**为什么 Linux 静态检查没拦住**：检查用的 `tools/sdk_mock/d3d12.h` 是手写的最小声明，
当时也写成了 `D3D12_RESOURCE_UAV_BARRIER Uav;`。**模拟头和源码同时错成一样**，
`g++ -fsyntax-only` 自然全绿。这类"mock 与被测代码共享同一个错误"的盲区，
是 v0.3.0 静态检查唯一的系统性漏洞。

**修复（3 处）**：

1. `src/render/d3d12/D3D12Common.h`：`barrier.Uav.pResource` → `barrier.UAV.pResource`；
2. `tools/sdk_mock/d3d12.h`：联合体成员改成 `UAV`，同时补上真实 SDK 里缺的两个成员
   `Aliasing`（`D3D12_RESOURCE_ALIASING_BARRIER`，含 `pResourceBefore/After`），
   以及 RTV/DSV/UAV 描述符里真实存在的 `Texture2D` 联合体分支，
   避免下次写 `desc.Texture2D` 时又踩"mock 没有"的坑；
3. `tools/static_check.sh` 新增规则（见 5.1），**双向**卡住这类问题：
   - 源码与 mock 里出现 `.Uav` / `.DsV` / `.Rtv` / `.Cbv` / `.Srv` 等错误大小写 → 失败；
   - mock 的 `D3D12_RESOURCE_BARRIER` 必须逐字包含
     `D3D12_RESOURCE_TRANSITION_BARRIER Transition;` /
     `D3D12_RESOURCE_ALIASING_BARRIER Aliasing;` /
     `D3D12_RESOURCE_UAV_BARRIER UAV;` → 少一个就失败；
   - `D3D12Common.h` 里必须出现 `barrier.UAV.pResource` → 否则失败。

**同时做了一次全局核对**：把 `src/render/d3d12/*` 里所有
`.大写开头` 的成员访问（去重后约 200 个）逐个对照真实 SDK 头文件核对过
——`Transition` / `StateBefore` / `StateAfter` / `Subresource`、`Aliasing`、
`SampleDesc` / `DepthOrArraySize` / `MipLevels` / `Layout`、
`RTVFormats` / `DSVFormat`、`BlendState` / `RasterizerState` / `DepthStencilState` 及其子字段、
静态采样器的 `AddressU/V/W` / `ComparisonFunc` / `BorderColor` / `MaxAnisotropy`、
根参数的 `ParameterType` / `DescriptorTable` / `Constants` / `ShaderVisibility`、
描述符范围的 `RangeType` / `BaseShaderRegister` / `OffsetInDescriptorsFromTableStart`、
`D3D12_TEXTURE_COPY_LOCATION` 的 `PlacedFootprint` / `SubresourceIndex`、
`FOOTPRINT` 的 `RowPitch`、`VIEW_DESC` 的 `Shader4ComponentMapping` / `ViewDimension`
等，**其余全部一致，只有 `.Uav` 这一处错**。
注意 `UavBarrier()` / `kSrvUav*` / `WriteUavTexture2DArray()` 是项目自己的标识符
（驼峰风格），不属于 SDK 成员，不受该规则约束。

**顺带证明 mock 也是错的**：把 `.UAV` 改回 `.Uav` 后，12 个渲染文件立刻语法失败
（mock 里只有 `UAV` 了）；把 mock 改回 `Uav` 而源码保持 `.UAV`，同样 12 个失败。
两个方向都验证过，见 5.1 节的自检记录。

### 3.8 v0.3.2 定位初始化 `Close() → E_INVALIDARG`

**现象**（用户机器上的 `lantern.log`）：设备、交换链、描述符堆、离屏目标、阴影图、
常量环、ImGui 全部成功；打出「场景资产：资源根目录 …」之后，
第一次 `CommandList::Close(Immediate)` 返回 `E_INVALIDARG (0x80070057)`，
且**没有任何单个资产的加载日志** —— 说明非法命令是在资产上传路径里录进去的。

**确定的违规（可以从资产字节 + 代码直接算出来，不依赖猜测）**：

`D3D12_PLACED_SUBRESOURCE_FOOTPRINT` 有两条硬性对齐要求：

| 字段 | 要求 | v0.3.1 的写法 |
|---|---|---|
| `Footprint.RowPitch` | 256 字节对齐（`D3D12_TEXTURE_DATA_PITCH_ALIGNMENT`） | ✅ 做了 |
| `Offset` | **512 字节对齐**（`D3D12_TEXTURE_DATA_PLACEMENT_ALIGNMENT`） | ❌ **没做** |

v0.3.1 的 `TextureLoader::UploadDds` 把 `mipOffset` 按 `rowPitch * rows` 逐级累加。
1024×1024 的 BC1 完整 mip 链有 11 级，**mip 9（8×8）的行宽只有 8 字节，
对齐后 RowPitch = 256，于是 mip 9 的 Offset 落在 704256 = 256×2751（奇数倍）上，
不是 512 的整数倍**。实测我们全部 33 张 BC 压缩贴图里，除两张 RGBA8 外，
**每一张都有且仅有这样一个"misaligned"的 mip**。这正是 `Close()` 拒绝整条命令列表、
而前面 8 个 mip 的拷贝看起来都正常的形态。

**修复**：

1. 把摆放算法抽成不依赖 D3D12 的纯算术 [TextureLayout.h](file:///workspace/lantern-photographer/src/render/TextureLayout.h)，
   每个 mip 的起点都 `AlignUp64(cursor, 512)`，`RowPitch` 仍按 256；
   memcpy 与 `CopyTextureRegion` **共用同一份布局**，不会一边写 256 一边报 512；
2. 新增 `tests/test_texture_layout.cpp`（5 个用例）：断言所有 mip 的 offset 512 对齐，
   并且**显式复现"朴素 256 累加会算出 512 不对齐"**，把这个坑钉在 CI 里；
3. 1×1 默认贴图的 staging 从 `BufferDesc(4)` 改成 512 字节
   （footprint 声明了 `RowPitch = 256`，缓冲至少要装得下一整行）。

**不是这个原因也会被日志抓到**：v0.3.2 在录制前逐项校验
（DDS 数据长度 vs 头部计算值、RowPitch 对齐、footprint 格式与资源格式一致、
`TEXTURE_COPY_LOCATION` 类型、缓冲是否够大），不合法就**跳过该资产并写明原因**，
不再等 `Close()` 报一个没有行号的 E_INVALIDARG。

**同一个排查里另外发现并修掉的 3 处屏障问题**（都会在第二帧或首帧触发非法状态）：

| 位置 | 问题 | 修法 |
|---|---|---|
| `ShadowMap::BeginPass` | 第一帧对阴影图做 `DEPTH_WRITE → DEPTH_WRITE` 同态转换（非法） | 状态相同就跳过该 barrier |
| `PostProcess::Draw` 结尾 | HDR / Bloom×5 / LDR 读完停在 `PIXEL_SHADER_RESOURCE`，下一帧又被当 RTV 绑定 | 帧末统一转回 `RENDER_TARGET` |
| `Ibl::Init` 结尾 | envCube/prefilter/irradiance 烘焙后停在 `NON_PIXEL_SHADER_RESOURCE`，却被像素着色器采样 | 追加 3 个 barrier 转到 `PIXEL_SHADER_RESOURCE` |

**核查过但没问题的**：
- 没有任何 `CreateConstantBufferView`，CBV 只走 `SetGraphicsRootConstantBufferView(0, …)`，
  **不存在"CBV 塞进 SRV 表"**；
- 所有 SRV/UAV 描述符都用 `Desc{}` 零初始化后再填字段（`WriteSrvTexture2D/Cube/2DArray`、
  `WriteUavTexture2DArray`），没有未初始化的 `D3D12_VIEW_DESC`；
- 每张贴图先 `COPY_DEST` → 拷完 → 一次性转 `PIXEL_SHADER_RESOURCE`，
  没有"先转 SRV 再拷贝"，也没有对同一子资源重复转换。

**新开关（排查用，默认关）**：

| 开关 | 作用 |
|---|---|
| `--debug-layer` | 设备创建前 `EnableDebugLayer()`，取 `ID3D12InfoQueue`，把每条 DEBUG/WARNING/ERROR 带 `id=` 写进 `lantern.log`；在 `Immediate` 的 **Close 之前**先排空消息，所以即使 Close 抛异常，造成它的命令也已经落盘 |
| `--no-assets` | 完全不读 `assets/`（材质库、道具、HDRI 都不读），用程序化灰盒跑完整帧，确认渲染管线其余部分正常 |

**如实说明**：以上是"从规格与资产字节推导出的确定违规"，**没有在实机上验证修复**。
用户下一步用 `--debug-layer` 重跑，日志里如果出现
`ID 为 1042/1043 之类的 "Invalid copy footprint"` 或仍是同一条命令，
就能直接确认；`--no-assets` 跑通则说明管线其余部分与资产无关。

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

### 4.5 v0.3.3：footprint 交给 D3D12 自己算，并逐字段校验

v0.3.2 的日志已经证明**对齐不是根因**（11 级 mip 的 offset 全部 512 对齐），
同时也暴露出一个盲区：我们只在日志里打印了 `1024x1024` 这样的 texel 尺寸，
**没有打印真正塞进 `CopyTextureRegion` 的 `Footprint.Width/Height/Depth/Format`**。

v0.3.3 的做法是"不再自己算，也不再自己声明"：

| 项 | v0.3.2 | v0.3.3 |
|---|---|---|
| footprint 来源 | `TextureLayout.h` 手算 | **`ID3D12Device::GetCopyableFootprints`**（唯一权威），手算只做交叉校验 |
| 不一致时 | 无感知 | 逐 mip 比对 offset/RowPitch/rows/rowBytes/宽高，不一致**记 WARNING 并打印两套数值**，一律以 D3D12 为准 |
| staging 大小 | 手算累加 | 直接用 API 返回的 `totalBytes`（再按 512 向上取整） |
| 资源描述 | 不记录 | 创建后打 `GetDesc()`：`Dimension / Format / Width×Height / MipLevels / DepthOrArraySize / SampleDesc / Flags`；若与请求不一致 → 记 ERROR 并跳过该贴图 |
| 提交前校验 | 只查 offset/RowPitch 对齐 | 再加：`footprint.Format == 资源 Format`、`subresource < MipLevels`、`Footprint.Width/Height` 不超过该级 texel 尺寸、`rowBytes ≤ RowPitch`、`Offset + RowPitch*rows ≤ staging`、`depth == 1` |
| 日志 | mip 的 rowBytes/rows/offset | 再加 **每个 mip 的 `texel WxHxD` + `Format` + `RowPitch` + `rows` + `rowBytes` + `offset`**，以及"已提交 N/M 个子资源 + 1 个屏障" |

**代码层能证明的三件事**（用户要求的口径）：

1. **格式一致**：footprint 的 `Format` 直接来自 `GetCopyableFootprints` 对同一份
   `D3D12_RESOURCE_DESC` 的计算结果，提交前再断言 `== 资源描述.Format`，不等就跳过；
2. **尺寸一致**：`Footprint.Width/Height` 由 API 按该 mip 的 texel 尺寸给出，
   并且再校验"不超过该级 texel 尺寸"（BC 的 4×4 块在 API 里已折算好，我们不碰）；
3. **子资源一致**：staging 总字节来自 API 的 `totalBytes`，拷贝的子资源数 = 资源
   的 `MipLevels`（创建后回读校验），并断言 `subresource < MipLevels`。

**仍然不能声称"已修好"**：真实原因还没有被驱动确认。上面三条只是把
"格式/尺寸/子资源/对齐"这四类提交前可判定的错误从代码里彻底排除；
如果 `Close()` 仍失败，说明非法命令不在这三项里，下一次 `--debug-layer` 的日志
会直接给出 D3D12 的 `id=` 与描述。

### 4.6 v0.3.2 排查开关：`--debug-layer` 与 `--no-assets`

```powershell
# 1) 先确认"是不是资产上传路径的问题"：不读 assets，用灰盒跑完整帧
.\build\Release\LanternPhotographer.exe --no-assets

# 2) 再打开调试层，让 D3D12 自己说哪条命令非法
.\build\Release\LanternPhotographer.exe --debug-layer
```

`--debug-layer` 做三件事：

1. 在 `D3D12CreateDevice` **之前** `ID3D12Debug::EnableDebugLayer()`（之后无法再打开）；
2. 设备建好后取 `ID3D12InfoQueue`，把每条消息按严重级别写进 `lantern.log`：
   `[D3D12][<阶段>] ERROR/WARNING/INFO id=<ID>：<描述>`；
3. 在 **`CommandList::Close()` 之前**先排空消息 —— 这样即使 Close 抛
   `E_INVALIDARG`，造成它的非法命令也已经写进日志，不会丢。

日志里新增的资产上传记录（每条贴图）：DDS 头（宽/高/格式/mip/像素段偏移）、
每个 mip 的 `rowBytes / rowPitch / rows / footprint.offset / 格式 / depth`、
`staging` 总字节与文件像素段字节、`COPY_DEST → PIXEL_SHADER_RESOURCE` 屏障；
每条网格：顶点字节/步长/个数、索引字节/个数、`CopyBufferRegion` 两端大小、
`VB/IB` 的 `BufferLocation / SizeInBytes / StrideInBytes(Format)`。

不合法时的行为：**跳过该资产并在日志里写明确原因**（哪一级 mip、哪个字段、
期望多少、实际多少），不再等 Close 报一个没有行号的 `E_INVALIDARG`；
被跳过的贴图会退回默认 1×1 贴图，界面仍然能起来。

## 5. 实测结果

Linux（Debian 13，C++17，clang 20 / zig c++）实际运行：

```text
用例：84 通过 / 0 失败；断言：1396 条，失败 0 条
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
- **v0.3.4 相机跟随**：走路时相机跟住角色、稳态相对偏移不漂（拖尾 = 速度/`springLag` = 0.32 米）；
  同一段匀速运动在 144 / 60 / 30 fps 下机位差 < 0.01 mm；
  鼠标快扫 90° 全程不进入方块；遮挡解除后 0.13 秒内臂长保持不变、之后才拉远；
  探索 FOV 仍是 60°。新增用例见 [tests/test_camera.cpp](tests/test_camera.cpp)。
- **v0.3.6 轨道相机**：枢轴 1.1 m、臂长 3.5 m（0.8–5）、FOV 60°/瞄准 45°、pitch −80°…70°、
  near 0.1 / far 500 全部集中在 `GameConfig`；走路 + 环绕 + 滚轮 90 帧内枢轴
  **NDC 最大误差 0.0000005（1920 宽下 0.0005 像素）**；144/60/30 fps 机位差 0.000 mm；
  遮挡收短到 0.71 m、解除后 0.13 秒只伸到 1.83 m（k=4）、1.4 秒到 3.49 m；
  自由视角模式已在 v0.3.7 删除（与轨道相机功能重复）。
  另修掉一个渲染底层缺陷：`LookToLH` 曾把 r/u/f 基向量写成"行"，
  而着色器按 `row_major + mul(pos, M)` 消费，导致 yaw≠0 时画面镜像、深度反号。
- **v0.3.10 遮挡淡出**：矮柱挡在身后时机位**完全不动**（臂长 3.50 m、俯仰 −8.0°、方位 0.0°，NDC 0），
  柱子平滑淡出到 0.25（约 0.8 s 收敛，单帧变化 ≤ 0.064）；人物走开后一帧 0.31、之后回到 1.00；
  侧后方不在视线上的道具透明度恒为 1.00；相机落进实体内部才兜底收臂。
- **v0.3.8 跳跃与飞行**：跳跃最高 **0.59 m**、滞空 **0.58 s**、落地回到 y=0；空中二段跳被拒绝，
  落地后可再跳；飞行 1 秒上升 **2.60 m**（与配置一致）、封顶 12 m、关闭飞行后落回 y=0；
  `flyEnabled=false` 时 `G` 无效；跳跃全程相机高度 = 枢轴 + 臂长·sin(俯仰)、臂长恒 3.50 m、
  枢轴 NDC 最大 **1e-7**；飞到 y=5.20 m 时相机跟到 y=6.79 m 且枢轴仍居中。
- **v0.3.7 相机加固**：贴身方柱（近面距枢轴 0.15 m）时臂长稳定在 **0.80 m 下限**，
  不再掉到 0.35 m；角色自身碰撞体被忽略（臂长保持 3.50 m）；
  绕 4 根方柱边走边转 360°：**最小臂长 0.95 m、0 帧低于下限、单帧收短 ≤ 0.167 m**（10 m/s 限速），
  枢轴 NDC 最大误差 6e-7。
- **v0.3.11 走路不抖**：匀速行走 120 帧，相机逐帧位移 **0.05333 m（最小 0.05333）**、
  二阶差分 **4.8e-7 m**、滚转 **0.000000°**、枢轴 NDC **6.8e-8**；
  走过 0.25 m 台阶时相机单帧竖直变化 ≤ **0.0417 m**（`stepSmoothSpeed` 限速），NDC 仍 < 1e-5；
  震屏只在落地冲击触发（行走/空中 0°，落地 **0.209°** ≤ 上限 0.35°，`shakeEnabled=false` 恒 0）。
  根因是旧 `ShakeRollDeg()` 按行走速度乘正弦逐帧改滚转角，加上 `Move` 把脚底单帧吸附到台阶顶面。
- **v0.2.0 设置**：12 个动作重绑定、非法键码拒绝、ini 往返一致、
  越界值钳制（灵敏度 0.02 / 臂长 5.0）、坏行忽略。
- **碰撞与模型**：胶囊撞墙停在 `x = 2.0 - 0.35 = 1.650`，擦边可滑过；
  角色模型 4 个零件，飘带摆幅权重 1.0，身体 0.1。
- **v0.3.0 场景渲染数据**：环境贴图路径、曝光/IBL/阴影/雾参数范围合法；
  7 个道具实例都在 14×14 平台内且有 1 个以上自发光；6 个地标的"可见方块"
  交给道具后碰撞盒/遮挡盒仍在，定点机位中心与四邻域不被任何碰撞盒覆盖；
  快照速度比例静止 0.00 / 步行 0.58 / 冲刺 1.00。新增用例见
  [tests/test_scene_data.cpp](tests/test_scene_data.cpp)。

完整输出见 [docs/TEST_OUTPUT.txt](docs/TEST_OUTPUT.txt)。

### 5.1 D3D12 静态检查

```bash
./tools/static_check.sh
```

实际结果（详见 [docs/STATIC_CHECK.txt](docs/STATIC_CHECK.txt)）：

- 13 个渲染文件 + `src/app/main.cpp`（共 14 个目标）在 `-D_WIN32` + 模拟 SDK 头下通过
  `g++ -fsyntax-only`；`TextureLoader/Material/SceneAssets/Ibl/ShadowMap/PostProcess` 都在其中；
- 76 个源码文件通过 UTF-8、include 存在性、花括号平衡、无 TODO 检查；
- 交换链、深度缓冲、描述符堆、根签名、图形/计算 PSO、Fence、resize、
  CBV 根参数、描述符表、比较采样器、`CopyTextureRegion`、cube SRV 关键词齐备；
- 描述符堆与常量布局逐条对齐规格（SRV 512 / 材质 4 连块 / 304 B 帧常量）；
- 5 个着色器文件与入口点齐全，pass 顺序为 阴影 → 主 pass → 后处理；
- HLSL 与 C++ 常量一致（FrameCB = 76 float = 304 B，ObjectCB = 24 DWORD，
  PostCB = 12 DWORD）；
- `cgltf` 只出现在 `tools/asset_bake/`，游戏源码里搜不到；
- 资产齐备：6 个模型 + 材质库 + HDRI；
- **v0.3.1 新增：D3D12 结构体成员大小写规则**——
  源码与 mock 里出现 `.Uav` / `.DsV` / `.Rtv` / `.Cbv` / `.Srv` 等错误大小写即失败；
  mock 的 `D3D12_RESOURCE_BARRIER` 必须逐字含 `Transition` / `Aliasing` / `UAV` 三个成员；
  `D3D12Common.h` 里必须出现 `barrier.UAV.pResource`；
- **v0.3.2 新增：资产上传路径的 12 条防回归规则**——
  `TextureLayout.h` 必须定义 512/256 两个对齐常量且每个 mip 起点重新 512 对齐；
  `TextureLoader.cpp` 必须复用 `TextureLayout.h`、必须调 `ValidateLayout(`、
  不得再出现 `BufferDesc(4)`（1×1 的 footprint 也要一整行 256 字节）；
  `GfxDevice.cpp` 必须有 `DrainDebugMessages(` 与 `GetNumStoredMessages`；
  `main.cpp` 必须有 `--debug-layer` / `--no-assets`，`Win32App.cpp` 必须把
  `skipAssets` 传下去；`ShadowMap.cpp` 必须跳过同态转换；`PostProcess.cpp` 必须把
  HDR/Bloom/LDR 转回 `RENDER_TARGET`；`Ibl.cpp` 必须把 IBL 贴图转成
  `PIXEL_SHADER_RESOURCE`；`tests/test_texture_layout.cpp` 必须存在。

新规则的自检（两个方向都试过，都用临时备份还原）：

| 人为制造的回归 | 静态检查结果 |
|---|---|
| 源码写回 `barrier.Uav.pResource` | **失败**：`D3D12Common.h:130: 成员写法 '.Uav' 与真实 SDK 不符` + `UavBarrier 必须写 barrier.UAV.pResource`，另有 12 个渲染文件语法失败 |
| mock 写回 `D3D12_RESOURCE_UAV_BARRIER Uav;` | **失败**：`sdk_mock/d3d12.h: D3D12_RESOURCE_BARRIER 联合体缺少 'D3D12_RESOURCE_UAV_BARRIER UAV;'`，另有 12 个渲染文件语法失败 |
| 把 `TextureLayout.h` 的 offset 对齐改回 256 累加 | **失败两处**：静态检查报 `TextureLayout.h 的每个 mip 起点必须用 AlignUp64(cursor, 512) 重新对齐`；逻辑测试变成 `59 通过 / 3 失败`（`偏移全部512对齐`、`512BC4与RGBA8也对齐` 等三条断言） |
| 恢复正确写法 | **通过**（本文件 5.1 的正常结果即还原后的输出） |

**该检查不能替代 Windows 实机编译**：`Win32App.cpp`、ImGui 的 DX12/Win32 后端、
真实 SDK 的枚举/宏差异、HLSL 真实编译与 GPU 运行行为都未覆盖。
v0.3.0 的 `.Uav` 事故正是从"mock 与源码一起写错"这个缝隙漏过去的，
v0.3.1 补上了成员大小写这一条，但**仍然不能证明 mock 与真实 SDK 逐字段等价**
（例如结构体尺寸、枚举取值、接口虚函数顺序都可能抄错）。
`Win32App.cpp` 因为用了 `std::ifstream(std::wstring)`（MSVC 支持、libstdc++ 不支持）
无法在 Linux 上做语法检查，这一条始终是"未验证"。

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
- **改渲染**：只读 `SessionSnapshot`，不要反向改玩法状态。
  **常量布局的唯一真源是 `src/render/d3d12/D3D12Common.h`**，
  `src/render/shaders/Common.hlsli` 里的 `FrameCB` / `ObjectCB` 必须与之逐字节对齐
  （当前 `FrameConstants` = 304 B / 76 float，`ObjectConstants` = 96 B / 24 DWORD，
  `PostConstants` = 48 B / 12 DWORD）。改任何一边都要同步另一边，
  并让 `static_assert` / `static_check.sh` 的常量 token 检查继续通过。
- **改 pass 顺序**：`Shadow → Sky → Opaque → Transparent → BloomDown×5 → BloomUp×4 →
  Tonemap(ACES+gamma2.2+dither) → FXAA → 后台缓冲 → ImGui` 是 `Renderer.cpp` 里的固定编排，
  `static_check.sh` 会检查这一串关键顺序，别打乱。
- **改接口/数据结构**：必须同步更新 `tests/` 和 `docs/INTERFACES.md`，并通知全栈工程师。

---

## 9. 已知限制与风险

| 风险 | 现状 | 后续方案 |
|---|---|---|
| **v0.3.2 的修复未在实机确认** | `mip offset 512 未对齐` 是从规格与资产字节推导出的确定违规（33 张 BC 贴图每张都命中一处），但**没有 Windows 实机跑过** | 用户用 `--debug-layer` 重跑；若日志里出现 copy footprint 相关 ERROR 且仍在同一位置，说明还有第二个原因；若 `--no-assets` 能跑通则排除管线其余部分 |
| **模拟 SDK 与真实 SDK 仍可能不一致** | v0.3.1 修了 `.Uav`，v0.3.2 又补了 `ID3D12InfoQueue` / `D3D12_MESSAGE`；结构体尺寸、枚举取值、接口虚函数顺序仍是手抄 | 成员大小写与关键成员名由 `static_check.sh` 逐字断言；其余靠 Windows CI 编译闸门 |
| **新渲染管线未在 Windows 实机验证** | CI 编译阶段抓到过 1 个错误（v0.3.1 已修）；实机初始化在资产上传处失败（v0.3.2 已定位）；**画面从未验证** | 按 4.5 节先 `--no-assets` 再 `--debug-layer`，逐步缩小范围 |
| **画面正确性未知** | 常量偏移、描述符索引、pass 顺序已由静态检查卡住，但阴影 bias、IBL 亮度、Bloom 阈值、FXAA 边缘都没有肉眼校过 | 先跑 `--no-ibl --no-shadow --no-bloom --no-fxaa` 逐个打开，用 ImGui 渲染面板对照 3.5 节的 pass 清单定位 |
| **60 fps / 显存 300 MB 是设计目标而非实测** | 115.8 MB 是 CPU 侧估算（贴图+网格+离屏目标+后台缓冲），不含驱动额外开销 | 接 `IDXGIAdapter3::QueryVideoMemoryInfo` 取真实读数；上真机后用 PIX / GPUView 看各 pass 耗时 |
| 启动游戏.bat 未实机验证 | 中文已移出 bat，bat 为纯 ASCII；结构检查通过，但 Linux 无法执行 cmd | Windows 同学双击确认错误提示与构建流程 |
| **`Win32App.cpp` 无法静态检查** | 它用了 MSVC 专有的 `std::ifstream(std::wstring)` 重载，Linux 的 libstdc++ 没有，`g++ -fsyntax-only` 必然失败 | 只靠 Windows CI 的编译闸门兜底；这文件是唯一没被静态检查覆盖的源文件 |
| **贴图压缩降级 BC7 → BC1/BC4** | 烘焙机在 Linux 上没有 `texconv.exe`，用工具内置的 BC1（颜色/法线 XY）与 BC4（ORM 单通道）编码器 | Windows 侧装了 DirectXTex 后，把 `asset_bake` 的 `dds-color`/`dds-normal`/`dds-orm` 换成 `texconv -f BC7_UNORM(_SRGB)` 即可，游戏端读 DDS 的代码不用改 |
| **envCube 只生成 mip0** | 规格里的 S5（cube mip 链）被跳过，`Ibl.cpp` 保留 `CSDownsample` kernel 但没派发 | 补一条逐子资源屏障 + 5 次 downsample dispatch；风险点是 D3D12 对 cube 单 mip 子资源的屏障写法 |
| **材质自发光只有标量强度** | `.lmat` 里是 `emissive=<float>`，不是 RGB | 需要彩色自发光时把 `MaterialDesc::emissive` 改成 `Vec3`，`ObjectConstants.material.z` 已占位 |
| 弹簧臂不避障 | 相机会穿过方柱 | 在 `CameraRig` 里对地形做球体射线裁剪（接口已隔离，改动小） |
| ImGui 中文字体依赖系统字体 | 依次尝试 msyh/simhei/simsun | 可把字体文件放进 `assets/` 随包分发 |
| 判定用 AABB 近似角色 | 角色是球+锥+环，AABB 略保守 | 可按部件做多包围盒，但接口不变 |
| 未做 DPI 缩放 | 1600×900 逻辑像素 | 接 `WM_DPICHANGED` 与 ImGui DPI 缩放 |
| 资产只接了 6 个道具 / 3 套材质 | 只覆盖灰盒场景 1，其余 3 组 glTF 与 3 套材质未烘焙 | 直接扩 `tools/bake_assets.sh` 的清单，`.lmesh/.lmat` 与读取代码无需改动 |

---

## 10. 交付说明

- 源码目录：`lantern-photographer/`
- 压缩包：`lantern-photographer-v0.3.3.zip`（含 `启动游戏.bat`、`shaders/`、烘焙好的 `assets/`，
  不包含 `build/` 产物）
- v0.3.2 相对 v0.3.1 的改动：
  - **新增** `src/render/TextureLayout.h`（纯算术，mip 上传布局：offset 512 / rowPitch 256）
    与 `tests/test_texture_layout.cpp`（5 个用例）；
  - `src/render/d3d12/TextureLoader.cpp`（改用共享布局、逐 mip 日志、录制前校验、
    1×1 默认贴图 staging 从 4 字节改成 512 字节）；
  - `src/render/d3d12/GfxDevice.h/.cpp`（`--debug-layer`、InfoQueue 排空、Immediate 在 Close 前落日志）；
  - `src/render/d3d12/GpuMesh.cpp`（顶点/索引字节、步长、VB/IB 绑定日志与尺寸校验）；
  - `src/render/d3d12/SceneAssets.cpp`（逐模型/逐材质库日志与尺寸不匹配时的明确错误）；
  - `src/render/d3d12/Renderer.h/.cpp`（`--no-assets`）、`src/app/main.cpp`、`src/app/Win32App.h/.cpp`（接线）；
  - `src/render/d3d12/ShadowMap.cpp`、`PostProcess.cpp`、`Ibl.cpp`（3 处屏障修正）；
  - `tools/sdk_mock/d3d12.h`（`ID3D12InfoQueue` / `D3D12_MESSAGE`）、
    `tools/static_check.sh`（资产上传路径的 12 条防回归规则）、`CMakeLists.txt`（0.3.2 + 新测试目标）。
  - **玩法逻辑、判定、场景数据、着色器、烘焙资产一个字节没动。**
- 按任务要求**没有尝试推送任何仓库**（团队仓库地址不可用）。
- 构建、测试、静态检查、资产校验的全部命令与真实输出都在本 README 与 `docs/` 中。
