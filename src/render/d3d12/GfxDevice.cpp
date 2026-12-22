// =============================================================================
// GfxDevice.cpp —— D3D12 设备与帧管理实现
// v0.3.0：HDR/LDR/Bloom 离屏目标、2048² 阴影图、CB 常量环、512 SRV 堆。
// =============================================================================
#if defined(_WIN32)

#include "GfxDevice.h"

#include <vector>

namespace lantern {
namespace gfx {

void GfxDevice::Init(HWND hwnd, UINT width, UINT height, const InitOptions& options) {
    width_ = width;
    height_ = height;
    debugLayer_ = options.debugLayer;
    log::Info("初始化图形设备：窗口尺寸 %ux%u（--debug-layer：%s）", width, height,
              debugLayer_ ? "开" : "关");

    // 调试层必须在 D3D12CreateDevice 之前启用，之后无法再打开
    if (debugLayer_) {
        ComPtr<ID3D12Debug> debugController;
        if (SUCCEEDED(D3D12GetDebugInterface(IID_PPV_ARGS(&debugController))) && debugController) {
            debugController->EnableDebugLayer();
            log::Info("D3D12 调试层已启用（--debug-layer）：InfoQueue 消息会逐条写入本日志");
        } else {
            log::Warn("--debug-layer 请求失败：系统未安装「图形工具」可选功能，"
                      "将不带调试层继续运行");
            debugLayer_ = false;
        }
    } else {
#if defined(_DEBUG)
        log::Info("Debug 构建但未加 --debug-layer：不启用调试层（避免拖慢启动）");
#else
        log::Info("Release 构建：未启用 D3D12 调试层（需要时加 --debug-layer）");
#endif
    }

    CreateFactoryAndDevice();
    CreateCommandObjects();
    CreateSwapChain(hwnd);
    CreateDescriptorHeaps();
    CreateRenderTargets();
    CreateDepthBuffer();
    CreateOffscreenTargets();
    CreateShadowMap();
    CreateConstantRing();
    CreateFence();

    frameIndex_ = swapChain_->GetCurrentBackBufferIndex();
    DrainDebugMessages("Init");
    log::Info("图形设备初始化完成，当前后台缓冲索引 %u", frameIndex_);
}

void GfxDevice::DrainDebugMessages(const char* stage) {
    if (!debugLayer_ || !infoQueue_) return;
    const UINT64 count = infoQueue_->GetNumStoredMessages();
    if (count == 0) return;

    for (UINT64 i = 0; i < count; ++i) {
        SIZE_T length = 0;
        if (FAILED(infoQueue_->GetMessage(i, nullptr, &length)) || length == 0) continue;
        std::vector<uint8_t> buffer(length);
        auto* message = reinterpret_cast<D3D12_MESSAGE*>(buffer.data());
        if (FAILED(infoQueue_->GetMessage(i, message, &length))) continue;
        const char* text = message->pDescription != nullptr ? message->pDescription : "(无描述)";
        ++debugMessageCount_;
        switch (message->Severity) {
            case D3D12_MESSAGE_SEVERITY_CORRUPTION:
            case D3D12_MESSAGE_SEVERITY_ERROR:
                log::Error("[D3D12][%s] ERROR id=%d：%s", stage,
                           static_cast<int>(message->ID), text);
                break;
            case D3D12_MESSAGE_SEVERITY_WARNING:
                log::Warn("[D3D12][%s] WARNING id=%d：%s", stage,
                          static_cast<int>(message->ID), text);
                break;
            default:
                log::Info("[D3D12][%s] INFO id=%d：%s", stage, static_cast<int>(message->ID), text);
                break;
        }
    }
    infoQueue_->ClearStoredMessages();
}

void GfxDevice::CreateFactoryAndDevice() {
    UINT factoryFlags = 0;
    if (debugLayer_) factoryFlags |= DXGI_CREATE_FACTORY_DEBUG;
    ThrowIfFailed(CreateDXGIFactory2(factoryFlags, IID_PPV_ARGS(&factory_)),
                  "CreateDXGIFactory2");

    // 默认适配器即可；如需指定独显可改用 EnumAdapterByGpuPreference
    ThrowIfFailed(D3D12CreateDevice(nullptr, D3D_FEATURE_LEVEL_11_0, IID_PPV_ARGS(&device_)),
                  "D3D12CreateDevice");
    log::Info("DXGI 工厂与 D3D12 设备创建成功（Feature Level 11_0）");

    // 设备建好之后再取 InfoQueue：此后所有消息都会进日志
    if (debugLayer_) {
        if (SUCCEEDED(device_.As(&infoQueue_)) && infoQueue_) {
            log::Info("InfoQueue 已就绪：后续每条 DEBUG/WARNING/ERROR 都带 ID 写进日志");
        } else {
            log::Warn("InfoQueue 获取失败：调试层消息不会进日志（设备仍可正常使用）");
            infoQueue_.Reset();
        }
    }

    // 记录显卡型号，便于判断"驱动不支持"类问题
    ComPtr<IDXGIAdapter1> adapter;
    if (SUCCEEDED(factory_->EnumAdapters1(0, adapter.GetAddressOf())) && adapter) {
        DXGI_ADAPTER_DESC1 desc{};
        if (SUCCEEDED(adapter->GetDesc1(&desc))) {
            char name[256] = {0};
            WideCharToMultiByte(CP_UTF8, 0, desc.Description, -1, name, sizeof(name), nullptr,
                                nullptr);
            log::Info("显卡：%s，显存 %llu MB，VendorId 0x%04X", name,
                      static_cast<unsigned long long>(desc.DedicatedVideoMemory / (1024ull * 1024ull)),
                      static_cast<unsigned int>(desc.VendorId));
        }
    }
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
    log::Info("命令队列/分配器/命令列表创建成功（%u 帧飞行）", kFrameCount);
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
    log::Info("交换链创建成功：%ux%u，%u 个缓冲，FLIP_DISCARD", width_, height_, kFrameCount);
}

void GfxDevice::CreateDescriptorHeaps() {
    D3D12_DESCRIPTOR_HEAP_DESC rtvDesc{};
    rtvDesc.Type = D3D12_DESCRIPTOR_HEAP_TYPE_RTV;
    rtvDesc.NumDescriptors = kRtvHeapSize;
    rtvDesc.Flags = D3D12_DESCRIPTOR_HEAP_FLAG_NONE;
    rtvDesc.NodeMask = 0;
    ThrowIfFailed(device_->CreateDescriptorHeap(&rtvDesc, IID_PPV_ARGS(&rtvHeap_)),
                  "CreateDescriptorHeap(RTV)");
    rtvDescriptorSize_ = device_->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_RTV);

