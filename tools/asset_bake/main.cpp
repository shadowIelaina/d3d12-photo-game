// =============================================================================
// asset_bake —— 离线资产烘焙工具（P1）
// 输入：glTF 2.0（cgltf 解析）+ JPEG/PNG 贴图（stb_image 解码）
// 输出：.lmesh（PbrVertex 68 B + 32 位索引）、.lmat（键值对文本）、*.dds（BC1/BC5/RGBA8 + mip）
//
// 重要约束（render-spec/03 第 6 节）：
//   · cgltf 与 stb_image 只出现在本工具里，游戏 exe 不新增任何运行时依赖；
//   · 工具不进游戏构建产物，只在有素材时手动/CI 运行；
//   · 工具在 Linux 上也能编译运行；没有 texconv.exe 时用内置 BC1/BC4 编码器降级
//     （质量低于规格默认的 BC7，但文件格式与游戏端接口完全一致，以后换 texconv
//      只需要替换编码步骤，游戏端零改动）。
//
// 用法：
//   asset_bake model <input.gltf> <outModelDir>
//   asset_bake dds-color  <inImage> <out.dds>
//   asset_bake dds-normal <inImage> <out.dds>
//   asset_bake dds-orm    <rough|-> <ao|-> <metal|-> <out.dds>
// =============================================================================
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>

#define CGLTF_IMPLEMENTATION
#include "third_party/cgltf.h"

#define STB_IMAGE_IMPLEMENTATION
#define STBI_NO_HDR
#define STBI_NO_PIC
#define STBI_NO_GIF
#include "third_party/stb_image.h"

