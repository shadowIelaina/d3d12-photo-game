#pragma once
// 最小 D3D12 模拟声明（仅用于 Linux 语法检查，不是真实 SDK）
#include "windows.h"

// ---------------- DXGI ----------------
enum DXGI_FORMAT {
    DXGI_FORMAT_UNKNOWN = 0,
    DXGI_FORMAT_R32G32B32_FLOAT = 6,
    DXGI_FORMAT_R32G32_FLOAT = 16,
    DXGI_FORMAT_R32_UINT = 42,
    DXGI_FORMAT_R8G8B8A8_UNORM = 28,
    DXGI_FORMAT_D32_FLOAT = 40,
};

struct DXGI_SAMPLE_DESC {
    UINT Count;
    UINT Quality;
};

enum DXGI_USAGE {
    DXGI_USAGE_RENDER_TARGET_OUTPUT = 0x20,
};
enum DXGI_SCALING {
    DXGI_SCALING_STRETCH = 0,
};
enum DXGI_SWAP_EFFECT {
    DXGI_SWAP_EFFECT_FLIP_DISCARD = 4,
};
enum DXGI_ALPHA_MODE {
    DXGI_ALPHA_MODE_IGNORE = 3,
};
enum DXGI_GPU_PREFERENCE {
    DXGI_GPU_PREFERENCE_HIGH_PERFORMANCE = 2,
};
constexpr UINT DXGI_MWA_NO_ALT_ENTER = 0x2;
constexpr UINT DXGI_CREATE_FACTORY_DEBUG = 0x1;

struct DXGI_SWAP_CHAIN_DESC1 {
    UINT Width;
    UINT Height;
    DXGI_FORMAT Format;
    BOOL Stereo;
    DXGI_SAMPLE_DESC SampleDesc;
    DXGI_USAGE BufferUsage;
    UINT BufferCount;
    DXGI_SCALING Scaling;
    DXGI_SWAP_EFFECT SwapEffect;
    DXGI_ALPHA_MODE AlphaMode;
    UINT Flags;
};

struct DXGI_SWAP_CHAIN_FULLSCREEN_DESC;
struct IDXGIOutput;

struct DXGI_ADAPTER_DESC1 {
    wchar_t Description[128];
    UINT VendorId;
    UINT DeviceId;
    UINT SubSysId;
    UINT Revision;
    SIZE_T DedicatedVideoMemory;
    SIZE_T DedicatedSystemMemory;
    SIZE_T SharedSystemMemory;
    LUID AdapterLuid;  // LUID 在 windows.h 里定义
    UINT Flags;
};

struct IDXGIAdapter1; // 定义在 IUnknown 之后

struct IUnknown {
    virtual ~IUnknown() = default;
};

struct IDXGIObject : IUnknown {};
struct IDXGIDeviceSubObject : IDXGIObject {};

struct IDXGISwapChain1 : IDXGIDeviceSubObject {
    virtual HRESULT Present(UINT syncInterval, UINT flags) = 0;
    virtual HRESULT GetBuffer(UINT index, REFIID riid, void** surface) = 0;
    virtual HRESULT SetFullscreenState(BOOL fullscreen, IDXGIOutput* target) = 0;
    virtual HRESULT ResizeBuffers(UINT bufferCount, UINT width, UINT height, DXGI_FORMAT format,
                                  UINT flags) = 0;
};

struct IDXGISwapChain4 : IDXGISwapChain1 {
    virtual UINT GetCurrentBackBufferIndex() = 0;
};

struct IDXGIFactory1 : IDXGIObject {
    virtual HRESULT EnumAdapters1(UINT index, IDXGIAdapter1** adapter) = 0;
    virtual HRESULT MakeWindowAssociation(HWND hwnd, UINT flags) = 0;
};

struct IDXGIAdapter1 : IUnknown {
    virtual HRESULT GetDesc1(DXGI_ADAPTER_DESC1* desc) = 0;
};

