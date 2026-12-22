#!/usr/bin/env python3
# =============================================================================
# verify_assets.py —— 离线资产校验（P1 的 Linux 侧可验证部分）
# 不启动 D3D12，只校验"烘焙产物是否自洽"：
#   · .lmesh 头/尺寸/part 索引范围/三角形统计
#   · .lmat 引用的贴图是否都存在、flags 是否与实际贴图一致
#   · .dds 是否为 DX10 扩展头、格式在白名单内、数据长度与 mip 链自洽
#   · 预算：显存估算 < 300 MB、draw call 估算 < 40、模型三角形 < 60k
# 退出码：0 全过，1 有硬错误，2 仅有警告
# 用法：tools/verify_assets.py [assets目录]
# =============================================================================
import os
import struct
import sys

ASSETS = sys.argv[1] if len(sys.argv) > 1 else os.path.join(
    os.path.dirname(os.path.dirname(os.path.abspath(__file__))), "assets")

PART_BYTES = 104
VERTEX_BYTES = 68
HEADER_BYTES = 48

DDS_FORMATS = {
    71: ("BC1_UNORM", 8, 4, 4),
    72: ("BC1_UNORM_SRGB", 8, 4, 4),
    83: ("BC5_UNORM", 16, 4, 4),
    29: ("R8G8B8A8_UNORM_SRGB", 4, 1, 1),
    28: ("R8G8B8A8_UNORM", 4, 1, 1),
}

errors = []
warnings = []


def fail(message):
    errors.append(message)


def warn(message):
    warnings.append(message)


def read_lmesh(path):
    with open(path, "rb") as handle:
        data = handle.read()
    if len(data) < HEADER_BYTES or data[0:4] != b"LMSH":
        fail(f"{path}: 缺少 LMSH 头")
        return None
    version, part_count, vertex_count, index_count = struct.unpack_from("<IIII", data, 4)
    bounds = struct.unpack_from("<6f", data, 20)
    material_count = struct.unpack_from("<I", data, 44)[0]
    if version != 1:
        fail(f"{path}: 版本号 {version} != 1")
    expected = HEADER_BYTES + part_count * PART_BYTES + vertex_count * VERTEX_BYTES + index_count * 4
    if expected != len(data):
        fail(f"{path}: 尺寸不符（期望 {expected}，实际 {len(data)}）")
        return None

    parts = []
    for i in range(part_count):
        base = HEADER_BYTES + i * PART_BYTES
        name = data[base:base + 64].split(b"\x00")[0].decode("utf-8", "replace")
        first_index, count, vertex_offset = struct.unpack_from("<III", data, base + 64)
        material = struct.unpack_from("<I", data, base + 100)[0]
        if first_index + count > index_count:
            fail(f"{path}: part {name} 索引越界（{first_index}+{count} > {index_count}）")
        if vertex_offset + 3 > vertex_count:
            fail(f"{path}: part {name} 顶点基址越界（{vertex_offset} >= {vertex_count}）")
        if material >= material_count:
            fail(f"{path}: part {name} 材质索引 {material} 越界（材质数 {material_count}）")
        parts.append({"name": name, "indexCount": count, "material": material})

    # 抽检索引范围
    index_base = HEADER_BYTES + part_count * PART_BYTES + vertex_count * VERTEX_BYTES
    indices = struct.unpack_from("<%dI" % index_count, data, index_base)
    if indices and max(indices) >= vertex_count:
        fail(f"{path}: 索引最大值 {max(indices)} 超过顶点数 {vertex_count}")
    if bounds[0] > bounds[3] or bounds[1] > bounds[4] or bounds[2] > bounds[5]:
        fail(f"{path}: AABB 非法 {bounds}")
    return {
        "path": path,
        "parts": parts,
        "vertices": vertex_count,
        "indices": index_count,
        "materials": material_count,
        "bytes": len(data),
        "bounds": bounds,
    }


def read_lmat(path):
    materials = []
    current = None
    with open(path, "r", encoding="utf-8") as handle:
        for line in handle:
            line = line.strip()
            if not line or line.startswith("#"):
                continue
            if line == "[material]":
                current = {}
                materials.append(current)
                continue
            if current is None or "=" not in line:
                continue
            key, value = line.split("=", 1)
            current[key.strip()] = value.strip()
    return materials