namespace {

// ---------------- 基础类型 ----------------
struct Vec2 {
    float x = 0.0f;
    float y = 0.0f;
};
struct Vec3 {
    float x = 0.0f;
    float y = 0.0f;
    float z = 0.0f;
};

// 与游戏端 PbrVertex（68 字节）逐字段一致
struct PbrVertex {
    Vec3 position;
    Vec3 normal;
    float tangent[4];
    Vec2 uv;
    Vec3 color;
    Vec2 sway;
};
static_assert(sizeof(PbrVertex) == 68, "PbrVertex 必须 68 字节");

struct Image {
    uint32_t width = 0;
    uint32_t height = 0;
    std::vector<uint8_t> rgba;
};

struct PartRecord {
    std::string name;
    uint32_t firstIndex = 0;
    uint32_t indexCount = 0;
    uint32_t vertexOffset = 0;
    float bounds[6] = {0, 0, 0, 0, 0, 0};
    uint32_t materialIndex = 0;
};

struct MaterialRecord {
    std::string name;
    float baseColor[3] = {1.0f, 1.0f, 1.0f};
    float metallic = 0.0f;
    float roughness = 0.85f;
    float emissive[3] = {0.0f, 0.0f, 0.0f};
    float emissiveScale = 0.0f;
    uint32_t flags = 0;
    std::string baseColorTex;
    std::string normalTex;
    std::string ormTex;
    std::string emissiveTex;
};

// 材质标志位，与 D3D12Common.h / Common.hlsli 一致
constexpr uint32_t kMatBaseColorTex = 1u << 0;
constexpr uint32_t kMatNormalTex = 1u << 1;
constexpr uint32_t kMatOrmTex = 1u << 2;
constexpr uint32_t kMatEmissiveTex = 1u << 3;
constexpr uint32_t kMatTwoSided = 1u << 4;
constexpr uint32_t kMatTransparent = 1u << 5;

// ---------------- 文件工具 ----------------
bool ReadFile(const std::string& path, std::vector<uint8_t>& out) {
    std::FILE* file = std::fopen(path.c_str(), "rb");
    if (file == nullptr) return false;
    std::fseek(file, 0, SEEK_END);
    const long size = std::ftell(file);
    std::fseek(file, 0, SEEK_SET);
    if (size <= 0) {
        std::fclose(file);
        return false;
    }
    out.resize(static_cast<size_t>(size));
    const size_t read = std::fread(out.data(), 1, out.size(), file);
    std::fclose(file);
    return read == out.size();
}

bool WriteFile(const std::string& path, const std::vector<uint8_t>& bytes) {
    std::FILE* file = std::fopen(path.c_str(), "wb");
    if (file == nullptr) return false;
    const size_t written = std::fwrite(bytes.data(), 1, bytes.size(), file);
    std::fclose(file);
    return written == bytes.size();
}

std::string DirectoryOf(const std::string& path) {
    const size_t pos = path.find_last_of("/\\");
    return pos == std::string::npos ? std::string(".") : path.substr(0, pos);
}

std::string BaseNameOf(const std::string& path) {
    const size_t pos = path.find_last_of("/\\");
    std::string name = pos == std::string::npos ? path : path.substr(pos + 1);
    const size_t dot = name.find_last_of('.');
    return dot == std::string::npos ? name : name.substr(0, dot);
}

bool EnsureDirectory(const std::string& path) {
    const std::string command = "mkdir -p \"" + path + "\"";
    return std::system(command.c_str()) == 0;
}

// ---------------- 贴图解码 / mip / 缩放 ----------------
bool DecodeImageBytes(const std::vector<uint8_t>& bytes, const std::string& debugName, Image& out) {
    int width = 0;
    int height = 0;
    int channels = 0;
    stbi_uc* pixels = stbi_load_from_memory(bytes.data(), static_cast<int>(bytes.size()), &width,
                                           &height, &channels, 4);
    if (pixels == nullptr) {
        std::fprintf(stderr, "[错误] 贴图解码失败：%s（%s）\n", debugName.c_str(),
                     stbi_failure_reason());
        return false;
    }
    out.width = static_cast<uint32_t>(width);
    out.height = static_cast<uint32_t>(height);
    out.rgba.assign(pixels, pixels + static_cast<size_t>(width) * height * 4);
    stbi_image_free(pixels);
    return true;
}

void ResizeImage(const Image& src, uint32_t width, uint32_t height, Image& out) {
    out.width = width;
    out.height = height;
    out.rgba.assign(static_cast<size_t>(width) * height * 4, 255);
    for (uint32_t y = 0; y < height; ++y) {
        const float v = (static_cast<float>(y) + 0.5f) / height * src.height - 0.5f;
        int y0 = static_cast<int>(std::floor(v));
        const float fy = v - y0;
        int y1 = y0 + 1;
        if (y0 < 0) y0 = 0;
        if (y1 < 0) y1 = 0;
        if (y0 >= static_cast<int>(src.height)) y0 = static_cast<int>(src.height) - 1;
        if (y1 >= static_cast<int>(src.height)) y1 = static_cast<int>(src.height) - 1;
        for (uint32_t x = 0; x < width; ++x) {
            const float u = (static_cast<float>(x) + 0.5f) / width * src.width - 0.5f;
            int x0 = static_cast<int>(std::floor(u));
            const float fx = u - x0;
            int x1 = x0 + 1;
            if (x0 < 0) x0 = 0;
            if (x1 < 0) x1 = 0;
            if (x0 >= static_cast<int>(src.width)) x0 = static_cast<int>(src.width) - 1;
            if (x1 >= static_cast<int>(src.width)) x1 = static_cast<int>(src.width) - 1;
            for (int c = 0; c < 4; ++c) {
                const size_t i00 = (static_cast<size_t>(y0) * src.width + x0) * 4 + c;
                const size_t i10 = (static_cast<size_t>(y0) * src.width + x1) * 4 + c;
                const size_t i01 = (static_cast<size_t>(y1) * src.width + x0) * 4 + c;
                const size_t i11 = (static_cast<size_t>(y1) * src.width + x1) * 4 + c;
                const float top = src.rgba[i00] * (1.0f - fx) + src.rgba[i10] * fx;
                const float bottom = src.rgba[i01] * (1.0f - fx) + src.rgba[i11] * fx;
                out.rgba[(static_cast<size_t>(y) * width + x) * 4 + c] =
                    static_cast<uint8_t>(top * (1.0f - fy) + bottom * fy + 0.5f);
            }
        }
    }
}

void DownsampleImage(const Image& src, Image& out) {
    out.width = src.width > 1 ? src.width / 2 : 1;
    out.height = src.height > 1 ? src.height / 2 : 1;
    out.rgba.assign(static_cast<size_t>(out.width) * out.height * 4, 255);
    for (uint32_t y = 0; y < out.height; ++y) {
        for (uint32_t x = 0; x < out.width; ++x) {
            int sum[4] = {0, 0, 0, 0};
            int count = 0;
            for (int dy = 0; dy < 2; ++dy) {
                for (int dx = 0; dx < 2; ++dx) {
                    const uint32_t sx = (src.width > 1 ? x * 2 + dx : 0);
                    const uint32_t sy = (src.height > 1 ? y * 2 + dy : 0);
                    if (sx >= src.width || sy >= src.height) continue;
                    const size_t index = (static_cast<size_t>(sy) * src.width + sx) * 4;
                    for (int c = 0; c < 4; ++c) sum[c] += src.rgba[index + c];
                    ++count;
                }
            }
            const size_t index = (static_cast<size_t>(y) * out.width + x) * 4;
            for (int c = 0; c < 4; ++c) {
                out.rgba[index + c] = count > 0 ? static_cast<uint8_t>(sum[c] / count) : 0;
            }
        }
    }
}

uint32_t MipCountFor(uint32_t width, uint32_t height) {
    uint32_t count = 1;
    uint32_t size = std::max(width, height);
    while (size > 1) {
        size /= 2;
        ++count;
    }
    return count;
}

std::vector<Image> BuildMipChain(const Image& base, uint32_t maxMip) {
    std::vector<Image> mips;
    mips.push_back(base);
    while (mips.size() < maxMip && (mips.back().width > 1 || mips.back().height > 1)) {
        Image next;
        DownsampleImage(mips.back(), next);
        if (next.width == mips.back().width && next.height == mips.back().height) break;
        mips.push_back(next);
    }
    return mips;
}

// ---------------- BC1 / BC4 编码（降级路径） ----------------
uint16_t PackRgb565(int r, int g, int b) {
    return static_cast<uint16_t>(((r >> 3) << 11) | ((g >> 2) << 5) | (b >> 3));
}

void UnpackRgb565(uint16_t value, int& r, int& g, int& b) {
    r = ((value >> 11) & 0x1F) * 255 / 31;
    g = ((value >> 5) & 0x3F) * 255 / 63;
    b = (value & 0x1F) * 255 / 31;
}

void EncodeBc1Block(const uint8_t* rgba, int stride, uint8_t* out) {
    int minR = 255;
    int minG = 255;
    int minB = 255;
    int maxR = 0;
    int maxG = 0;
    int maxB = 0;
    for (int y = 0; y < 4; ++y) {
        for (int x = 0; x < 4; ++x) {
            const uint8_t* p = rgba + static_cast<size_t>(y) * stride + x * 4;
            minR = std::min(minR, static_cast<int>(p[0]));
            minG = std::min(minG, static_cast<int>(p[1]));
            minB = std::min(minB, static_cast<int>(p[2]));
            maxR = std::max(maxR, static_cast<int>(p[0]));
            maxG = std::max(maxG, static_cast<int>(p[1]));
            maxB = std::max(maxB, static_cast<int>(p[2]));
        }
    }
    uint16_t c0 = PackRgb565(maxR, maxG, maxB);
    uint16_t c1 = PackRgb565(minR, minG, minB);
    if (c0 < c1) std::swap(c0, c1);

    int palette[4][3];
    UnpackRgb565(c0, palette[0][0], palette[0][1], palette[0][2]);
    UnpackRgb565(c1, palette[1][0], palette[1][1], palette[1][2]);
    for (int c = 0; c < 3; ++c) {
        palette[2][c] = (2 * palette[0][c] + palette[1][c]) / 3;
        palette[3][c] = (palette[0][c] + 2 * palette[1][c]) / 3;
    }

    uint32_t indices = 0;
    for (int y = 0; y < 4; ++y) {
        for (int x = 0; x < 4; ++x) {
            const uint8_t* p = rgba + static_cast<size_t>(y) * stride + x * 4;
            int best = 0;
            int bestDistance = 0x7FFFFFFF;
            for (int i = 0; i < 4; ++i) {
                const int dr = static_cast<int>(p[0]) - palette[i][0];
                const int dg = static_cast<int>(p[1]) - palette[i][1];
                const int db = static_cast<int>(p[2]) - palette[i][2];
                const int distance = dr * dr + dg * dg + db * db;
                if (distance < bestDistance) {
                    bestDistance = distance;
                    best = i;
                }
            }
            indices |= static_cast<uint32_t>(best) << ((y * 4 + x) * 2);
        }
    }
    out[0] = static_cast<uint8_t>(c0 & 0xFF);
    out[1] = static_cast<uint8_t>(c0 >> 8);
    out[2] = static_cast<uint8_t>(c1 & 0xFF);
    out[3] = static_cast<uint8_t>(c1 >> 8);
    out[4] = static_cast<uint8_t>(indices & 0xFF);
    out[5] = static_cast<uint8_t>((indices >> 8) & 0xFF);
    out[6] = static_cast<uint8_t>((indices >> 16) & 0xFF);
    out[7] = static_cast<uint8_t>((indices >> 24) & 0xFF);
}

void EncodeBc4Block(const uint8_t* rgba, int stride, int channel, uint8_t* out) {
    int minValue = 255;
    int maxValue = 0;
    for (int y = 0; y < 4; ++y) {
        for (int x = 0; x < 4; ++x) {
            const int value = rgba[static_cast<size_t>(y) * stride + x * 4 + channel];
            minValue = std::min(minValue, value);
            maxValue = std::max(maxValue, value);
        }
    }
    out[0] = static_cast<uint8_t>(maxValue);
    out[1] = static_cast<uint8_t>(minValue);

    int palette[8];
    palette[0] = maxValue;
    palette[1] = minValue;
    for (int i = 2; i < 8; ++i) {
        palette[i] = ((8 - i) * maxValue + (i - 1) * minValue) / 7;
    }

    uint64_t indices = 0;
    for (int y = 0; y < 4; ++y) {
        for (int x = 0; x < 4; ++x) {
            const int value = rgba[static_cast<size_t>(y) * stride + x * 4 + channel];
            int best = 0;
            int bestDistance = 0x7FFFFFFF;
            for (int i = 0; i < 8; ++i) {
                const int distance = std::abs(value - palette[i]);
                if (distance < bestDistance) {
                    bestDistance = distance;
                    best = i;
                }
            }
            indices |= static_cast<uint64_t>(best) << ((y * 4 + x) * 3);
        }
    }
    for (int i = 0; i < 6; ++i) {
        out[2 + i] = static_cast<uint8_t>((indices >> (i * 8)) & 0xFF);
    }
}

enum class EEncode { Bc1Srgb, Bc1Linear, Bc5, Bc4, Rgba8Srgb };

std::vector<uint8_t> EncodeMip(const Image& image, EEncode kind) {
    const uint32_t width = image.width;
    const uint32_t height = image.height;
    if (kind == EEncode::Rgba8Srgb) return image.rgba;

    const uint32_t blocksX = (width + 3) / 4;
    const uint32_t blocksY = (height + 3) / 4;

    auto fetchBlock = [&](uint32_t bx, uint32_t by, uint8_t* block) {
        for (int y = 0; y < 4; ++y) {
            for (int x = 0; x < 4; ++x) {
                const uint32_t sx = std::min(bx * 4 + static_cast<uint32_t>(x), width - 1);
                const uint32_t sy = std::min(by * 4 + static_cast<uint32_t>(y), height - 1);
                std::memcpy(&block[(y * 4 + x) * 4],
                            &image.rgba[(static_cast<size_t>(sy) * width + sx) * 4], 4);
            }
        }
    };

    if (kind == EEncode::Bc1Srgb || kind == EEncode::Bc1Linear) {
        std::vector<uint8_t> out(static_cast<size_t>(blocksX) * blocksY * 8, 0);
        for (uint32_t by = 0; by < blocksY; ++by) {
            for (uint32_t bx = 0; bx < blocksX; ++bx) {
                uint8_t block[64];
                fetchBlock(bx, by, block);
                EncodeBc1Block(block, 16, &out[(static_cast<size_t>(by) * blocksX + bx) * 8]);
            }
        }
        return out;
    }

    if (kind == EEncode::Bc4) {
        std::vector<uint8_t> out(static_cast<size_t>(blocksX) * blocksY * 8, 0);
        for (uint32_t by = 0; by < blocksY; ++by) {
            for (uint32_t bx = 0; bx < blocksX; ++bx) {
                uint8_t block[64];
                fetchBlock(bx, by, block);
                EncodeBc4Block(block, 16, 0,
                               &out[(static_cast<size_t>(by) * blocksX + bx) * 8]);
            }
        }
        return out;
    }

    // BC5：R 通道 BC4 + G 通道 BC4
    std::vector<uint8_t> out(static_cast<size_t>(blocksX) * blocksY * 16, 0);
    for (uint32_t by = 0; by < blocksY; ++by) {
        for (uint32_t bx = 0; bx < blocksX; ++bx) {
            uint8_t block[64];
            fetchBlock(bx, by, block);
            uint8_t* destination = &out[(static_cast<size_t>(by) * blocksX + bx) * 16];
            EncodeBc4Block(block, 16, 0, destination);
            EncodeBc4Block(block, 16, 1, destination + 8);
        }
    }
    return out;
}

void PutU32(std::vector<uint8_t>& bytes, size_t offset, uint32_t value) {
    bytes[offset + 0] = static_cast<uint8_t>(value & 0xFF);
    bytes[offset + 1] = static_cast<uint8_t>((value >> 8) & 0xFF);
    bytes[offset + 2] = static_cast<uint8_t>((value >> 16) & 0xFF);
    bytes[offset + 3] = static_cast<uint8_t>((value >> 24) & 0xFF);
}

bool WriteDds(const std::string& path, const std::vector<Image>& mips, EEncode kind,
              uint32_t dxgiFormat) {
    if (mips.empty()) return false;
    std::vector<std::vector<uint8_t>> encoded;
    encoded.reserve(mips.size());
    for (const Image& mip : mips) encoded.push_back(EncodeMip(mip, kind));

    std::vector<uint8_t> bytes(4 + 124 + 20, 0);
    std::memcpy(bytes.data(), "DDS ", 4);
    PutU32(bytes, 4, 124);
    uint32_t flags = 0x1 | 0x2 | 0x4 | 0x1000 | 0x80000;  // CAPS|HEIGHT|WIDTH|PIXELFORMAT|LINEARSIZE
    if (mips.size() > 1) flags |= 0x20000;                // MIPMAPCOUNT
    PutU32(bytes, 8, flags);
    PutU32(bytes, 12, mips[0].height);
    PutU32(bytes, 16, mips[0].width);
    PutU32(bytes, 20, static_cast<uint32_t>(encoded[0].size()));
    PutU32(bytes, 24, 0);
    PutU32(bytes, 28, static_cast<uint32_t>(mips.size()));
    PutU32(bytes, 76, 32);
    PutU32(bytes, 80, 0x4);  // DDPF_FOURCC
    std::memcpy(bytes.data() + 84, "DX10", 4);
    PutU32(bytes, 108, 0x1000 | (mips.size() > 1 ? (0x400000 | 0x8) : 0));
    PutU32(bytes, 128, dxgiFormat);
    PutU32(bytes, 132, 3);  // TEXTURE2D
    PutU32(bytes, 136, 0);
    PutU32(bytes, 140, 1);
    PutU32(bytes, 144, 0);

    size_t total = bytes.size();
    for (const std::vector<uint8_t>& mip : encoded) total += mip.size();
    bytes.resize(total);
    size_t cursor = 148;
    for (const std::vector<uint8_t>& mip : encoded) {
        std::memcpy(bytes.data() + cursor, mip.data(), mip.size());
        cursor += mip.size();
    }
    return WriteFile(path, bytes);
}

// 贴图尺寸上限（显存预算，render-spec/03 第 3.3 节）
Image ClampTo(const Image& image, uint32_t maxSize) {
    if (image.width <= maxSize && image.height <= maxSize) return image;
    const uint32_t width = std::min<uint32_t>(image.width, maxSize);
    const uint32_t height = std::min<uint32_t>(image.height, maxSize);
    Image resized;
    ResizeImage(image, width, height, resized);
    return resized;
}

bool ExportDds(const Image& image, const std::string& outPath, EEncode kind, uint32_t format,
               uint32_t maxSize = 1024) {
    const Image clamped = ClampTo(image, maxSize);
    const std::vector<Image> mips = BuildMipChain(clamped, MipCountFor(clamped.width, clamped.height));
    if (!WriteDds(outPath, mips, kind, format)) {
        std::fprintf(stderr, "[错误] 写 DDS 失败：%s\n", outPath.c_str());
        return false;
    }
    std::printf("[贴图] %s（%ux%u，%zu mip，格式 %u）\n", outPath.c_str(), clamped.width,
                clamped.height, mips.size(), format);
    return true;
}

// ---------------- 命令：单张贴图 → DDS ----------------
int CommandDdsColor(const std::string& input, const std::string& output) {
    std::vector<uint8_t> bytes;
    if (!ReadFile(input, bytes)) {
        std::fprintf(stderr, "[错误] 读不到贴图：%s\n", input.c_str());
        return 2;
    }
    Image image;
    if (!DecodeImageBytes(bytes, input, image)) return 2;
    return ExportDds(image, output, EEncode::Bc1Srgb, 72 /*BC1_UNORM_SRGB*/) ? 0 : 3;
}

int CommandDdsNormal(const std::string& input, const std::string& output) {
    std::vector<uint8_t> bytes;
    if (!ReadFile(input, bytes)) {
        std::fprintf(stderr, "[错误] 读不到贴图：%s\n", input.c_str());
        return 2;
    }
    Image image;
    if (!DecodeImageBytes(bytes, input, image)) return 2;
    // BC5 只保留 RG，B 由着色器重建；GL 的 +Y 留给运行时翻转
    return ExportDds(image, output, EEncode::Bc5, 83 /*BC5_UNORM*/) ? 0 : 3;
}

int CommandDdsOrm(const std::string& roughPath, const std::string& aoPath,
                  const std::string& metalPath, const std::string& output) {
    auto load = [](const std::string& path, Image& out) -> bool {
        if (path == "-") return false;
        std::vector<uint8_t> bytes;
        if (!ReadFile(path, bytes)) {
            std::fprintf(stderr, "[警告] 读不到 %s，按缺省值处理\n", path.c_str());
            return false;
        }
        return DecodeImageBytes(bytes, path, out);
    };

    Image rough;
    Image ao;
    Image metal;
    const bool hasRough = load(roughPath, rough);
    const bool hasAo = load(aoPath, ao);
    const bool hasMetal = load(metalPath, metal);
    if (!hasRough && !hasAo && !hasMetal) {
        std::fprintf(stderr, "[错误] dds-orm 至少需要一个有效输入\n");
        return 2;
    }

    const Image* reference = hasRough ? &rough : (hasAo ? &ao : &metal);
    const uint32_t width = std::min<uint32_t>(reference->width, 1024);
    const uint32_t height = std::min<uint32_t>(reference->height, 1024);

    Image roughScaled;
    Image aoScaled;
    Image metalScaled;
    if (hasRough) ResizeImage(rough, width, height, roughScaled);
    if (hasAo) ResizeImage(ao, width, height, aoScaled);
    if (hasMetal) ResizeImage(metal, width, height, metalScaled);

    Image orm;
    orm.width = width;
    orm.height = height;
    orm.rgba.assign(static_cast<size_t>(width) * height * 4, 255);
    for (size_t i = 0; i < static_cast<size_t>(width) * height; ++i) {
        orm.rgba[i * 4 + 0] = hasAo ? aoScaled.rgba[i * 4 + 0] : 255;
        orm.rgba[i * 4 + 1] = hasRough ? roughScaled.rgba[i * 4 + 0] : 255;
        orm.rgba[i * 4 + 2] = hasMetal ? metalScaled.rgba[i * 4 + 2] : 0;
        orm.rgba[i * 4 + 3] = 255;
    }
    std::printf("[ORM] rough=%s ao=%s metal=%s\n", roughPath.c_str(), aoPath.c_str(),
                metalPath.c_str());
    // 规格默认 BC7（B 通道 8 位）；没有 texconv 时退 BC1（B 通道 5 位，质量下降）
    return ExportDds(orm, output, EEncode::Bc1Linear, 71 /*BC1_UNORM*/) ? 0 : 3;
}

// ---------------- glTF → .lmesh / .lmat ----------------
struct Mat4Col {
    float m[16] = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1};
};

