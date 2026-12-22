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
void MipGeometry(DXGI_FORMAT format, UINT width, UINT height, UINT mip, UINT& rowBytes,
                 UINT& rows) {
    UINT blockWidth = 1;
    UINT blockHeight = 1;
    UINT blockBytes = 4;
    FormatBlockSize(format, blockWidth, blockHeight, blockBytes);
    const UINT w = width >> mip > 0 ? width >> mip : 1;
    const UINT h = height >> mip > 0 ? height >> mip : 1;
    const UINT blocksX = (w + blockWidth - 1) / blockWidth;
    rows = (h + blockHeight - 1) / blockHeight;
    rowBytes = blocksX * blockBytes;
}

UINT64 TextureBytes(DXGI_FORMAT format, UINT width, UINT height, UINT mips) {
    UINT64 total = 0;
    for (UINT mip = 0; mip < mips; ++mip) {
        UINT rowBytes = 0;
        UINT rows = 0;
        MipGeometry(format, width, height, mip, rowBytes, rows);
        total += static_cast<UINT64>(AlignTo(rowBytes, D3D12_TEXTURE_DATA_PITCH_ALIGNMENT)) *
                 static_cast<UINT64>(rows);
    }
    return total;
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
    const D3D12_RESOURCE_DESC stagingDesc = BufferDesc(4);
    const D3D12_HEAP_PROPERTIES uploadHeap = HeapProps(D3D12_HEAP_TYPE_UPLOAD);
    ThrowIfFailed(gfx.Device()->CreateCommittedResource(
                      &uploadHeap, D3D12_HEAP_FLAG_NONE, &stagingDesc,
                      D3D12_RESOURCE_STATE_GENERIC_READ, nullptr, IID_PPV_ARGS(&staging)),
                  "CreateCommittedResource(DefaultTextureStaging)");
    void* mapped = nullptr;
    ThrowIfFailed(staging->Map(0, nullptr, &mapped), "Map(DefaultTexture)");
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
    if (width == 0 || height == 0 || fileBytes.size() <= dataOffset) {
        log::Warn("DDS 头部尺寸异常：%s", path.c_str());
        return nullptr;
    }

    auto* texture = new TextureResource();
    texture->format = format;
    texture->width = width;
    texture->height = height;
    texture->mips = mips;
    texture->debugName = path;

    const D3D12_RESOURCE_DESC desc = Texture2DDesc(width, height, format, mips, 1,
                                                   D3D12_RESOURCE_FLAG_NONE);
    const D3D12_HEAP_PROPERTIES heap = HeapProps(D3D12_HEAP_TYPE_DEFAULT);
    ThrowIfFailed(gfx.Device()->CreateCommittedResource(
                      &heap, D3D12_HEAP_FLAG_NONE, &desc, D3D12_RESOURCE_STATE_COPY_DEST, nullptr,
                      IID_PPV_ARGS(&texture->resource)),
                  "CreateCommittedResource(Texture)");

    // 上传暂存：按 mip 逐级对齐到 256 字节行宽
    const UINT64 stagingBytes = TextureBytes(format, width, height, mips);
    ComPtr<ID3D12Resource> staging;
    const D3D12_RESOURCE_DESC stagingDesc = BufferDesc(stagingBytes);
    const D3D12_HEAP_PROPERTIES uploadHeap = HeapProps(D3D12_HEAP_TYPE_UPLOAD);
    ThrowIfFailed(gfx.Device()->CreateCommittedResource(
                      &uploadHeap, D3D12_HEAP_FLAG_NONE, &stagingDesc,
                      D3D12_RESOURCE_STATE_GENERIC_READ, nullptr, IID_PPV_ARGS(&staging)),
                  "CreateCommittedResource(TextureStaging)");
    void* mapped = nullptr;
    ThrowIfFailed(staging->Map(0, nullptr, &mapped), "Map(TextureStaging)");

    const uint8_t* src = fileBytes.data() + dataOffset;
    const uint8_t* srcEnd = fileBytes.data() + fileBytes.size();
    UINT64 offset = 0;
    UINT64 sourceCursor = 0;
    bool overflow = false;
    for (UINT mip = 0; mip < mips; ++mip) {
        UINT rowBytes = 0;
        UINT rows = 0;
        MipGeometry(format, width, height, mip, rowBytes, rows);
        const UINT dstPitch = AlignTo(rowBytes, D3D12_TEXTURE_DATA_PITCH_ALIGNMENT);
        for (UINT row = 0; row < rows; ++row) {
            if (src + sourceCursor + rowBytes > srcEnd) {
                overflow = true;
                break;
            }
            std::memcpy(static_cast<uint8_t*>(mapped) + offset + static_cast<UINT64>(row) * dstPitch,
                        src + sourceCursor, rowBytes);
            sourceCursor += rowBytes;
        }
        if (overflow) break;
        offset += static_cast<UINT64>(dstPitch) * rows;
    }
    staging->Unmap(0, nullptr);
    if (overflow) {
        log::Warn("DDS 像素数据不足（文件被截断？）：%s", path.c_str());
        texture->resource.Reset();
        delete texture;
        return nullptr;
    }

    gfx.Immediate([&](ID3D12GraphicsCommandList* list) {
        UINT64 mipOffset = 0;
        for (UINT mip = 0; mip < mips; ++mip) {
            UINT rowBytes = 0;
            UINT rows = 0;
            MipGeometry(format, width, height, mip, rowBytes, rows);
            const UINT dstPitch = AlignTo(rowBytes, D3D12_TEXTURE_DATA_PITCH_ALIGNMENT);

            D3D12_TEXTURE_COPY_LOCATION dst{};
            dst.pResource = texture->resource.Get();
            dst.Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
            dst.SubresourceIndex = mip;

            D3D12_TEXTURE_COPY_LOCATION srcLoc{};
            srcLoc.pResource = staging.Get();
            srcLoc.Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT;
            srcLoc.PlacedFootprint.Offset = mipOffset;
            srcLoc.PlacedFootprint.Footprint.Format = format;
            srcLoc.PlacedFootprint.Footprint.Width = width >> mip > 0 ? width >> mip : 1;
            srcLoc.PlacedFootprint.Footprint.Height = height >> mip > 0 ? height >> mip : 1;
            srcLoc.PlacedFootprint.Footprint.Depth = 1;
            srcLoc.PlacedFootprint.Footprint.RowPitch = dstPitch;

            list->CopyTextureRegion(&dst, 0, 0, 0, &srcLoc, nullptr);
            mipOffset += static_cast<UINT64>(dstPitch) * rows;
        }
        const D3D12_RESOURCE_BARRIER barrier = TransitionBarrier(
            texture->resource.Get(), D3D12_RESOURCE_STATE_COPY_DEST,
            D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);
        list->ResourceBarrier(1, &barrier);
    });

    texture->bytes = stagingBytes;
    totalBytes_ += stagingBytes;
    ++loadedCount_;
    loaded_.push_back(texture);
    log::Info("贴图加载：%s（%ux%u，%u mip，格式 %d，%llu KB）", path.c_str(), width, height, mips,
              static_cast<int>(format),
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
        list->CopyTextureRegion(&dst, 0, 0, 0, &srcLoc, nullptr);
        const D3D12_RESOURCE_BARRIER barrier =
            TransitionBarrier(texture->resource.Get(), D3D12_RESOURCE_STATE_COPY_DEST,
                              D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);
        list->ResourceBarrier(1, &barrier);
    });

    texture->bytes = stagingBytes;
    totalBytes_ += stagingBytes;
    equirect_ = texture;
    log::Info("等距柱状纹理上传：%ux%u R16G16B16A16_FLOAT（%llu KB）", width, height,
              static_cast<unsigned long long>(stagingBytes / 1024));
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
