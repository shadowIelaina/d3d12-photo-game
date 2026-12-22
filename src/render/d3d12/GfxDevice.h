#pragma once
// =============================================================================
// GfxDevice.h —— D3D12 设备/交换链/离屏目标/描述符堆/常量环/Fence/窗口 resize
// 帧结构：3 帧飞行（kFrameCount = 3），每帧独立分配器 + 命令列表 + Fence 值。
//
// v0.3.0（render-spec/02 第 5、9 节）：
//   · SRV 堆扩到 512，index 0..15 留给 ImGui 字体，材质块从 20 开始
//   · RTV 堆 16（后台缓冲 3 + HDR + LDR + Bloom 5），DSV 堆 2（场景深度 + 阴影）
//   · 场景不再直接画到后台缓冲：HDR → Bloom → LDR → FXAA → 后台缓冲 → ImGui
//   · b0 帧常量改成 CBV，用每帧 64 KB 的常量环（256 字节对齐切分）
// =============================================================================
#if defined(_WIN32)

#include <functional>

#include "D3D12Common.h"

namespace lantern {
namespace gfx {

// 设备初始化选项（放在类外：嵌套类带默认成员初始化器时，
// GCC 不允许在同一个类的默认实参里使用它）
struct GfxInitOptions {
    // --debug-layer：设备创建前启用 D3D12 调试层，并把 InfoQueue 的
    // DEBUG/WARNING/ERROR 逐条写进 lantern.log（默认关，不影响发布版性能）
    bool debugLayer = false;
};

class GfxDevice {
public:
    static constexpr UINT kFrameCount = gfx::kFrameCount;

    struct SrvAllocation {
        D3D12_CPU_DESCRIPTOR_HANDLE cpu{};
        D3D12_GPU_DESCRIPTOR_HANDLE gpu{};
    };

    using InitOptions = GfxInitOptions;

    void Init(HWND hwnd, UINT width, UINT height, const InitOptions& options = InitOptions());
    void Shutdown();
    void Resize(UINT width, UINT height);

    // 把 InfoQueue 里积压的消息全部写进日志（未启用调试层时是空操作）
    void DrainDebugMessages(const char* stage);
    bool DebugLayerActive() const { return debugLayer_; }

    // 一帧：等待该帧上一轮 GPU 工作 -> 重置分配器/命令列表 -> 后台缓冲转 RT（不清屏）
    void BeginFrame();
    // 提交：后台缓冲转 PRESENT -> ExecuteCommandLists -> Present -> 记录 Fence
    void EndFrame(bool vsync);
    void WaitForGpu();

    // 一次性提交（Init 期的网格/贴图上传、IBL 烘焙）：内部 WaitForGpu + 一次 fence
    void Immediate(const std::function<void(ID3D12GraphicsCommandList*)>& fn);

    bool Ready() const { return device_ != nullptr; }
    UINT Width() const { return width_; }
    UINT Height() const { return height_; }
    float Aspect() const {
        return height_ > 0 ? static_cast<float>(width_) / static_cast<float>(height_) : 16.0f / 9.0f;
    }

    ID3D12Device* Device() const { return device_.Get(); }
    ID3D12CommandQueue* Queue() const { return queue_.Get(); }
    ID3D12GraphicsCommandList* CommandList() const { return commandList_.Get(); }
    ID3D12DescriptorHeap* SrvHeap() const { return srvHeap_.Get(); }
    UINT SrvDescriptorSize() const { return srvDescriptorSize_; }
    DXGI_FORMAT BackBufferFormat() const { return kBackBufferFormat; }
    DXGI_FORMAT DepthFormat() const { return kDepthFormat; }
    D3D12_CPU_DESCRIPTOR_HANDLE CurrentRtv() const;

    // ---------------- 常量环（b0 帧常量） ----------------
    // 返回 256 字节对齐的 GPU 地址；每帧 BeginFrame 重置写指针
    D3D12_GPU_VIRTUAL_ADDRESS AllocConstants(UINT sizeInBytes);
    // 同时给出 CPU 可写指针（常量环常驻映射，写 cbuf 不需要 Map/Unmap）
    D3D12_GPU_VIRTUAL_ADDRESS AllocConstants(UINT sizeInBytes, void*& cpuPointer);
    D3D12_GPU_VIRTUAL_ADDRESS FrameCbAddress() const { return frameCbAddress_; }

    // ---------------- 描述符 ----------------
    D3D12_CPU_DESCRIPTOR_HANDLE SrvCpu(UINT index) const;
    D3D12_GPU_DESCRIPTOR_HANDLE SrvGpu(UINT index) const;
    D3D12_CPU_DESCRIPTOR_HANDLE RtvCpu(UINT index) const;
    D3D12_CPU_DESCRIPTOR_HANDLE DsvCpu(UINT index) const;

    // ImGui 字体纹理需要从着色器可见堆里分配一个 SRV（只能落在 0..15）
    SrvAllocation AllocateSrv();

    // ---------------- 离屏目标 ----------------
    ID3D12Resource* HdrTarget() const { return hdrTarget_.Get(); }
    ID3D12Resource* LdrTarget() const { return ldrTarget_.Get(); }
    ID3D12Resource* BloomTarget(UINT mip) const {
        return mip < kBloomMipCount ? bloomTargets_[mip].Get() : nullptr;
    }
    ID3D12Resource* ShadowMap() const { return shadowMap_.Get(); }
    ID3D12Resource* SceneDepth() const { return depthBuffer_.Get(); }