void TransformPoint(const Mat4Col& matrix, const float in[3], float out[3]) {
    out[0] = matrix.m[0] * in[0] + matrix.m[4] * in[1] + matrix.m[8] * in[2] + matrix.m[12];
    out[1] = matrix.m[1] * in[0] + matrix.m[5] * in[1] + matrix.m[9] * in[2] + matrix.m[13];
    out[2] = matrix.m[2] * in[0] + matrix.m[6] * in[1] + matrix.m[10] * in[2] + matrix.m[14];
}

void TransformDirection(const Mat4Col& matrix, const float in[3], float out[3]) {
    out[0] = matrix.m[0] * in[0] + matrix.m[4] * in[1] + matrix.m[8] * in[2];
    out[1] = matrix.m[1] * in[0] + matrix.m[5] * in[1] + matrix.m[9] * in[2];
    out[2] = matrix.m[2] * in[0] + matrix.m[6] * in[1] + matrix.m[10] * in[2];
}

void Normalize3(float v[3]) {
    const float length = std::sqrt(v[0] * v[0] + v[1] * v[1] + v[2] * v[2]);
    if (length > 1e-8f) {
        v[0] /= length;
        v[1] /= length;
        v[2] /= length;
    } else {
        v[0] = 0.0f;
        v[1] = 1.0f;
        v[2] = 0.0f;
    }
}

