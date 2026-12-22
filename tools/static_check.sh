#!/usr/bin/env bash
# =============================================================================
# static_check.sh —— D3D12 代码静态检查（Linux 环境，无真实 D3D12 SDK）
# 检查内容：
#   1. 用 tools/sdk_mock 里的最小 SDK 声明做 g++ -fsyntax-only 语法/类型检查；
#   2. 文本规则：头文件存在、花括号平衡、UTF-8 合法、无 TODO；
#   3. 需求关键词覆盖：交换链/深度/描述符堆/根签名/PSO/Fence/resize；
#   4. 八步判定顺序、HLSL 与 C++ 常量数量一致；
#   5. D3D12 结构体成员大小写（.Uav 这类误写必须失败，v0.3.1 新增）；
#   6. 启动游戏.bat 的结构检查（编码、行尾、提示行形式）。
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
RENDER_FILES="Log CrashDump GfxDevice Pipeline GpuMesh TextureLoader Material SceneAssets Ibl ShadowMap PostProcess Renderer ImGuiLayer"
for file in $RENDER_FILES; do
    if "$CXX" -std=c++17 -fsyntax-only -D_WIN32 -include "$MOCK_DIR/win_crt_shim.h" \
        -I"$MOCK_DIR" -Ithird_party/imgui -Ithird_party/imgui/backends \
        -Isrc -Isrc/core "$RENDER_DIR/$file.cpp" 2>/tmp/lantern_syntax_$file.log; then
        echo "  [通过] $file.cpp"
    else
        echo "  [失败] $file.cpp"
        sed -n '1,25p' "/tmp/lantern_syntax_$file.log"
        FAIL=1
    fi
done
# main.cpp 也纳入检查（命令行开关解析；Win32App.cpp 因 libstdc++ 不支持宽字符
# 文件路径无法在 Linux 上检查，仍需 Windows 实机编译）
if "$CXX" -std=c++17 -fsyntax-only -D_WIN32 -include "$MOCK_DIR/win_crt_shim.h" \
    -I"$MOCK_DIR" -Ithird_party/imgui -Ithird_party/imgui/backends \
    -Isrc -Isrc/core -Isrc/render/d3d12 src/app/main.cpp 2>/tmp/lantern_syntax_main.log; then
    echo "  [通过] app/main.cpp"
else
    echo "  [失败] app/main.cpp"
    sed -n '1,25p' /tmp/lantern_syntax_main.log
    FAIL=1
fi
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
        # 第三方单头文件（cgltf/stb_image）属于 vendored 代码，不参与本项目风格检查
        if os.sep + "third_party" in dirpath:
            continue
        for name in names:
            if name.endswith((".cpp", ".h", ".hlsl", ".hlsli")):
                source_files.append(os.path.join(dirpath, name))

