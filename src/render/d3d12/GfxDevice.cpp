// =============================================================================
// GfxDevice.cpp —— D3D12 设备与帧管理实现
// =============================================================================
#if defined(_WIN32)

#include "GfxDevice.h"

namespace lantern {
namespace gfx {

void GfxDevice::Init(HWND hwnd, UINT width, UINT height) {
    width_ = width;
    height_ = height;

#if defined(_DEBUG)
    // 调试层：仅 Debug 构建启用，Release 不要求安装 Graphics Tools
    ComPtr<ID3D12Debug> debugController;
    if (SUCCEEDED(D3D12GetDebugInterface(IID_PPV_ARGS(&debugController)))) {
        debugController->EnableDebugLayer();
    }
#endif

    CreateFactoryAndDevice();
    CreateCommandObjects();
    CreateSwapChain(hwnd);
    CreateDescriptorHeaps();
    CreateRenderTargets();
    CreateDepthBuffer();
    CreateFence();

    frameIndex_ = swapChain_->GetCurrentBackBufferIndex();
}

void GfxDevice::CreateFactoryAndDevice() {
    UINT factoryFlags = 0;
#if defined(_DEBUG)
    factoryFlags |= DXGI_CREATE_FACTORY_DEBUG;
#endif
    ThrowIfFailed(CreateDXGIFactory2(factoryFlags, IID_PPV_ARGS(&factory_)),
                  "CreateDXGIFactory2");

    // 默认适配器即可；如需指定独显可改用 EnumAdapterByGpuPreference
    ThrowIfFailed(D3D12CreateDevice(nullptr, D3D_FEATURE_LEVEL_11_0, IID_PPV_ARGS(&device_)),
                  "D3D12CreateDevice");
}

void GfxDevice::CreateCommandObjects() {
    D3D12_COMMAND_QUEUE_DESC queueDesc{};
    queueDesc.Type = D3D12_COMMAND_LIST_TYPE_DIRECT;
    queueDesc.Priority = D3D12_COMMAND_QUEUE_PRIORITY_NORMAL;
    queueDesc.Flags = D3D12_COMMAND_QUEUE_FLAG_NONE;
    queueDesc.NodeMask = 0;
    ThrowIfFailed(device_->CreateCommandQueue(&queueDesc, IID_PPV_ARGS(&queue_)),
                  "CreateCommandQueue");

    for (UINT i = 0; i < kFrameCount; ++i) {
        ThrowIfFailed(device_->CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE_DIRECT,
                                                      IID_PPV_ARGS(&allocators_[i])),
                      "CreateCommandAllocator");
    }

    ThrowIfFailed(device_->CreateCommandList(0, D3D12_COMMAND_LIST_TYPE_DIRECT,
                                             allocators_[0].Get(), nullptr,
                                             IID_PPV_ARGS(&commandList_)),
                  "CreateCommandList");
    ThrowIfFailed(commandList_->Close(), "CommandList::Close");
}

void GfxDevice::CreateSwapChain(HWND hwnd) {
    DXGI_SWAP_CHAIN_DESC1 desc{};
    desc.Width = width_;
    desc.Height = height_;
    desc.Format = kBackBufferFormat;
    desc.Stereo = FALSE;
    desc.SampleDesc.Count = 1;
    desc.SampleDesc.Quality = 0;
    desc.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
    desc.BufferCount = kFrameCount;
    desc.Scaling = DXGI_SCALING_STRETCH;
    desc.SwapEffect = DXGI_SWAP_EFFECT_FLIP_DISCARD;
    desc.AlphaMode = DXGI_ALPHA_MODE_IGNORE;
    desc.Flags = 0;

    ComPtr<IDXGISwapChain1> swapChain1;
    ThrowIfFailed(factory_->CreateSwapChainForHwnd(queue_.Get(), hwnd, &desc, nullptr, nullptr,
                                                   swapChain1.GetAddressOf()),
                  "CreateSwapChainForHwnd");
    ThrowIfFailed(factory_->MakeWindowAssociation(hwnd, DXGI_MWA_NO_ALT_ENTER),
                  "MakeWindowAssociation");
    ThrowIfFailed(swapChain1.As(&swapChain_), "QueryInterface IDXGISwapChain4");
}

void GfxDevice::CreateDescriptorHeaps() {
    D3D12_DESCRIPTOR_HEAP_DESC rtvDesc{};
    rtvDesc.Type = D3D12_DESCRIPTOR_HEAP_TYPE_RTV;
    rtvDesc.NumDescriptors = kFrameCount;
    rtvDesc.Flags = D3D12_DESCRIPTOR_HEAP_FLAG_NONE;
    rtvDesc.NodeMask = 0;
    ThrowIfFailed(device_->CreateDescriptorHeap(&rtvDesc, IID_PPV_ARGS(&rtvHeap_)),
                  "CreateDescriptorHeap(RTV)");
    rtvDescriptorSize_ = device_->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_RTV);