struct IDXGIFactory6 : IDXGIFactory1 {
    virtual HRESULT CreateSwapChainForHwnd(IUnknown* queue, HWND hwnd,
                                           const DXGI_SWAP_CHAIN_DESC1* desc,
                                           const DXGI_SWAP_CHAIN_FULLSCREEN_DESC* fullscreenDesc,
                                           IDXGIOutput* restrictToOutput,
                                           IDXGISwapChain1** swapChain) = 0;
    virtual HRESULT EnumAdapterByGpuPreference(UINT index, DXGI_GPU_PREFERENCE preference,
                                               REFIID riid, void** adapter) = 0;
};

// ---------------- D3D12 基础枚举 ----------------
enum D3D_FEATURE_LEVEL {
    D3D_FEATURE_LEVEL_11_0 = 0xb000,
};
enum D3D12_COMMAND_LIST_TYPE {
    D3D12_COMMAND_LIST_TYPE_DIRECT = 0,
};
enum D3D12_COMMAND_QUEUE_PRIORITY {
    D3D12_COMMAND_QUEUE_PRIORITY_NORMAL = 0,
};
enum D3D12_COMMAND_QUEUE_FLAGS {
    D3D12_COMMAND_QUEUE_FLAG_NONE = 0,
};
enum D3D12_DESCRIPTOR_HEAP_TYPE {
    D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV = 0,
    D3D12_DESCRIPTOR_HEAP_TYPE_RTV = 2,
    D3D12_DESCRIPTOR_HEAP_TYPE_DSV = 3,
};
enum D3D12_DESCRIPTOR_HEAP_FLAGS {
    D3D12_DESCRIPTOR_HEAP_FLAG_NONE = 0,
    D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE = 1,
};
enum D3D12_HEAP_TYPE {
    D3D12_HEAP_TYPE_DEFAULT = 1,
    D3D12_HEAP_TYPE_UPLOAD = 2,
};
enum D3D12_CPU_PAGE_PROPERTY {
    D3D12_CPU_PAGE_PROPERTY_UNKNOWN = 0,
};
enum D3D12_MEMORY_POOL {
    D3D12_MEMORY_POOL_UNKNOWN = 0,
};
enum D3D12_HEAP_FLAGS {
    D3D12_HEAP_FLAG_NONE = 0,
};
enum D3D12_RESOURCE_DIMENSION {
    D3D12_RESOURCE_DIMENSION_BUFFER = 1,
    D3D12_RESOURCE_DIMENSION_TEXTURE2D = 3,
};
enum D3D12_TEXTURE_LAYOUT {
    D3D12_TEXTURE_LAYOUT_UNKNOWN = 0,
    D3D12_TEXTURE_LAYOUT_ROW_MAJOR = 1,
};
enum D3D12_RESOURCE_FLAGS {
    D3D12_RESOURCE_FLAG_NONE = 0,
    D3D12_RESOURCE_FLAG_ALLOW_DEPTH_STENCIL = 0x2,
};
enum D3D12_RESOURCE_STATES {
    D3D12_RESOURCE_STATE_PRESENT = 0,
    D3D12_RESOURCE_STATE_RENDER_TARGET = 4,
    D3D12_RESOURCE_STATE_DEPTH_WRITE = 16,
    D3D12_RESOURCE_STATE_GENERIC_READ = 0x440,
};
enum D3D12_RESOURCE_BARRIER_TYPE {
    D3D12_RESOURCE_BARRIER_TYPE_TRANSITION = 0,
};
enum D3D12_RESOURCE_BARRIER_FLAGS {
    D3D12_RESOURCE_BARRIER_FLAG_NONE = 0,
};
constexpr UINT D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES = 0xFFFFFFFFu;

