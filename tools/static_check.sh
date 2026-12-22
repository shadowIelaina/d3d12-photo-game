#!/usr/bin/env bash
# =============================================================================
# static_check.sh —— D3D12 代码静态检查（Linux 环境，无真实 D3D12 SDK）
# 检查内容：
#   1. 用 tools/sdk_mock 里的最小 SDK 声明做 g++ -fsyntax-only 语法/类型检查；
#   2. 文本规则：头文件存在、花括号平衡、UTF-8 合法、无 TODO；
#   3. 需求关键词覆盖：交换链/深度/描述符堆/根签名/PSO/Fence/resize；
#   4. 八步判定顺序、HLSL 与 C++ 常量数量一致；
#   5. 启动游戏.bat 的结构检查（编码、行尾、提示行形式）。
# 注意：这只证明"能通过语法检查"，不代表能在 Windows 上编译或运行。
# =============================================================================
set -u

ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
cd "$ROOT" || exit 1

FAIL=0
CXX="${CXX:-g++}"
MOCK_DIR="tools/sdk_mock"
RENDER_DIR="src/render/d3d12"

echo "=================================================================="
echo " D3D12 静态检查（模拟 SDK + 文本规则）"
echo " 编译器：$($CXX --version | head -1)"
echo "=================================================================="
echo

echo "[1/4] 模拟 SDK 语法检查（-fsyntax-only，定义了 _WIN32）"
for file in Log CrashDump GfxDevice Pipeline GpuMesh Renderer ImGuiLayer; do
    if "$CXX" -std=c++17 -fsyntax-only -D_WIN32 \
        -I"$MOCK_DIR" -Ithird_party/imgui -Ithird_party/imgui/backends \
        -Isrc -Isrc/core "$RENDER_DIR/$file.cpp" 2>/tmp/lantern_syntax_$file.log; then
        echo "  [通过] $file.cpp"
    else
        echo "  [失败] $file.cpp"
        sed -n '1,25p' "/tmp/lantern_syntax_$file.log"
        FAIL=1
    fi
done
echo

echo "[2/4] 文本规则"
python3 - "$ROOT" <<'PY'
import os
import re
import sys

root = sys.argv[1]
failures = []

def read(path):
    with open(path, "rb") as f:
        raw = f.read()
    try:
        return raw.decode("utf-8")
    except UnicodeDecodeError as exc:
        failures.append(f"{path}: 不是合法 UTF-8（{exc}）")
        return raw.decode("utf-8", errors="replace")

source_files = []
for base in ("src", "tests", "tools"):
    for dirpath, _, names in os.walk(os.path.join(root, base)):
        for name in names:
            if name.endswith((".cpp", ".h", ".hlsl", ".hlsli")):
                source_files.append(os.path.join(dirpath, name))

# 1. 头文件存在性 + 花括号平衡
include_dirs = [
    os.path.join(root, "src"),
    os.path.join(root, "src", "core"),
    os.path.join(root, "src", "render", "d3d12"),
    os.path.join(root, "third_party", "imgui"),
    os.path.join(root, "third_party", "imgui", "backends"),
]
for path in source_files:
    text = read(path)
    for match in re.finditer(r'#include\s+"([^"]+)"', text):
        target = match.group(1)
        candidates = [os.path.join(os.path.dirname(path), target)]
        candidates += [os.path.join(directory, target) for directory in include_dirs]
        if not any(os.path.isfile(candidate) for candidate in candidates):
            failures.append(f"{path}: 找不到本地 include \"{target}\"")

    # 粗略去掉行注释与字符串，检查花括号
    stripped = re.sub(r'//[^\n]*', '', text)
    stripped = re.sub(r'/\*.*?\*/', '', stripped, flags=re.S)
    stripped = re.sub(r'"(\\.|[^"\\])*"', '""', stripped)
    if stripped.count("{") != stripped.count("}"):
        failures.append(f"{path}: 花括号不平衡 {{={stripped.count('{')} }}={stripped.count('}')}")

    if "TODO" in text or "FIXME" in text:
        failures.append(f"{path}: 残留 TODO/FIXME")

    # 所有 #include 必须在第一个 namespace / extern "C" 之前（标准库不能进命名空间）
    lines = text.splitlines()
    first_scope = None
    last_include = None
    for index, line in enumerate(lines):
        stripped_line = line.strip()
        if stripped_line.startswith(("namespace ", 'extern "C"')):
            if first_scope is None:
                first_scope = index
        if stripped_line.startswith("#include"):
            last_include = index
    if first_scope is not None and last_include is not None and last_include > first_scope:
        failures.append(f"{path}: 有 #include 出现在 namespace/extern \"C\" 之后")

