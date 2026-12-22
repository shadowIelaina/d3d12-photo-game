#pragma once
// =============================================================================
// TextureLoader.h —— 贴图加载（离线烘焙好的 DDS + Radiance HDR）
// 设计取舍（render-spec/02 第 6 节）：
//   · 运行时不解码 JPEG/PNG，也不做 mip 生成与 BC 压缩：全部放在离线烘焙工具里；
//   · 这里只解析 DDS 头（DX10 扩展头）+ 逐 subresource CopyTextureRegion；
//   · HDR（RGBE + RLE）只用于 IBL，解成 R16G16B16A16_FLOAT 的等距柱状图。
// =============================================================================
#if defined(_WIN32)

#include <string>
#include <vector>

#include "D3D12Common.h"
#include "GfxDevice.h"

namespace lantern {
namespace gfx {

struct TextureResource {
    ComPtr<ID3D12Resource> resource;
    DXGI_FORMAT format = DXGI_FORMAT_UNKNOWN;
    UINT width = 0;
    UINT height = 0;
    UINT mips = 1;
    UINT arraySize = 1;
    UINT64 bytes = 0;
    std::string debugName;
};

class TextureLoader {
public:
    // 创建 4 张 1×1 默认贴图（白 / 平法线 / 默认 ORM / 黑自发光），
    // SRV 固定落在 kSrvDefaultMaterial..+3
    void InitDefaults(GfxDevice& gfx);
    void Shutdown();

    // 相对 assets 根目录的 DDS 路径；失败返回 nullptr（调用方退默认贴图，不抛异常）
    const TextureResource* LoadDds(GfxDevice& gfx, const std::string& relativePath);

    // 等距柱状 HDR：解码后上传成 R16G16B16A16_FLOAT（失败返回 nullptr）
    TextureResource* LoadEquirectFromHdr(GfxDevice& gfx, const std::string& relativePath);

    // 没有 HDRI 时也建一张 1×1 的占位等距柱状图，保证描述符表永远有效
    TextureResource* CreatePlaceholderEquirect(GfxDevice& gfx);

    const TextureResource* DefaultTexture(UINT slot) const {
        return slot < 4 ? &defaults_[slot] : nullptr;
    }
    DXGI_FORMAT DefaultFormat(UINT slot) const {
        return slot < 4 ? defaults_[slot].format : DXGI_FORMAT_R8G8B8A8_UNORM;
    }

    UINT64 TotalTextureBytes() const { return totalBytes_; }
    UINT LoadedCount() const { return loadedCount_; }
    // v0.3.2：校验失败被跳过的贴图数（不中断启动，材质退默认贴图）
    UINT RejectedCount() const { return rejectedCount_; }

    // 资源根目录（= exe 同级的 assets），LoadDds 用相对路径拼接
    void SetRoot(const std::string& rootAssetsDir) { root_ = rootAssetsDir; }
    const std::string& Root() const { return root_; }

private:
    std::string ResolvePath(const std::string& relativePath) const;
    TextureResource* UploadDds(GfxDevice& gfx, const std::string& path,
                               const std::vector<uint8_t>& fileBytes);
    TextureResource* UploadFloatEquirect(GfxDevice& gfx, UINT width, UINT height,
                                         const std::vector<float>& rgba,
                                         const std::string& debugName);
    TextureResource CreateSolid(GfxDevice& gfx, UINT r, UINT g, UINT b, UINT a,
                                const char* debugName, UINT srvIndex);

    TextureResource defaults_[4];
    std::string root_;                      // 资源根目录（assets）
    std::vector<TextureResource*> loaded_;  // 生命周期归本对象
    TextureResource* equirect_ = nullptr;
    UINT64 totalBytes_ = 0;
    UINT loadedCount_ = 0;
    UINT rejectedCount_ = 0;
};

// Radiance .hdr 解码（RGBE + 新式 RLE），输出线性 float RGBA
bool DecodeRadianceHdr(const std::vector<uint8_t>& fileBytes, UINT& width, UINT& height,
                       std::vector<float>& outRgba);

} // namespace gfx
} // namespace lantern

#endif // _WIN32