enum D3D12_FENCE_FLAGS {
    D3D12_FENCE_FLAG_NONE = 0,
};
enum D3D12_ROOT_SIGNATURE_FLAGS {
    D3D12_ROOT_SIGNATURE_FLAG_NONE = 0,
    D3D12_ROOT_SIGNATURE_FLAG_ALLOW_INPUT_ASSEMBLER_INPUT_LAYOUT = 0x1,
    D3D12_ROOT_SIGNATURE_FLAG_DENY_HULL_SHADER_ROOT_ACCESS = 0x8,
    D3D12_ROOT_SIGNATURE_FLAG_DENY_DOMAIN_SHADER_ROOT_ACCESS = 0x10,
    D3D12_ROOT_SIGNATURE_FLAG_DENY_GEOMETRY_SHADER_ROOT_ACCESS = 0x20,
};
enum D3D12_ROOT_PARAMETER_TYPE {
    D3D12_ROOT_PARAMETER_TYPE_32BIT_CONSTANTS = 2,
};
enum D3D12_SHADER_VISIBILITY {
    D3D12_SHADER_VISIBILITY_ALL = 0,
};
enum D3D12_ROOT_SIGNATURE_VERSION {
    D3D_ROOT_SIGNATURE_VERSION_1 = 1,
};
enum D3D12_PRIMITIVE_TOPOLOGY_TYPE {
    D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE = 3,
};
enum D3D_PRIMITIVE_TOPOLOGY {
    D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST = 4,
};
enum D3D12_FILL_MODE {
    D3D12_FILL_MODE_SOLID = 3,
};
enum D3D12_CULL_MODE {
    D3D12_CULL_MODE_NONE = 1,
};
enum D3D12_CONSERVATIVE_RASTERIZATION_MODE {
    D3D12_CONSERVATIVE_RASTERIZATION_MODE_OFF = 0,
};
enum D3D12_DEPTH_WRITE_MASK {
    D3D12_DEPTH_WRITE_MASK_ALL = 1,
};
enum D3D12_COMPARISON_FUNC {
    D3D12_COMPARISON_FUNC_ALWAYS = 8,
    D3D12_COMPARISON_FUNC_LESS_EQUAL = 4,
};
enum D3D12_STENCIL_OP {
    D3D12_STENCIL_OP_KEEP = 1,
};
constexpr UINT8 D3D12_DEFAULT_STENCIL_READ_MASK = 0xFF;
constexpr UINT8 D3D12_DEFAULT_STENCIL_WRITE_MASK = 0xFF;
enum D3D12_BLEND {
    D3D12_BLEND_ZERO = 1,
    D3D12_BLEND_ONE = 2,
};
enum D3D12_BLEND_OP {
    D3D12_BLEND_OP_ADD = 1,
};
enum D3D12_LOGIC_OP {
    D3D12_LOGIC_OP_NOOP = 3,
};
constexpr UINT8 D3D12_COLOR_WRITE_ENABLE_ALL = 0x0F;
enum D3D12_PIPELINE_STATE_FLAGS {
    D3D12_PIPELINE_STATE_FLAG_NONE = 0,
};
enum D3D12_CLEAR_FLAGS {
    D3D12_CLEAR_FLAG_DEPTH = 1,
};
enum D3D12_INDEX_BUFFER_STRIP_CUT_VALUE {
    D3D12_INDEX_BUFFER_STRIP_CUT_VALUE_DISABLED = 0,
};
enum D3D12_INPUT_CLASSIFICATION {
    D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA = 0,
};
enum D3D12_DSV_FLAGS {
    D3D12_DSV_FLAG_NONE = 0,
};
enum D3D12_DSV_DIMENSION {
    D3D12_DSV_DIMENSION_TEXTURE2D = 1,
};