    D3D12_DESCRIPTOR_HEAP_DESC dsvDesc{};
    dsvDesc.Type = D3D12_DESCRIPTOR_HEAP_TYPE_DSV;
    dsvDesc.NumDescriptors = 1;
    dsvDesc.Flags = D3D12_DESCRIPTOR_HEAP_FLAG_NONE;
    dsvDesc.NodeMask = 0;
    ThrowIfFailed(device_->CreateDescriptorHeap(&dsvDesc, IID_PPV_ARGS(&dsvHeap_)),
                  "CreateDescriptorHeap(DSV)");
    dsvHandle_ = dsvHeap_->GetCPUDescriptorHandleForHeapStart();

    D3D12_DESCRIPTOR_HEAP_DESC srvDesc{};
    srvDesc.Type = D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV;
    srvDesc.NumDescriptors = kSrvHeapSize;
    srvDesc.Flags = D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE;
    srvDesc.NodeMask = 0;
    ThrowIfFailed(device_->CreateDescriptorHeap(&srvDesc, IID_PPV_ARGS(&srvHeap_)),
                  "CreateDescriptorHeap(SRV)");
    srvDescriptorSize_ =
        device_->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV);
}

void GfxDevice::CreateRenderTargets() {
    D3D12_CPU_DESCRIPTOR_HANDLE handle = rtvHeap_->GetCPUDescriptorHandleForHeapStart();
    for (UINT i = 0; i < kFrameCount; ++i) {
        ThrowIfFailed(swapChain_->GetBuffer(i, IID_PPV_ARGS(&renderTargets_[i])),
                      "SwapChain::GetBuffer");
        device_->CreateRenderTargetView(renderTargets_[i].Get(), nullptr, handle);
        handle.ptr += rtvDescriptorSize_;
    }
}

void GfxDevice::CreateDepthBuffer() {
    D3D12_CLEAR_VALUE clear{};
    clear.Format = kDepthFormat;
    clear.DepthStencil.Depth = 1.0f;
    clear.DepthStencil.Stencil = 0;

    const D3D12_RESOURCE_DESC desc =
        Texture2DDesc(width_, height_, kDepthFormat, D3D12_RESOURCE_FLAG_ALLOW_DEPTH_STENCIL);
    const D3D12_HEAP_PROPERTIES heap = HeapProps(D3D12_HEAP_TYPE_DEFAULT);
    ThrowIfFailed(device_->CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE, &desc,
                                                   D3D12_RESOURCE_STATE_DEPTH_WRITE, &clear,
                                                   IID_PPV_ARGS(&depthBuffer_)),
                  "CreateCommittedResource(Depth)");

    D3D12_DEPTH_STENCIL_VIEW_DESC dsvDesc{};
    dsvDesc.Format = kDepthFormat;
    dsvDesc.ViewDimension = D3D12_DSV_DIMENSION_TEXTURE2D;
    dsvDesc.Flags = D3D12_DSV_FLAG_NONE;
    device_->CreateDepthStencilView(depthBuffer_.Get(), &dsvDesc, dsvHandle_);
}

void GfxDevice::CreateFence() {
    ThrowIfFailed(device_->CreateFence(0, D3D12_FENCE_FLAG_NONE, IID_PPV_ARGS(&fence_)),
                  "CreateFence");
    fenceValue_ = 0;
    fenceEvent_ = CreateEventW(nullptr, FALSE, FALSE, nullptr);
    if (fenceEvent_ == nullptr) {
        ThrowIfFailed(HRESULT_FROM_WIN32(GetLastError()), "CreateEvent");
    }
}

void GfxDevice::WaitForFence(UINT64 value) {
    if (fence_->GetCompletedValue() < value) {
        ThrowIfFailed(fence_->SetEventOnCompletion(value, fenceEvent_), "SetEventOnCompletion");
        WaitForSingleObject(fenceEvent_, INFINITE);
    }
}

void GfxDevice::WaitForGpu() {
    if (!queue_ || !fence_) return;
    const UINT64 value = ++fenceValue_;
    ThrowIfFailed(queue_->Signal(fence_.Get(), value), "Queue::Signal");
    WaitForFence(value);
}

