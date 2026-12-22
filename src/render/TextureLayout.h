#pragma once
// =============================================================================
// TextureLayout.h —— 贴图 mip 链摆进上传缓冲时的偏移/行宽计算（纯算术，无 D3D12）
//
// 为什么单独拆出来：v0.3.1 在用户机器上初始化就 Close() 返回 E_INVALIDARG，
// 根因是 D3D12 对 D3D12_PLACED_SUBRESOURCE_FOOTPRINT 的两条硬要求被踩了：
//   · RowPitch 只需 256 对齐（D3D12_TEXTURE_DATA_PITCH_ALIGNMENT）；
//   · **Offset 必须 512 对齐**（D3D12_TEXTURE_DATA_PLACEMENT_ALIGNMENT）。
// 4×4 及以下的小 mip 行宽只有 8 字节，RowPitch 对齐后是 256；如果 offsets
// 直接按 256 的倍数累加，后面每个 mip 都会落在 256 的奇数倍上 → 非法。
//
// 这段逻辑不依赖任何 Windows 头，因此可以在 Linux 上直接单元测试
// （tests/test_texture_layout.cpp），把"对齐"这件事变成 CI 能拦的回归。
// =============================================================================
#include <cstdint>
#include <vector>

namespace lantern {
namespace gfx {

constexpr uint32_t kTextureDataPitchAlignment = 256;      // RowPitch 对齐
constexpr uint32_t kTextureDataPlacementAlignment = 512;  // footprint.Offset 对齐

// 一个 mip 在上传缓冲里的摆放
struct MipPlacement {
    uint64_t offset = 0;   // 缓冲内字节偏移（512 对齐）
    uint32_t rowPitch = 0; // 对齐后的行宽（256 对齐）
    uint32_t rowBytes = 0; // 真实行字节（未对齐）
    uint32_t rows = 0;     // 块行数（BC 格式按 4 像素一块）
    uint32_t width = 0;
    uint32_t height = 0;
    uint64_t bytes = 0;    // rowPitch * rows
};

inline uint64_t AlignUp64(uint64_t value, uint64_t alignment) {
    return alignment == 0 ? value : (value + alignment - 1) / alignment * alignment;
}

// 计算 mip 链的摆放。blockWidth/blockHeight/blockBytes 由 DXGI 格式决定
// （BC1/BC4 = 4/4/8，BC5/BC7 = 4/4/16，R16G16B16A16_FLOAT = 1/1/8，RGBA8 = 1/1/4）。
// out 为空、totalBytes 为 0 表示参数非法。
inline bool BuildMipPlacements(uint32_t blockBytes, uint32_t blockWidth, uint32_t blockHeight,
                               uint32_t width, uint32_t height, uint32_t mips,
                               std::vector<MipPlacement>& out, uint64_t& totalBytes) {
    out.clear();
    totalBytes = 0;
    if (blockBytes == 0 || blockWidth == 0 || blockHeight == 0) return false;
    if (width == 0 || height == 0 || mips == 0) return false;

    out.reserve(mips);
    uint64_t cursor = 0;
    for (uint32_t mip = 0; mip < mips; ++mip) {
        const uint32_t w = (width >> mip) > 0 ? (width >> mip) : 1;
        const uint32_t h = (height >> mip) > 0 ? (height >> mip) : 1;
        const uint32_t blocksX = (w + blockWidth - 1) / blockWidth;
        const uint32_t rows = (h + blockHeight - 1) / blockHeight;
        const uint32_t rowBytes = blocksX * blockBytes;
        if (rowBytes == 0 || rows == 0) return false;

        MipPlacement placement;
        // 关键：每个 mip 的起点都重新对齐到 512，而不是累加上一个 mip 的 256 倍数
        placement.offset = AlignUp64(cursor, kTextureDataPlacementAlignment);
        placement.rowPitch =
            static_cast<uint32_t>(AlignUp64(rowBytes, kTextureDataPitchAlignment));
        placement.rowBytes = rowBytes;
        placement.rows = rows;
        placement.width = w;
        placement.height = h;
        placement.bytes = static_cast<uint64_t>(placement.rowPitch) * rows;
        cursor = placement.offset + placement.bytes;
        out.push_back(placement);
    }
    totalBytes = AlignUp64(cursor, kTextureDataPlacementAlignment);
    return true;
}

} // namespace gfx
} // namespace lantern
