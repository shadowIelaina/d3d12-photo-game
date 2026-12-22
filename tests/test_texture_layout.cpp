// =============================================================================
// test_texture_layout.cpp —— v0.3.2：贴图 mip 上传布局的对齐规则
//
// 这一组用例守的是 v0.3.1 的真实事故：D3D12 要求
//   · D3D12_PLACED_SUBRESOURCE_FOOTPRINT.RowPitch 只需 256 对齐；
//   · Offset 必须 512 对齐（D3D12_TEXTURE_DATA_PLACEMENT_ALIGNMENT）。
// 小 mip（4×4 及以下）行宽 8 字节 → RowPitch 变 256，若偏移按 256 累加，
// 之后每个 mip 都会落在 256 的奇数倍上，Close() 返回 E_INVALIDARG。
// =============================================================================
#include <cstdio>
#include <vector>

#include "TestFramework.h"
#include "TextureLayout.h"

using namespace lantern::gfx;

namespace {

// BC1 / BC4 / BC7 都是 4×4 块；BC1/BC4 是 8 字节，BC7/BC5 是 16 字节
constexpr uint32_t kBC1Bytes = 8;
constexpr uint32_t kRGBA8Bytes = 4;

// 完整 mip 链：1024 → 1 共 11 级
constexpr uint32_t kMips1024 = 11;

void CheckAligned(const std::vector<MipPlacement>& layout, const char* what) {
    for (size_t mip = 0; mip < layout.size(); ++mip) {
        const MipPlacement& item = layout[mip];
        CHECK(item.offset % kTextureDataPlacementAlignment == 0);
        CHECK(item.rowPitch % kTextureDataPitchAlignment == 0);
        CHECK(item.rowBytes <= item.rowPitch);
        CHECK(item.bytes == static_cast<uint64_t>(item.rowPitch) * item.rows);
        if (item.offset % kTextureDataPlacementAlignment != 0) {
            std::printf("    [%s] mip %zu 的 offset = %llu 不是 512 的整数倍\n", what, mip,
                        static_cast<unsigned long long>(item.offset));
        }
    }
}

} // namespace

TEST_CASE(贴图布局_BC1完整mip链的偏移全部512对齐) {
    std::vector<MipPlacement> layout;
    uint64_t totalBytes = 0;
    CHECK(BuildMipPlacements(kBC1Bytes, 4, 4, 1024, 1024, kMips1024, layout, totalBytes));
    CHECK(layout.size() == kMips1024);
    CHECK(totalBytes % kTextureDataPlacementAlignment == 0);
    CheckAligned(layout, "BC1 1024");

    // mip0：1024/4 = 256 块 × 8 字节 = 2048 行宽，256 行
    CHECK(layout[0].rowBytes == 2048);
    CHECK(layout[0].rowPitch == 2048);
    CHECK(layout[0].rows == 256);
    CHECK(layout[0].offset == 0);

    // 小 mip：4×4 及以下行宽只有 8 字节，RowPitch 被抬到 256
    CHECK(layout[9].rowBytes == 8);
    CHECK(layout[9].rowPitch == 256);
    CHECK(layout[10].rowBytes == 8);
    CHECK(layout[10].rowPitch == 256);
    std::printf("    1024² BC1 共 %u mip，staging %llu 字节，mip10 offset = %llu\n", kMips1024,
                static_cast<unsigned long long>(totalBytes),
                static_cast<unsigned long long>(layout[10].offset));
}