def dds_expected_bytes(fmt, width, height, mips):
    entry = DDS_FORMATS.get(fmt)
    if entry is None:
        return None
    _, block_bytes, block_w, block_h = entry
    total = 0
    for mip in range(mips):
        w = max(1, width >> mip)
        h = max(1, height >> mip)
        blocks_x = (w + block_w - 1) // block_w
        blocks_y = (h + block_h - 1) // block_h
        total += blocks_x * blocks_y * block_bytes
    return total


def read_dds(path):
    with open(path, "rb") as handle:
        data = handle.read()
    if len(data) < 148 or data[0:4] != b"DDS ":
        fail(f"{path}: 不是 DDS 或文件过短")
        return None
    if data[84:88] != b"DX10":
        fail(f"{path}: 不是 DX10 扩展头（运行时 TextureLoader 只认这种）")
        return None
    height, width = struct.unpack_from("<II", data, 12)
    mips = struct.unpack_from("<I", data, 28)[0] or 1
    fmt, dimension, _, array_size, _ = struct.unpack_from("<IIIII", data, 128)
    if fmt not in DDS_FORMATS:
        fail(f"{path}: 不支持的 DXGI 格式 {fmt}")
        return None
    if dimension != 3:
        fail(f"{path}: resourceDimension {dimension} != 3(TEXTURE2D)")
    if array_size != 1:
        fail(f"{path}: arraySize {array_size} != 1")
    expected = dds_expected_bytes(fmt, width, height, mips)
    actual = len(data) - 148
    if expected != actual:
        fail(f"{path}: 像素数据 {actual} 字节，期望 {expected}（{width}x{height}，{mips} mip）")
    max_mips = 1
    size = max(width, height)
    while size > 1:
        size //= 2
        max_mips += 1
    if mips != max_mips:
        warn(f"{path}: mip 数 {mips} != 完整链 {max_mips}")
    return {"path": path, "format": DDS_FORMATS[fmt][0], "bytes": actual, "width": width,
            "height": height, "mips": mips}