// ---------------- D3D12 结构体 ----------------
struct D3D12_CPU_DESCRIPTOR_HANDLE {
    SIZE_T ptr;
};
struct D3D12_GPU_DESCRIPTOR_HANDLE {
    UINT64 ptr;
};
struct D3D12_HEAP_PROPERTIES {
    D3D12_HEAP_TYPE Type;
    D3D12_CPU_PAGE_PROPERTY CPUPageProperty;
    D3D12_MEMORY_POOL MemoryPoolPreference;
    UINT CreationNodeMask;
    UINT VisibleNodeMask;
};
struct D3D12_RESOURCE_DESC {
    D3D12_RESOURCE_DIMENSION Dimension;
    UINT64 Alignment;
    UINT64 Width;
    UINT Height;
    WORD DepthOrArraySize;
    WORD MipLevels;
    DXGI_FORMAT Format;
    DXGI_SAMPLE_DESC SampleDesc;
    D3D12_TEXTURE_LAYOUT Layout;
    D3D12_RESOURCE_FLAGS Flags;
};
struct D3D12_CLEAR_VALUE {
    DXGI_FORMAT Format;
    union {
        float Color[4];
        struct {
            float Depth;
            UINT8 Stencil;
        } DepthStencil;
    };
};
struct D3D12_RESOURCE_TRANSITION_BARRIER {
    struct ID3D12Resource* pResource;
    UINT Subresource;
    D3D12_RESOURCE_STATES StateBefore;
    D3D12_RESOURCE_STATES StateAfter;
};
struct D3D12_RESOURCE_BARRIER {
    D3D12_RESOURCE_BARRIER_TYPE Type;
    D3D12_RESOURCE_BARRIER_FLAGS Flags;
    D3D12_RESOURCE_TRANSITION_BARRIER Transition;
};
struct D3D12_VIEWPORT {
    float TopLeftX;
    float TopLeftY;
    float Width;
    float Height;
    float MinDepth;
    float MaxDepth;
};
struct D3D12_RECT : RECT {};
struct D3D12_DESCRIPTOR_HEAP_DESC {
    D3D12_DESCRIPTOR_HEAP_TYPE Type;
    UINT NumDescriptors;
    D3D12_DESCRIPTOR_HEAP_FLAGS Flags;
    UINT NodeMask;
};
struct D3D12_DEPTH_STENCIL_VIEW_DESC {
    DXGI_FORMAT Format;
    D3D12_DSV_DIMENSION ViewDimension;
    D3D12_DSV_FLAGS Flags;
};
struct D3D12_COMMAND_QUEUE_DESC {
    D3D12_COMMAND_LIST_TYPE Type;
    INT Priority;
    D3D12_COMMAND_QUEUE_FLAGS Flags;
    UINT NodeMask;
};
struct D3D12_ROOT_CONSTANTS {
    UINT ShaderRegister;
    UINT RegisterSpace;
    UINT Num32BitValues;
};
struct D3D12_ROOT_PARAMETER {
    D3D12_ROOT_PARAMETER_TYPE ParameterType;
    D3D12_ROOT_CONSTANTS Constants;
    D3D12_SHADER_VISIBILITY ShaderVisibility;
};
struct D3D12_ROOT_SIGNATURE_DESC {
    UINT NumParameters;
    const D3D12_ROOT_PARAMETER* pParameters;
    UINT NumStaticSamplers;
    const void* pStaticSamplers;
    D3D12_ROOT_SIGNATURE_FLAGS Flags;
};
struct D3D12_SHADER_BYTECODE {
    const void* pShaderBytecode;
    SIZE_T BytecodeLength;
};
struct D3D12_STREAM_OUTPUT_DESC {
    int unused;
};
struct D3D12_RENDER_TARGET_BLEND_DESC {
    BOOL BlendEnable;
    BOOL LogicOpEnable;
    D3D12_BLEND SrcBlend;
    D3D12_BLEND DestBlend;
    D3D12_BLEND_OP BlendOp;
    D3D12_BLEND SrcBlendAlpha;
    D3D12_BLEND DestBlendAlpha;
    D3D12_BLEND_OP BlendOpAlpha;
    D3D12_LOGIC_OP LogicOp;
    UINT8 RenderTargetWriteMask;
};
struct D3D12_BLEND_DESC {
    BOOL AlphaToCoverageEnable;
    BOOL IndependentBlendEnable;
    D3D12_RENDER_TARGET_BLEND_DESC RenderTarget[8];
};
struct D3D12_RASTERIZER_DESC {
    D3D12_FILL_MODE FillMode;
    D3D12_CULL_MODE CullMode;
    BOOL FrontCounterClockwise;
    INT DepthBias;
    float DepthBiasClamp;
    float SlopeScaledDepthBias;
    BOOL DepthClipEnable;
    BOOL MultisampleEnable;
    BOOL AntialiasedLineEnable;
    UINT ForcedSampleCount;
    D3D12_CONSERVATIVE_RASTERIZATION_MODE ConservativeRaster;
};
struct D3D12_DEPTH_STENCILOP_DESC {
    D3D12_STENCIL_OP StencilFailOp;
    D3D12_STENCIL_OP StencilDepthFailOp;
    D3D12_STENCIL_OP StencilPassOp;
    D3D12_COMPARISON_FUNC StencilFunc;
};
struct D3D12_DEPTH_STENCIL_DESC {
    BOOL DepthEnable;
    D3D12_DEPTH_WRITE_MASK DepthWriteMask;
    D3D12_COMPARISON_FUNC DepthFunc;
    BOOL StencilEnable;
    UINT8 StencilReadMask;
    UINT8 StencilWriteMask;
    D3D12_DEPTH_STENCILOP_DESC FrontFace;
    D3D12_DEPTH_STENCILOP_DESC BackFace;
};
struct D3D12_INPUT_ELEMENT_DESC {
    const char* SemanticName;
    UINT SemanticIndex;
    DXGI_FORMAT Format;
    UINT InputSlot;
    UINT AlignedByteOffset;
    D3D12_INPUT_CLASSIFICATION InputSlotClass;
    UINT InstanceDataStepRate;
};
struct D3D12_INPUT_LAYOUT_DESC {
    const D3D12_INPUT_ELEMENT_DESC* pInputElementDescs;
    UINT NumElements;
};
struct D3D12_CACHED_PIPELINE_STATE {
    const void* pCachedBlob;
    SIZE_T CachedBlobSizeInBytes;
};
struct D3D12_GRAPHICS_PIPELINE_STATE_DESC {
    struct ID3D12RootSignature* pRootSignature;
    D3D12_SHADER_BYTECODE VS;
    D3D12_SHADER_BYTECODE PS;
    D3D12_SHADER_BYTECODE DS;
    D3D12_SHADER_BYTECODE HS;
    D3D12_SHADER_BYTECODE GS;
    D3D12_STREAM_OUTPUT_DESC StreamOutput;
    D3D12_BLEND_DESC BlendState;
    UINT SampleMask;
    D3D12_RASTERIZER_DESC RasterizerState;
    D3D12_DEPTH_STENCIL_DESC DepthStencilState;
    D3D12_INPUT_LAYOUT_DESC InputLayout;
    D3D12_INDEX_BUFFER_STRIP_CUT_VALUE IBStripCutValue;
    D3D12_PRIMITIVE_TOPOLOGY_TYPE PrimitiveTopologyType;
    UINT NumRenderTargets;
    DXGI_FORMAT RTVFormats[8];
    DXGI_FORMAT DSVFormat;
    DXGI_SAMPLE_DESC SampleDesc;
    UINT NodeMask;
    D3D12_CACHED_PIPELINE_STATE CachedPSO;
    D3D12_PIPELINE_STATE_FLAGS Flags;
};
struct D3D12_VERTEX_BUFFER_VIEW {
    UINT64 BufferLocation;
    UINT SizeInBytes;
    UINT StrideInBytes;
};
struct D3D12_INDEX_BUFFER_VIEW {
    UINT64 BufferLocation;
    UINT SizeInBytes;
    DXGI_FORMAT Format;
};
struct D3D12_RANGE {
    SIZE_T Begin;
    SIZE_T End;
};