struct BakeContext {
    std::vector<PbrVertex> vertices;
    std::vector<uint32_t> indices;
    std::vector<PartRecord> parts;
    std::vector<MaterialRecord> materials;
    std::string modelName;
    std::string outDir;
    std::string gltfDir;
};

// 材质名可能带空格/点号，做一次文件名安全化
std::string SafeName(const std::string& name) {
    std::string out;
    out.reserve(name.size());
    for (char c : name) {
        if ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') ||
            c == '_' || c == '-') {
            out.push_back(c);
        } else {
            out.push_back('_');
        }
    }
    return out.empty() ? std::string("material") : out;
}

// 贴图相对模型目录的路径（.lmat 里写的也是这个）
std::string TextureRelative(const std::string& material, const char* suffix) {
    return std::string("textures/") + SafeName(material) + "_" + suffix + ".dds";
}

bool LoadImageBytes(const BakeContext& context, const cgltf_image* image,
                    std::vector<uint8_t>& bytes) {    if (image == nullptr) return false;
    if (image->uri != nullptr) {
        return ReadFile(context.gltfDir + "/" + image->uri, bytes);
    }
    if (image->buffer_view != nullptr) {
        const auto* data = static_cast<const uint8_t*>(cgltf_buffer_view_data(image->buffer_view));
        if (data == nullptr) return false;
        bytes.assign(data, data + image->buffer_view->size);
        return true;
    }
    return false;
}