    D3D12_DESCRIPTOR_HEAP_DESC dsvDesc{};
    dsvDesc.Type = D3D12_DESCRIPTOR_HEAP_TYPE_DSV;
    dsvDesc.NumDescriptors = kDsvHeapSize;
    dsvDesc.Flags = D3D12_DESCRIPTOR_HEAP_FLAG_NONE;
    dsvDesc.NodeMask = 0;
    ThrowIfFailed(device_->CreateDescriptorHeap(&dsvDesc, IID_PPV_ARGS(&dsvHeap_)),
                  "CreateDescriptorHeap(DSV)");
    dsvDescriptorSize_ = device_->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_DSV);

    D3D12_DESCRIPTOR_HEAP_DESC srvDesc{};
    srvDesc.Type = D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV;
    srvDesc.NumDescriptors = kSrvHeapSize;
    srvDesc.Flags = D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE;
    srvDesc.NodeMask = 0;
    ThrowIfFailed(device_->CreateDescriptorHeap(&srvDesc, IID_PPV_ARGS(&srvHeap_)),
                  "CreateDescriptorHeap(SRV)");
    srvDescriptorSize_ =
        device_->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV);
    // 索引 0..15 给 ImGui 字体：ImGui 必须在其它 SRV 之前完成初始化，
    // 否则字体被材质纹理顶掉，HUD 会整块不显示（v0.1.9 踩过的坑）
    nextSrvIndex_ = 0;
    log::Info("描述符堆创建成功：RTV×%u / DSV×%u / SRV×%u（0..%u 预留 ImGui 字体）", kRtvHeapSize,
              kDsvHeapSize, kSrvHeapSize, kSrvImGuiReserved - 1);
}