// ---------------- 接口 ----------------
struct ID3D12Object : IUnknown {};
struct ID3D12DeviceChild : ID3D12Object {};
struct ID3D12Pageable : ID3D12DeviceChild {};
struct ID3D12Resource : ID3D12Pageable {
    virtual HRESULT Map(UINT subresource, const D3D12_RANGE* readRange, void** data) = 0;
    virtual void Unmap(UINT subresource, const D3D12_RANGE* writtenRange) = 0;
    virtual UINT64 GetGPUVirtualAddress() = 0;
};
struct ID3D12DescriptorHeap : ID3D12Pageable {
    virtual D3D12_CPU_DESCRIPTOR_HANDLE GetCPUDescriptorHandleForHeapStart() = 0;
    virtual D3D12_GPU_DESCRIPTOR_HANDLE GetGPUDescriptorHandleForHeapStart() = 0;
};
struct ID3D12RootSignature : ID3D12DeviceChild {};
struct ID3D12PipelineState : ID3D12Pageable {};
struct ID3D12CommandAllocator : ID3D12Pageable {
    virtual HRESULT Reset() = 0;
};
struct ID3D12Fence : ID3D12Pageable {
    virtual UINT64 GetCompletedValue() = 0;
    virtual HRESULT SetEventOnCompletion(UINT64 value, HANDLE event) = 0;
    virtual HRESULT Signal(UINT64 value) = 0;
};
struct ID3D12CommandList : ID3D12DeviceChild {};
struct ID3D12GraphicsCommandList : ID3D12CommandList {
    virtual HRESULT Close() = 0;
    virtual HRESULT Reset(ID3D12CommandAllocator* allocator, ID3D12PipelineState* initial) = 0;
    // 真实签名：void SetDescriptorHeaps(UINT, ID3D12DescriptorHeap* const*)
    virtual void SetDescriptorHeaps(UINT count, ID3D12DescriptorHeap* const* heaps) = 0;
    virtual void ResourceBarrier(UINT count, const D3D12_RESOURCE_BARRIER* barriers) = 0;
    virtual void OMSetRenderTargets(UINT count, const D3D12_CPU_DESCRIPTOR_HANDLE* rtvs,
                                    BOOL singleHandleToDescriptorRange,
                                    const D3D12_CPU_DESCRIPTOR_HANDLE* dsv) = 0;
    virtual void ClearRenderTargetView(D3D12_CPU_DESCRIPTOR_HANDLE rtv, const FLOAT color[4],
                                       UINT rectCount, const D3D12_RECT* rects) = 0;
    virtual void ClearDepthStencilView(D3D12_CPU_DESCRIPTOR_HANDLE dsv, D3D12_CLEAR_FLAGS flags,
                                       FLOAT depth, UINT8 stencil, UINT rectCount,
                                       const D3D12_RECT* rects) = 0;
    virtual void RSSetViewports(UINT count, const D3D12_VIEWPORT* viewports) = 0;
    virtual void RSSetScissorRects(UINT count, const D3D12_RECT* rects) = 0;
    virtual void SetGraphicsRootSignature(ID3D12RootSignature* rootSignature) = 0;
    virtual void SetPipelineState(ID3D12PipelineState* pipelineState) = 0;
    virtual void SetGraphicsRoot32BitConstants(UINT rootParameterIndex, UINT num32BitValues,
                                               const void* data, UINT destOffset) = 0;
    virtual void IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY topology) = 0;
    virtual void IASetVertexBuffers(UINT startSlot, UINT count,
                                    const D3D12_VERTEX_BUFFER_VIEW* views) = 0;
    virtual void IASetIndexBuffer(const D3D12_INDEX_BUFFER_VIEW* view) = 0;
    virtual void DrawIndexedInstanced(UINT indexCountPerInstance, UINT instanceCount,
                                      UINT startIndexLocation, INT baseVertexLocation,
                                      UINT startInstanceLocation) = 0;
};
struct ID3D12CommandQueue : ID3D12Pageable {
    virtual void ExecuteCommandLists(UINT count, ID3D12CommandList* const* lists) = 0;
    virtual HRESULT Signal(ID3D12Fence* fence, UINT64 value) = 0;
};
struct ID3D12Debug : IUnknown {
    virtual void EnableDebugLayer() = 0;
};
struct ID3D12Device : ID3D12Object {
    virtual HRESULT CreateCommandQueue(const D3D12_COMMAND_QUEUE_DESC* desc, REFIID riid,
                                       void** queue) = 0;
    virtual HRESULT CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE type, REFIID riid,
                                           void** allocator) = 0;
    virtual HRESULT CreateCommandList(UINT nodeMask, D3D12_COMMAND_LIST_TYPE type,
                                      ID3D12CommandAllocator* allocator,
                                      ID3D12PipelineState* initialState, REFIID riid,
                                      void** commandList) = 0;
    virtual HRESULT CreateDescriptorHeap(const D3D12_DESCRIPTOR_HEAP_DESC* desc, REFIID riid,
                                         void** heap) = 0;
    virtual UINT GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE type) = 0;
    virtual HRESULT CreateRenderTargetView(ID3D12Resource* resource, const void* desc,
                                           D3D12_CPU_DESCRIPTOR_HANDLE handle) = 0;
    virtual HRESULT CreateDepthStencilView(ID3D12Resource* resource,
                                           const D3D12_DEPTH_STENCIL_VIEW_DESC* desc,
                                           D3D12_CPU_DESCRIPTOR_HANDLE handle) = 0;
    virtual HRESULT CreateFence(UINT64 initialValue, D3D12_FENCE_FLAGS flags, REFIID riid,
                                void** fence) = 0;
    virtual HRESULT GetDeviceRemovedReason() = 0;
    virtual HRESULT CreateRootSignature(UINT nodeMask, const void* bytecode, SIZE_T size,
                                        REFIID riid, void** rootSignature) = 0;
    virtual HRESULT CreateGraphicsPipelineState(const D3D12_GRAPHICS_PIPELINE_STATE_DESC* desc,
                                                REFIID riid, void** pipelineState) = 0;
    virtual HRESULT CreateCommittedResource(const D3D12_HEAP_PROPERTIES* heapProps,
                                            D3D12_HEAP_FLAGS heapFlags,
                                            const D3D12_RESOURCE_DESC* desc,
                                            D3D12_RESOURCE_STATES initialState,
                                            const D3D12_CLEAR_VALUE* optimizedClearValue,
                                            REFIID riid, void** resource) = 0;
};
struct ID3DBlob : IUnknown {
    virtual const void* GetBufferPointer() = 0;
    virtual SIZE_T GetBufferSize() = 0;
};

// ---------------- 全局函数 ----------------
HRESULT CreateDXGIFactory2(UINT flags, REFIID riid, void** factory);
HRESULT D3D12CreateDevice(IUnknown* adapter, D3D_FEATURE_LEVEL minimumFeatureLevel, REFIID riid,
                          void** device);
HRESULT D3D12GetDebugInterface(REFIID riid, void** debug);
HRESULT D3D12SerializeRootSignature(const D3D12_ROOT_SIGNATURE_DESC* desc,
                                    D3D12_ROOT_SIGNATURE_VERSION version, ID3DBlob** blob,
                                    ID3DBlob** errorBlob);
// 签名与真实 SDK 一致：文件名是 LPCWSTR，入口点/目标 profile 是 LPCSTR。
// 故意保持"宽窄混用"，这样把 L"VSMain" 传进来时语法检查会直接报错。
HRESULT D3DCompileFromFile(LPCWSTR fileName, const void* defines, void* include,
                           LPCSTR entryPoint, LPCSTR target, UINT flags1, UINT flags2,
                           ID3DBlob** code, ID3DBlob** errorMsgs);