# 3. 头文件名不能与 CRT / 标准库同名（Windows 大小写不敏感，会遮蔽真正头文件）
crt_names = {
    "math.h", "string.h", "time.h", "stdio.h", "stdlib.h", "memory.h", "float.h",
    "limits.h", "errno.h", "ctype.h", "assert.h", "stdarg.h", "stddef.h", "io.h",
    "process.h", "signal.h", "setjmp.h", "locale.h", "wchar.h", "stdint.h",
    "inttypes.h", "complex.h", "tgmath.h", "fenv.h", "uchar.h", "wctype.h",
}
for path in source_files:
    if os.path.basename(path).lower() in crt_names:
        failures.append(f"{path}: 头文件名与 CRT 头文件重名，会在 /I 路径下遮蔽标准库")

# 4. 着色器入口点 / profile 必须是窄字符串（D3DCompileFromFile 的 LPCSTR 参数）
pipeline = read(os.path.join(root, "src", "render", "d3d12", "Pipeline.cpp"))
for match in re.finditer(r'L"(?:VSMain|PSMain|vs_\d|ps_\d|cs_\d|gs_\d|hs_\d|ds_\d)[^"]*"', pipeline):
    failures.append(f"Pipeline.cpp: 宽字符串 {match.group(0)} 不能传给 D3DCompileFromFile")
if re.search(r'D3DCompileFromFile', pipeline) and '"vs_5_1"' not in pipeline:
    failures.append("Pipeline.cpp: 未使用窄字符串 profile，例如 \"vs_5_1\"")

# 5. 渲染关键能力覆盖
render_text = ""
for name in ("GfxDevice.cpp", "Pipeline.cpp", "GpuMesh.cpp", "Renderer.cpp", "GfxDevice.h"):
    render_text += read(os.path.join(root, "src", "render", "d3d12", name))

required = {
    "交换链创建": "CreateSwapChainForHwnd",
    "窗口 resize": "ResizeBuffers",
    "深度缓冲": "D32_FLOAT",
    "RTV/DSV 描述符堆": "CreateDescriptorHeap",
    "着色器可见 SRV 堆": "D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE",
    "根签名": "CreateRootSignature",
    "PSO": "CreateGraphicsPipelineState",
    "Fence": "CreateFence",
    "Fence 等待": "SetEventOnCompletion",
    "资源屏障": "ResourceBarrier",
    "深度清屏": "ClearDepthStencilView",
}
for label, keyword in required.items():
    if keyword not in render_text:
        failures.append(f"渲染层缺少关键能力：{label}（未找到 {keyword}）")

# 3. 八步判定顺序
judge = read(os.path.join(root, "src", "core", "PhotoJudge.cpp"))
positions = []
for i in range(1, 8):
    marker = f"---- 第 {i} 步"
    pos = judge.find(marker)
    if pos < 0:
        failures.append(f"PhotoJudge.cpp 缺少 {marker} 标记")
    else:
        positions.append((i, pos))
if positions != sorted(positions, key=lambda item: item[1]):
    failures.append("八步判定顺序与编号不一致")

# 4. HLSL 常量数量与 C++ 一致
hlsl = read(os.path.join(root, "src", "render", "shaders", "Scene.hlsl"))
common = read(os.path.join(root, "src", "render", "d3d12", "D3D12Common.h"))

def cbuffer_floats(name):
    match = re.search(r"cbuffer\s+%s\b(.*?)\};" % name, hlsl, flags=re.S)
    if not match:
        return None
    body = match.group(1)
    return body.count("float4x4") * 16 + len(re.findall(r"\bfloat4\s+\w+", body)) * 4