    D3D12_CPU_DESCRIPTOR_HANDLE HdrRtv() const { return RtvCpu(kRtvHdr); }
    D3D12_CPU_DESCRIPTOR_HANDLE LdrRtv() const { return RtvCpu(kRtvLdr); }
    D3D12_CPU_DESCRIPTOR_HANDLE BloomRtv(UINT mip) const { return RtvCpu(kRtvBloomBase + mip); }
    D3D12_CPU_DESCRIPTOR_HANDLE SceneDsv() const { return DsvCpu(kDsvScene); }
    D3D12_CPU_DESCRIPTOR_HANDLE ShadowDsv() const { return DsvCpu(kDsvShadow); }
    UINT BloomWidth(UINT mip) const { return mip < kBloomMipCount ? bloomWidth_[mip] : 0; }
    UINT BloomHeight(UINT mip) const { return mip < kBloomMipCount ? bloomHeight_[mip] : 0; }

    // SRV 写入辅助：材质/IBL/目标都从这里进堆
    void WriteSrvTexture2D(ID3D12Resource* resource, DXGI_FORMAT format, UINT mipLevels,
                           UINT index);
    void WriteSrvTextureCube(ID3D12Resource* resource, DXGI_FORMAT format, UINT mipLevels,
                             UINT index);
    void WriteSrvTexture2DArray(ID3D12Resource* resource, DXGI_FORMAT format, UINT mipLevels,
                                UINT arraySize, UINT index);
    void WriteUavTexture2DArray(ID3D12Resource* resource, DXGI_FORMAT format, UINT mipSlice,
                                UINT arraySize, UINT index);

private:
    void CreateFactoryAndDevice();
    void CreateSwapChain(HWND hwnd);
    void CreateDescriptorHeaps();
    void CreateRenderTargets();
    void CreateDepthBuffer();
    void CreateOffscreenTargets();
    void ReleaseOffscreenTargets();
    void CreateShadowMap();
    void CreateConstantRing();
    void ReleaseConstantRing();
    void CreateCommandObjects();
    void CreateFence();
    void WaitForFence(UINT64 value);
    void ReleaseRenderTargets();

    static constexpr DXGI_FORMAT kBackBufferFormat = DXGI_FORMAT_R8G8B8A8_UNORM;
    static constexpr DXGI_FORMAT kDepthFormat = DXGI_FORMAT_D32_FLOAT;
    static constexpr DXGI_FORMAT kHdrFormat = DXGI_FORMAT_R16G16B16A16_FLOAT;

    ComPtr<IDXGIFactory6> factory_;
    ComPtr<ID3D12Device> device_;
    ComPtr<ID3D12CommandQueue> queue_;
    ComPtr<IDXGISwapChain4> swapChain_;

    ComPtr<ID3D12DescriptorHeap> rtvHeap_;
    ComPtr<ID3D12DescriptorHeap> dsvHeap_;
    ComPtr<ID3D12DescriptorHeap> srvHeap_;
    UINT rtvDescriptorSize_ = 0;
    UINT dsvDescriptorSize_ = 0;
    UINT srvDescriptorSize_ = 0;
    UINT nextSrvIndex_ = 0;

    ComPtr<ID3D12Resource> renderTargets_[kFrameCount];
    ComPtr<ID3D12Resource> depthBuffer_;

    // v0.3.0 离屏目标
    ComPtr<ID3D12Resource> hdrTarget_;
    ComPtr<ID3D12Resource> ldrTarget_;
    ComPtr<ID3D12Resource> bloomTargets_[kBloomMipCount];
    UINT bloomWidth_[kBloomMipCount] = {0, 0, 0, 0, 0};
    UINT bloomHeight_[kBloomMipCount] = {0, 0, 0, 0, 0};
    ComPtr<ID3D12Resource> shadowMap_;

    // 常量环：3 帧各一块 UPLOAD，常驻映射
    ComPtr<ID3D12Resource> frameCbRing_[kFrameCount];
    void* frameCbMapped_[kFrameCount] = {nullptr, nullptr, nullptr};
    UINT frameCbOffset_ = 0;
    D3D12_GPU_VIRTUAL_ADDRESS frameCbAddress_ = 0;

    ComPtr<ID3D12CommandAllocator> allocators_[kFrameCount];
    ComPtr<ID3D12GraphicsCommandList> commandList_;

    ComPtr<ID3D12Fence> fence_;
    HANDLE fenceEvent_ = nullptr;
    UINT64 fenceValue_ = 0;
    UINT64 frameFenceValues_[kFrameCount] = {0, 0, 0};
    UINT frameIndex_ = 0;

    // v0.3.2：--debug-layer 时启用的 InfoQueue（默认空，所有 Drain 调用都是空操作）
    bool debugLayer_ = false;
    ComPtr<ID3D12InfoQueue> infoQueue_;
    UINT64 debugMessageCount_ = 0;

    UINT frameTraceCount_ = 0;  // 只为前 3 帧打印阶段日志

    UINT width_ = 0;
    UINT height_ = 0;
};

} // namespace gfx
} // namespace lantern

#endif // _WIN32
