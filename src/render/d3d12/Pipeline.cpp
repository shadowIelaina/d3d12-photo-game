// =============================================================================
// Pipeline.cpp —— 根签名 / PSO / 着色器编译
// =============================================================================
#if defined(_WIN32)

#include "Pipeline.h"

#include <climits>
#include <cstddef>
#include <vector>

#include "../../core/MeshBuilder.h"

namespace lantern {
namespace gfx {
namespace {

using lantern::MeshVertex;

// 宽字符路径转当前 ANSI 代码页，仅用于错误提示里显示路径
std::string NarrowPath(const std::wstring& wide) {
    if (wide.empty()) return std::string();
    const int length = static_cast<int>(wide.size());
    const int size = WideCharToMultiByte(CP_ACP, 0, wide.c_str(), length, nullptr, 0, nullptr,
                                         nullptr);
    if (size <= 0) return std::string();
    std::string out(static_cast<size_t>(size), '\0');
    WideCharToMultiByte(CP_ACP, 0, wide.c_str(), length, out.data(), size, nullptr, nullptr);
    return out;
}

ComPtr<ID3DBlob> CompileShader(const std::wstring& path, const char* entryPoint,
                               const char* target) {
    UINT flags = D3DCOMPILE_ENABLE_STRICTNESS;
#if defined(_DEBUG)
    flags |= D3DCOMPILE_DEBUG | D3DCOMPILE_SKIP_OPTIMIZATION;
#else
    flags |= D3DCOMPILE_OPTIMIZATION_LEVEL3;
#endif

    ComPtr<ID3DBlob> blob;
    ComPtr<ID3DBlob> errors;
    log::Info("编译着色器：%s 入口=%s profile=%s", NarrowPath(path).c_str(), entryPoint, target);
    // 注意参数类型：文件名是 LPCWSTR（宽），入口点和 profile 是 LPCSTR（窄），
    // 两者不能混用，否则 MSVC 会报 C2664。
    const HRESULT hr = D3DCompileFromFile(path.c_str(), nullptr,
                                          D3D_COMPILE_STANDARD_FILE_INCLUDE, entryPoint, target,
                                          flags, 0, blob.GetAddressOf(),
                                          errors.GetAddressOf());
    if (FAILED(hr)) {
        std::string message = "着色器编译失败（";
        message += target;
        message += "）：";
        if (errors) {
            message.append(static_cast<const char*>(errors->GetBufferPointer()),
                           errors->GetBufferSize());
        }
        message.append("\n路径：");
        message.append(NarrowPath(path));
        log::Error("着色器编译失败：profile=%s，HRESULT=%s，路径=%s", target,
                   log::FormatHresult(hr).c_str(), NarrowPath(path).c_str());
        if (errors) {
            // D3D 编译器输出不一定以 \0 结尾，按长度截断打印
            const std::string detail(static_cast<const char*>(errors->GetBufferPointer()),
                                     errors->GetBufferSize());
            log::Error("编译器输出：%s", detail.c_str());
        }
        log::ShowMessageBox("着色器错误", message);
        throw std::runtime_error(message);
    }
    log::Info("着色器编译成功：%s，字节数 %llu", target,
              static_cast<unsigned long long>(blob->GetBufferSize()));
    return blob;
}

} // namespace

const D3D12_INPUT_LAYOUT_DESC& SceneInputLayout() {
    static const D3D12_INPUT_ELEMENT_DESC elements[] = {
        {"POSITION", 0, DXGI_FORMAT_R32G32B32_FLOAT, 0,
         static_cast<UINT>(offsetof(MeshVertex, position)),
         D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0},
        {"NORMAL", 0, DXGI_FORMAT_R32G32B32_FLOAT, 0,
         static_cast<UINT>(offsetof(MeshVertex, normal)),
         D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0},
        {"COLOR", 0, DXGI_FORMAT_R32G32B32_FLOAT, 0,
         static_cast<UINT>(offsetof(MeshVertex, color)),
         D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0},
        {"TEXCOORD", 0, DXGI_FORMAT_R32G32_FLOAT, 0,
         static_cast<UINT>(offsetof(MeshVertex, sway)),
         D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0},
    };
    static const D3D12_INPUT_LAYOUT_DESC layout = {
        elements, static_cast<UINT>(sizeof(elements) / sizeof(elements[0]))};
    return layout;
}

void Pipeline::CreateRootSignature(ID3D12Device* device) {
    D3D12_ROOT_PARAMETER params[2]{};
    params[0].ParameterType = D3D12_ROOT_PARAMETER_TYPE_32BIT_CONSTANTS;
    params[0].Constants.ShaderRegister = 0;  // b0
    params[0].Constants.RegisterSpace = 0;
    params[0].Constants.Num32BitValues = kFrameConstantCount;
    params[0].ShaderVisibility = D3D12_SHADER_VISIBILITY_ALL;

    params[1].ParameterType = D3D12_ROOT_PARAMETER_TYPE_32BIT_CONSTANTS;
    params[1].Constants.ShaderRegister = 1;  // b1
    params[1].Constants.RegisterSpace = 0;
    params[1].Constants.Num32BitValues = kObjectConstantCount;
    params[1].ShaderVisibility = D3D12_SHADER_VISIBILITY_ALL;

    D3D12_ROOT_SIGNATURE_DESC desc{};
    desc.NumParameters = 2;
    desc.pParameters = params;
    desc.NumStaticSamplers = 0;
    desc.pStaticSamplers = nullptr;
    desc.Flags = static_cast<D3D12_ROOT_SIGNATURE_FLAGS>(
        D3D12_ROOT_SIGNATURE_FLAG_ALLOW_INPUT_ASSEMBLER_INPUT_LAYOUT |
        D3D12_ROOT_SIGNATURE_FLAG_DENY_HULL_SHADER_ROOT_ACCESS |
        D3D12_ROOT_SIGNATURE_FLAG_DENY_DOMAIN_SHADER_ROOT_ACCESS |
        D3D12_ROOT_SIGNATURE_FLAG_DENY_GEOMETRY_SHADER_ROOT_ACCESS);

    ComPtr<ID3DBlob> signature;
    ComPtr<ID3DBlob> error;
    const HRESULT hr =
        D3D12SerializeRootSignature(&desc, D3D_ROOT_SIGNATURE_VERSION_1,
                                    signature.GetAddressOf(), error.GetAddressOf());
    if (FAILED(hr)) {
        std::string message = "根签名序列化失败：";
        if (error) {
            message.append(static_cast<const char*>(error->GetBufferPointer()),
                           error->GetBufferSize());
        }
        throw std::runtime_error(message);
    }
    ThrowIfFailed(device->CreateRootSignature(0, signature->GetBufferPointer(),
                                              signature->GetBufferSize(),
                                              IID_PPV_ARGS(&rootSignature_)),
                  "CreateRootSignature");
    log::Info("根签名创建成功：b0=%u 个 float，b1=%u 个 float", kFrameConstantCount,
              kObjectConstantCount);
}

void Pipeline::CreatePipeline(ID3D12Device* device, const std::wstring& shaderPath) {
    // 入口点与 profile 都是窄字符串（LPCSTR），Shader Model 5.1 是 D3D12 的常规选择
    ComPtr<ID3DBlob> vs = CompileShader(shaderPath, "VSMain", "vs_5_1");
    ComPtr<ID3DBlob> ps = CompileShader(shaderPath, "PSMain", "ps_5_1");

    D3D12_GRAPHICS_PIPELINE_STATE_DESC desc{};
    desc.pRootSignature = rootSignature_.Get();
    desc.VS = {vs->GetBufferPointer(), vs->GetBufferSize()};
    desc.PS = {ps->GetBufferPointer(), ps->GetBufferSize()};

    // 不透明混合；写掩码必须显式打开，否则颜色不会写入
    desc.BlendState.AlphaToCoverageEnable = FALSE;
    desc.BlendState.IndependentBlendEnable = FALSE;
    desc.BlendState.RenderTarget[0].BlendEnable = FALSE;
    desc.BlendState.RenderTarget[0].LogicOpEnable = FALSE;
    desc.BlendState.RenderTarget[0].SrcBlend = D3D12_BLEND_ONE;
    desc.BlendState.RenderTarget[0].DestBlend = D3D12_BLEND_ZERO;
    desc.BlendState.RenderTarget[0].BlendOp = D3D12_BLEND_OP_ADD;
    desc.BlendState.RenderTarget[0].SrcBlendAlpha = D3D12_BLEND_ONE;
    desc.BlendState.RenderTarget[0].DestBlendAlpha = D3D12_BLEND_ZERO;
    desc.BlendState.RenderTarget[0].BlendOpAlpha = D3D12_BLEND_OP_ADD;
    desc.BlendState.RenderTarget[0].LogicOp = D3D12_LOGIC_OP_NOOP;
    desc.BlendState.RenderTarget[0].RenderTargetWriteMask = D3D12_COLOR_WRITE_ENABLE_ALL;

    desc.SampleMask = UINT_MAX;

    // 飘带是单面片，统一关闭背面剔除
    desc.RasterizerState.FillMode = D3D12_FILL_MODE_SOLID;
    desc.RasterizerState.CullMode = D3D12_CULL_MODE_NONE;
    desc.RasterizerState.FrontCounterClockwise = FALSE;
    desc.RasterizerState.DepthBias = 0;
    desc.RasterizerState.DepthBiasClamp = 0.0f;
    desc.RasterizerState.SlopeScaledDepthBias = 0.0f;
    desc.RasterizerState.DepthClipEnable = TRUE;
    desc.RasterizerState.MultisampleEnable = FALSE;
    desc.RasterizerState.AntialiasedLineEnable = FALSE;
    desc.RasterizerState.ForcedSampleCount = 0;
    desc.RasterizerState.ConservativeRaster = D3D12_CONSERVATIVE_RASTERIZATION_MODE_OFF;

    desc.DepthStencilState.DepthEnable = TRUE;
    desc.DepthStencilState.DepthWriteMask = D3D12_DEPTH_WRITE_MASK_ALL;
    desc.DepthStencilState.DepthFunc = D3D12_COMPARISON_FUNC_LESS_EQUAL;
    desc.DepthStencilState.StencilEnable = FALSE;
    desc.DepthStencilState.StencilReadMask = D3D12_DEFAULT_STENCIL_READ_MASK;
    desc.DepthStencilState.StencilWriteMask = D3D12_DEFAULT_STENCIL_WRITE_MASK;
    desc.DepthStencilState.FrontFace.StencilFailOp = D3D12_STENCIL_OP_KEEP;
    desc.DepthStencilState.FrontFace.StencilDepthFailOp = D3D12_STENCIL_OP_KEEP;
    desc.DepthStencilState.FrontFace.StencilPassOp = D3D12_STENCIL_OP_KEEP;
    desc.DepthStencilState.FrontFace.StencilFunc = D3D12_COMPARISON_FUNC_ALWAYS;
    desc.DepthStencilState.BackFace = desc.DepthStencilState.FrontFace;

    desc.InputLayout = SceneInputLayout();
    desc.IBStripCutValue = D3D12_INDEX_BUFFER_STRIP_CUT_VALUE_DISABLED;
    desc.PrimitiveTopologyType = D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE;
    desc.NumRenderTargets = 1;
    desc.RTVFormats[0] = DXGI_FORMAT_R8G8B8A8_UNORM;
    desc.DSVFormat = DXGI_FORMAT_D32_FLOAT;
    desc.SampleDesc.Count = 1;
    desc.SampleDesc.Quality = 0;
    desc.NodeMask = 0;
    desc.Flags = D3D12_PIPELINE_STATE_FLAG_NONE;

    ThrowIfFailed(device->CreateGraphicsPipelineState(&desc, IID_PPV_ARGS(&pipelineState_)),
                  "CreateGraphicsPipelineState");
    log::Info("PSO 创建成功：输入布局 4 个元素，RTV R8G8B8A8_UNORM，DSV D32_FLOAT");
}

void Pipeline::Init(ID3D12Device* device, const std::wstring& shaderPath) {
    CreateRootSignature(device);
    CreatePipeline(device, shaderPath);
}

void Pipeline::Bind(ID3D12GraphicsCommandList* commandList) const {
    commandList->SetGraphicsRootSignature(rootSignature_.Get());
    commandList->SetPipelineState(pipelineState_.Get());
    commandList->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
}

void Pipeline::Shutdown() {
    pipelineState_.Reset();
    rootSignature_.Reset();
}

} // namespace gfx
} // namespace lantern

#endif // _WIN32