void GfxDevice::BeginFrame() {
    frameIndex_ = swapChain_->GetCurrentBackBufferIndex();
    WaitForFence(frameFenceValues_[frameIndex_]);

    ThrowIfFailed(allocators_[frameIndex_]->Reset(), "CommandAllocator::Reset");
    ThrowIfFailed(commandList_->Reset(allocators_[frameIndex_].Get(), nullptr),
                  "CommandList::Reset");

    D3D12_RESOURCE_BARRIER barrier = TransitionBarrier(
        renderTargets_[frameIndex_].Get(), D3D12_RESOURCE_STATE_PRESENT,
        D3D12_RESOURCE_STATE_RENDER_TARGET);
    commandList_->ResourceBarrier(1, &barrier);

    D3D12_CPU_DESCRIPTOR_HANDLE rtv = CurrentRtv();
    D3D12_CPU_DESCRIPTOR_HANDLE dsv = DsvHandle();
    commandList_->OMSetRenderTargets(1, &rtv, FALSE, &dsv);

    D3D12_VIEWPORT viewport{0.0f, 0.0f, static_cast<float>(width_),
                            static_cast<float>(height_), 0.0f, 1.0f};
    D3D12_RECT scissor{0, 0, static_cast<LONG>(width_), static_cast<LONG>(height_)};
    commandList_->RSSetViewports(1, &viewport);
    commandList_->RSSetScissorRects(1, &scissor);

    const float clearColor[4] = {0.055f, 0.065f, 0.085f, 1.0f};
    commandList_->ClearRenderTargetView(rtv, clearColor, 0, nullptr);
    commandList_->ClearDepthStencilView(dsv, D3D12_CLEAR_FLAG_DEPTH, 1.0f, 0, 0, nullptr);
}

void GfxDevice::EndFrame(bool vsync) {
    D3D12_RESOURCE_BARRIER barrier = TransitionBarrier(
        renderTargets_[frameIndex_].Get(), D3D12_RESOURCE_STATE_RENDER_TARGET,
        D3D12_RESOURCE_STATE_PRESENT);
    commandList_->ResourceBarrier(1, &barrier);

    ThrowIfFailed(commandList_->Close(), "CommandList::Close");
    ID3D12CommandList* lists[] = {commandList_.Get()};
    queue_->ExecuteCommandLists(1, lists);

    ThrowIfFailed(swapChain_->Present(vsync ? 1 : 0, 0), "SwapChain::Present");

    // 记录本帧的 Fence 值，下一轮 BeginFrame 会等待复用该分配器
    frameFenceValues_[frameIndex_] = ++fenceValue_;
    ThrowIfFailed(queue_->Signal(fence_.Get(), fenceValue_), "Queue::Signal(Frame)");
}

void GfxDevice::Resize(UINT width, UINT height) {
    if (!swapChain_ || width == 0 || height == 0) return;
    if (width == width_ && height == height_) return;

    WaitForGpu();

    ReleaseRenderTargets();
    depthBuffer_.Reset();

    ThrowIfFailed(swapChain_->ResizeBuffers(0, width, height, kBackBufferFormat, 0),
                  "SwapChain::ResizeBuffers");

    width_ = width;
    height_ = height;
    CreateRenderTargets();
    CreateDepthBuffer();

    frameIndex_ = swapChain_->GetCurrentBackBufferIndex();
    for (UINT i = 0; i < kFrameCount; ++i) {
        frameFenceValues_[i] = fenceValue_;
    }
}

void GfxDevice::ReleaseRenderTargets() {
    for (UINT i = 0; i < kFrameCount; ++i) {
        renderTargets_[i].Reset();
    }
}

D3D12_CPU_DESCRIPTOR_HANDLE GfxDevice::CurrentRtv() const {
    D3D12_CPU_DESCRIPTOR_HANDLE handle = rtvHeap_->GetCPUDescriptorHandleForHeapStart();
    handle.ptr += static_cast<SIZE_T>(frameIndex_) * rtvDescriptorSize_;
    return handle;
}

GfxDevice::SrvAllocation GfxDevice::AllocateSrv() {
    SrvAllocation allocation;
    const UINT index = nextSrvIndex_ % kSrvHeapSize;
    ++nextSrvIndex_;

    allocation.cpu = srvHeap_->GetCPUDescriptorHandleForHeapStart();
    allocation.gpu = srvHeap_->GetGPUDescriptorHandleForHeapStart();
    allocation.cpu.ptr += static_cast<SIZE_T>(index) * srvDescriptorSize_;
    allocation.gpu.ptr += static_cast<SIZE_T>(index) * srvDescriptorSize_;
    return allocation;
}

void GfxDevice::Shutdown() {
    if (!device_) return;
    WaitForGpu();

    if (swapChain_) {
        swapChain_->SetFullscreenState(FALSE, nullptr);
    }
    if (fenceEvent_ != nullptr) {
        CloseHandle(fenceEvent_);
        fenceEvent_ = nullptr;
    }

    ReleaseRenderTargets();
    depthBuffer_.Reset();
    fence_.Reset();
    commandList_.Reset();
    for (UINT i = 0; i < kFrameCount; ++i) allocators_[i].Reset();
    srvHeap_.Reset();
    dsvHeap_.Reset();
    rtvHeap_.Reset();
    swapChain_.Reset();
    queue_.Reset();
    device_.Reset();
    factory_.Reset();
}

} // namespace gfx
} // namespace lantern

#endif // _WIN32