def main():
    print(f"资产校验：{ASSETS}")
    if not os.path.isdir(ASSETS):
        fail(f"资产目录不存在：{ASSETS}")
        return report()

    models_dir = os.path.join(ASSETS, "models")
    total_mesh_bytes = 0
    total_texture_bytes = 0
    total_triangles = 0
    total_draw_calls = 0
    model_reports = []

    for model in sorted(os.listdir(models_dir)) if os.path.isdir(models_dir) else []:
        model_dir = os.path.join(models_dir, model)
        if not os.path.isdir(model_dir):
            continue
        mesh_path = os.path.join(model_dir, f"{model}.lmesh")
        mat_path = os.path.join(model_dir, f"{model}.lmat")
        if not os.path.isfile(mesh_path):
            fail(f"缺少 {mesh_path}")
            continue
        if not os.path.isfile(mat_path):
            fail(f"缺少 {mat_path}")
            continue
        mesh = read_lmesh(mesh_path)
        materials = read_lmat(mat_path)
        if mesh is None:
            continue
        if len(materials) != mesh["materials"]:
            fail(f"{model}: .lmat 材质数 {len(materials)} != .lmesh 声明 {mesh['materials']}")
        for material in materials:
            flags = int(material.get("flags", "0"))
            name = material.get("name", "?")
            for key, bit in (("baseColorTex", 1), ("normalTex", 2), ("ormTex", 4),
                             ("emissiveTex", 8)):
                relative = material.get(key, "")
                if (flags & bit) != 0 and not relative:
                    fail(f"{model}/{name}: flags 声明了 {key}，但 .lmat 没写路径")
                if relative:
                    if (flags & bit) == 0:
                        fail(f"{model}/{name}: 有 {key} 路径但 flags 没置位")
                    dds_path = os.path.join(model_dir, relative.replace("/", os.sep))
                    if not os.path.isfile(dds_path):
                        fail(f"{model}/{name}: 贴图缺失 {relative}")
                    else:
                        info = read_dds(dds_path)
                        if info is not None:
                            total_texture_bytes += info["bytes"]
        triangles = mesh["indices"] // 3
        total_triangles += triangles
        total_mesh_bytes += mesh["bytes"]
        total_draw_calls += len(mesh["parts"])
        model_reports.append((model, len(mesh["parts"]), triangles, mesh["bytes"]))
        if triangles > 60000:
            warn(f"{model}: {triangles} 三角形，超出单模型 60k 预算")

    materials_dir = os.path.join(ASSETS, "materials")
    library = os.path.join(materials_dir, "materials.lmat")
    material_sets = 0
    if os.path.isfile(library):
        for material in read_lmat(library):
            material_sets += 1
            flags = int(material.get("flags", "0"))
            name = material.get("name", "?")
            for key, bit in (("baseColorTex", 1), ("normalTex", 2), ("ormTex", 4),
                             ("emissiveTex", 8)):
                relative = material.get(key, "")
                if relative:
                    dds_path = os.path.join(ASSETS, relative.replace("/", os.sep))
                    if not os.path.isfile(dds_path):
                        fail(f"材质库 {name}: 贴图缺失 {relative}")
                    else:
                        info = read_dds(dds_path)
                        if info is not None:
                            total_texture_bytes += info["bytes"]
            if (flags & 7) != 7:
                warn(f"材质库 {name}: flags=0x{flags:X}，不是完整的 baseColor/normal/orm 三件套")
    else:
        fail("缺少 materials/materials.lmat")

    env_dir = os.path.join(ASSETS, "env")
    hdr_bytes = 0
    for name in sorted(os.listdir(env_dir)) if os.path.isdir(env_dir) else []:
        if name.lower().endswith(".hdr"):
            hdr_bytes += os.path.getsize(os.path.join(env_dir, name))
    if hdr_bytes == 0:
        warn("没有 HDRI：运行时会退到程序化夜空")

    # 显存估算（1080p：HDR 8B + LDR 4B + 深度 4B + 后台缓冲 4B×3 + Bloom 4/3 半分辨率 + 阴影 4B）
    width, height = 1920, 1080
    rt_bytes = (width * height * (8 + 4 + 4) + (width // 2) * (height // 2) * 8 * 4 // 3
                + 2048 * 2048 * 4 + width * height * 4 * 3)
    ibl_bytes = 128 * 128 * 6 * 8 + (128 * 128 * 6 * 8 * 4) // 3 + 32 * 32 * 6 * 8
    equirect_bytes = hdr_bytes  # 解码后 half RGBA 与 1k HDR 同量级
    vram = total_texture_bytes + total_mesh_bytes + rt_bytes + ibl_bytes + equirect_bytes

    print()
    for model, parts, triangles, size in model_reports:
        print(f"  {model:<24} part {parts:>2}  三角形 {triangles:>7}  {size / 1024:>8.0f} KB")
    print(f"  {'材质集':<22} {material_sets:>3} 套")
    print()
    print(f"  三角形合计        {total_triangles:>9}")
    print(f"  网格字节          {total_mesh_bytes / 1024:>9.0f} KB")
    print(f"  贴图字节（GPU）   {total_texture_bytes / 1024:>9.0f} KB")
    print(f"  离屏目标（1080p） {rt_bytes / 1024 / 1024:>9.1f} MB")
    print(f"  显存估算          {vram / 1024 / 1024:>9.1f} MB（预算 300 MB）")
    print(f"  draw call 估算    {total_draw_calls + 6:>9}（道具 part + 地标/光圈/角色，预算 40）")

    if vram > 300 * 1024 * 1024:
        fail(f"显存估算 {vram / 1024 / 1024:.1f} MB 超过 300 MB 预算")
    if total_draw_calls + 6 > 40:
        fail(f"draw call 估算 {total_draw_calls + 6} 超过 40")
    if total_triangles > 200000:
        fail(f"三角形总数 {total_triangles} 超过 200k 预算")
    return report()


def report():
    print()
    for message in warnings:
        print(f"[警告] {message}")
    for message in errors:
        print(f"[错误] {message}")
    if errors:
        print(f"\n结果：失败（{len(errors)} 个错误，{len(warnings)} 个警告）")
        return 1
    print(f"结果：通过（{len(warnings)} 个警告）")
    return 0 if not warnings else 2


if __name__ == "__main__":
    sys.exit(main())
