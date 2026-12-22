// =============================================================================
// TextureLoader.cpp —— DDS（DX10 头）与 Radiance HDR 的读取与上传
// =============================================================================
#if defined(_WIN32)

#include "TextureLoader.h"

#include <cmath>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <new>

#include "../TextureLayout.h"

namespace lantern {
namespace gfx {
namespace {

constexpr UINT kDdsMagic = 0x20534444;  // "DDS "

UINT ReadU32(const std::vector<uint8_t>& bytes, size_t offset) {
    if (offset + 4 > bytes.size()) return 0;
    return static_cast<UINT>(bytes[offset]) | (static_cast<UINT>(bytes[offset + 1]) << 8) |
           (static_cast<UINT>(bytes[offset + 2]) << 16) |
           (static_cast<UINT>(bytes[offset + 3]) << 24);
}

bool ReadFileBytes(const std::string& path, std::vector<uint8_t>& out) {
    std::ifstream file(path.c_str(), std::ios::binary);
    if (!file) return false;
    file.seekg(0, std::ios::end);
    const std::streamoff size = file.tellg();
    if (size <= 0) return false;
    file.seekg(0, std::ios::beg);
    out.resize(static_cast<size_t>(size));
    file.read(reinterpret_cast<char*>(out.data()), size);
    return file.good() || file.eof();
}

// 计算某个 mip 的（未对齐）行字节数与行数
// 把 DXGI 格式换算成块参数，再交给 TextureLayout.h 的纯算术实现
bool BuildMipLayout(DXGI_FORMAT format, UINT width, UINT height, UINT mips,
                    std::vector<MipPlacement>& out, uint64_t& totalBytes) {
    if (format == DXGI_FORMAT_UNKNOWN) return false;
    UINT blockWidth = 1;
    UINT blockHeight = 1;
    UINT blockBytes = 4;
    FormatBlockSize(format, blockWidth, blockHeight, blockBytes);
    return BuildMipPlacements(blockBytes, blockWidth, blockHeight, width, height, mips, out,
                              totalBytes);
}

// 文件里紧排（无行对齐）的总字节数：DDS 的像素段通常就是这么存的
UINT64 TightPixelBytes(const std::vector<UINT>& rows, const std::vector<UINT64>& rowBytes) {
    UINT64 total = 0;
    for (size_t mip = 0; mip < rows.size() && mip < rowBytes.size(); ++mip) {
        total += rowBytes[mip] * rows[mip];
    }
    return total;
}

// v0.3.3：拿 D3D12 自己算出来的 footprint 逐字段校验。
// 这些正是"录制时看不出、Close() 才返回 E_INVALIDARG"的硬要求，全部提前拦。
bool ValidateApiFootprints(const D3D12_RESOURCE_DESC& resourceDesc,
                           const std::vector<D3D12_PLACED_SUBRESOURCE_FOOTPRINT>& layout,
                           const std::vector<UINT>& rows, const std::vector<UINT64>& rowBytes,
                           UINT64 stagingBytes, UINT64 filePixelBytes, std::string& error) {
    const UINT mips = static_cast<UINT>(layout.size());
    if (mips == 0 || rows.size() != mips || rowBytes.size() != mips) {
        error = "mip 数与输出数组长度不一致";
        return false;
    }
    if (resourceDesc.MipLevels < mips) {
        error = "资源只创建了 " + std::to_string(resourceDesc.MipLevels) +
                " 级 mip，却要拷贝 " + std::to_string(mips) + " 个子资源";
        return false;
    }
    UINT64 tight = 0;
    for (UINT mip = 0; mip < mips; ++mip) {
        const D3D12_PLACED_SUBRESOURCE_FOOTPRINT& item = layout[mip];
        const auto& fp = item.Footprint;
        const UINT mipWidth = resourceDesc.Width >> mip > 0 ? static_cast<UINT>(resourceDesc.Width >> mip) : 1;
        const UINT mipHeight = resourceDesc.Height >> mip > 0 ? resourceDesc.Height >> mip : 1;
        if (fp.Format != resourceDesc.Format) {
            error = "mip " + std::to_string(mip) + " 的 footprint 格式（" +
                    std::to_string(static_cast<int>(fp.Format)) + "）与资源格式（" +
                    std::to_string(static_cast<int>(resourceDesc.Format)) + "）不一致";
            return false;
        }
        if (fp.Width == 0 || fp.Height == 0 || fp.Depth == 0) {
            error = "mip " + std::to_string(mip) + " 的 footprint 尺寸为 0";
            return false;
        }
        // v0.3.5 修复：块压缩格式（BC1/BC4/BC5/BC7）的 footprint 是按 4×4 块对齐后的尺寸。
        // 1024² 纹理的第 9 级是 2×2、第 10 级是 1×1，但 footprint 必然是 4×4，这是合法的。
        // v0.3.3/v0.3.4 直接拿 footprint 和 mip 尺寸比，把 34 张贴图全部判成错误丢掉。
        // 改成与"按块对齐后的期望尺寸"比较：既放过合法值，也仍能抓住真正的越界。
        UINT blockWidth = 1;
        UINT blockHeight = 1;
        UINT blockBytes = 4;
        FormatBlockSize(resourceDesc.Format, blockWidth, blockHeight, blockBytes);
        const UINT expectWidth = AlignTo(mipWidth, blockWidth);
        const UINT expectHeight = AlignTo(mipHeight, blockHeight);
        if (fp.Width > expectWidth || fp.Height > expectHeight) {
            error = "mip " + std::to_string(mip) + " 的 footprint " + std::to_string(fp.Width) +
                    "x" + std::to_string(fp.Height) + " 超出该级纹理 " +
                    std::to_string(mipWidth) + "x" + std::to_string(mipHeight) + "（块对齐后上限 " +
                    std::to_string(expectWidth) + "x" + std::to_string(expectHeight) + "）";
            return false;
        }
        if (item.Offset % D3D12_TEXTURE_DATA_PLACEMENT_ALIGNMENT != 0) {
            error = "mip " + std::to_string(mip) + " 的 Offset（" + std::to_string(item.Offset) +
                    "）不是 512 的整数倍";
            return false;
        }
        if (fp.RowPitch % D3D12_TEXTURE_DATA_PITCH_ALIGNMENT != 0) {
            error = "mip " + std::to_string(mip) + " 的 RowPitch（" +
                    std::to_string(fp.RowPitch) + "）不是 256 的整数倍";
            return false;
        }
        if (rowBytes[mip] > fp.RowPitch) {
            error = "mip " + std::to_string(mip) + " 的行字节超过 RowPitch";
            return false;
        }
        if (item.Offset + static_cast<UINT64>(fp.RowPitch) * rows[mip] > stagingBytes) {
            error = "mip " + std::to_string(mip) + " 超出 staging 缓冲";
            return false;
        }
        tight += rowBytes[mip] * rows[mip];
    }
    if (filePixelBytes < tight) {
        error = "DDS 像素数据不足（文件 " + std::to_string(filePixelBytes) + " 字节，需要 " +
                std::to_string(tight) + " 字节）";
        return false;
    }
    return true;
}

} // namespace

std::string TextureLoader::ResolvePath(const std::string& relativePath) const {
    std::string path = relativePath;
    for (char& c : path) {
        if (c == '/') c = '\\';
    }
    if (root_.empty()) return path;
    if (path.size() > 1 && path[1] == ':') return path;  // 已经是绝对路径
    return root_ + "\\" + path;
}

void TextureLoader::InitDefaults(GfxDevice& gfx) {
    // 16 白底、17 平法线(128,128,255)、18 默认 ORM(255,128,0)、19 黑自发光
    defaults_[0] = CreateSolid(gfx, 255, 255, 255, 255, "default_basecolor",
                               kSrvDefaultMaterial + 0);
    defaults_[1] = CreateSolid(gfx, 128, 128, 255, 255, "default_normal",
                               kSrvDefaultMaterial + 1);
    defaults_[2] = CreateSolid(gfx, 255, 128, 0, 255, "default_orm", kSrvDefaultMaterial + 2);
    defaults_[3] = CreateSolid(gfx, 0, 0, 0, 255, "default_emissive", kSrvDefaultMaterial + 3);
    log::Info("默认材质贴图创建完成：白/平法线/ORM/黑自发光（SRV %u..%u）", kSrvDefaultMaterial,
              kSrvDefaultMaterial + 3);
}

TextureResource TextureLoader::CreateSolid(GfxDevice& gfx, UINT r, UINT g, UINT b, UINT a,
                                           const char* debugName, UINT srvIndex) {
    TextureResource texture;
    texture.format = DXGI_FORMAT_R8G8B8A8_UNORM;
    texture.width = 1;
    texture.height = 1;
    texture.debugName = debugName;
    texture.bytes = 4;

    const uint8_t pixel[4] = {static_cast<uint8_t>(r), static_cast<uint8_t>(g),
                              static_cast<uint8_t>(b), static_cast<uint8_t>(a)};
    const D3D12_RESOURCE_DESC desc =
        Texture2DDesc(1, 1, texture.format, D3D12_RESOURCE_FLAG_NONE);
    const D3D12_HEAP_PROPERTIES heap = HeapProps(D3D12_HEAP_TYPE_DEFAULT);
    ThrowIfFailed(gfx.Device()->CreateCommittedResource(
                      &heap, D3D12_HEAP_FLAG_NONE, &desc, D3D12_RESOURCE_STATE_COPY_DEST, nullptr,
                      IID_PPV_ARGS(&texture.resource)),
                  "CreateCommittedResource(DefaultTexture)");

    ComPtr<ID3D12Resource> staging;
    // staging 必须容得下"一行 = RowPitch(256) 字节"，不是 4 字节：
    // 1×1 的 footprint 也要 256 字节的行宽（并且整体 512 对齐）
    const UINT64 stagingBytes = AlignUp64(D3D12_TEXTURE_DATA_PITCH_ALIGNMENT,
                                         D3D12_TEXTURE_DATA_PLACEMENT_ALIGNMENT);
    const D3D12_RESOURCE_DESC stagingDesc = BufferDesc(stagingBytes);
    const D3D12_HEAP_PROPERTIES uploadHeap = HeapProps(D3D12_HEAP_TYPE_UPLOAD);
    ThrowIfFailed(gfx.Device()->CreateCommittedResource(
                      &uploadHeap, D3D12_HEAP_FLAG_NONE, &stagingDesc,
                      D3D12_RESOURCE_STATE_GENERIC_READ, nullptr, IID_PPV_ARGS(&staging)),
                  "CreateCommittedResource(DefaultTextureStaging)");
    void* mapped = nullptr;
    ThrowIfFailed(staging->Map(0, nullptr, &mapped), "Map(DefaultTexture)");
    std::memset(mapped, 0, static_cast<size_t>(stagingBytes));
    std::memcpy(mapped, pixel, 4);
    staging->Unmap(0, nullptr);

    gfx.Immediate([&](ID3D12GraphicsCommandList* list) {
        D3D12_TEXTURE_COPY_LOCATION dst{};
        dst.pResource = texture.resource.Get();
        dst.Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
        dst.SubresourceIndex = 0;
        D3D12_TEXTURE_COPY_LOCATION src{};
        src.pResource = staging.Get();
        src.Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT;
        src.PlacedFootprint.Offset = 0;
        src.PlacedFootprint.Footprint.Format = texture.format;
        src.PlacedFootprint.Footprint.Width = 1;
        src.PlacedFootprint.Footprint.Height = 1;
        src.PlacedFootprint.Footprint.Depth = 1;
        src.PlacedFootprint.Footprint.RowPitch = D3D12_TEXTURE_DATA_PITCH_ALIGNMENT;
        log::Info("  默认贴图上传：%s（1x1，offset=0，rowPitch=%u，格式 %d，staging=%llu B，"
                  "SRV %u）",
                  debugName, D3D12_TEXTURE_DATA_PITCH_ALIGNMENT, static_cast<int>(texture.format),
                  static_cast<unsigned long long>(stagingBytes), srvIndex);
        list->CopyTextureRegion(&dst, 0, 0, 0, &src, nullptr);
        const D3D12_RESOURCE_BARRIER barrier = TransitionBarrier(
            texture.resource.Get(), D3D12_RESOURCE_STATE_COPY_DEST,
            D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);
        list->ResourceBarrier(1, &barrier);
    });

    gfx.WriteSrvTexture2D(texture.resource.Get(), texture.format, 1, srvIndex);
    texture.bytes = 4;
    return texture;
}

const TextureResource* TextureLoader::LoadDds(GfxDevice& gfx, const std::string& relativePath) {
    const std::string path = ResolvePath(relativePath);
    std::vector<uint8_t> bytes;
    if (!ReadFileBytes(path, bytes)) {
        log::Warn("贴图不存在或无法读取：%s（材质退默认贴图）", path.c_str());
        return nullptr;
    }
    if (bytes.size() < 148 || ReadU32(bytes, 0) != kDdsMagic) {
        log::Warn("不是合法 DDS：%s", path.c_str());
        return nullptr;
    }
    const UINT height = ReadU32(bytes, 12);
    const UINT width = ReadU32(bytes, 16);
    UINT mips = ReadU32(bytes, 28);
    if (mips == 0) mips = 1;
    if (ReadU32(bytes, 84) != 0x30315844 /* "DX10" */) {
        log::Warn("DDS 不是 DX10 扩展头（贴图烘焙请用 texconv 默认输出）：%s", path.c_str());
        return nullptr;
    }
    const UINT dxgiFormat = ReadU32(bytes, 128);
    const UINT arraySize = ReadU32(bytes, 140);
    if (arraySize > 1) {
        log::Warn("DDS 是数组纹理（arraySize=%u），材质贴图只支持 2D：%s", arraySize, path.c_str());
        return nullptr;
    }
    return UploadDds(gfx, path, bytes);
}

TextureResource* TextureLoader::UploadDds(GfxDevice& gfx, const std::string& path,
                                          const std::vector<uint8_t>& fileBytes) {
    const UINT height = ReadU32(fileBytes, 12);
    const UINT width = ReadU32(fileBytes, 16);
    UINT mips = ReadU32(fileBytes, 28);
    if (mips == 0) mips = 1;
    const DXGI_FORMAT format = static_cast<DXGI_FORMAT>(ReadU32(fileBytes, 128));
    const size_t dataOffset = 148;
    log::Info("DDS 头：%s（%ux%u，格式 %d，%u mip，文件 %llu 字节，像素段偏移 %zu）", path.c_str(),
              width, height, static_cast<int>(format), mips,
              static_cast<unsigned long long>(fileBytes.size()), dataOffset);
    if (width == 0 || height == 0 || fileBytes.size() <= dataOffset) {
        log::Error("贴图校验失败，跳过该资产：%s（DDS 头部尺寸异常：%ux%u，%zu 字节）", path.c_str(),
                   width, height, fileBytes.size());
        ++rejectedCount_;
        return nullptr;
    }

    // =====================================================================
    // v0.3.3：布局与 footprint 全部由 D3D12 自己算（GetCopyableFootprints），
    // 不再手算 Width/Height/Format/RowPitch。手算版本只用于交叉校验与单元测试，
    // 两边不一致就 WARNING 并把两套数值都打出来。
    // =====================================================================
    const D3D12_RESOURCE_DESC resourceDesc =
        Texture2DDesc(width, height, format, mips, 1, D3D12_RESOURCE_FLAG_NONE);

    std::vector<D3D12_PLACED_SUBRESOURCE_FOOTPRINT> apiLayout(mips);
    std::vector<UINT> apiRows(mips, 0);
    std::vector<UINT64> apiRowBytes(mips, 0);
    UINT64 apiTotalBytes = 0;
    gfx.Device()->GetCopyableFootprints(&resourceDesc, 0, mips, 0, apiLayout.data(), apiRows.data(),
                                        apiRowBytes.data(), &apiTotalBytes);
    const uint64_t stagingBytes =
        AlignUp64(apiTotalBytes, D3D12_TEXTURE_DATA_PLACEMENT_ALIGNMENT);
    log::Info("  GetCopyableFootprints：%u 个子资源，总计 %llu 字节，staging 取 %llu（512 对齐）", mips,
              static_cast<unsigned long long>(apiTotalBytes),
              static_cast<unsigned long long>(stagingBytes));

    // ---- 交叉校验：手算 vs D3D12（不一致只告警，一律以 D3D12 为准）----
    {
        std::vector<MipPlacement> ownLayout;
        uint64_t ownTotal = 0;
        if (!BuildMipLayout(format, width, height, mips, ownLayout, ownTotal)) {
            log::Warn("  手算布局失败（格式 %d），完全以 GetCopyableFootprints 为准",
                      static_cast<int>(format));
        } else {
            for (size_t mip = 0; mip < ownLayout.size() && mip < apiLayout.size(); ++mip) {
                const MipPlacement& own = ownLayout[mip];
                const D3D12_PLACED_SUBRESOURCE_FOOTPRINT& api = apiLayout[mip];
                if (own.offset != api.Offset || own.rowPitch != api.Footprint.RowPitch ||
                    own.rows != apiRows[mip] || own.rowBytes != apiRowBytes[mip] ||
                    own.width != api.Footprint.Width || own.height != api.Footprint.Height) {
                    log::Warn("  布局不一致（mip %zu）：手算 offset %llu / rowPitch %u / rows %u / "
                              "rowBytes %llu / %ux%u；D3D12 offset %llu / rowPitch %u / rows %u / "
                              "rowBytes %llu / %ux%u —— 以 D3D12 为准",
                              mip, static_cast<unsigned long long>(own.offset), own.rowPitch,
                              own.rows, static_cast<unsigned long long>(own.rowBytes), own.width,
                              own.height, static_cast<unsigned long long>(api.Offset),
                              api.Footprint.RowPitch, apiRows[mip],
                              static_cast<unsigned long long>(apiRowBytes[mip]),
                              api.Footprint.Width, api.Footprint.Height);
                }
            }
        }
    }

    // ---- 逐字段校验（格式 / 子资源数 / 尺寸 / 对齐 / 缓冲大小）----
    const UINT64 filePixelBytes = fileBytes.size() - dataOffset;
    std::string layoutError;
    if (!ValidateApiFootprints(resourceDesc, apiLayout, apiRows, apiRowBytes, stagingBytes,
                               filePixelBytes, layoutError)) {
        log::Error("贴图校验失败，跳过该资产：%s：%s", path.c_str(), layoutError.c_str());
        ++rejectedCount_;
        return nullptr;
    }
    for (UINT mip = 0; mip < mips; ++mip) {
        const auto& fp = apiLayout[mip].Footprint;
        log::Info("  footprint mip %u/%u：texel %ux%ux%u，format %d，RowPitch %u，rows %u，"
                  "rowBytes %llu，offset %llu（512 对齐 %s）",
                  mip, mips, fp.Width, fp.Height, fp.Depth, static_cast<int>(fp.Format),
                  fp.RowPitch, apiRows[mip],
                  static_cast<unsigned long long>(apiRowBytes[mip]),
                  static_cast<unsigned long long>(apiLayout[mip].Offset),
                  apiLayout[mip].Offset % D3D12_TEXTURE_DATA_PLACEMENT_ALIGNMENT == 0 ? "是" : "否");
    }
    log::Info("  贴图总字节：staging %llu（512 对齐），文件像素段 %llu，紧排需求 %llu",
              static_cast<unsigned long long>(stagingBytes),
              static_cast<unsigned long long>(filePixelBytes),
              static_cast<unsigned long long>(TightPixelBytes(apiRows, apiRowBytes)));

    auto* texture = new TextureResource();
    texture->format = format;
    texture->width = width;
    texture->height = height;
    texture->mips = mips;
    texture->debugName = path;

    const D3D12_HEAP_PROPERTIES heap = HeapProps(D3D12_HEAP_TYPE_DEFAULT);
    ThrowIfFailed(gfx.Device()->CreateCommittedResource(
                      &heap, D3D12_HEAP_FLAG_NONE, &resourceDesc,
                      D3D12_RESOURCE_STATE_COPY_DEST, nullptr, IID_PPV_ARGS(&texture->resource)),
                  "CreateCommittedResource(Texture)");
    {
        // 创建后把真实描述打出来：format / mip / array / dimension 是否与预期一致，
        // 一眼就能看出来（上一版缺的就是这条证据）
        const D3D12_RESOURCE_DESC created = texture->resource->GetDesc();
        log::Info("  纹理资源描述：Dimension %d，Format %d，%llux%u，MipLevels %u，"
                  "DepthOrArraySize %u，SampleDesc %u/%u，Flags 0x%X",
                  static_cast<int>(created.Dimension), static_cast<int>(created.Format),
                  static_cast<unsigned long long>(created.Width), created.Height,
                  created.MipLevels, created.DepthOrArraySize, created.SampleDesc.Count,
                  created.SampleDesc.Quality, static_cast<unsigned>(created.Flags));
        if (created.Format != resourceDesc.Format || created.MipLevels < mips) {
            log::Error("贴图校验失败，跳过该资产：%s（创建出来的资源与请求不一致：Format %d vs %d，"
                       "MipLevels %u vs %u）",
                       path.c_str(), static_cast<int>(created.Format),
                       static_cast<int>(resourceDesc.Format), created.MipLevels, mips);
            texture->resource.Reset();
            delete texture;
            ++rejectedCount_;
            return nullptr;
        }
    }

    // 上传暂存：大小直接用 GetCopyableFootprints 的 totalBytes
    ComPtr<ID3D12Resource> staging;
    const D3D12_RESOURCE_DESC stagingDesc = BufferDesc(stagingBytes);
    const D3D12_HEAP_PROPERTIES uploadHeap = HeapProps(D3D12_HEAP_TYPE_UPLOAD);
    ThrowIfFailed(gfx.Device()->CreateCommittedResource(
                      &uploadHeap, D3D12_HEAP_FLAG_NONE, &stagingDesc,
                      D3D12_RESOURCE_STATE_GENERIC_READ, nullptr, IID_PPV_ARGS(&staging)),
                  "CreateCommittedResource(TextureStaging)");
    void* mapped = nullptr;
    ThrowIfFailed(staging->Map(0, nullptr, &mapped), "Map(TextureStaging)");
    std::memset(mapped, 0, static_cast<size_t>(stagingBytes));

    // 文件像素段是紧排的：按 D3D12 给的 rows / rowBytes 逐行搬到它指定的 offset / RowPitch
    const uint8_t* src = fileBytes.data() + dataOffset;
    UINT64 sourceCursor = 0;
    for (UINT mip = 0; mip < mips; ++mip) {
        for (UINT row = 0; row < apiRows[mip]; ++row) {
            std::memcpy(static_cast<uint8_t*>(mapped) + apiLayout[mip].Offset +
                            static_cast<UINT64>(row) * apiLayout[mip].Footprint.RowPitch,
                        src + sourceCursor, static_cast<size_t>(apiRowBytes[mip]));
            sourceCursor += apiRowBytes[mip];
        }
    }
    staging->Unmap(0, nullptr);

    gfx.Immediate([&](ID3D12GraphicsCommandList* list) {
        UINT copied = 0;
        for (UINT mip = 0; mip < mips; ++mip) {
            const D3D12_PLACED_SUBRESOURCE_FOOTPRINT& item = apiLayout[mip];
            // 提交前最后一道自检（资源侧与 footprint 侧必须完全一致）
            if (mip >= resourceDesc.MipLevels ||
                item.Footprint.Format != resourceDesc.Format ||
                item.Footprint.RowPitch == 0 ||
                item.Offset % D3D12_TEXTURE_DATA_PLACEMENT_ALIGNMENT != 0 ||
                item.Footprint.RowPitch % D3D12_TEXTURE_DATA_PITCH_ALIGNMENT != 0) {
                log::Error("内部错误：mip %u 的拷贝描述在提交时仍不合法（format %d vs %d，"
                           "offset %llu，rowPitch %u），已跳过后续 mip：%s",
                           mip, static_cast<int>(item.Footprint.Format),
                           static_cast<int>(resourceDesc.Format),
                           static_cast<unsigned long long>(item.Offset),
                           item.Footprint.RowPitch, path.c_str());
                break;
            }

            D3D12_TEXTURE_COPY_LOCATION dst{};
            dst.pResource = texture->resource.Get();
            dst.Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
            dst.SubresourceIndex = mip;

            D3D12_TEXTURE_COPY_LOCATION srcLoc{};
            srcLoc.pResource = staging.Get();
            srcLoc.Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT;
            srcLoc.PlacedFootprint = item;

            list->CopyTextureRegion(&dst, 0, 0, 0, &srcLoc, nullptr);
            ++copied;
        }
        const D3D12_RESOURCE_BARRIER barrier = TransitionBarrier(
            texture->resource.Get(), D3D12_RESOURCE_STATE_COPY_DEST,
            D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);
        list->ResourceBarrier(1, &barrier);
        log::Info("  已提交 %u/%u 个子资源拷贝 + 1 个屏障（COPY_DEST → PIXEL_SHADER_RESOURCE）",
                  copied, mips);
    });

    texture->bytes = stagingBytes;
    totalBytes_ += stagingBytes;
    ++loadedCount_;
    loaded_.push_back(texture);
    log::Info("贴图加载完成：%s（%ux%u，%u mip，格式 %d，%llu KB，SRV 屏障 COPY_DEST → "
              "PIXEL_SHADER_RESOURCE 已提交）",
              path.c_str(), width, height, mips, static_cast<int>(format),
              static_cast<unsigned long long>(stagingBytes / 1024));
    return texture;
}

TextureResource* TextureLoader::LoadEquirectFromHdr(GfxDevice& gfx,
                                                    const std::string& relativePath) {
    const std::string path = ResolvePath(relativePath);
    std::vector<uint8_t> bytes;
    if (!ReadFileBytes(path, bytes)) {
        log::Warn("HDRI 不存在或无法读取：%s（改用程序化夜空）", path.c_str());
        return nullptr;
    }
    UINT width = 0;
    UINT height = 0;
    std::vector<float> rgba;
    if (!DecodeRadianceHdr(bytes, width, height, rgba)) {
        log::Warn("HDRI 解码失败：%s（改用程序化夜空）", path.c_str());
        return nullptr;
    }
    log::Info("HDRI 解码成功：%s（%ux%u，线性 RGBE → R16G16B16A16_FLOAT）", path.c_str(), width,
              height);
    return UploadFloatEquirect(gfx, width, height, rgba, path);
}

TextureResource* TextureLoader::CreatePlaceholderEquirect(GfxDevice& gfx) {
    const UINT width = 4;
    const UINT height = 2;
    std::vector<float> rgba(static_cast<size_t>(width) * height * 4, 0.0f);
    for (UINT y = 0; y < height; ++y) {
        for (UINT x = 0; x < width; ++x) {
            const size_t index = (static_cast<size_t>(y) * width + x) * 4;
            rgba[index + 0] = 0.006f;
            rgba[index + 1] = 0.010f;
            rgba[index + 2] = 0.026f;
            rgba[index + 3] = 1.0f;
        }
    }
    return UploadFloatEquirect(gfx, width, height, rgba, "placeholder_equirect");
}

TextureResource* TextureLoader::UploadFloatEquirect(GfxDevice& gfx, UINT width, UINT height,
                                                    const std::vector<float>& rgba,
                                                    const std::string& debugName) {
    const DXGI_FORMAT format = DXGI_FORMAT_R16G16B16A16_FLOAT;
    const UINT mips = 1;
    const UINT srcRowBytes = width * 8;  // 4 通道 × 2 字节
    const UINT dstPitch = AlignTo(srcRowBytes, D3D12_TEXTURE_DATA_PITCH_ALIGNMENT);
    const UINT64 stagingBytes = static_cast<UINT64>(dstPitch) * height;

    auto* texture = new TextureResource();
    texture->format = format;
    texture->width = width;
    texture->height = height;
    texture->mips = mips;
    texture->debugName = debugName;

    const D3D12_RESOURCE_DESC desc =
        Texture2DDesc(width, height, format, D3D12_RESOURCE_FLAG_NONE);
    const D3D12_HEAP_PROPERTIES heap = HeapProps(D3D12_HEAP_TYPE_DEFAULT);
    ThrowIfFailed(gfx.Device()->CreateCommittedResource(
                      &heap, D3D12_HEAP_FLAG_NONE, &desc, D3D12_RESOURCE_STATE_COPY_DEST, nullptr,
                      IID_PPV_ARGS(&texture->resource)),
                  "CreateCommittedResource(Equirect)");

    ComPtr<ID3D12Resource> staging;
    const D3D12_RESOURCE_DESC stagingDesc = BufferDesc(stagingBytes);
    const D3D12_HEAP_PROPERTIES uploadHeap = HeapProps(D3D12_HEAP_TYPE_UPLOAD);
    ThrowIfFailed(gfx.Device()->CreateCommittedResource(
                      &uploadHeap, D3D12_HEAP_FLAG_NONE, &stagingDesc,
                      D3D12_RESOURCE_STATE_GENERIC_READ, nullptr, IID_PPV_ARGS(&staging)),
                  "CreateCommittedResource(EquirectStaging)");
    void* mapped = nullptr;
    ThrowIfFailed(staging->Map(0, nullptr, &mapped), "Map(EquirectStaging)");

    // float RGBA → half RGBA（fp16 转换用手写版本，避免额外依赖）
    auto toHalf = [](float value, uint16_t& out) {
        uint32_t bits = 0;
        std::memcpy(&bits, &value, sizeof(bits));
        const uint32_t sign = (bits >> 16) & 0x8000u;
        int exponent = static_cast<int>((bits >> 23) & 0xFF) - 127;
        uint32_t mantissa = bits & 0x7FFFFFu;
        if (exponent > 15) {
            out = static_cast<uint16_t>(sign | 0x7C00u);  // Inf
            return;
        }
        if (exponent < -14) {
            out = static_cast<uint16_t>(sign);  // 下溢到 0
            return;
        }
        out = static_cast<uint16_t>(sign | ((exponent + 15) << 10) | (mantissa >> 13));
    };

    for (UINT y = 0; y < height; ++y) {
        uint16_t* row = reinterpret_cast<uint16_t*>(static_cast<uint8_t*>(mapped) +
                                                    static_cast<UINT64>(y) * dstPitch);
        for (UINT x = 0; x < width; ++x) {
            const size_t index = (static_cast<size_t>(y) * width + x) * 4;
            for (int c = 0; c < 4; ++c) {
                uint16_t half = 0;
                toHalf(rgba[index + c], half);
                row[x * 4 + c] = half;
            }
        }
    }
    staging->Unmap(0, nullptr);

    gfx.Immediate([&](ID3D12GraphicsCommandList* list) {
        D3D12_TEXTURE_COPY_LOCATION dst{};
        dst.pResource = texture->resource.Get();
        dst.Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
        dst.SubresourceIndex = 0;
        D3D12_TEXTURE_COPY_LOCATION srcLoc{};
        srcLoc.pResource = staging.Get();
        srcLoc.Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT;
        srcLoc.PlacedFootprint.Offset = 0;
        srcLoc.PlacedFootprint.Footprint.Format = format;
        srcLoc.PlacedFootprint.Footprint.Width = width;
        srcLoc.PlacedFootprint.Footprint.Height = height;
        srcLoc.PlacedFootprint.Footprint.Depth = 1;
        srcLoc.PlacedFootprint.Footprint.RowPitch = dstPitch;
        log::Info("  等距柱状上传：offset 0（512 对齐），rowPitch %u（256 对齐），%ux%u，格式 %d，"
                  "staging %llu B，屏障 COPY_DEST → NON_PIXEL_SHADER_RESOURCE",
                  dstPitch, width, height, static_cast<int>(format),
                  static_cast<unsigned long long>(stagingBytes));
        list->CopyTextureRegion(&dst, 0, 0, 0, &srcLoc, nullptr);
        const D3D12_RESOURCE_BARRIER barrier =
            TransitionBarrier(texture->resource.Get(), D3D12_RESOURCE_STATE_COPY_DEST,
                              D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);
        list->ResourceBarrier(1, &barrier);
    });

    // v0.3.4 修复：等距柱状图是 IBL S2（CSEquirectToCube）的 t0 ——
    // Ibl.cpp 用 gfx.SrvGpu(kSrvEquirect) 绑定它。这里必须真的把描述符写进 SRV 堆，
    // 否则 compute 采样到一个从未写入过的描述符：
    //   envCube 全黑 → 天空 pass 采到黑（整片天空黑）→ irradiance/prefilter 也全黑
    //   → 场景只剩方向光，夜景看起来就是"一片全黑"。
    gfx.WriteSrvTexture2D(texture->resource.Get(), format, 1, kSrvEquirect);

    texture->bytes = stagingBytes;
    totalBytes_ += stagingBytes;
    equirect_ = texture;
    log::Info("等距柱状纹理上传：%ux%u R16G16B16A16_FLOAT（%llu KB，SRV 索引 %u）", width, height,
              static_cast<unsigned long long>(stagingBytes / 1024), kSrvEquirect);
    return texture;
}

void TextureLoader::Shutdown() {
    for (TextureResource* texture : loaded_) {
        delete texture;
    }
    loaded_.clear();
    if (equirect_ != nullptr) {
        delete equirect_;
        equirect_ = nullptr;
    }
    for (TextureResource& texture : defaults_) {
        texture = TextureResource();
    }
    totalBytes_ = 0;
    loadedCount_ = 0;
    rejectedCount_ = 0;
}

// -----------------------------------------------------------------------------
// Radiance .hdr（RGBE）解码：支持平铺与"新式 RLE"两种扫描线
// -----------------------------------------------------------------------------
bool DecodeRadianceHdr(const std::vector<uint8_t>& fileBytes, UINT& width, UINT& height,
                       std::vector<float>& outRgba) {
    if (fileBytes.size() < 32) return false;
    size_t cursor = 0;
    auto readLine = [&](std::string& line) -> bool {
        line.clear();
        while (cursor < fileBytes.size()) {
            const char c = static_cast<char>(fileBytes[cursor++]);
            if (c == '\n') return true;
            line.push_back(c);
        }
        return false;
    };

    std::string line;
    if (!readLine(line)) return false;
    if (line.rfind("#?", 0) != 0) return false;  // 必须以 #?RADIANCE / #?RGBE 开头

    bool formatOk = false;
    while (readLine(line)) {
        if (line.empty()) break;  // 头部结束
        if (line.rfind("FORMAT=", 0) == 0) {
            formatOk = (line.find("32-bit_rle_rgbe") != std::string::npos);
        }
    }
    if (!formatOk) return false;
    if (!readLine(line)) return false;

    // 分辨率行形如 "-Y 512 +X 1024"
    int w = 0;
    int h = 0;
    if (std::sscanf(line.c_str(), "-Y %d +X %d", &h, &w) != 2) {
        if (std::sscanf(line.c_str(), "+Y %d +X %d", &h, &w) != 2) return false;
    }
    if (w <= 0 || h <= 0) return false;

    width = static_cast<UINT>(w);
    height = static_cast<UINT>(h);
    outRgba.assign(static_cast<size_t>(width) * height * 4, 1.0f);

    std::vector<uint8_t> scanline(static_cast<size_t>(width) * 4);
    for (UINT y = 0; y < height; ++y) {
        if (cursor + 4 > fileBytes.size()) return false;
        const uint8_t b0 = fileBytes[cursor];
        const uint8_t b1 = fileBytes[cursor + 1];
        const uint8_t b2 = fileBytes[cursor + 2];
        const uint8_t b3 = fileBytes[cursor + 3];
        cursor += 4;

        const bool newRle =
            (b0 == 2 && b1 == 2 && ((static_cast<UINT>(b2) << 8) | b3) == width && width >= 8 &&
             width < 32768);
        if (newRle) {
            for (int channel = 0; channel < 4; ++channel) {
                UINT x = 0;
                while (x < width) {
                    if (cursor >= fileBytes.size()) return false;
                    UINT count = fileBytes[cursor++];
                    if (count > 128) {
                        count -= 128;
                        if (cursor >= fileBytes.size()) return false;
                        const uint8_t value = fileBytes[cursor++];
                        for (UINT i = 0; i < count && x < width; ++i) {
                            scanline[static_cast<size_t>(x) * 4 + channel] = value;
                            ++x;
                        }
                    } else {
                        for (UINT i = 0; i < count && x < width; ++i) {
                            if (cursor >= fileBytes.size()) return false;
                            scanline[static_cast<size_t>(x) * 4 + channel] = fileBytes[cursor++];
                            ++x;
                        }
                    }
                }
            }
        } else {
            // 平铺 RGBE：把刚才读的 4 字节当作第一个像素
            scanline[0] = b0;
            scanline[1] = b1;
            scanline[2] = b2;
            scanline[3] = b3;
            const size_t remaining = (static_cast<size_t>(width) - 1) * 4;
            if (cursor + remaining > fileBytes.size()) return false;
            std::memcpy(scanline.data() + 4, fileBytes.data() + cursor, remaining);
            cursor += remaining;
        }

        for (UINT x = 0; x < width; ++x) {
            const uint8_t r = scanline[static_cast<size_t>(x) * 4 + 0];
            const uint8_t g = scanline[static_cast<size_t>(x) * 4 + 1];
            const uint8_t b = scanline[static_cast<size_t>(x) * 4 + 2];
            const uint8_t e = scanline[static_cast<size_t>(x) * 4 + 3];
            float scale = 0.0f;
            if (e != 0) {
                scale = std::ldexp(1.0f, static_cast<int>(e) - (128 + 8));
            }
            const size_t index = (static_cast<size_t>(y) * width + x) * 4;
            outRgba[index + 0] = r * scale;
            outRgba[index + 1] = g * scale;
            outRgba[index + 2] = b * scale;
            outRgba[index + 3] = 1.0f;
        }
    }
    return true;
}

} // namespace gfx
} // namespace lantern

#endif // _WIN32