void GfxDevice::CreateRenderTargets() {
    D3D12_CPU_DESCRIPTOR_HANDLE handle = rtvHeap_->GetCPUDescriptorHandleForHeapStart();
    for (UINT i = 0; i < kFrameCount; ++i) {
        ThrowIfFailed(swapChain_->GetBuffer(i, IID_PPV_ARGS(&renderTargets_[i])),
                      "SwapChain::GetBuffer");
        device_->CreateRenderTargetView(renderTargets_[i].Get(), nullptr, handle);
        handle.ptr += rtvDescriptorSize_;
    }
    log::Info("后台缓冲 RTV 创建成功：%u 张", kFrameCount);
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
    device_->CreateDepthStencilView(depthBuffer_.Get(), &dsvDesc, DsvCpu(kDsvScene));
    log::Info("场景深度缓冲创建成功：%ux%u D32_FLOAT（DSV 索引 %u）", width_, height_, kDsvScene);
}

void GfxDevice::CreateOffscreenTargets() {
    // 1) HDR：场景主 pass 的目标（R16G16B16A16_FLOAT，保留 HDR 值域给 Bloom/ACES）
    {
        D3D12_CLEAR_VALUE clear{};
        clear.Format = kHdrFormat;
        clear.Color[0] = 0.0f;
        clear.Color[1] = 0.0f;
        clear.Color[2] = 0.0f;
        clear.Color[3] = 1.0f;
        const D3D12_RESOURCE_DESC desc = Texture2DDesc(
            width_, height_, kHdrFormat, D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET);
        const D3D12_HEAP_PROPERTIES heap = HeapProps(D3D12_HEAP_TYPE_DEFAULT);
        ThrowIfFailed(device_->CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE, &desc,
                                                       D3D12_RESOURCE_STATE_RENDER_TARGET, &clear,
                                                       IID_PPV_ARGS(&hdrTarget_)),
                      "CreateCommittedResource(HDR)");
        device_->CreateRenderTargetView(hdrTarget_.Get(), nullptr, RtvCpu(kRtvHdr));
        WriteSrvTexture2D(hdrTarget_.Get(), kHdrFormat, 1, kSrvHdrTarget);
    }

    // 2) LDR：ACES 之后的 sRGB 空间画布（做 gamma，所以格式仍是 UNORM）
    {
        const D3D12_RESOURCE_DESC desc = Texture2DDesc(
            width_, height_, kBackBufferFormat, D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET);
        const D3D12_HEAP_PROPERTIES heap = HeapProps(D3D12_HEAP_TYPE_DEFAULT);
        ThrowIfFailed(device_->CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE, &desc,
                                                       D3D12_RESOURCE_STATE_RENDER_TARGET, nullptr,
                                                       IID_PPV_ARGS(&ldrTarget_)),
                      "CreateCommittedResource(LDR)");
        device_->CreateRenderTargetView(ldrTarget_.Get(), nullptr, RtvCpu(kRtvLdr));
        WriteSrvTexture2D(ldrTarget_.Get(), kBackBufferFormat, 1, kSrvLdrTarget);
    }

    // 3) Bloom 5 级：半分辨率起步，逐级减半
    UINT bw = width_ / 2 > 0 ? width_ / 2 : 1;
    UINT bh = height_ / 2 > 0 ? height_ / 2 : 1;
    for (UINT mip = 0; mip < kBloomMipCount; ++mip) {
        bloomWidth_[mip] = bw > 0 ? bw : 1;
        bloomHeight_[mip] = bh > 0 ? bh : 1;
        const D3D12_RESOURCE_DESC desc = Texture2DDesc(
            bloomWidth_[mip], bloomHeight_[mip], kHdrFormat, D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET);
        const D3D12_HEAP_PROPERTIES heap = HeapProps(D3D12_HEAP_TYPE_DEFAULT);
        ThrowIfFailed(device_->CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE, &desc,
                                                       D3D12_RESOURCE_STATE_RENDER_TARGET, nullptr,
                                                       IID_PPV_ARGS(&bloomTargets_[mip])),
                      "CreateCommittedResource(Bloom)");
        device_->CreateRenderTargetView(bloomTargets_[mip].Get(), nullptr,
                                        RtvCpu(kRtvBloomBase + mip));
        WriteSrvTexture2D(bloomTargets_[mip].Get(), kHdrFormat, 1, kSrvBloomBase + mip);
        bw = bw / 2 > 0 ? bw / 2 : 1;
        bh = bh / 2 > 0 ? bh / 2 : 1;
    }

    log::Info("离屏目标创建成功：HDR/LDR %ux%u（R16G16B16A16_FLOAT / R8G8B8A8_UNORM），"
              "Bloom %u 级（%ux%u → %ux%u）",
              width_, height_, kBloomMipCount, bloomWidth_[0], bloomHeight_[0],
              bloomWidth_[kBloomMipCount - 1], bloomHeight_[kBloomMipCount - 1]);
}