bool ExportTexture(const BakeContext& context, const cgltf_texture_view& view,
                   const std::string& relativeName, EEncode kind, uint32_t format,
                   uint32_t maxSize = 1024) {
    if (view.texture == nullptr || view.texture->image == nullptr) return false;
    std::vector<uint8_t> bytes;
    if (!LoadImageBytes(context, view.texture->image, bytes)) {
        std::fprintf(stderr, "[警告] 贴图数据读不到（可能是未内嵌的 buffer）：%s\n",
                     relativeName.c_str());
        return false;
    }
    Image image;
    if (!DecodeImageBytes(bytes, relativeName, image)) return false;
    return ExportDds(image, context.outDir + "/" + relativeName, kind, format, maxSize);
}

MaterialRecord BakeMaterial(BakeContext& context, const cgltf_material& material,
                            uint32_t index) {
    MaterialRecord record;
    record.name = material.name != nullptr ? material.name : (context.modelName + "_mat" + std::to_string(index));

    if (material.has_pbr_metallic_roughness) {
        const cgltf_pbr_metallic_roughness& pbr = material.pbr_metallic_roughness;
        record.baseColor[0] = pbr.base_color_factor[0];
        record.baseColor[1] = pbr.base_color_factor[1];
        record.baseColor[2] = pbr.base_color_factor[2];
        record.metallic = pbr.metallic_factor;
        record.roughness = pbr.roughness_factor;

        const std::string safeName = record.name;
        if (pbr.base_color_texture.texture != nullptr) {
            const bool transparent = material.alpha_mode == cgltf_alpha_mode_blend;
            if (transparent) {
                record.flags |= kMatTransparent;
                if (ExportTexture(context, pbr.base_color_texture, TextureRelative(safeName, "basecolor"),
                                  EEncode::Rgba8Srgb, 29 /*R8G8B8A8_UNORM_SRGB*/, 512)) {
                    record.flags |= kMatBaseColorTex;
                    record.baseColorTex = TextureRelative(safeName, "basecolor");
                }
            } else if (ExportTexture(context, pbr.base_color_texture,
                                     TextureRelative(safeName, "basecolor"), EEncode::Bc1Srgb,
                                     72 /*BC1_UNORM_SRGB*/)) {
                record.flags |= kMatBaseColorTex;
                record.baseColorTex = TextureRelative(safeName, "basecolor");
            }
        }
    }

    if (material.normal_texture.texture != nullptr) {
        const std::string relative = TextureRelative(record.name, "normal");
        if (ExportTexture(context, material.normal_texture, relative, EEncode::Bc5, 83)) {
            record.flags |= kMatNormalTex;
            record.normalTex = relative;
        }
    }

    // ORM：R=AO（occlusion）、G=roughness、B=metallic（metallicRoughness）
    Image orm;
    bool hasOrm = false;
    const bool hasOcclusion = material.occlusion_texture.texture != nullptr;
    const bool hasMetallicRoughness = material.has_pbr_metallic_roughness &&
                                      material.pbr_metallic_roughness.metallic_roughness_texture.texture != nullptr;
    if (hasOcclusion || hasMetallicRoughness) {
        Image occlusion;
        Image metallicRoughness;
        if (hasOcclusion) {
            std::vector<uint8_t> bytes;
            if (LoadImageBytes(context, material.occlusion_texture.texture->image, bytes)) {
                DecodeImageBytes(bytes, "occlusion", occlusion);
            }
        }
        if (hasMetallicRoughness) {
            std::vector<uint8_t> bytes;
            if (LoadImageBytes(context,
                               material.pbr_metallic_roughness.metallic_roughness_texture.texture->image,
                               bytes)) {
                DecodeImageBytes(bytes, "metallicRoughness", metallicRoughness);
            }
        }
        const Image* reference = occlusion.width > 0 ? &occlusion
                                                    : (metallicRoughness.width > 0 ? &metallicRoughness : nullptr);
        if (reference != nullptr) {
            const uint32_t width = std::min<uint32_t>(reference->width, 1024);
            const uint32_t height = std::min<uint32_t>(reference->height, 1024);
            Image occlScaled;
            Image mrScaled;
            if (occlusion.width > 0) ResizeImage(occlusion, width, height, occlScaled);
            if (metallicRoughness.width > 0) ResizeImage(metallicRoughness, width, height, mrScaled);
            orm.width = width;
            orm.height = height;
            orm.rgba.assign(static_cast<size_t>(width) * height * 4, 255);
            for (size_t i = 0; i < static_cast<size_t>(width) * height; ++i) {
                const uint8_t ao = occlusion.width > 0 ? occlScaled.rgba[i * 4 + 0] : 255;
                const uint8_t rough =
                    metallicRoughness.width > 0 ? mrScaled.rgba[i * 4 + 1] : 255;
                const uint8_t metal =
                    metallicRoughness.width > 0 ? mrScaled.rgba[i * 4 + 2] : 0;
                orm.rgba[i * 4 + 0] = ao;
                orm.rgba[i * 4 + 1] = rough;
                orm.rgba[i * 4 + 2] = metal;
                orm.rgba[i * 4 + 3] = 255;
            }
            const std::string relative = TextureRelative(record.name, "orm");
            hasOrm = ExportDds(orm, context.outDir + "/" + relative, EEncode::Bc1Linear, 71, 512);
            if (hasOrm) {
                record.flags |= kMatOrmTex;
                record.ormTex = relative;
                // 贴图已含 AO/roughness/metallic，因子归 1，避免二次相乘
                record.metallic = 1.0f;
                record.roughness = 1.0f;
            }
        }
    }

    if (material.emissive_factor[0] > 0.0f || material.emissive_factor[1] > 0.0f ||
        material.emissive_factor[2] > 0.0f || material.emissive_texture.texture != nullptr) {
        record.emissive[0] = material.emissive_factor[0];
        record.emissive[1] = material.emissive_factor[1];
        record.emissive[2] = material.emissive_factor[2];
        record.emissiveScale = 1.0f;
        if (material.emissive_texture.texture != nullptr) {
            const std::string relative = TextureRelative(record.name, "emissive");
            if (ExportTexture(context, material.emissive_texture, relative, EEncode::Bc1Srgb,
                              72, 512)) {
                record.flags |= kMatEmissiveTex;
                record.emissiveTex = relative;
            }
        }
    }

    if (material.double_sided) record.flags |= kMatTwoSided;

    std::printf("[材质] %s：baseColor=(%.2f %.2f %.2f)，metallic=%.2f，roughness=%.2f，flags=0x%02X\n",
                record.name.c_str(), record.baseColor[0], record.baseColor[1],
                record.baseColor[2], record.metallic, record.roughness, record.flags);
    return record;
}