frame_floats = cbuffer_floats("FrameCB")
object_floats = cbuffer_floats("ObjectCB")
if frame_floats != 36:
    failures.append(f"HLSL FrameCB 常量数量为 {frame_floats}，期望 36")
if object_floats != 24:
    failures.append(f"HLSL ObjectCB 常量数量为 {object_floats}，期望 24")
if "kFrameConstantCount = 36" not in common:
    failures.append("C++ kFrameConstantCount 不是 36")
if "kObjectConstantCount = 24" not in common:
    failures.append("C++ kObjectConstantCount 不是 24")

# 7. _s 系列 CRT 函数在全局命名空间，加 std:: 前缀 MSVC 会报 C2039
for path in source_files:
    text = read(path)
    code_only = re.sub(r'//[^\n]*', '', text)  # 注释里提到函数名不算误用
    for match in re.finditer(
            r'std::(fopen_s|wfopen_s|strcpy_s|wcscpy_s|strcat_s|sprintf_s|swprintf_s|memcpy_s|'
            r'localtime_s|gmtime_s|strncpy_s|_wfopen_s)', code_only):
        failures.append("%s: 误用 %s（_s 函数不在 std 命名空间）"
                        % (os.path.relpath(path, root), match.group(0)))

# 6. 诊断覆盖：日志/弹窗/退出原因/心跳必须齐全
diag_files = {
    "Log.cpp": os.path.join(root, "src", "render", "d3d12", "Log.cpp"),
    "main.cpp": os.path.join(root, "src", "app", "main.cpp"),
    "Win32App.cpp": os.path.join(root, "src", "app", "Win32App.cpp"),
    "GfxDevice.cpp": os.path.join(root, "src", "render", "d3d12", "GfxDevice.cpp"),
    "CrashDump.cpp": os.path.join(root, "src", "render", "d3d12", "CrashDump.cpp"),
    "D3D12Common.h": os.path.join(root, "src", "render", "d3d12", "D3D12Common.h"),
}
diag_text = {name: read(path) for name, path in diag_files.items()}
diagnostics = (
    ("Log.cpp", "fflush", "日志没有逐行 flush"),
    ("Log.cpp", "lantern.log", "日志文件名不是 lantern.log"),
    ("Log.cpp", "MessageBoxW", "错误弹窗没有使用宽字符版本"),
    ("main.cpp", "SetUnhandledExceptionFilter", "缺少 SEH 兜底"),
    ("main.cpp", "catch (const std::exception&", "缺少 C++ 异常兜底"),
    ("Win32App.cpp", "首帧", "缺少首帧日志"),
    ("Win32App.cpp", "心跳", "缺少每 60 帧心跳"),
    ("Win32App.cpp", "主循环退出：原因=", "缺少退出原因记录"),
    ("GfxDevice.cpp", "GetDeviceRemovedReason", "缺少设备移除诊断"),
    ("D3D12Common.h", "log::HresultFailure", "ThrowIfFailed 没有写日志/弹窗"),
    ("CrashDump.cpp", "MiniDumpWriteDump", "缺少 minidump 写入"),
    ("CrashDump.cpp", "StackWalk64", "缺少调用栈符号化"),
    ("main.cpp", "WriteCrashDump", "崩溃过滤器没有写转储"),
    ("Win32App.cpp", "noImgui_", "缺少 --no-imgui 支持"),
    ("Win32App.cpp", "阶段 1/6", "缺少帧阶段日志"),
    ("GfxDevice.cpp", "BeginFrame[", "缺少 BeginFrame 子阶段日志"),
)
# v0.2.0：手感与相机参数必须齐全，取景辅助必须在
imgui_layer = read(os.path.join(root, "src", "render", "d3d12", "ImGuiLayer.cpp"))
if "PendingRebindAction" not in read(os.path.join(root, "src", "render", "d3d12", "ImGuiLayer.h")):
    failures.append("ImGuiLayer.h: 缺少按键重绑定入口 PendingRebindAction")
