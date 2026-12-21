#!/usr/bin/env bash
# =============================================================================
# static_check.sh —— D3D12 代码静态检查（Linux 环境，无真实 D3D12 SDK）
# 检查内容：
#   1. 用 tools/sdk_mock 里的最小 SDK 声明做 g++ -fsyntax-only 语法/类型检查；
#   2. 文本规则：头文件存在、花括号平衡、UTF-8 合法、无 TODO；
#   3. 需求关键词覆盖：交换链/深度/描述符堆/根签名/PSO/Fence/resize；
#   4. 八步判定顺序、HLSL 与 C++ 常量数量一致。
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

echo "[1/3] 模拟 SDK 语法检查（-fsyntax-only，定义了 _WIN32）"
for file in GfxDevice Pipeline GpuMesh Renderer ImGuiLayer; do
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

echo "[2/3] 文本规则"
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

# 2. 渲染关键能力覆盖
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

echo "[3/3] 说明"
echo "  · 本检查使用模拟头文件，不链接真实 d3d12.lib，也不执行 GPU 代码。"
echo "  · Win32App.cpp / imgui backend 未纳入语法检查，需在 Windows + VS2022 实机编译。"
echo

if [ $FAIL -ne 0 ]; then
    echo "静态检查结果：失败"
    exit 1
fi
echo "静态检查结果：全部通过（语法与规则层面）"