void BakePrimitive(BakeContext& context, const cgltf_primitive& primitive, const Mat4Col& world,
                   const std::string& partName, uint32_t materialIndex) {
    const cgltf_accessor* positions = nullptr;
    const cgltf_accessor* normals = nullptr;
    const cgltf_accessor* uvs = nullptr;
    const cgltf_accessor* tangents = nullptr;
    for (cgltf_size i = 0; i < primitive.attributes_count; ++i) {
        const cgltf_attribute& attribute = primitive.attributes[i];
        if (attribute.type == cgltf_attribute_type_position && attribute.index == 0) {
            positions = attribute.data;
        } else if (attribute.type == cgltf_attribute_type_normal && attribute.index == 0) {
            normals = attribute.data;
        } else if (attribute.type == cgltf_attribute_type_texcoord && attribute.index == 0) {
            uvs = attribute.data;
        } else if (attribute.type == cgltf_attribute_type_tangent && attribute.index == 0) {
            tangents = attribute.data;
        }
    }
    if (positions == nullptr || positions->count == 0) return;

    const uint32_t baseVertex = static_cast<uint32_t>(context.vertices.size());
    const size_t vertexCount = positions->count;

    float boundsMin[3] = {1e30f, 1e30f, 1e30f};
    float boundsMax[3] = {-1e30f, -1e30f, -1e30f};

    for (size_t i = 0; i < vertexCount; ++i) {
        PbrVertex vertex{};
        float value[4] = {0.0f, 0.0f, 0.0f, 0.0f};
        cgltf_accessor_read_float(positions, i, value, 3);
        TransformPoint(world, value, value);
        // glTF 右手系 → D3D 左手系：Z 取反
        value[2] = -value[2];
        vertex.position = Vec3{value[0], value[1], value[2]};
        for (int c = 0; c < 3; ++c) {
            boundsMin[c] = std::min(boundsMin[c], value[c]);
            boundsMax[c] = std::max(boundsMax[c], value[c]);
        }

        float normal[3] = {0.0f, 1.0f, 0.0f};
        if (normals != nullptr) {
            cgltf_accessor_read_float(normals, i, value, 3);
            TransformDirection(world, value, normal);
            normal[2] = -normal[2];
            Normalize3(normal);
        }
        vertex.normal = Vec3{normal[0], normal[1], normal[2]};

        float uv[2] = {0.0f, 0.0f};
        if (uvs != nullptr) {
            cgltf_accessor_read_float(uvs, i, value, 2);
            uv[0] = value[0];
            uv[1] = value[1];
        }
        vertex.uv = Vec2{uv[0], uv[1]};

        if (tangents != nullptr) {
            cgltf_accessor_read_float(tangents, i, value, 4);
            float tangent[3] = {value[0], value[1], value[2]};
            TransformDirection(world, tangent, tangent);
            tangent[2] = -tangent[2];
            Normalize3(tangent);
            vertex.tangent[0] = tangent[0];
            vertex.tangent[1] = tangent[1];
            vertex.tangent[2] = tangent[2];
            // 手性随 Z 镜像翻转
            vertex.tangent[3] = -value[3];
        } else {
            // 先占位，索引写完后统一按 Lengyel 方法生成
            vertex.tangent[0] = 0.0f;
            vertex.tangent[1] = 0.0f;
            vertex.tangent[2] = 0.0f;
            vertex.tangent[3] = 1.0f;
        }

        vertex.color = Vec3{1.0f, 1.0f, 1.0f};
        vertex.sway = Vec2{0.0f, 0.0f};
        context.vertices.push_back(vertex);
    }

    const uint32_t firstIndex = static_cast<uint32_t>(context.indices.size());
    if (primitive.indices != nullptr) {
        for (cgltf_size i = 0; i < primitive.indices->count; ++i) {
            // 合并缓冲里的索引要加上本 part 的顶点基址
            context.indices.push_back(
                baseVertex +
                static_cast<uint32_t>(cgltf_accessor_read_index(primitive.indices, i)));
        }
    } else {
        for (size_t i = 0; i < vertexCount; ++i) {
            context.indices.push_back(static_cast<uint32_t>(i));
        }
    }

    // 镜像 Z 之后必须反转三角形环绕顺序，否则背面剔除会把模型剔光
    for (size_t i = 0; i + 2 < context.indices.size() - firstIndex; i += 3) {
        std::swap(context.indices[firstIndex + i + 1], context.indices[firstIndex + i + 2]);
    }

    // 缺少 TANGENT 属性时生成切线（Lengyel 方法）
    bool needsTangents = true;
    for (size_t i = 0; i < vertexCount; ++i) {
        const PbrVertex& vertex = context.vertices[baseVertex + i];
        if (vertex.tangent[0] != 0.0f || vertex.tangent[1] != 0.0f || vertex.tangent[2] != 0.0f) {
            needsTangents = false;
            break;
        }
    }
    if (needsTangents) {
        std::vector<float> tangentAccum(vertexCount * 3, 0.0f);
        std::vector<float> bitangentAccum(vertexCount * 3, 0.0f);
        for (size_t i = firstIndex; i + 2 < context.indices.size(); i += 3) {
            const uint32_t i0 = context.indices[i] - baseVertex;
            const uint32_t i1 = context.indices[i + 1] - baseVertex;
            const uint32_t i2 = context.indices[i + 2] - baseVertex;
            if (i0 >= vertexCount || i1 >= vertexCount || i2 >= vertexCount) continue;
            const PbrVertex& v0 = context.vertices[baseVertex + i0];
            const PbrVertex& v1 = context.vertices[baseVertex + i1];
            const PbrVertex& v2 = context.vertices[baseVertex + i2];
            const float e1[3] = {v1.position.x - v0.position.x, v1.position.y - v0.position.y,
                                 v1.position.z - v0.position.z};
            const float e2[3] = {v2.position.x - v0.position.x, v2.position.y - v0.position.y,
                                 v2.position.z - v0.position.z};
            const float du1 = v1.uv.x - v0.uv.x;
            const float dv1 = v1.uv.y - v0.uv.y;
            const float du2 = v2.uv.x - v0.uv.x;
            const float dv2 = v2.uv.y - v0.uv.y;
            const float det = du1 * dv2 - du2 * dv1;
            if (std::fabs(det) < 1e-12f) continue;
            const float r = 1.0f / det;
            const float t[3] = {(e1[0] * dv2 - e2[0] * dv1) * r, (e1[1] * dv2 - e2[1] * dv1) * r,
                                (e1[2] * dv2 - e2[2] * dv1) * r};
            const float b[3] = {(e2[0] * du1 - e1[0] * du2) * r, (e2[1] * du1 - e1[1] * du2) * r,
                                (e2[2] * du1 - e1[2] * du2) * r};
            for (uint32_t index : {i0, i1, i2}) {
                for (int c = 0; c < 3; ++c) {
                    tangentAccum[index * 3 + c] += t[c];
                    bitangentAccum[index * 3 + c] += b[c];
                }
            }
        }
        for (size_t i = 0; i < vertexCount; ++i) {
            PbrVertex& vertex = context.vertices[baseVertex + i];
            float normal[3] = {vertex.normal.x, vertex.normal.y, vertex.normal.z};
            float tangent[3] = {tangentAccum[i * 3 + 0], tangentAccum[i * 3 + 1],
                                tangentAccum[i * 3 + 2]};
            const float projection = tangent[0] * normal[0] + tangent[1] * normal[1] +
                                     tangent[2] * normal[2];
            for (int c = 0; c < 3; ++c) tangent[c] -= normal[c] * projection;
            Normalize3(tangent);
            if (tangent[0] == 0.0f && tangent[1] == 0.0f && tangent[2] == 0.0f) {
                tangent[0] = 1.0f;
            }
            const float cross[3] = {normal[1] * tangent[2] - normal[2] * tangent[1],
                                    normal[2] * tangent[0] - normal[0] * tangent[2],
                                    normal[0] * tangent[1] - normal[1] * tangent[0]};
            const float sign =
                (cross[0] * bitangentAccum[i * 3 + 0] + cross[1] * bitangentAccum[i * 3 + 1] +
                 cross[2] * bitangentAccum[i * 3 + 2]) < 0.0f
                    ? -1.0f
                    : 1.0f;
            vertex.tangent[0] = tangent[0];
            vertex.tangent[1] = tangent[1];
            vertex.tangent[2] = tangent[2];
            vertex.tangent[3] = sign;
        }
    }

    PartRecord part;
    part.name = partName;
    part.firstIndex = firstIndex;
    part.indexCount = static_cast<uint32_t>(context.indices.size()) - firstIndex;
    part.vertexOffset = baseVertex;
    part.bounds[0] = boundsMin[0];
    part.bounds[1] = boundsMin[1];
    part.bounds[2] = boundsMin[2];
    part.bounds[3] = boundsMax[0];
    part.bounds[4] = boundsMax[1];
    part.bounds[5] = boundsMax[2];
    part.materialIndex = materialIndex;
    context.parts.push_back(part);
}