# 1. 头文件存在性 + 花括号平衡
include_dirs = [
    os.path.join(root, "src"),
    os.path.join(root, "src", "core"),
    os.path.join(root, "src", "render"),
    os.path.join(root, "src", "render", "d3d12"),
    os.path.join(root, "tests"),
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

    # 粗略去掉行注释、字符常量与字符串，检查花括号
    # 先剥字符常量（如 '"'），否则里面的引号会把后面的代码整段当成字符串
    stripped = re.sub(r'//[^\n]*', '', text)
    stripped = re.sub(r'/\*.*?\*/', '', stripped, flags=re.S)
    stripped = re.sub(r"'(\\\\.|[^'\\\\])'", "''", stripped)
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

# 5. 渲染关键能力覆盖（v0.3.0：PBR + IBL + 阴影 + Bloom/ACES/FXAA）
render_text = ""
for name in ("GfxDevice.cpp", "Pipeline.cpp", "GpuMesh.cpp", "Renderer.cpp", "GfxDevice.h",
             "TextureLoader.cpp", "Material.cpp", "SceneAssets.cpp", "Ibl.cpp", "ShadowMap.cpp",
             "PostProcess.cpp"):
    render_text += read(os.path.join(root, "src", "render", "d3d12", name))

required = {
    "交换链创建": "CreateSwapChainForHwnd",
    "窗口 resize": "ResizeBuffers",
    "深度缓冲": "D32_FLOAT",
    "RTV/DSV 描述符堆": "CreateDescriptorHeap",
    "着色器可见 SRV 堆": "D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE",
    "根签名": "CreateRootSignature",
    "图形 PSO": "CreateGraphicsPipelineState",
    "计算 PSO（IBL）": "CreateComputePipelineState",
    "CBV 根参数（b0 帧常量）": "D3D12_ROOT_PARAMETER_TYPE_CBV",
    "描述符表根参数": "D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE",
    "比较采样器（PCF）": "D3D12_FILTER_COMPARISON_MIN_MAG_LINEAR_MIP_POINT",
    "纹理拷贝上传": "CopyTextureRegion",
    "UAV 描述符": "CreateUnorderedAccessView",
    "cube SRV": "D3D12_SRV_DIMENSION_TEXTURECUBE",
    "Fence": "CreateFence",
    "Fence 等待": "SetEventOnCompletion",
    "资源屏障": "ResourceBarrier",
    "深度清屏": "ClearDepthStencilView",
    "HDR 目标格式": "R16G16B16A16_FLOAT",
}
for label, keyword in required.items():
    if keyword not in render_text:
        failures.append(f"渲染层缺少关键能力：{label}（未找到 {keyword}）")

# 6. 常量与描述符堆布局必须与 render-spec/02 第 3、5 节一致
common = read(os.path.join(root, "src", "render", "d3d12", "D3D12Common.h"))
layout_tokens = (
    "kFrameConstantBytes = 304",
    "kObjectConstantCount = 24",
    "kPostConstantCount = 12",
    "kSrvHeapSize = 512",
    "kSrvImGuiReserved = 16",
    "kSrvDefaultMaterial = 16",
    "kSrvMaterialBase = 20",
    "kSrvMaterialStride = 4",
    "kSrvMaterialCount = 63",
    "kSrvGlobalBase = 272",
    "kSrvTargetBase = 280",
    "kShadowMapSize = 2048",
    "kBloomMipCount = 5",
    "kFrameCount = 3",
    "sizeof(FrameConstants) == 304",
    "sizeof(ObjectConstants) == 96",
    "sizeof(PostConstants) == 48",
    "offsetof(ObjectConstants, baseColor) == 64",
    "offsetof(ObjectConstants, material) == 80",
)
for token in layout_tokens:
    if token not in common:
        failures.append(f"D3D12Common.h 缺少规格约定：{token}")
if "ShaderRegister = 0;  // b0" in read(os.path.join(root, "src", "render", "d3d12", "Pipeline.cpp")):
    failures.append("Pipeline.cpp 仍在用根常量 b0（规格要求 b0 改成 CBV）")

# 7. 着色器文件与入口点齐全
shader_dir = os.path.join(root, "src", "render", "shaders")
shader_requirements = {
    "Common.hlsli": ("FrameCB", "ObjectCB", "ApplySway", "EnvBRDFApprox"),
    "Pbr.hlsl": ("VSMain", "PSSky", "PSOpaque", "PSTransparent", "SampleCmpLevelZero",
                 "gIrradiance", "gPrefilter", "gShadowMap"),
    "Shadow.hlsl": ("VSMain", "gShadowViewProj"),
    "Post.hlsl": ("PSBloomDown", "PSBloomUp", "PSTonemap", "PSFxaa", "ACESFitted",
                  "1.0 / 2.2"),
    "Ibl.hlsl": ("CSEquirectToCube", "CSProceduralSky", "CSPrefilter", "CSIrrradiance",
                 "ImportanceSampleGGX", "numthreads(8, 8, 6)"),
}
for name, keywords in shader_requirements.items():
    path = os.path.join(shader_dir, name)
    if not os.path.isfile(path):
        failures.append(f"缺少着色器 {name}")
        continue
    text = read(path)
    for keyword in keywords:
        if keyword not in text:
            failures.append(f"{name} 缺少 {keyword}")
if os.path.isfile(os.path.join(shader_dir, "Scene.hlsl")):
    failures.append("旧的 Scene.hlsl 未删除（v0.3.0 已拆成 Pbr/Shadow/Post/Ibl）")

# 8. pass 顺序：阴影 → 主 pass（天空/不透明/透明）→ 后处理
renderer_text = read(os.path.join(root, "src", "render", "d3d12", "Renderer.cpp"))
shadow_pos = renderer_text.find("DrawShadowPass(gfx)")
main_pos = renderer_text.find("DrawMainPass(gfx, scene)")
post_pos = renderer_text.find("post_.Draw(gfx, pipeline_, postSettings)")
if min(shadow_pos, main_pos, post_pos) < 0:
    failures.append("Renderer.cpp 缺少阴影/主 pass/后处理之一")
elif not (shadow_pos < main_pos < post_pos):
    failures.append("Renderer.cpp pass 顺序不是 阴影 → 主 pass → 后处理")
for keyword in ("EPso::Sky", "EPso::Opaque", "EPso::Transparent", "kSrvGlobalBase"):
    if keyword not in renderer_text:
        failures.append(f"Renderer.cpp 缺少 {keyword}")

# 9. cgltf 只能出现在离线工具里，游戏 exe 不新增运行时依赖
for path in source_files:
    relative = os.path.relpath(path, root)
    if relative.startswith(os.path.join("tools", "asset_bake")):
        continue
    if "cgltf" in read(path):
        failures.append(f"{relative}: cgltf 只能出现在 tools/asset_bake")

# 10. 离线烘焙资产必须齐备（P1）
assets_dir = os.path.join(root, "assets")
models_dir = os.path.join(assets_dir, "models")
model_count = 0
for name in sorted(os.listdir(models_dir)) if os.path.isdir(models_dir) else []:
    if os.path.isfile(os.path.join(models_dir, name, f"{name}.lmesh")) and \
            os.path.isfile(os.path.join(models_dir, name, f"{name}.lmat")):
        model_count += 1
if model_count < 4:
    failures.append(f"assets/models 里只有 {model_count} 个可用模型（P1 要求先接 4-6 个道具）")
if not os.path.isfile(os.path.join(assets_dir, "materials", "materials.lmat")):
    failures.append("缺少 assets/materials/materials.lmat（3 套 PBR 材质）")
env_dir = os.path.join(assets_dir, "env")
if not (os.path.isdir(env_dir) and any(n.lower().endswith(".hdr") for n in os.listdir(env_dir))):
    failures.append("缺少 assets/env/*.hdr（IBL 的 HDRI 或程序化降级都不该省掉资产检查）")

# 11. D3D12 结构体成员大小写必须与真实 Windows SDK 一致（v0.3.1 回归）
#     v0.3.0 曾把 D3D12_RESOURCE_BARRIER 的联合体成员写成 .Uav，
#     真实 SDK 是全大写 UAV，Windows 上直接 C2039；而模拟头也写成 Uav，
#     于是 Linux 静态检查全绿、Windows 编译失败。这里双向卡住。
d3d_scan = []
for scan_base in (os.path.join(root, "src"), os.path.join(root, "tools", "sdk_mock")):
    for dirpath, _, names in os.walk(scan_base):
        if os.sep + "third_party" in dirpath:
            continue
        for name in names:
            if name.endswith((".cpp", ".h", ".hlsli", ".hlsl")):
                d3d_scan.append(os.path.join(dirpath, name))

# 已知的真实 SDK 成员全大写，写成混合大小写一定编译不过
bad_member_access = re.compile(
    r"\.\s*(Uav|uAV|uav|Dsv|DsV|DSv|Rtv|Cbv|Srv|Aliaslng|Transltion|Resouce|Resourse)\b")
for path in d3d_scan:
    code_only = re.sub(r'//[^\n]*', '', read(path))
    for match in bad_member_access.finditer(code_only):
        line = code_only.count("\n", 0, match.start()) + 1
        failures.append("%s:%d: 成员写法 `%s` 与真实 SDK 不符（D3D12_RESOURCE_BARRIER 用全大写 UAV）"
                        % (os.path.relpath(path, root), line, match.group(0)))

mock_text = read(os.path.join(root, "tools", "sdk_mock", "d3d12.h"))
for token in ("D3D12_RESOURCE_TRANSITION_BARRIER Transition;",
              "D3D12_RESOURCE_ALIASING_BARRIER Aliasing;",
              "D3D12_RESOURCE_UAV_BARRIER UAV;"):
    if token not in mock_text:
        failures.append("tools/sdk_mock/d3d12.h: D3D12_RESOURCE_BARRIER 联合体缺少 `%s`"
                        "（必须与真实 SDK 逐字一致）" % token)
if "barrier.UAV.pResource" not in common:
    failures.append("D3D12Common.h: UavBarrier 必须写 barrier.UAV.pResource")

# 12. v0.3.2：资产上传路径的防回归（对齐规则 / 调试层 / 灰盒开关）
texture_loader = read(os.path.join(root, "src", "render", "d3d12", "TextureLoader.cpp"))
texture_layout = read(os.path.join(root, "src", "render", "TextureLayout.h"))
gfx_device = read(os.path.join(root, "src", "render", "d3d12", "GfxDevice.cpp"))
main_cpp = read(os.path.join(root, "src", "app", "main.cpp"))
app_cpp = read(os.path.join(root, "src", "app", "Win32App.cpp"))
shadow_cpp = read(os.path.join(root, "src", "render", "d3d12", "ShadowMap.cpp"))
post_cpp = read(os.path.join(root, "src", "render", "d3d12", "PostProcess.cpp"))
ibl_cpp = read(os.path.join(root, "src", "render", "d3d12", "Ibl.cpp"))

v032_rules = (
    (texture_layout, "kTextureDataPlacementAlignment = 512",
     "TextureLayout.h 必须定义 512 字节的 footprint.Offset 对齐"),
    (texture_layout, "kTextureDataPitchAlignment = 256",
     "TextureLayout.h 必须定义 256 字节的 RowPitch 对齐"),
    (texture_layout, "placement.offset = AlignUp64(cursor, kTextureDataPlacementAlignment);",
     "TextureLayout.h 的每个 mip 起点必须用 AlignUp64(cursor, 512) 重新对齐"),
    (texture_loader, "../TextureLayout.h",
     "TextureLoader.cpp 必须复用 TextureLayout.h 的布局计算（不要在本地另算一套）"),
    (texture_loader, "GetCopyableFootprints(",
     "TextureLoader.cpp 必须用 GetCopyableFootprints 计算上传布局（不要手算 footprint）"),
    (texture_loader, "ValidateApiFootprints(",
     "TextureLoader.cpp 必须在录制命令前逐字段校验 footprint"),
    (texture_loader, "created.MipLevels < mips",
     "TextureLoader.cpp 必须校验创建出来的资源 MipLevels 是否够拷贝"),
    (texture_loader, "resource->GetDesc()",
     "TextureLoader.cpp 必须记录创建后资源的 GetDesc()（Format/MipLevels/ArraySize）"),
    (texture_loader, "D3D12_TEXTURE_DATA_PLACEMENT_ALIGNMENT",
     "TextureLoader.cpp 必须检查 footprint.Offset 的 512 对齐"),
    (gfx_device, "DrainDebugMessages(",
     "GfxDevice.cpp 必须把 InfoQueue 消息排空写进日志"),
    (gfx_device, "GetNumStoredMessages",
     "GfxDevice.cpp 缺少 ID3D12InfoQueue 消息读取"),
    (main_cpp, "--debug-layer", "main.cpp 缺少 --debug-layer 开关"),
    (main_cpp, "--no-assets", "main.cpp 缺少 --no-assets 开关"),
    (app_cpp, "renderOptions_.skipAssets", "Win32App.cpp 没有把 --no-assets 传给渲染器"),
    (shadow_cpp, "if (state_ != D3D12_RESOURCE_STATE_DEPTH_WRITE)",
     "ShadowMap.cpp 必须跳过同态转换屏障（第一帧阴影图本来就是 DEPTH_WRITE）"),
    (post_cpp, "复位成",
     "PostProcess.cpp 必须把 HDR/Bloom/LDR 在帧末转回 RENDER_TARGET"),
    (ibl_cpp, "toPixel",
     "Ibl.cpp 必须把 IBL 贴图从 NON_PIXEL_SHADER_RESOURCE 转成 PIXEL_SHADER_RESOURCE"),
)
for text, token, hint in v032_rules:
    if token not in text:
        failures.append(f"{hint}（未找到 {token}）")

# 1×1 默认贴图的 staging 曾经只分配 4 字节，却声明 RowPitch=256 —— 缓冲装不下一行
if "BufferDesc(4)" in texture_loader:
    failures.append("TextureLoader.cpp: 默认贴图 staging 仍是 BufferDesc(4)，"
                    "1×1 的 footprint 也需要一整行（256 字节）")
if not os.path.isfile(os.path.join(root, "tests", "test_texture_layout.cpp")):
    failures.append("缺少 tests/test_texture_layout.cpp（mip 上传对齐的回归用例）")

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
common_hlsl = read(os.path.join(shader_dir, "Common.hlsli"))
post_hlsl = read(os.path.join(shader_dir, "Post.hlsl"))

def cbuffer_floats(text, name):
    match = re.search(r"cbuffer\s+%s\b(.*?)\};" % name, text, flags=re.S)
    if not match:
        return None
    body = match.group(1)
    sizes = {"float4x4": 16, "float4": 4, "float3": 3, "float2": 2, "float": 1}
    total = 0
    for chunk in body.split(";"):
        declaration = re.sub(r"//.*", "", chunk).strip()
        declaration = declaration.replace("row_major", "").strip()
        match = re.search(r"(float4x4|float4|float3|float2|float)\s+\w+", declaration)
        if match:
            total += sizes[match.group(1)]
    return total

frame_floats = cbuffer_floats(common_hlsl, "FrameCB")
object_floats = cbuffer_floats(common_hlsl, "ObjectCB")
post_floats = cbuffer_floats(post_hlsl, "PostCB")
if frame_floats != 76:
    failures.append(f"HLSL FrameCB 常量数量为 {frame_floats}，期望 76（304 字节）")
if object_floats != 24:
    failures.append(f"HLSL ObjectCB 常量数量为 {object_floats}，期望 24")
if post_floats != 12:
    failures.append(f"HLSL PostCB 常量数量为 {post_floats}，期望 12（48 字节）")
if "kFrameConstantBytes = 304" not in common:
    failures.append("C++ kFrameConstantBytes 不是 304")
if "kObjectConstantCount = 24" not in common:
    failures.append("C++ kObjectConstantCount 不是 24")
if "kPostConstantCount = 12" not in common:
    failures.append("C++ kPostConstantCount 不是 12")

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
print("  [通过] 渲染关键能力齐备：交换链/深度/描述符堆/根签名/图形+计算 PSO/Fence/resize")
print("  [通过] 描述符堆与常量布局符合规格（SRV 512 / 材质 4 连块 / 304B 帧常量）")
print("  [通过] 着色器 5 个文件与入口点齐全，pass 顺序：阴影 → 主 pass → 后处理")
print(f"  [通过] HLSL 与 C++ 常量一致：FrameCB={frame_floats}，ObjectCB={object_floats}，"
      f"PostCB={post_floats}")
print(f"  [通过] 离线资产：{model_count} 个模型 + 材质库 + HDRI；cgltf 未进入游戏源码")
print("  [通过] D3D12 结构体成员大小写与真实 SDK 一致（Transition / Aliasing / UAV）")
print("  [通过] 资产上传路径：footprint 由 GetCopyableFootprints 权威计算并逐字段校验，"
      "--debug-layer 与 --no-assets 开关齐备")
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