void GfxDevice::CreateShadowMap() {
    D3D12_CLEAR_VALUE clear{};
    clear.Format = kDepthFormat;
    clear.DepthStencil.Depth = 1.0f;
    clear.DepthStencil.Stencil = 0;

    const D3D12_RESOURCE_DESC desc = Texture2DDesc(
        kShadowMapSize, kShadowMapSize, kDepthFormat, D3D12_RESOURCE_FLAG_ALLOW_DEPTH_STENCIL);
    const D3D12_HEAP_PROPERTIES heap = HeapProps(D3D12_HEAP_TYPE_DEFAULT);
    ThrowIfFailed(device_->CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE, &desc,
                                                   D3D12_RESOURCE_STATE_DEPTH_WRITE, &clear,
                                                   IID_PPV_ARGS(&shadowMap_)),
                  "CreateCommittedResource(ShadowMap)");

    D3D12_DEPTH_STENCIL_VIEW_DESC dsvDesc{};
    dsvDesc.Format = kDepthFormat;
    dsvDesc.ViewDimension = D3D12_DSV_DIMENSION_TEXTURE2D;
    dsvDesc.Flags = D3D12_DSV_FLAG_NONE;
    device_->CreateDepthStencilView(shadowMap_.Get(), &dsvDesc, DsvCpu(kDsvShadow));

    // 深度图当纹理读：D32_FLOAT 资源用 R32_FLOAT 建 SRV
    WriteSrvTexture2D(shadowMap_.Get(), DXGI_FORMAT_R32_FLOAT, 1, kSrvShadowMap);
    log::Info("阴影图创建成功：%ux%u D32_FLOAT（DSV 索引 %u / SRV 索引 %u）", kShadowMapSize,
              kShadowMapSize, kDsvShadow, kSrvShadowMap);
}

void GfxDevice::CreateConstantRing() {
    for (UINT i = 0; i < kFrameCount; ++i) {
        const D3D12_RESOURCE_DESC desc = BufferDesc(kConstantRingBytes);
        const D3D12_HEAP_PROPERTIES heap = HeapProps(D3D12_HEAP_TYPE_UPLOAD);
        ThrowIfFailed(device_->CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE, &desc,
                                                       D3D12_RESOURCE_STATE_GENERIC_READ, nullptr,
                                                       IID_PPV_ARGS(&frameCbRing_[i])),
                      "CreateCommittedResource(ConstantRing)");
        ThrowIfFailed(frameCbRing_[i]->Map(0, nullptr, &frameCbMapped_[i]),
                      "ConstantRing::Map");
    }
    frameCbOffset_ = 0;
    frameCbAddress_ = 0;
    log::Info("常量环创建成功：%u × %u KB（每帧一块，256 字节对齐切分）", kFrameCount,
              kConstantRingBytes / 1024);
}