void AppendFloat(std::vector<uint8_t>& bytes, float value) {
    uint8_t raw[4];
    std::memcpy(raw, &value, 4);
    bytes.insert(bytes.end(), raw, raw + 4);
}

void AppendU32(std::vector<uint8_t>& bytes, uint32_t value) {
    bytes.push_back(static_cast<uint8_t>(value & 0xFF));
    bytes.push_back(static_cast<uint8_t>((value >> 8) & 0xFF));
    bytes.push_back(static_cast<uint8_t>((value >> 16) & 0xFF));
    bytes.push_back(static_cast<uint8_t>((value >> 24) & 0xFF));
}

bool WriteLmesh(const std::string& path, const BakeContext& context) {
    std::vector<uint8_t> bytes;
    bytes.insert(bytes.end(), {'L', 'M', 'S', 'H'});
    AppendU32(bytes, 1);
    AppendU32(bytes, static_cast<uint32_t>(context.parts.size()));
    AppendU32(bytes, static_cast<uint32_t>(context.vertices.size()));
    AppendU32(bytes, static_cast<uint32_t>(context.indices.size()));

    float bounds[6] = {1e30f, 1e30f, 1e30f, -1e30f, -1e30f, -1e30f};
    for (const PartRecord& part : context.parts) {
        for (int c = 0; c < 3; ++c) {
            bounds[c] = std::min(bounds[c], part.bounds[c]);
            bounds[3 + c] = std::max(bounds[3 + c], part.bounds[3 + c]);
        }
    }
    for (float value : bounds) AppendFloat(bytes, value);
    AppendU32(bytes, static_cast<uint32_t>(context.materials.size()));

    for (const PartRecord& part : context.parts) {
        char name[64] = {0};
        std::snprintf(name, sizeof(name), "%s", part.name.c_str());
        bytes.insert(bytes.end(), name, name + 64);
        AppendU32(bytes, part.firstIndex);
        AppendU32(bytes, part.indexCount);
        AppendU32(bytes, part.vertexOffset);
        for (float value : part.bounds) AppendFloat(bytes, value);
        AppendU32(bytes, part.materialIndex);
    }

    for (const PbrVertex& vertex : context.vertices) {
        AppendFloat(bytes, vertex.position.x);
        AppendFloat(bytes, vertex.position.y);
        AppendFloat(bytes, vertex.position.z);
        AppendFloat(bytes, vertex.normal.x);
        AppendFloat(bytes, vertex.normal.y);
        AppendFloat(bytes, vertex.normal.z);
        for (float value : vertex.tangent) AppendFloat(bytes, value);
        AppendFloat(bytes, vertex.uv.x);
        AppendFloat(bytes, vertex.uv.y);
        AppendFloat(bytes, vertex.color.x);
        AppendFloat(bytes, vertex.color.y);
        AppendFloat(bytes, vertex.color.z);
        AppendFloat(bytes, vertex.sway.x);
        AppendFloat(bytes, vertex.sway.y);
    }
    for (uint32_t index : context.indices) AppendU32(bytes, index);

    if (!WriteFile(path, bytes)) {
        std::fprintf(stderr, "[错误] 写 .lmesh 失败：%s\n", path.c_str());
        return false;
    }
    std::printf("[模型] %s：%zu part，%zu 顶点，%zu 索引，%zu 字节\n", path.c_str(),
                context.parts.size(), context.vertices.size(), context.indices.size(),
                bytes.size());
    return true;
}

