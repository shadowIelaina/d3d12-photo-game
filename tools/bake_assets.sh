#!/usr/bin/env bash
# =============================================================================
# bake_assets.sh —— 离线烘焙驱动脚本（P1）
# 把 glTF 道具与 PBR 材质集烘成游戏运行时资产：
#   assets/models/<道具>/<道具>.lmesh|.lmat|textures/*.dds
#   assets/materials/materials.lmat + materials/<材质集>/*.dds
#   assets/env/moonless_golf_1k.hdr
# 用法：
#   tools/bake_assets.sh [素材根目录] [输出资产目录]
# 默认：素材 /home/trae/assets/d3d12-photo-game，输出 <repo>/assets
# 依赖：g++（Linux）或已构建的 asset_bake 可执行文件（BAKE_BIN 环境变量）
# =============================================================================
set -euo pipefail

REPO_ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
SRC="${1:-/home/trae/assets/d3d12-photo-game}"
OUT="${2:-${REPO_ROOT}/assets}"
TOOL_DIR="${REPO_ROOT}/tools/asset_bake"
TOOL_BIN="${BAKE_BIN:-${TOOL_DIR}/build/asset_bake}"

if [[ ! -x "${TOOL_BIN}" ]]; then
    echo "[烘焙] 编译 asset_bake（cgltf + stb_image 只进工具，不进游戏 exe）"
    mkdir -p "${TOOL_DIR}/build"
    g++ -std=c++17 -O2 -o "${TOOL_BIN}" "${TOOL_DIR}/main.cpp"
fi

if [[ ! -d "${SRC}/props" ]]; then
    echo "[错误] 素材目录不存在：${SRC}" >&2
    exit 1
fi

mkdir -p "${OUT}/models" "${OUT}/materials" "${OUT}/env"

# ---------------- 道具（6 个，见 render-spec/02 第 13 节） ----------------
PROPS=(
    large_iron_gate
    street_lamp_01
    tree_stump_01
    dead_quiver_trunk
    stone_fire_pit
    wooden_lantern_01
)

for prop in "${PROPS[@]}"; do
    gltf="$(find "${SRC}/props/${prop}" -maxdepth 1 -name '*.gltf' | head -n 1)"
    if [[ -z "${gltf}" ]]; then
        echo "[警告] 找不到 ${prop} 的 glTF，跳过" >&2
        continue
    fi
    echo "[烘焙] 道具 ${prop}"
    "${TOOL_BIN}" model "${gltf}" "${OUT}/models/${prop}" "${prop}"
done

# ---------------- 材质集（3 套） ----------------
# R=AO / G=roughness / B=metallic 三通道合成 ORM（见 asset_bake dds-orm）
bake_material_set() {
    local id="$1"
    local dir="${SRC}/materials/${id}"
    local out="${OUT}/materials/${id}"
    mkdir -p "${out}"
    local color="${dir}/${id}_1K-JPG_Color.jpg"
    local normal="${dir}/${id}_1K-JPG_NormalGL.jpg"
    local rough="${dir}/${id}_1K-JPG_Roughness.jpg"
    local ao="${dir}/${id}_1K-JPG_AmbientOcclusion.jpg"

    "${TOOL_BIN}" dds-color "${color}" "${out}/${id}_basecolor.dds"
    "${TOOL_BIN}" dds-normal "${normal}" "${out}/${id}_normal.dds"
    if [[ -f "${ao}" ]]; then
        "${TOOL_BIN}" dds-orm "${rough}" "${ao}" "-" "${out}/${id}_orm.dds"
    else
        "${TOOL_BIN}" dds-orm "${rough}" "-" "-" "${out}/${id}_orm.dds"
    fi
}

for material in PavingStones070 Wood051 Rock030; do
    echo "[烘焙] 材质集 ${material}"
    bake_material_set "${material}"
done

# 材质库（路径相对 assets 根目录）
cat > "${OUT}/materials/materials.lmat" <<'LMAT'
# 由 tools/bake_assets.sh 生成：地台/方柱/石块用的 PBR 材质集
# flags：1 baseColor / 2 normal / 4 orm / 8 emissive / 16 双面 / 32 透明
[material]
name=PavingStones070
baseColor=1 1 1
metallic=0.0
roughness=1.0
emissive=0 0 0
emissiveScale=0
flags=7
baseColorTex=materials/PavingStones070/PavingStones070_basecolor.dds
normalTex=materials/PavingStones070/PavingStones070_normal.dds
ormTex=materials/PavingStones070/PavingStones070_orm.dds

[material]
name=Wood051
baseColor=1 1 1
metallic=0.0
roughness=1.0
emissive=0 0 0
emissiveScale=0
flags=7
baseColorTex=materials/Wood051/Wood051_basecolor.dds
normalTex=materials/Wood051/Wood051_normal.dds
ormTex=materials/Wood051/Wood051_orm.dds

[material]
name=Rock030
baseColor=1 1 1
metallic=0.0
roughness=1.0
emissive=0 0 0
emissiveScale=0
flags=7
baseColorTex=materials/Rock030/Rock030_basecolor.dds
normalTex=materials/Rock030/Rock030_normal.dds
ormTex=materials/Rock030/Rock030_orm.dds
LMAT

# ---------------- 环境贴图 ----------------
if [[ -f "${SRC}/hdri/moonless_golf_1k.hdr" ]]; then
    cp "${SRC}/hdri/moonless_golf_1k.hdr" "${OUT}/env/moonless_golf_1k.hdr"
    echo "[烘焙] 环境贴图 env/moonless_golf_1k.hdr"
else
    echo "[警告] 缺少 HDRI，运行时会退到程序化夜空" >&2
fi

echo "[完成] 资产已输出到 ${OUT}"
du -sh "${OUT}"
