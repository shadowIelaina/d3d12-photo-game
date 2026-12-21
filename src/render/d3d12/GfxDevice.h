#pragma once
// =============================================================================
// GfxDevice.h —— D3D12 设备/交换链/深度缓冲/描述符堆/Fence/窗口 resize
// 帧结构：3 帧飞行（FrameCount = 3），每帧独立分配器 + 命令列表 + Fence 值。
// =============================================================================
#if defined(_WIN32)

#include <cstdint>

#include "D3D12Common.h"

namespace lantern {
namespace gfx {

class GfxDevice {
public:
    static constexpr UINT kFrameCount = 3;
    static constexpr UINT kSrvHeapSize = 64;

    struct SrvAllocation {
        D3D12_CPU_DESCRIPTOR_HANDLE cpu{};
        D3D12_GPU_DESCRIPTOR_HANDLE gpu{};
    };

    void Init(HWND hwnd, UINT width, UINT height);
    void Shutdown();
    void Resize(UINT width, UINT height);

    // 一帧：等待该帧上一轮 GPU 工作 -> 重置 -> 绑定 RTV/DSV -> 清屏
    void BeginFrame();
    // 提交：RTV 转 PRESENT -> ExecuteCommandLists -> Present -> 记录 Fence
    void EndFrame(bool vsync);
    void WaitForGpu();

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
    D3D12_CPU_DESCRIPTOR_HANDLE DsvHandle() const { return dsvHandle_; }

    // ImGui 字体纹理需要从着色器可见堆里分配一个 SRV
    SrvAllocation AllocateSrv();

private:
    void CreateFactoryAndDevice();
    void CreateSwapChain(HWND hwnd);
    void CreateDescriptorHeaps();
    void CreateRenderTargets();
    void CreateDepthBuffer();
    void CreateCommandObjects();
    void CreateFence();
    void WaitForFence(UINT64 value);
    void ReleaseRenderTargets();

    static constexpr DXGI_FORMAT kBackBufferFormat = DXGI_FORMAT_R8G8B8A8_UNORM;
    static constexpr DXGI_FORMAT kDepthFormat = DXGI_FORMAT_D32_FLOAT;

    ComPtr<IDXGIFactory6> factory_;
    ComPtr<ID3D12Device> device_;
    ComPtr<ID3D12CommandQueue> queue_;
    ComPtr<IDXGISwapChain4> swapChain_;

    ComPtr<ID3D12DescriptorHeap> rtvHeap_;
    ComPtr<ID3D12DescriptorHeap> dsvHeap_;
    ComPtr<ID3D12DescriptorHeap> srvHeap_;
    UINT rtvDescriptorSize_ = 0;
    UINT srvDescriptorSize_ = 0;
    D3D12_CPU_DESCRIPTOR_HANDLE dsvHandle_{};
    UINT nextSrvIndex_ = 0;

    ComPtr<ID3D12Resource> renderTargets_[kFrameCount];
    ComPtr<ID3D12Resource> depthBuffer_;

    ComPtr<ID3D12CommandAllocator> allocators_[kFrameCount];
    ComPtr<ID3D12GraphicsCommandList> commandList_;

    ComPtr<ID3D12Fence> fence_;
    HANDLE fenceEvent_ = nullptr;
    UINT64 fenceValue_ = 0;
    UINT64 frameFenceValues_[kFrameCount] = {0, 0, 0};
    UINT frameIndex_ = 0;

    UINT frameTraceCount_ = 0;  // 只为前 3 帧打印阶段日志

    UINT width_ = 0;
    UINT height_ = 0;
};

} // namespace gfx
} // namespace lantern

#endif // _WIN32