bool WriteLmat(const std::string& path, const BakeContext& context) {
    std::string text;
    text += "# 由 tools/asset_bake 生成，请勿手改（改素材后重新烘焙）\n";
    text += "# flags：1 baseColor / 2 normal / 4 orm / 8 emissive / 16 双面 / 32 透明\n";
    for (const MaterialRecord& material : context.materials) {
        text += "[material]\n";
        text += "name=" + material.name + "\n";
        char buffer[256] = {0};
        std::snprintf(buffer, sizeof(buffer), "baseColor=%.4f %.4f %.4f\n", material.baseColor[0],
                      material.baseColor[1], material.baseColor[2]);
        text += buffer;
        std::snprintf(buffer, sizeof(buffer), "metallic=%.4f\n", material.metallic);
        text += buffer;
        std::snprintf(buffer, sizeof(buffer), "roughness=%.4f\n", material.roughness);
        text += buffer;
        std::snprintf(buffer, sizeof(buffer), "emissive=%.4f %.4f %.4f\n", material.emissive[0],
                      material.emissive[1], material.emissive[2]);
        text += buffer;
        std::snprintf(buffer, sizeof(buffer), "emissiveScale=%.4f\n", material.emissiveScale);
        text += buffer;
        std::snprintf(buffer, sizeof(buffer), "flags=%u\n", material.flags);
        text += buffer;
        if (!material.baseColorTex.empty()) text += "baseColorTex=" + material.baseColorTex + "\n";
        if (!material.normalTex.empty()) text += "normalTex=" + material.normalTex + "\n";
        if (!material.ormTex.empty()) text += "ormTex=" + material.ormTex + "\n";
        if (!material.emissiveTex.empty()) text += "emissiveTex=" + material.emissiveTex + "\n";
        text += "\n";
    }
    std::vector<uint8_t> bytes(text.begin(), text.end());
    return WriteFile(path, bytes);
}

int CommandModel(const std::string& gltfPath, const std::string& outDir,
                 const std::string& modelNameOverride) {
    cgltf_options options{};
    cgltf_data* data = nullptr;
    if (cgltf_parse_file(&options, gltfPath.c_str(), &data) != cgltf_result_success) {
        std::fprintf(stderr, "[错误] glTF 解析失败：%s\n", gltfPath.c_str());
        return 2;
    }
    if (cgltf_load_buffers(&options, data, gltfPath.c_str()) != cgltf_result_success) {
        std::fprintf(stderr, "[错误] glTF buffer 加载失败：%s\n", gltfPath.c_str());
        cgltf_free(data);
        return 2;
    }
    cgltf_validate(data);

    BakeContext context;
    context.modelName = modelNameOverride.empty() ? BaseNameOf(gltfPath) : modelNameOverride;
    context.outDir = outDir;
    context.gltfDir = DirectoryOf(gltfPath);
    EnsureDirectory(outDir);
    EnsureDirectory(outDir + "/textures");

    for (cgltf_size i = 0; i < data->materials_count; ++i) {
        context.materials.push_back(BakeMaterial(context, data->materials[i],
                                                 static_cast<uint32_t>(i)));
    }
    if (context.materials.empty()) {
        MaterialRecord fallback;
        fallback.name = context.modelName + "_default";
        context.materials.push_back(fallback);
    }

    for (cgltf_size i = 0; i < data->nodes_count; ++i) {
        const cgltf_node& node = data->nodes[i];
        if (node.mesh == nullptr) continue;
        Mat4Col world;
        cgltf_node_transform_world(&node, world.m);
        for (cgltf_size p = 0; p < node.mesh->primitives_count; ++p) {
            const cgltf_primitive& primitive = node.mesh->primitives[p];
            if (primitive.type != cgltf_primitive_type_triangles) continue;
            const uint32_t materialIndex =
                primitive.material != nullptr
                    ? static_cast<uint32_t>(primitive.material - data->materials)
                    : 0u;
            const char* nodeName = node.name != nullptr ? node.name : "part";
            const char* meshName = node.mesh->name != nullptr ? node.mesh->name : "mesh";
            std::string partName = std::string(nodeName);
            if (node.mesh->primitives_count > 1) {
                partName += "_" + std::string(meshName) + "_" + std::to_string(p);
            }
            BakePrimitive(context, primitive, world, partName, materialIndex);
        }
    }

    if (context.parts.empty()) {
        std::fprintf(stderr, "[错误] 没有三角面片可烘：%s\n", gltfPath.c_str());
        cgltf_free(data);
        return 4;
    }

    const bool okMesh = WriteLmesh(outDir + "/" + context.modelName + ".lmesh", context);
    const bool okMat = WriteLmat(outDir + "/" + context.modelName + ".lmat", context);
    cgltf_free(data);
    if (!okMesh || !okMat) return 3;

    std::printf("[完成] %s：%zu 三角形，%zu 材质\n", context.modelName.c_str(),
                context.indices.size() / 3, context.materials.size());
    return 0;
}

} // namespace

int main(int argc, char** argv) {
    if (argc < 2) {
        std::printf("asset_bake —— 离线资产烘焙工具\n"
                    "  asset_bake model <input.gltf> <outModelDir>\n"
                    "  asset_bake dds-color  <inImage> <out.dds>\n"
                    "  asset_bake dds-normal <inImage> <out.dds>\n"
                    "  asset_bake dds-orm    <rough|-> <ao|-> <metal|-> <out.dds>\n");
        return 1;
    }
    const std::string command = argv[1];
    if (command == "model" && argc >= 4) {
        return CommandModel(argv[2], argv[3], argc >= 5 ? argv[4] : std::string());
    }
    if (command == "dds-color" && argc >= 4) {
        return CommandDdsColor(argv[2], argv[3]);
    }
    if (command == "dds-normal" && argc >= 4) {
        return CommandDdsNormal(argv[2], argv[3]);
    }
    if (command == "dds-orm" && argc >= 6) {
        return CommandDdsOrm(argv[2], argv[3], argv[4], argv[5]);
    }
    std::fprintf(stderr, "[错误] 参数不合法\n");
    return 1;
}