config_text = read(os.path.join(root, "src", "core", "GameConfig.h"))
for keyword in ("walkSpeed", "sprintSpeed", "slowWalkSpeed", "accel", "decel",
                "stepHeight", "maxSlopeDeg", "armMinLength", "armMaxLength",
                "shoulderOffsetDefault", "lookSensitivityDefault"):
    if keyword not in config_text:
        failures.append("GameConfig.h 缺少 v0.2.0 参数：" + keyword)
for keyword, hint in (("三分构图线", "缺少三分构图线"),
                      ("水平仪", "缺少水平仪"),
                      ("snapshot.flash", "缺少快门白闪")):
    if keyword not in imgui_layer:
        failures.append("ImGuiLayer.cpp: " + hint)

# ImGui DX12 后端不绑定描述符堆，必须由调用方在 RenderDrawData 前 SetDescriptorHeaps
imgui_layer = read(os.path.join(root, "src", "render", "d3d12", "ImGuiLayer.cpp"))
if "PendingRebindAction" not in read(os.path.join(root, "src", "render", "d3d12", "ImGuiLayer.h")):
    failures.append("ImGuiLayer.h: 缺少按键重绑定入口 PendingRebindAction")
if "ImGui_ImplDX12_RenderDrawData" in imgui_layer and "SetDescriptorHeaps" not in imgui_layer:
    failures.append("ImGuiLayer.cpp: 调用 ImGui_ImplDX12_RenderDrawData 前缺少 SetDescriptorHeaps")
for file_name, keyword, hint in diagnostics:
    if keyword not in diag_text[file_name]:
        failures.append(f"{file_name}: {hint}（未找到 {keyword}）")

if failures:
    for item in failures:
        print("  [失败] " + item)
    sys.exit(1)
print(f"  [通过] 检查了 {len(source_files)} 个源码文件")
print("  [通过] 渲染关键能力齐备：交换链/深度/描述符堆/根签名/PSO/Fence/resize")
print("  [通过] 八步判定顺序正确")
print(f"  [通过] HLSL 与 C++ 常量一致：FrameCB={frame_floats}，ObjectCB={object_floats}")
PY
if [ $? -ne 0 ]; then FAIL=1; fi
echo

echo "[3/4] 启动脚本结构检查（启动游戏.bat + tools/msg）"
python3 - "$ROOT" <<'PYCHECK'
import os
import re
import sys

root = sys.argv[1]
bat_path = os.path.join(root, "启动游戏.bat")
msg_dir = os.path.join(root, "tools", "msg")
raw = open(bat_path, "rb").read()
failures = []

# ---------- 1. bat 自身必须是纯 ASCII 文本 ----------
try:
    bat = raw.decode("ascii")
except UnicodeDecodeError as exc:
    failures.append("bat 含非 ASCII 字节（%s），中文必须放到 tools/msg/*.txt" % exc)
    bat = raw.decode("ascii", errors="replace")

if raw.startswith(b"\xef\xbb\xbf"):
    failures.append("bat 带 BOM")
if b"\n" in raw.replace(b"\r\n", b""):
    failures.append("bat 存在非 CRLF 的换行")
if not raw.endswith(b"\r\n"):
    failures.append("bat 最后一行没有 CRLF 结尾")

lines = bat.split("\r\n")
allowed = ("@echo off", "chcp ", "setlocal ", "cd /d ", "set ", "if ", "goto ",
           "rem", ":", "for ", "where ", "del ", "start ", "exit ", "pause ",
           "type ", "call ", "echo(")

for number, line in enumerate(lines, 1):
    if not line.strip():
        continue
    if line.startswith('"'):
        if not re.match(r'^"[^"]+"(\s|$)', line):
            failures.append("第 %d 行以引号开头又不是命令调用：%s" % (number, line[:40]))
        continue
    if not line.startswith(allowed):
        failures.append("第 %d 行不是已知命令形式：%s" % (number, line[:40]))
        continue
    if line.startswith("echo("):
        text = line[len("echo("):]
        # %VAR% 是合法的变量展开，先剔除再检查其它特殊字符
        probe = re.sub(r"%[A-Za-z0-9_]+%", "", text)
        bad = [c for c in '&|<>()%^!"' if c in probe]
        if bad:
            failures.append("第 %d 行 echo 文本含未转义字符 %s：%s" % (number, bad, text[:40]))
        if text != text.strip():
            failures.append("第 %d 行 echo 文本首尾有空白：%s" % (number, text[:40]))