void GfxDevice::ReleaseConstantRing() {
    for (UINT i = 0; i < kFrameCount; ++i) {
        if (frameCbRing_[i] && frameCbMapped_[i] != nullptr) {
            frameCbRing_[i]->Unmap(0, nullptr);
        }
        frameCbMapped_[i] = nullptr;
        frameCbRing_[i].Reset();
    }
    frameCbOffset_ = 0;
    frameCbAddress_ = 0;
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

void GfxDevice::Immediate(const std::function<void(ID3D12GraphicsCommandList*)>& fn) {
    if (!fn) return;
    // Init 期的上传/烘焙：先把 GPU 排空，再复用第 0 帧的分配器，
    // 提交一次 + 等一次 fence（render-spec/03 第 6 节：禁止每张纹理一次 fence）
    WaitForGpu();
    const UINT index = frameIndex_;
    ThrowIfFailed(allocators_[index]->Reset(), "CommandAllocator::Reset(Immediate)");
    ThrowIfFailed(commandList_->Reset(allocators_[index].Get(), nullptr),
                  "CommandList::Reset(Immediate)");
    fn(commandList_.Get());
    // 关键顺序：先排空调试层消息再 Close —— 如果 Close 抛出 E_INVALIDARG，
    // 造成它的那几条非法命令（ID + 描述）已经写在日志里了，不会丢
    DrainDebugMessages("Immediate(录制完成，Close 之前)");
    ThrowIfFailed(commandList_->Close(), "CommandList::Close(Immediate)");
    ID3D12CommandList* lists[] = {commandList_.Get()};
    queue_->ExecuteCommandLists(1, lists);
    WaitForGpu();
    DrainDebugMessages("Immediate(GPU 执行完)");
}

D3D12_GPU_VIRTUAL_ADDRESS GfxDevice::AllocConstants(UINT sizeInBytes) {
    void* unused = nullptr;
    return AllocConstants(sizeInBytes, unused);
}

D3D12_GPU_VIRTUAL_ADDRESS GfxDevice::AllocConstants(UINT sizeInBytes, void*& cpuPointer) {
    cpuPointer = nullptr;
    const UINT index = frameIndex_;
    if (frameCbRing_[index] == nullptr || frameCbMapped_[index] == nullptr) return 0;
    const UINT aligned = AlignTo(sizeInBytes, D3D12_CONSTANT_BUFFER_DATA_PLACEMENT_ALIGNMENT);
    if (frameCbOffset_ + aligned > kConstantRingBytes) {
        log::Warn("常量环本帧写满（%u 字节），从头覆盖：本帧可能出现常量错乱", frameCbOffset_);
        frameCbOffset_ = 0;
    }
    const UINT64 gpu = frameCbRing_[index]->GetGPUVirtualAddress() + frameCbOffset_;
    cpuPointer = static_cast<uint8_t*>(frameCbMapped_[index]) + frameCbOffset_;
    frameCbAddress_ = gpu;
    frameCbOffset_ += aligned;
    return gpu;
}

void GfxDevice::BeginFrame() {
    // 只在前 3 帧打印细阶段，帮助定位"第二帧开始崩"的问题
    const bool trace = frameTraceCount_ < 3;
    frameIndex_ = swapChain_->GetCurrentBackBufferIndex();
    if (trace) {
        log::Info("  BeginFrame[%u]：等待 Fence（frameIndex=%u，等待值 %llu）", frameTraceCount_,
                  frameIndex_, static_cast<unsigned long long>(frameFenceValues_[frameIndex_]));
    }
    WaitForFence(frameFenceValues_[frameIndex_]);

    if (trace) log::Info("  BeginFrame[%u]：Reset 分配器与命令列表", frameTraceCount_);
    ThrowIfFailed(allocators_[frameIndex_]->Reset(), "CommandAllocator::Reset");
    ThrowIfFailed(commandList_->Reset(allocators_[frameIndex_].Get(), nullptr),
                  "CommandList::Reset");

    // 常量环只重置写指针：fence 已保证 GPU 用完上一轮这一块
    frameCbOffset_ = 0;

    D3D12_RESOURCE_BARRIER barrier = TransitionBarrier(
        renderTargets_[frameIndex_].Get(), D3D12_RESOURCE_STATE_PRESENT,
        D3D12_RESOURCE_STATE_RENDER_TARGET);
    commandList_->ResourceBarrier(1, &barrier);

    D3D12_VIEWPORT viewport{0.0f, 0.0f, static_cast<float>(width_),
                            static_cast<float>(height_), 0.0f, 1.0f};
    D3D12_RECT scissor{0, 0, static_cast<LONG>(width_), static_cast<LONG>(height_)};
    commandList_->RSSetViewports(1, &viewport);
    commandList_->RSSetScissorRects(1, &scissor);

    // v0.3.0：这里不再清屏、也不绑定 RTV —— 清屏交给天空 pass，
    // 场景画到 HDR 目标，后处理链最后才写回后台缓冲（render-spec/02 第 9 节）
    if (trace) {
        log::Info("  BeginFrame[%u]：后台缓冲转 RENDER_TARGET，视口 %ux%u（不清屏）",
                  frameTraceCount_, width_, height_);
    }
    ++frameTraceCount_;
}

void GfxDevice::EndFrame(bool vsync) {
    // 本帧所有 pass 都记录完了：先把调试层消息落盘，再看 Close/Present 是否失败
    DrainDebugMessages("帧 pass 记录完成");

    D3D12_RESOURCE_BARRIER barrier = TransitionBarrier(
        renderTargets_[frameIndex_].Get(), D3D12_RESOURCE_STATE_RENDER_TARGET,
        D3D12_RESOURCE_STATE_PRESENT);
    commandList_->ResourceBarrier(1, &barrier);

    const bool trace = frameTraceCount_ <= 3;
    if (trace) log::Info("  EndFrame：Close 命令列表 + ExecuteCommandLists");
    ThrowIfFailed(commandList_->Close(), "CommandList::Close");
    ID3D12CommandList* lists[] = {commandList_.Get()};
    queue_->ExecuteCommandLists(1, lists);

    // Present 是"设备移除"最常暴露的位置，单独检查并记录移除原因
    if (trace) log::Info("  EndFrame：Present（vsync=%d，frameIndex=%u）", vsync ? 1 : 0, frameIndex_);
    const HRESULT presentHr = swapChain_->Present(vsync ? 1 : 0, 0);
    if (FAILED(presentHr)) {
        const HRESULT reason = device_ ? device_->GetDeviceRemovedReason() : presentHr;
        log::Error("Present 失败：%s；设备移除原因：%s",
                   log::FormatHresult(presentHr).c_str(),
                   log::FormatHresult(reason).c_str());
        std::string text = "Present 失败：\n";
        text += log::FormatHresult(presentHr);
        text += "\n设备移除原因：";
        text += log::FormatHresult(reason);
        text += "\n\n详细信息见 exe 同目录的 lantern.log。";
        log::ShowMessageBox("渲染中断", text);
        throw std::runtime_error("Present 失败（设备可能已被移除或驱动重置）");
    }
    if (trace) log::Info("  EndFrame：Present 成功，Signal 帧 Fence");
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
    ReleaseOffscreenTargets();

    ThrowIfFailed(swapChain_->ResizeBuffers(0, width, height, kBackBufferFormat, 0),
                  "SwapChain::ResizeBuffers");

    width_ = width;
    height_ = height;
    CreateRenderTargets();
    CreateDepthBuffer();
    CreateOffscreenTargets();

    frameIndex_ = swapChain_->GetCurrentBackBufferIndex();
    for (UINT i = 0; i < kFrameCount; ++i) {
        frameFenceValues_[i] = fenceValue_;
    }
    DrainDebugMessages("Resize");
    log::Info("Resize 完成：所有尺寸相关资源（深度/HDR/LDR/Bloom）已重建");
}

void GfxDevice::ReleaseRenderTargets() {
    for (UINT i = 0; i < kFrameCount; ++i) {
        renderTargets_[i].Reset();
    }
}

void GfxDevice::ReleaseOffscreenTargets() {
    hdrTarget_.Reset();
    ldrTarget_.Reset();
    for (UINT i = 0; i < kBloomMipCount; ++i) bloomTargets_[i].Reset();
}

D3D12_CPU_DESCRIPTOR_HANDLE GfxDevice::CurrentRtv() const {
    D3D12_CPU_DESCRIPTOR_HANDLE handle = rtvHeap_->GetCPUDescriptorHandleForHeapStart();
    handle.ptr += static_cast<SIZE_T>(frameIndex_) * rtvDescriptorSize_;
    return handle;
}

D3D12_CPU_DESCRIPTOR_HANDLE GfxDevice::SrvCpu(UINT index) const {
    D3D12_CPU_DESCRIPTOR_HANDLE handle = srvHeap_->GetCPUDescriptorHandleForHeapStart();
    handle.ptr += static_cast<SIZE_T>(index) * srvDescriptorSize_;
    return handle;
}

D3D12_GPU_DESCRIPTOR_HANDLE GfxDevice::SrvGpu(UINT index) const {
    D3D12_GPU_DESCRIPTOR_HANDLE handle = srvHeap_->GetGPUDescriptorHandleForHeapStart();
    handle.ptr += static_cast<SIZE_T>(index) * srvDescriptorSize_;
    return handle;
}

D3D12_CPU_DESCRIPTOR_HANDLE GfxDevice::RtvCpu(UINT index) const {
    D3D12_CPU_DESCRIPTOR_HANDLE handle = rtvHeap_->GetCPUDescriptorHandleForHeapStart();
    handle.ptr += static_cast<SIZE_T>(index) * rtvDescriptorSize_;
    return handle;
}

D3D12_CPU_DESCRIPTOR_HANDLE GfxDevice::DsvCpu(UINT index) const {
    D3D12_CPU_DESCRIPTOR_HANDLE handle = dsvHeap_->GetCPUDescriptorHandleForHeapStart();
    handle.ptr += static_cast<SIZE_T>(index) * dsvDescriptorSize_;
    return handle;
}

GfxDevice::SrvAllocation GfxDevice::AllocateSrv() {
    if (nextSrvIndex_ >= kSrvImGuiReserved) {
        log::Error("SRV 堆分配越界：ImGui 预留区只有 %u 个（当前请求索引 %u）", kSrvImGuiReserved,
                   nextSrvIndex_);
    }
    const UINT index = nextSrvIndex_ % kSrvImGuiReserved;
    ++nextSrvIndex_;

    SrvAllocation allocation;
    allocation.cpu = SrvCpu(index);
    allocation.gpu = SrvGpu(index);
    return allocation;
}

void GfxDevice::WriteSrvTexture2D(ID3D12Resource* resource, DXGI_FORMAT format, UINT mipLevels,
                                  UINT index) {
    if (resource == nullptr) return;
    D3D12_SHADER_RESOURCE_VIEW_DESC desc{};
    desc.Format = format;
    desc.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2D;
    desc.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
    desc.Texture2D.MostDetailedMip = 0;
    desc.Texture2D.MipLevels = mipLevels == 0 ? 1 : mipLevels;
    desc.Texture2D.PlaneSlice = 0;
    desc.Texture2D.ResourceMinLODClamp = 0.0f;
    device_->CreateShaderResourceView(resource, &desc, SrvCpu(index));
}

void GfxDevice::WriteSrvTextureCube(ID3D12Resource* resource, DXGI_FORMAT format, UINT mipLevels,
                                    UINT index) {
    if (resource == nullptr) return;
    D3D12_SHADER_RESOURCE_VIEW_DESC desc{};
    desc.Format = format;
    desc.ViewDimension = D3D12_SRV_DIMENSION_TEXTURECUBE;
    desc.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
    desc.TextureCube.MostDetailedMip = 0;
    desc.TextureCube.MipLevels = mipLevels == 0 ? 1 : mipLevels;
    desc.TextureCube.ResourceMinLODClamp = 0.0f;
    device_->CreateShaderResourceView(resource, &desc, SrvCpu(index));
}

void GfxDevice::WriteSrvTexture2DArray(ID3D12Resource* resource, DXGI_FORMAT format,
                                       UINT mipLevels, UINT arraySize, UINT index) {
    if (resource == nullptr) return;
    D3D12_SHADER_RESOURCE_VIEW_DESC desc{};
    desc.Format = format;
    desc.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2DARRAY;
    desc.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
    desc.Texture2DArray.MostDetailedMip = 0;
    desc.Texture2DArray.MipLevels = mipLevels == 0 ? 1 : mipLevels;
    desc.Texture2DArray.FirstArraySlice = 0;
    desc.Texture2DArray.ArraySize = arraySize;
    desc.Texture2DArray.PlaneSlice = 0;
    desc.Texture2DArray.ResourceMinLODClamp = 0.0f;
    device_->CreateShaderResourceView(resource, &desc, SrvCpu(index));
}

void GfxDevice::WriteUavTexture2DArray(ID3D12Resource* resource, DXGI_FORMAT format, UINT mipSlice,
                                       UINT arraySize, UINT index) {
    if (resource == nullptr) return;
    D3D12_UNORDERED_ACCESS_VIEW_DESC desc{};
    desc.Format = format;
    desc.ViewDimension = D3D12_UAV_DIMENSION_TEXTURE2DARRAY;
    desc.Texture2DArray.MipSlice = mipSlice;
    desc.Texture2DArray.FirstArraySlice = 0;
    desc.Texture2DArray.ArraySize = arraySize;
    desc.Texture2DArray.PlaneSlice = 0;
    device_->CreateUnorderedAccessView(resource, nullptr, &desc, SrvCpu(index));
}

void GfxDevice::Shutdown() {
    if (!device_) return;
    log::Info("开始释放图形资源");
    WaitForGpu();

    if (swapChain_) {
        swapChain_->SetFullscreenState(FALSE, nullptr);
    }
    if (fenceEvent_ != nullptr) {
        CloseHandle(fenceEvent_);
        fenceEvent_ = nullptr;
    }

    ReleaseConstantRing();
    ReleaseOffscreenTargets();
    shadowMap_.Reset();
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
    log::Info("图形资源释放完成");
}

} // namespace gfx
} // namespace lantern

#endif // _WIN32
