#pragma once
// 最小 D3D12 模拟声明（仅用于 Linux 语法检查，不是真实 SDK）
// v0.3.0：补齐 CBV 根参数、描述符表、静态采样器、计算管线、纹理/UAV 拷贝等声明，
// 让新的 PBR + IBL + 阴影 + 后处理渲染层可以在 Linux 上做 -fsyntax-only 检查。
// 注意：这里只保证"能通过语法与类型检查"，不代表真实 SDK 下的行为正确。
#include "windows.h"

// ---------------- DXGI ----------------
enum DXGI_FORMAT {
    DXGI_FORMAT_UNKNOWN = 0,
    DXGI_FORMAT_R32G32B32A32_FLOAT = 2,
    DXGI_FORMAT_R32G32B32_FLOAT = 6,
    DXGI_FORMAT_R16G16B16A16_FLOAT = 10,
    DXGI_FORMAT_R32G32_FLOAT = 16,
    DXGI_FORMAT_R11G11B10_FLOAT = 26,
    DXGI_FORMAT_R8G8B8A8_UNORM = 28,
    DXGI_FORMAT_R8G8B8A8_UNORM_SRGB = 29,
    DXGI_FORMAT_D32_FLOAT = 40,
    DXGI_FORMAT_R32_FLOAT = 41,
    DXGI_FORMAT_R32_UINT = 42,
    DXGI_FORMAT_R16_FLOAT = 54,
    DXGI_FORMAT_BC1_UNORM = 71,
    DXGI_FORMAT_BC1_UNORM_SRGB = 72,
    DXGI_FORMAT_BC4_UNORM = 80,
    DXGI_FORMAT_BC5_UNORM = 83,
    DXGI_FORMAT_BC7_UNORM = 98,
    DXGI_FORMAT_BC7_UNORM_SRGB = 99,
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
    D3D12_COMMAND_LIST_TYPE_COMPUTE = 1,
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
    D3D12_HEAP_TYPE_READBACK = 3,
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
    D3D12_RESOURCE_DIMENSION_TEXTURE1D = 2,
    D3D12_RESOURCE_DIMENSION_TEXTURE2D = 3,
    D3D12_RESOURCE_DIMENSION_TEXTURE3D = 4,
};
enum D3D12_TEXTURE_LAYOUT {
    D3D12_TEXTURE_LAYOUT_UNKNOWN = 0,
    D3D12_TEXTURE_LAYOUT_ROW_MAJOR = 1,
};
enum D3D12_RESOURCE_FLAGS {
    D3D12_RESOURCE_FLAG_NONE = 0,
    D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET = 0x1,
    D3D12_RESOURCE_FLAG_ALLOW_DEPTH_STENCIL = 0x2,
    D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS = 0x4,
};
enum D3D12_RESOURCE_STATES {
    D3D12_RESOURCE_STATE_COMMON = 0,
    D3D12_RESOURCE_STATE_VERTEX_AND_CONSTANT_BUFFER = 0x1,
    D3D12_RESOURCE_STATE_INDEX_BUFFER = 0x2,
    D3D12_RESOURCE_STATE_RENDER_TARGET = 0x4,
    D3D12_RESOURCE_STATE_UNORDERED_ACCESS = 0x8,
    D3D12_RESOURCE_STATE_DEPTH_WRITE = 0x10,
    D3D12_RESOURCE_STATE_DEPTH_READ = 0x20,
    D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE = 0x40,
    D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE = 0x80,
    D3D12_RESOURCE_STATE_COPY_DEST = 0x400,
    D3D12_RESOURCE_STATE_COPY_SOURCE = 0x800,
    D3D12_RESOURCE_STATE_GENERIC_READ = 0x1 | 0x2 | 0x40 | 0x80 | 0x800,
    D3D12_RESOURCE_STATE_PRESENT = 0,
};
enum D3D12_RESOURCE_BARRIER_TYPE {
    D3D12_RESOURCE_BARRIER_TYPE_TRANSITION = 0,
    D3D12_RESOURCE_BARRIER_TYPE_ALIASING = 1,
    D3D12_RESOURCE_BARRIER_TYPE_UAV = 2,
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
    D3D12_ROOT_SIGNATURE_FLAG_DENY_VERTEX_SHADER_ROOT_ACCESS = 0x4,
    D3D12_ROOT_SIGNATURE_FLAG_DENY_HULL_SHADER_ROOT_ACCESS = 0x8,
    D3D12_ROOT_SIGNATURE_FLAG_DENY_DOMAIN_SHADER_ROOT_ACCESS = 0x10,
    D3D12_ROOT_SIGNATURE_FLAG_DENY_GEOMETRY_SHADER_ROOT_ACCESS = 0x20,
    D3D12_ROOT_SIGNATURE_FLAG_DENY_PIXEL_SHADER_ROOT_ACCESS = 0x40,
};
enum D3D12_ROOT_PARAMETER_TYPE {
    D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE = 0,
    D3D12_ROOT_PARAMETER_TYPE_32BIT_CONSTANTS = 1,
    D3D12_ROOT_PARAMETER_TYPE_CBV = 2,
    D3D12_ROOT_PARAMETER_TYPE_SRV = 3,
    D3D12_ROOT_PARAMETER_TYPE_UAV = 4,
};
enum D3D12_SHADER_VISIBILITY {
    D3D12_SHADER_VISIBILITY_ALL = 0,
    D3D12_SHADER_VISIBILITY_VERTEX = 1,
    D3D12_SHADER_VISIBILITY_PIXEL = 5,
};
enum D3D12_ROOT_SIGNATURE_VERSION {
    D3D_ROOT_SIGNATURE_VERSION_1 = 1,
};
enum D3D12_DESCRIPTOR_RANGE_TYPE {
    D3D12_DESCRIPTOR_RANGE_TYPE_SRV = 0,
    D3D12_DESCRIPTOR_RANGE_TYPE_UAV = 1,
    D3D12_DESCRIPTOR_RANGE_TYPE_CBV = 2,
    D3D12_DESCRIPTOR_RANGE_TYPE_SAMPLER = 3,
};
enum D3D12_FILTER {
    D3D12_FILTER_MIN_MAG_MIP_POINT = 0,
    D3D12_FILTER_MIN_MAG_MIP_LINEAR = 0x15,
    D3D12_FILTER_ANISOTROPIC = 0x55,
    D3D12_FILTER_COMPARISON_MIN_MAG_LINEAR_MIP_POINT = 0x94,
};
enum D3D12_TEXTURE_ADDRESS_MODE {
    D3D12_TEXTURE_ADDRESS_MODE_WRAP = 1,
    D3D12_TEXTURE_ADDRESS_MODE_MIRROR = 2,
    D3D12_TEXTURE_ADDRESS_MODE_CLAMP = 3,
    D3D12_TEXTURE_ADDRESS_MODE_BORDER = 4,
};
enum D3D12_STATIC_BORDER_COLOR {
    D3D12_STATIC_BORDER_COLOR_TRANSPARENT_BLACK = 0,
    D3D12_STATIC_BORDER_COLOR_OPAQUE_BLACK = 1,
    D3D12_STATIC_BORDER_COLOR_OPAQUE_WHITE = 2,
};
enum D3D12_SRV_DIMENSION {
    D3D12_SRV_DIMENSION_UNKNOWN = 0,
    D3D12_SRV_DIMENSION_BUFFER = 1,
    D3D12_SRV_DIMENSION_TEXTURE2D = 4,
    D3D12_SRV_DIMENSION_TEXTURE2DARRAY = 5,
    D3D12_SRV_DIMENSION_TEXTURECUBE = 6,
};
enum D3D12_UAV_DIMENSION {
    D3D12_UAV_DIMENSION_UNKNOWN = 0,
    D3D12_UAV_DIMENSION_BUFFER = 1,
    D3D12_UAV_DIMENSION_TEXTURE2D = 4,
    D3D12_UAV_DIMENSION_TEXTURE2DARRAY = 5,
};
enum D3D12_RTV_DIMENSION {
    D3D12_RTV_DIMENSION_TEXTURE2D = 4,
};
constexpr UINT D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING = 5768;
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
    D3D12_CULL_MODE_FRONT = 2,
    D3D12_CULL_MODE_BACK = 3,
};
enum D3D12_CONSERVATIVE_RASTERIZATION_MODE {
    D3D12_CONSERVATIVE_RASTERIZATION_MODE_OFF = 0,
};
enum D3D12_DEPTH_WRITE_MASK {
    D3D12_DEPTH_WRITE_MASK_ZERO = 0,
    D3D12_DEPTH_WRITE_MASK_ALL = 1,
};
enum D3D12_COMPARISON_FUNC {
    D3D12_COMPARISON_FUNC_NEVER = 1,
    D3D12_COMPARISON_FUNC_LESS = 2,
    D3D12_COMPARISON_FUNC_EQUAL = 3,
    D3D12_COMPARISON_FUNC_LESS_EQUAL = 4,
    D3D12_COMPARISON_FUNC_ALWAYS = 8,
};
enum D3D12_STENCIL_OP {
    D3D12_STENCIL_OP_KEEP = 1,
};
constexpr UINT8 D3D12_DEFAULT_STENCIL_READ_MASK = 0xFF;
constexpr UINT8 D3D12_DEFAULT_STENCIL_WRITE_MASK = 0xFF;
enum D3D12_BLEND {
    D3D12_BLEND_ZERO = 1,
    D3D12_BLEND_ONE = 2,
    D3D12_BLEND_SRC_ALPHA = 5,
    D3D12_BLEND_INV_SRC_ALPHA = 6,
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
enum D3D12_TEXTURE_COPY_TYPE {
    D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX = 0,
    D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT = 1,
};

// ---------------- D3D12 结构体 ----------------
using D3D12_GPU_VIRTUAL_ADDRESS = UINT64;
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
struct D3D12_RESOURCE_UAV_BARRIER {
    struct ID3D12Resource* pResource;
};
struct D3D12_RESOURCE_ALIASING_BARRIER {
    struct ID3D12Resource* pResourceBefore;
    struct ID3D12Resource* pResourceAfter;
};
struct D3D12_RESOURCE_BARRIER {
    D3D12_RESOURCE_BARRIER_TYPE Type;
    D3D12_RESOURCE_BARRIER_FLAGS Flags;
    union {
        D3D12_RESOURCE_TRANSITION_BARRIER Transition;
        D3D12_RESOURCE_ALIASING_BARRIER Aliasing;
        // 真实 SDK 是全大写 UAV；v0.3.1 修正：以前写成 Uav，
        // 导致 barrier.Uav.pResource 在 Linux 能过、在 Windows 报 C2039。
        D3D12_RESOURCE_UAV_BARRIER UAV;
    };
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
struct D3D12_TEX2D_RTV {
    UINT MipSlice;
    UINT PlaneSlice;
    UINT ResourceMinLODClamp;
};
struct D3D12_RENDER_TARGET_VIEW_DESC {
    DXGI_FORMAT Format;
    D3D12_RTV_DIMENSION ViewDimension;
    union {
        D3D12_TEX2D_RTV Texture2D;
    };
};
struct D3D12_TEX2D_DSV {
    UINT MipSlice;
};
struct D3D12_DEPTH_STENCIL_VIEW_DESC {
    DXGI_FORMAT Format;
    D3D12_DSV_DIMENSION ViewDimension;
    D3D12_DSV_FLAGS Flags;
    union {
        D3D12_TEX2D_DSV Texture2D;
    };
};
struct D3D12_CONSTANT_BUFFER_VIEW_DESC {
    UINT64 BufferLocation;
    UINT SizeInBytes;
};
struct D3D12_TEX2D_SRV {
    UINT MostDetailedMip;
    UINT MipLevels;
    UINT PlaneSlice;
    FLOAT ResourceMinLODClamp;
};
struct D3D12_TEX2D_ARRAY_SRV {
    UINT MostDetailedMip;
    UINT MipLevels;
    UINT FirstArraySlice;
    UINT ArraySize;
    UINT PlaneSlice;
    FLOAT ResourceMinLODClamp;
};
struct D3D12_TEXCUBE_SRV {
    UINT MostDetailedMip;
    UINT MipLevels;
    FLOAT ResourceMinLODClamp;
};
struct D3D12_SHADER_RESOURCE_VIEW_DESC {
    DXGI_FORMAT Format;
    D3D12_SRV_DIMENSION ViewDimension;
    UINT Shader4ComponentMapping;
    union {
        D3D12_TEX2D_SRV Texture2D;
        D3D12_TEX2D_ARRAY_SRV Texture2DArray;
        D3D12_TEXCUBE_SRV TextureCube;
    };
};
struct D3D12_TEX2D_UAV {
    UINT MipSlice;
    UINT PlaneSlice;
    UINT ResourceMinLODClamp;
};
struct D3D12_TEX2D_ARRAY_UAV {
    UINT MipSlice;
    UINT FirstArraySlice;
    UINT ArraySize;
    UINT PlaneSlice;
};
struct D3D12_UNORDERED_ACCESS_VIEW_DESC {
    DXGI_FORMAT Format;
    D3D12_UAV_DIMENSION ViewDimension;
    union {
        D3D12_TEX2D_UAV Texture2D;
        D3D12_TEX2D_ARRAY_UAV Texture2DArray;
    };
};
struct D3D12_SUBRESOURCE_FOOTPRINT {
    DXGI_FORMAT Format;
    UINT Width;
    UINT Height;
    UINT Depth;
    UINT RowPitch;
};
struct D3D12_PLACED_SUBRESOURCE_FOOTPRINT {
    UINT64 Offset;
    D3D12_SUBRESOURCE_FOOTPRINT Footprint;
};
struct D3D12_BOX {
    UINT left;
    UINT top;
    UINT front;
    UINT right;
    UINT bottom;
    UINT back;
};
struct D3D12_TEXTURE_COPY_LOCATION {
    struct ID3D12Resource* pResource;
    D3D12_TEXTURE_COPY_TYPE Type;
    union {
        D3D12_PLACED_SUBRESOURCE_FOOTPRINT PlacedFootprint;
        UINT SubresourceIndex;
    };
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
struct D3D12_ROOT_DESCRIPTOR {
    UINT ShaderRegister;
    UINT RegisterSpace;
};
struct D3D12_DESCRIPTOR_RANGE {
    D3D12_DESCRIPTOR_RANGE_TYPE RangeType;
    UINT NumDescriptors;
    UINT BaseShaderRegister;
    UINT RegisterSpace;
    UINT OffsetInDescriptorsFromTableStart;
};
struct D3D12_ROOT_DESCRIPTOR_TABLE {
    UINT NumDescriptorRanges;
    const D3D12_DESCRIPTOR_RANGE* pDescriptorRanges;
};
struct D3D12_ROOT_PARAMETER {
    D3D12_ROOT_PARAMETER_TYPE ParameterType;
    union {
        D3D12_ROOT_DESCRIPTOR_TABLE DescriptorTable;
        D3D12_ROOT_CONSTANTS Constants;
        D3D12_ROOT_DESCRIPTOR Descriptor;
    };
    D3D12_SHADER_VISIBILITY ShaderVisibility;
};
struct D3D12_STATIC_SAMPLER_DESC {
    D3D12_FILTER Filter;
    D3D12_TEXTURE_ADDRESS_MODE AddressU;
    D3D12_TEXTURE_ADDRESS_MODE AddressV;
    D3D12_TEXTURE_ADDRESS_MODE AddressW;
    FLOAT MipLODBias;
    UINT MaxAnisotropy;
    D3D12_COMPARISON_FUNC ComparisonFunc;
    D3D12_STATIC_BORDER_COLOR BorderColor;
    FLOAT MinLOD;
    FLOAT MaxLOD;
    UINT ShaderRegister;
    UINT RegisterSpace;
    D3D12_SHADER_VISIBILITY ShaderVisibility;
};
struct D3D12_ROOT_SIGNATURE_DESC {
    UINT NumParameters;
    const D3D12_ROOT_PARAMETER* pParameters;
    UINT NumStaticSamplers;
    const D3D12_STATIC_SAMPLER_DESC* pStaticSamplers;
    D3D12_ROOT_SIGNATURE_FLAGS Flags;
};
struct D3D12_SHADER_BYTECODE {
    const void* pShaderBytecode;
    SIZE_T BytecodeLength;
};
struct D3D_SHADER_MACRO {
    LPCSTR Name;
    LPCSTR Definition;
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
struct D3D12_COMPUTE_PIPELINE_STATE_DESC {
    struct ID3D12RootSignature* pRootSignature;
    D3D12_SHADER_BYTECODE CS;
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
struct D3D12_TEXTURE_DATA_PLACEMENT {
    int unused;
};
constexpr UINT D3D12_TEXTURE_DATA_PITCH_ALIGNMENT = 256;
constexpr UINT D3D12_TEXTURE_DATA_PLACEMENT_ALIGNMENT = 512;
constexpr UINT D3D12_CONSTANT_BUFFER_DATA_PLACEMENT_ALIGNMENT = 256;

// ---------------- 接口 ----------------
struct ID3D12Object : IUnknown {};
struct ID3D12DeviceChild : ID3D12Object {};
struct ID3D12Pageable : ID3D12DeviceChild {};
struct ID3D12Resource : ID3D12Pageable {
    virtual HRESULT Map(UINT subresource, const D3D12_RANGE* readRange, void** data) = 0;
    virtual void Unmap(UINT subresource, const D3D12_RANGE* writtenRange) = 0;
    virtual UINT64 GetGPUVirtualAddress() = 0;
    virtual D3D12_RESOURCE_DESC GetDesc() = 0;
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
    virtual void SetComputeRootSignature(ID3D12RootSignature* rootSignature) = 0;
    virtual void SetPipelineState(ID3D12PipelineState* pipelineState) = 0;
    virtual void SetGraphicsRoot32BitConstants(UINT rootParameterIndex, UINT num32BitValues,
                                               const void* data, UINT destOffset) = 0;
    virtual void SetComputeRoot32BitConstants(UINT rootParameterIndex, UINT num32BitValues,
                                              const void* data, UINT destOffset) = 0;
    virtual void SetGraphicsRootDescriptorTable(UINT rootParameterIndex,
                                                D3D12_GPU_DESCRIPTOR_HANDLE baseDescriptor) = 0;
    virtual void SetComputeRootDescriptorTable(UINT rootParameterIndex,
                                               D3D12_GPU_DESCRIPTOR_HANDLE baseDescriptor) = 0;
    virtual void SetGraphicsRootConstantBufferView(UINT rootParameterIndex,
                                                   UINT64 bufferLocation) = 0;
    virtual void SetComputeRootConstantBufferView(UINT rootParameterIndex,
                                                  UINT64 bufferLocation) = 0;
    virtual void IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY topology) = 0;
    virtual void IASetVertexBuffers(UINT startSlot, UINT count,
                                    const D3D12_VERTEX_BUFFER_VIEW* views) = 0;
    virtual void IASetIndexBuffer(const D3D12_INDEX_BUFFER_VIEW* view) = 0;
    virtual void DrawIndexedInstanced(UINT indexCountPerInstance, UINT instanceCount,
                                      UINT startIndexLocation, INT baseVertexLocation,
                                      UINT startInstanceLocation) = 0;
    virtual void DrawInstanced(UINT vertexCountPerInstance, UINT instanceCount,
                               UINT startVertexLocation, UINT startInstanceLocation) = 0;
    virtual void Dispatch(UINT threadGroupCountX, UINT threadGroupCountY,
                          UINT threadGroupCountZ) = 0;
    virtual void CopyBufferRegion(ID3D12Resource* dst, UINT64 dstOffset, ID3D12Resource* src,
                                  UINT64 srcOffset, UINT64 numBytes) = 0;
    virtual void CopyTextureRegion(const D3D12_TEXTURE_COPY_LOCATION* dst, UINT dstX, UINT dstY,
                                   UINT dstZ, const D3D12_TEXTURE_COPY_LOCATION* src,
                                   const D3D12_BOX* srcBox) = 0;
    virtual void CopyResource(ID3D12Resource* dst, ID3D12Resource* src) = 0;
};
struct ID3D12CommandQueue : ID3D12Pageable {
    virtual void ExecuteCommandLists(UINT count, ID3D12CommandList* const* lists) = 0;
    virtual HRESULT Signal(ID3D12Fence* fence, UINT64 value) = 0;
};
struct ID3D12Debug : IUnknown {
    virtual void EnableDebugLayer() = 0;
};
// v0.3.2：--debug-layer 用到的 InfoQueue（成员名与真实 SDK 一致）
enum D3D12_MESSAGE_SEVERITY {
    D3D12_MESSAGE_SEVERITY_CORRUPTION = 0,
    D3D12_MESSAGE_SEVERITY_ERROR = 1,
    D3D12_MESSAGE_SEVERITY_WARNING = 2,
    D3D12_MESSAGE_SEVERITY_INFO = 3,
    D3D12_MESSAGE_SEVERITY_MESSAGE = 4,
};
enum D3D12_MESSAGE_CATEGORY {
    D3D12_MESSAGE_CATEGORY_APPLICATION_DEFINED = 0,
    D3D12_MESSAGE_CATEGORY_MISCELLANEOUS = 1,
    D3D12_MESSAGE_CATEGORY_INITIALIZATION = 2,
    D3D12_MESSAGE_CATEGORY_CLEANUP = 3,
    D3D12_MESSAGE_CATEGORY_RESOURCE_MANIPULATION = 4,
    D3D12_MESSAGE_CATEGORY_EXECUTION = 5,
    D3D12_MESSAGE_CATEGORY_SHADER = 6,
};
enum D3D12_MESSAGE_ID {
    D3D12_MESSAGE_ID_UNKNOWN = 0,
};
struct D3D12_MESSAGE {
    D3D12_MESSAGE_CATEGORY Category;
    D3D12_MESSAGE_SEVERITY Severity;
    D3D12_MESSAGE_ID ID;
    const char* pDescription;
    SIZE_T DescriptionByteLength;
};
struct ID3D12InfoQueue : ID3D12Pageable {
    virtual UINT64 GetNumStoredMessages() = 0;
    virtual HRESULT GetMessage(UINT64 messageIndex, D3D12_MESSAGE* message,
                               SIZE_T* messageByteLength) = 0;
    virtual void ClearStoredMessages() = 0;
    virtual HRESULT SetBreakOnSeverity(D3D12_MESSAGE_SEVERITY severity, BOOL b) = 0;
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
    virtual HRESULT CreateRenderTargetView(ID3D12Resource* resource,
                                           const D3D12_RENDER_TARGET_VIEW_DESC* desc,
                                           D3D12_CPU_DESCRIPTOR_HANDLE handle) = 0;
    virtual HRESULT CreateDepthStencilView(ID3D12Resource* resource,
                                           const D3D12_DEPTH_STENCIL_VIEW_DESC* desc,
                                           D3D12_CPU_DESCRIPTOR_HANDLE handle) = 0;
    virtual HRESULT CreateShaderResourceView(ID3D12Resource* resource,
                                             const D3D12_SHADER_RESOURCE_VIEW_DESC* desc,
                                             D3D12_CPU_DESCRIPTOR_HANDLE handle) = 0;
    virtual HRESULT CreateUnorderedAccessView(ID3D12Resource* resource,
                                              ID3D12Resource* counterResource,
                                              const D3D12_UNORDERED_ACCESS_VIEW_DESC* desc,
                                              D3D12_CPU_DESCRIPTOR_HANDLE handle) = 0;
    virtual HRESULT CreateConstantBufferView(const D3D12_CONSTANT_BUFFER_VIEW_DESC* desc,
                                             D3D12_CPU_DESCRIPTOR_HANDLE handle) = 0;
    virtual HRESULT CreateFence(UINT64 initialValue, D3D12_FENCE_FLAGS flags, REFIID riid,
                                void** fence) = 0;
    virtual HRESULT GetDeviceRemovedReason() = 0;
    virtual HRESULT CreateRootSignature(UINT nodeMask, const void* bytecode, SIZE_T size,
                                        REFIID riid, void** rootSignature) = 0;
    virtual HRESULT CreateGraphicsPipelineState(const D3D12_GRAPHICS_PIPELINE_STATE_DESC* desc,
                                                REFIID riid, void** pipelineState) = 0;
    virtual HRESULT CreateComputePipelineState(const D3D12_COMPUTE_PIPELINE_STATE_DESC* desc,
                                               REFIID riid, void** pipelineState) = 0;
    virtual HRESULT CreateCommittedResource(const D3D12_HEAP_PROPERTIES* heapProps,
                                            D3D12_HEAP_FLAGS heapFlags,
                                            const D3D12_RESOURCE_DESC* desc,
                                            D3D12_RESOURCE_STATES initialState,
                                            const D3D12_CLEAR_VALUE* optimizedClearValue,
                                            REFIID riid, void** resource) = 0;
    // v0.3.3：贴图上传布局的权威来源（真实 SDK 签名：4 个输出参数）
    virtual void GetCopyableFootprints(const D3D12_RESOURCE_DESC* desc, UINT firstSubresource,
                                       UINT numSubresources, UINT64 baseOffset,
                                       D3D12_PLACED_SUBRESOURCE_FOOTPRINT* layouts,
                                       UINT* numRows, UINT64* rowSizeInBytes,
                                       UINT64* totalBytes) = 0;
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