# ---------- 2. call :say 引用的提示文件必须存在 ----------
referenced = re.findall(r"call :say ([A-Za-z0-9_.]+)", bat)
if not referenced:
    failures.append("bat 里没有任何 call :say 提示调用")
for name in referenced:
    if not os.path.isfile(os.path.join(msg_dir, name)):
        failures.append("bat 引用了不存在的提示文件 tools/msg/%s" % name)

# ---------- 3. 逐行打印并检查五个错误分支 ----------
branches = ("err_toolchain.txt", "err_cmake.txt", "err_configure.txt",
            "err_build.txt", "err_noexe.txt")
print("  五个错误分支的实际内容（逐行核对）：")
for name in branches:
    path = os.path.join(msg_dir, name)
    if not os.path.isfile(path):
        failures.append("缺少错误分支提示文件 tools/msg/%s" % name)
        continue
    data = open(path, "rb").read()
    if data.startswith(b"\xef\xbb\xbf"):
        failures.append("tools/msg/%s 带 BOM" % name)
    if b"\n" in data.replace(b"\r\n", b""):
        failures.append("tools/msg/%s 存在非 CRLF 换行" % name)
    try:
        text = data.decode("utf-8")
    except UnicodeDecodeError as exc:
        failures.append("tools/msg/%s 不是合法 UTF-8（%s）" % (name, exc))
        continue
    print("   --- %s ---" % name)
    for number, line in enumerate(text.split("\r\n")[:-1], 1):
        print("   %2d| %s" % (number, line))
        bad = [c for c in '&|<>()%^!"' if c in line]
        if bad:
            failures.append("tools/msg/%s 第 %d 行含特殊字符 %s" % (name, number, bad))
        if line != line.strip():
            failures.append("tools/msg/%s 第 %d 行首尾有空白" % (name, number))

# ---------- 4. 关键内容 ----------
bat_keywords = (("-products *", "vswhere 需要 -products * 才能列出 Build Tools"),
                ("BuildTools", "缺少 Build Tools 安装路径兜底"),
                ("ProgramFiles(x86)", "缺少 Program Files (x86) 兜底"),
                ("Common7\\IDE\\CommonExtensions\\Microsoft\\CMake", "缺少 VS 自带 CMake 路径"),
                ("where cmake", "缺少系统 PATH 的 CMake 兜底"),
                ("pause >nul", "失败后没有停窗"))
for keyword, hint in bat_keywords:
    if keyword not in bat:
        failures.append("bat 缺少关键内容（%s）：%s" % (hint, keyword))

hint_path = os.path.join(msg_dir, "pause_hint.txt")
if os.path.isfile(hint_path):
    if "按任意键" not in open(hint_path, encoding="utf-8").read():
        failures.append("pause_hint.txt 缺少停窗提示")
else:
    failures.append("缺少 tools/msg/pause_hint.txt")

if failures:
    for item in failures:
        print("  [失败] " + item)
    sys.exit(1)
print("  [通过] bat 共 %d 行：纯 ASCII、无 BOM、全 CRLF、命令形式全部合法" % len(lines))
print("  [通过] 中文提示全部在 tools/msg：%d 处 call :say，五个错误分支逐行通过" % len(referenced))
PYCHECK
if [ $? -ne 0 ]; then FAIL=1; fi
echo

echo "[4/4] 说明"
echo "  · 本检查使用模拟头文件，不链接真实 d3d12.lib，也不执行 GPU 代码。"
echo "  · Win32App.cpp / imgui backend 未纳入语法检查，需在 Windows + VS2022 实机编译。"
echo

if [ $FAIL -ne 0 ]; then
    echo "静态检查结果：失败"
    exit 1
fi
echo "静态检查结果：全部通过（语法与规则层面）"