TEST_CASE(贴图布局_朴素256累加会踩到512不对齐的坑) {
    // 复现 v0.3.1 的算法：offset 直接按 rowPitch(256) 累加
    uint64_t naive = 0;
    uint64_t badCount = 0;
    for (uint32_t mip = 0; mip < kMips1024; ++mip) {
        const uint32_t w = 1024u >> mip > 0 ? 1024u >> mip : 1u;
        const uint32_t h = 1024u >> mip > 0 ? 1024u >> mip : 1u;
        const uint32_t rowBytes = ((w + 3) / 4) * kBC1Bytes;
        const uint32_t rows = (h + 3) / 4;
        const uint32_t rowPitch = (rowBytes + 255u) / 256u * 256u;
        if (naive % kTextureDataPlacementAlignment != 0) ++badCount;
        naive += static_cast<uint64_t>(rowPitch) * rows;
    }
    // 至少最后几级小 mip 会落在 256 的奇数倍上 —— 这就是 Close() 报 E_INVALIDARG 的原因
    CHECK(badCount > 0);
    std::printf("    朴素累加：%llu 个 mip 的 offset 不是 512 对齐（共 %u 级）\n",
                static_cast<unsigned long long>(badCount), kMips1024);

    // 换成 BuildMipPlacements 后一个都不剩
    std::vector<MipPlacement> layout;
    uint64_t totalBytes = 0;
    CHECK(BuildMipPlacements(kBC1Bytes, 4, 4, 1024, 1024, kMips1024, layout, totalBytes));
    uint64_t stillBad = 0;
    for (const MipPlacement& item : layout) {
        if (item.offset % kTextureDataPlacementAlignment != 0) ++stillBad;
    }
    CHECK(stillBad == 0);
}

TEST_CASE(贴图布局_512BC4与RGBA8也对齐) {
    std::vector<MipPlacement> bc4;
    uint64_t bc4Total = 0;
    CHECK(BuildMipPlacements(kBC1Bytes, 4, 4, 512, 512, 10, bc4, bc4Total));
    CHECK(bc4.size() == 10);
    CheckAligned(bc4, "BC4 512");

    std::vector<MipPlacement> rgba;
    uint64_t rgbaTotal = 0;
    CHECK(BuildMipPlacements(kRGBA8Bytes, 1, 1, 512, 512, 10, rgba, rgbaTotal));
    CheckAligned(rgba, "RGBA8 512");
    CHECK(rgba[0].rowBytes == 512u * 4u);
    CHECK(rgba[0].rowPitch == 2048);
    std::printf("    BC4 512 staging %llu 字节；RGBA8 512 staging %llu 字节\n",
                static_cast<unsigned long long>(bc4Total),
                static_cast<unsigned long long>(rgbaTotal));
}

TEST_CASE(贴图布局_staging大于等于紧排像素与自身体积) {
    std::vector<MipPlacement> layout;
    uint64_t totalBytes = 0;
    CHECK(BuildMipPlacements(kBC1Bytes, 4, 4, 1024, 1024, kMips1024, layout, totalBytes));

    uint64_t tight = 0;
    uint64_t occupied = 0;
    for (const MipPlacement& item : layout) {
        tight += static_cast<uint64_t>(item.rowBytes) * item.rows;
        occupied += item.bytes;
    }
    CHECK(totalBytes >= occupied);  // 末尾还有 512 对齐的余量
    CHECK(occupied >= tight);       // 行对齐只会让占用变大
    // 1054 KB 级：和 verify_assets.py 报的"贴图字节"口径一致（对齐后）
    std::printf("    1024² BC1：紧排 %llu，占用 %llu，staging %llu\n",
                static_cast<unsigned long long>(tight),
                static_cast<unsigned long long>(occupied),
                static_cast<unsigned long long>(totalBytes));
}

TEST_CASE(贴图布局_非法参数返回失败) {
    std::vector<MipPlacement> layout;
    uint64_t totalBytes = 0;
    CHECK(!BuildMipPlacements(kBC1Bytes, 4, 4, 0, 1024, 11, layout, totalBytes));
    CHECK(!BuildMipPlacements(kBC1Bytes, 4, 4, 1024, 0, 11, layout, totalBytes));
    CHECK(!BuildMipPlacements(kBC1Bytes, 4, 4, 1024, 1024, 0, layout, totalBytes));
    CHECK(!BuildMipPlacements(0, 4, 4, 1024, 1024, 11, layout, totalBytes));
    CHECK(layout.empty());
    CHECK(totalBytes == 0);
}
