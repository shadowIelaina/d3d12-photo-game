// =============================================================================
// Pipeline.cpp —— 根签名 / PSO / 着色器编译
// =============================================================================
#if defined(_WIN32)

#include "Pipeline.h"

#include <cfloat>
#include <climits>
#include <cstddef>
#include <vector>

#include "GpuMesh.h"

namespace lantern {
namespace gfx {
namespace {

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

ComPtr<ID3DBlob> CompileShader(const std::wstring& path, const char* entryPoint, const char* target,
                               const D3D_SHADER_MACRO* defines = nullptr) {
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
    const HRESULT hr = D3DCompileFromFile(path.c_str(), defines,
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

D3D12_STATIC_SAMPLER_DESC LinearClampSampler(UINT shaderRegister,
                                             D3D12_SHADER_VISIBILITY visibility) {
    D3D12_STATIC_SAMPLER_DESC sampler{};
    sampler.Filter = D3D12_FILTER_MIN_MAG_MIP_LINEAR;
    sampler.AddressU = D3D12_TEXTURE_ADDRESS_MODE_CLAMP;
    sampler.AddressV = D3D12_TEXTURE_ADDRESS_MODE_CLAMP;
    sampler.AddressW = D3D12_TEXTURE_ADDRESS_MODE_CLAMP;
    sampler.MipLODBias = 0.0f;
    sampler.MaxAnisotropy = 1;
    sampler.ComparisonFunc = D3D12_COMPARISON_FUNC_ALWAYS;
    sampler.BorderColor = D3D12_STATIC_BORDER_COLOR_OPAQUE_BLACK;
    sampler.MinLOD = 0.0f;
    sampler.MaxLOD = FLT_MAX;
    sampler.ShaderRegister = shaderRegister;
    sampler.RegisterSpace = 0;
    sampler.ShaderVisibility = visibility;
    return sampler;
}

// 所有图形 PSO 的公共默认状态
D3D12_GRAPHICS_PIPELINE_STATE_DESC BaseGraphicsDesc(ID3D12RootSignature* rootSignature) {
    D3D12_GRAPHICS_PIPELINE_STATE_DESC desc{};
    desc.pRootSignature = rootSignature;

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

    desc.RasterizerState.FillMode = D3D12_FILL_MODE_SOLID;
    desc.RasterizerState.CullMode = D3D12_CULL_MODE_BACK;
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

    desc.IBStripCutValue = D3D12_INDEX_BUFFER_STRIP_CUT_VALUE_DISABLED;
    desc.PrimitiveTopologyType = D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE;
    desc.NumRenderTargets = 1;
    desc.RTVFormats[0] = DXGI_FORMAT_R16G16B16A16_FLOAT;
    desc.DSVFormat = DXGI_FORMAT_D32_FLOAT;
    desc.SampleDesc.Count = 1;
    desc.SampleDesc.Quality = 0;
    desc.NodeMask = 0;
    desc.Flags = D3D12_PIPELINE_STATE_FLAG_NONE;
    return desc;
}

} // namespace

const D3D12_INPUT_LAYOUT_DESC& PbrInputLayout() {
    static const D3D12_INPUT_ELEMENT_DESC elements[] = {
        {"POSITION", 0, DXGI_FORMAT_R32G32B32_FLOAT, 0,
         static_cast<UINT>(offsetof(PbrVertex, position)), D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA,
         0},
        {"NORMAL", 0, DXGI_FORMAT_R32G32B32_FLOAT, 0,
         static_cast<UINT>(offsetof(PbrVertex, normal)), D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA,
         0},
        {"TANGENT", 0, DXGI_FORMAT_R32G32B32A32_FLOAT, 0,
         static_cast<UINT>(offsetof(PbrVertex, tangent)), D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA,
         0},
        {"TEXCOORD", 0, DXGI_FORMAT_R32G32_FLOAT, 0, static_cast<UINT>(offsetof(PbrVertex, uv)),
         D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0},
        {"COLOR", 0, DXGI_FORMAT_R32G32B32_FLOAT, 0,
         static_cast<UINT>(offsetof(PbrVertex, color)), D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA,
         0},
        {"TEXCOORD", 1, DXGI_FORMAT_R32G32_FLOAT, 0, static_cast<UINT>(offsetof(PbrVertex, sway)),
         D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0},
    };
    static const D3D12_INPUT_LAYOUT_DESC layout = {
        elements, static_cast<UINT>(sizeof(elements) / sizeof(elements[0]))};
    return layout;
}

void Pipeline::CreateRootSignatures(ID3D12Device* device) {
    // ---------------- RS_Scene ----------------
    {
        D3D12_DESCRIPTOR_RANGE matRange{};
        matRange.RangeType = D3D12_DESCRIPTOR_RANGE_TYPE_SRV;
        matRange.NumDescriptors = 4;  // t0..t3
        matRange.BaseShaderRegister = 0;
        matRange.RegisterSpace = 0;
        matRange.OffsetInDescriptorsFromTableStart = 0;

        D3D12_DESCRIPTOR_RANGE globalRange{};
        globalRange.RangeType = D3D12_DESCRIPTOR_RANGE_TYPE_SRV;
        globalRange.NumDescriptors = 4;  // t4..t7
        globalRange.BaseShaderRegister = 4;
        globalRange.RegisterSpace = 0;
        globalRange.OffsetInDescriptorsFromTableStart = 0;

        D3D12_ROOT_PARAMETER params[4]{};
        params[0].ParameterType = D3D12_ROOT_PARAMETER_TYPE_CBV;  // b0 帧常量
        params[0].Descriptor.ShaderRegister = 0;
        params[0].Descriptor.RegisterSpace = 0;
        params[0].ShaderVisibility = D3D12_SHADER_VISIBILITY_ALL;

        params[1].ParameterType = D3D12_ROOT_PARAMETER_TYPE_32BIT_CONSTANTS;  // b1 物体常量
        params[1].Constants.ShaderRegister = 1;
        params[1].Constants.RegisterSpace = 0;
        params[1].Constants.Num32BitValues = kObjectConstantCount;
        params[1].ShaderVisibility = D3D12_SHADER_VISIBILITY_ALL;

        params[2].ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;
        params[2].DescriptorTable.NumDescriptorRanges = 1;
        params[2].DescriptorTable.pDescriptorRanges = &matRange;
        params[2].ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;

        params[3].ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;
        params[3].DescriptorTable.NumDescriptorRanges = 1;
        params[3].DescriptorTable.pDescriptorRanges = &globalRange;
        params[3].ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;

        D3D12_STATIC_SAMPLER_DESC samplers[3]{};
        samplers[0] = LinearClampSampler(0, D3D12_SHADER_VISIBILITY_PIXEL);
        samplers[0].Filter = D3D12_FILTER_ANISOTROPIC;
        samplers[0].MaxAnisotropy = 8;
        samplers[0].AddressU = D3D12_TEXTURE_ADDRESS_MODE_WRAP;
        samplers[0].AddressV = D3D12_TEXTURE_ADDRESS_MODE_WRAP;
        samplers[0].AddressW = D3D12_TEXTURE_ADDRESS_MODE_WRAP;
        samplers[1] = LinearClampSampler(1, D3D12_SHADER_VISIBILITY_PIXEL);
        samplers[2] = LinearClampSampler(2, D3D12_SHADER_VISIBILITY_PIXEL);
        samplers[2].Filter = D3D12_FILTER_COMPARISON_MIN_MAG_LINEAR_MIP_POINT;
        samplers[2].ComparisonFunc = D3D12_COMPARISON_FUNC_LESS_EQUAL;

        D3D12_ROOT_SIGNATURE_DESC desc{};
        desc.NumParameters = 4;
        desc.pParameters = params;
        desc.NumStaticSamplers = 3;
        desc.pStaticSamplers = samplers;
        desc.Flags = static_cast<D3D12_ROOT_SIGNATURE_FLAGS>(
            D3D12_ROOT_SIGNATURE_FLAG_ALLOW_INPUT_ASSEMBLER_INPUT_LAYOUT |
            D3D12_ROOT_SIGNATURE_FLAG_DENY_HULL_SHADER_ROOT_ACCESS |
            D3D12_ROOT_SIGNATURE_FLAG_DENY_DOMAIN_SHADER_ROOT_ACCESS |
            D3D12_ROOT_SIGNATURE_FLAG_DENY_GEOMETRY_SHADER_ROOT_ACCESS);

        ComPtr<ID3DBlob> signature;
        ComPtr<ID3DBlob> error;
        ThrowIfFailed(D3D12SerializeRootSignature(&desc, D3D_ROOT_SIGNATURE_VERSION_1,
                                                  signature.GetAddressOf(), error.GetAddressOf()),
                      "D3D12SerializeRootSignature(RS_Scene)");
        ThrowIfFailed(device->CreateRootSignature(0, signature->GetBufferPointer(),
                                                  signature->GetBufferSize(),
                                                  IID_PPV_ARGS(&sceneRootSignature_)),
                      "CreateRootSignature(RS_Scene)");
        log::Info("RS_Scene 创建成功：CBV b0(304B) + 根常量 b1(%u) + 材质表 t0..t3 + 全局表 t4..t7",
                  kObjectConstantCount);
    }

    // ---------------- RS_Post ----------------
    {
        D3D12_DESCRIPTOR_RANGE srcRange{};
        srcRange.RangeType = D3D12_DESCRIPTOR_RANGE_TYPE_SRV;
        srcRange.NumDescriptors = 4;
        srcRange.BaseShaderRegister = 0;
        srcRange.RegisterSpace = 0;
        srcRange.OffsetInDescriptorsFromTableStart = 0;

        D3D12_ROOT_PARAMETER params[2]{};
        params[0].ParameterType = D3D12_ROOT_PARAMETER_TYPE_32BIT_CONSTANTS;
        params[0].Constants.ShaderRegister = 0;
        params[0].Constants.RegisterSpace = 0;
        params[0].Constants.Num32BitValues = kPostConstantCount;
        params[0].ShaderVisibility = D3D12_SHADER_VISIBILITY_ALL;

        params[1].ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;
        params[1].DescriptorTable.NumDescriptorRanges = 1;
        params[1].DescriptorTable.pDescriptorRanges = &srcRange;
        params[1].ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;

        D3D12_STATIC_SAMPLER_DESC samplers[1]{};
        samplers[0] = LinearClampSampler(0, D3D12_SHADER_VISIBILITY_PIXEL);

        D3D12_ROOT_SIGNATURE_DESC desc{};
        desc.NumParameters = 2;
        desc.pParameters = params;
        desc.NumStaticSamplers = 1;
        desc.pStaticSamplers = samplers;
        // v0.3.4：后处理虽然不用顶点缓冲，但全屏三角形是 IA 的 DrawInstanced 发出去的。
        // 缺 ALLOW_INPUT_ASSEMBLER_INPUT_LAYOUT 时 IA 会被关掉，部分驱动上
        // DrawInstanced 一个像素都不产生 → 后处理链什么都不写 → 后台缓冲保持"未画过"
        // 的状态，用户看到的就是纯黑窗口。这个 flag 对空输入布局没有任何副作用。
        desc.Flags = static_cast<D3D12_ROOT_SIGNATURE_FLAGS>(
            D3D12_ROOT_SIGNATURE_FLAG_ALLOW_INPUT_ASSEMBLER_INPUT_LAYOUT |
            D3D12_ROOT_SIGNATURE_FLAG_DENY_HULL_SHADER_ROOT_ACCESS |
            D3D12_ROOT_SIGNATURE_FLAG_DENY_DOMAIN_SHADER_ROOT_ACCESS |
            D3D12_ROOT_SIGNATURE_FLAG_DENY_GEOMETRY_SHADER_ROOT_ACCESS |
            D3D12_ROOT_SIGNATURE_FLAG_DENY_VERTEX_SHADER_ROOT_ACCESS);

        ComPtr<ID3DBlob> signature;
        ComPtr<ID3DBlob> error;
        ThrowIfFailed(D3D12SerializeRootSignature(&desc, D3D_ROOT_SIGNATURE_VERSION_1,
                                                  signature.GetAddressOf(), error.GetAddressOf()),
                      "D3D12SerializeRootSignature(RS_Post)");
        ThrowIfFailed(device->CreateRootSignature(0, signature->GetBufferPointer(),
                                                  signature->GetBufferSize(),
                                                  IID_PPV_ARGS(&postRootSignature_)),
                      "CreateRootSignature(RS_Post)");
        log::Info("RS_Post 创建成功：根常量 b0(%u) + 输入表 t0..t3", kPostConstantCount);
    }

    // ---------------- RS_Ibl（compute） ----------------
    {
        D3D12_DESCRIPTOR_RANGE uavRange{};
        uavRange.RangeType = D3D12_DESCRIPTOR_RANGE_TYPE_UAV;
        uavRange.NumDescriptors = 1;
        uavRange.BaseShaderRegister = 0;
        uavRange.RegisterSpace = 0;
        uavRange.OffsetInDescriptorsFromTableStart = 0;

        D3D12_DESCRIPTOR_RANGE srvRange{};
        srvRange.RangeType = D3D12_DESCRIPTOR_RANGE_TYPE_SRV;
        srvRange.NumDescriptors = 1;
        srvRange.BaseShaderRegister = 0;
        srvRange.RegisterSpace = 0;
        srvRange.OffsetInDescriptorsFromTableStart = 0;

        D3D12_ROOT_PARAMETER params[3]{};
        params[0].ParameterType = D3D12_ROOT_PARAMETER_TYPE_32BIT_CONSTANTS;
        params[0].Constants.ShaderRegister = 0;
        params[0].Constants.RegisterSpace = 0;
        params[0].Constants.Num32BitValues = kIblConstantCount;
        params[0].ShaderVisibility = D3D12_SHADER_VISIBILITY_ALL;

        params[1].ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;
        params[1].DescriptorTable.NumDescriptorRanges = 1;
        params[1].DescriptorTable.pDescriptorRanges = &uavRange;
        params[1].ShaderVisibility = D3D12_SHADER_VISIBILITY_ALL;

        params[2].ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;
        params[2].DescriptorTable.NumDescriptorRanges = 1;
        params[2].DescriptorTable.pDescriptorRanges = &srvRange;
        params[2].ShaderVisibility = D3D12_SHADER_VISIBILITY_ALL;

        D3D12_STATIC_SAMPLER_DESC samplers[1]{};
        samplers[0] = LinearClampSampler(0, D3D12_SHADER_VISIBILITY_ALL);

        D3D12_ROOT_SIGNATURE_DESC desc{};
        desc.NumParameters = 3;
        desc.pParameters = params;
        desc.NumStaticSamplers = 1;
        desc.pStaticSamplers = samplers;
        desc.Flags = D3D12_ROOT_SIGNATURE_FLAG_NONE;

        ComPtr<ID3DBlob> signature;
        ComPtr<ID3DBlob> error;
        ThrowIfFailed(D3D12SerializeRootSignature(&desc, D3D_ROOT_SIGNATURE_VERSION_1,
                                                  signature.GetAddressOf(), error.GetAddressOf()),
                      "D3D12SerializeRootSignature(RS_Ibl)");
        ThrowIfFailed(device->CreateRootSignature(0, signature->GetBufferPointer(),
                                                  signature->GetBufferSize(),
                                                  IID_PPV_ARGS(&iblRootSignature_)),
                      "CreateRootSignature(RS_Ibl)");
        log::Info("RS_Ibl 创建成功：根常量 b0(%u) + UAV 表 u0 + SRV 表 t0", kIblConstantCount);
    }
}

void Pipeline::CreateGraphicsPipelines(ID3D12Device* device, const std::wstring& shaderDir) {
    const std::wstring pbrPath = shaderDir + L"\\Pbr.hlsl";
    const std::wstring shadowPath = shaderDir + L"\\Shadow.hlsl";
    const std::wstring postPath = shaderDir + L"\\Post.hlsl";

    ComPtr<ID3DBlob> pbrVs = CompileShader(pbrPath, "VSMain", "vs_5_1");
    ComPtr<ID3DBlob> pbrPs = CompileShader(pbrPath, "PSOpaque", "ps_5_1");
    const D3D_SHADER_MACRO twoSidedDefines[] = {{"TWO_SIDED", "1"}, {nullptr, nullptr}};
    ComPtr<ID3DBlob> pbrPsTwoSided =
        CompileShader(pbrPath, "PSOpaque", "ps_5_1", twoSidedDefines);
    ComPtr<ID3DBlob> transparentPs = CompileShader(pbrPath, "PSTransparent", "ps_5_1");
    ComPtr<ID3DBlob> waterPs = CompileShader(pbrPath, "PSWater", "ps_5_1");
    ComPtr<ID3DBlob> bubblePs = CompileShader(pbrPath, "PSBubble", "ps_5_1");
    ComPtr<ID3DBlob> skyVs = CompileShader(pbrPath, "VSSky", "vs_5_1");
    ComPtr<ID3DBlob> skyPs = CompileShader(pbrPath, "PSSky", "ps_5_1");
    ComPtr<ID3DBlob> shadowVs = CompileShader(shadowPath, "VSMain", "vs_5_1");

    ComPtr<ID3DBlob> postVs = CompileShader(postPath, "VSFullscreen", "vs_5_1");
    ComPtr<ID3DBlob> bloomDownPs = CompileShader(postPath, "PSBloomDown", "ps_5_1");
    ComPtr<ID3DBlob> bloomUpPs = CompileShader(postPath, "PSBloomUp", "ps_5_1");
    ComPtr<ID3DBlob> tonemapPs = CompileShader(postPath, "PSTonemap", "ps_5_1");
    ComPtr<ID3DBlob> fxaaPs = CompileShader(postPath, "PSFxaa", "ps_5_1");

    // ---- 不透明 / 双面 ----
    for (int variant = 0; variant < 2; ++variant) {
        D3D12_GRAPHICS_PIPELINE_STATE_DESC desc = BaseGraphicsDesc(sceneRootSignature_.Get());
        desc.VS = {pbrVs->GetBufferPointer(), pbrVs->GetBufferSize()};
        ID3DBlob* ps = variant == 0 ? pbrPs.Get() : pbrPsTwoSided.Get();
        desc.PS = {ps->GetBufferPointer(), ps->GetBufferSize()};
        desc.RasterizerState.CullMode =
            variant == 0 ? D3D12_CULL_MODE_BACK : D3D12_CULL_MODE_NONE;
        desc.InputLayout = PbrInputLayout();
        const EPso kind = variant == 0 ? EPso::Opaque : EPso::OpaqueTwoSided;
        ThrowIfFailed(device->CreateGraphicsPipelineState(&desc,
                                                          IID_PPV_ARGS(&pso_[static_cast<int>(kind)])),
                      "CreateGraphicsPipelineState(Opaque)");
    }

    // ---- 透明（预乘 alpha，深度只读） ----
    {
        D3D12_GRAPHICS_PIPELINE_STATE_DESC desc = BaseGraphicsDesc(sceneRootSignature_.Get());
        desc.VS = {pbrVs->GetBufferPointer(), pbrVs->GetBufferSize()};
        desc.PS = {transparentPs->GetBufferPointer(), transparentPs->GetBufferSize()};
        desc.RasterizerState.CullMode = D3D12_CULL_MODE_NONE;
        desc.DepthStencilState.DepthWriteMask = D3D12_DEPTH_WRITE_MASK_ZERO;
        desc.BlendState.RenderTarget[0].BlendEnable = TRUE;
        desc.BlendState.RenderTarget[0].SrcBlend = D3D12_BLEND_ONE;
        desc.BlendState.RenderTarget[0].DestBlend = D3D12_BLEND_INV_SRC_ALPHA;
        desc.BlendState.RenderTarget[0].SrcBlendAlpha = D3D12_BLEND_ONE;
        desc.BlendState.RenderTarget[0].DestBlendAlpha = D3D12_BLEND_INV_SRC_ALPHA;
        desc.InputLayout = PbrInputLayout();
        ThrowIfFailed(device->CreateGraphicsPipelineState(
                          &desc, IID_PPV_ARGS(&pso_[static_cast<int>(EPso::Transparent)])),
                      "CreateGraphicsPipelineState(Transparent)");
    }

    // ---- 阴影（只写深度、双面、深度偏置） ----
    {
        D3D12_GRAPHICS_PIPELINE_STATE_DESC desc = BaseGraphicsDesc(sceneRootSignature_.Get());
        desc.VS = {shadowVs->GetBufferPointer(), shadowVs->GetBufferSize()};
        desc.PS = {nullptr, 0};
        desc.NumRenderTargets = 0;
        desc.RTVFormats[0] = DXGI_FORMAT_UNKNOWN;
        desc.RasterizerState.CullMode = D3D12_CULL_MODE_NONE;
        desc.RasterizerState.DepthBias = 100;
        desc.RasterizerState.SlopeScaledDepthBias = 1.5f;
        desc.InputLayout = PbrInputLayout();
        ThrowIfFailed(device->CreateGraphicsPipelineState(
                          &desc, IID_PPV_ARGS(&pso_[static_cast<int>(EPso::Shadow)])),
                      "CreateGraphicsPipelineState(Shadow)");
    }

    // ---- 天空（全屏三角形，无深度读写） ----
    {
        D3D12_GRAPHICS_PIPELINE_STATE_DESC desc = BaseGraphicsDesc(sceneRootSignature_.Get());
        desc.VS = {skyVs->GetBufferPointer(), skyVs->GetBufferSize()};
        desc.PS = {skyPs->GetBufferPointer(), skyPs->GetBufferSize()};
        desc.DepthStencilState.DepthEnable = FALSE;
        desc.DepthStencilState.DepthWriteMask = D3D12_DEPTH_WRITE_MASK_ZERO;
        desc.RasterizerState.CullMode = D3D12_CULL_MODE_NONE;
        desc.InputLayout = {nullptr, 0};
        ThrowIfFailed(device->CreateGraphicsPipelineState(
                          &desc, IID_PPV_ARGS(&pso_[static_cast<int>(EPso::Sky)])),
                      "CreateGraphicsPipelineState(Sky)");
    }

    // ---- 后处理公共：无深度、无剔除、无输入布局 ----
    auto makePostDesc = [&](const ComPtr<ID3DBlob>& psBlob, DXGI_FORMAT rtvFormat) {
        D3D12_GRAPHICS_PIPELINE_STATE_DESC desc = BaseGraphicsDesc(postRootSignature_.Get());
        desc.VS = {postVs->GetBufferPointer(), postVs->GetBufferSize()};
        desc.PS = {psBlob->GetBufferPointer(), psBlob->GetBufferSize()};
        desc.DepthStencilState.DepthEnable = FALSE;
        desc.DepthStencilState.DepthWriteMask = D3D12_DEPTH_WRITE_MASK_ZERO;
        desc.RasterizerState.CullMode = D3D12_CULL_MODE_NONE;
        desc.InputLayout = {nullptr, 0};
        desc.DSVFormat = DXGI_FORMAT_UNKNOWN;
        desc.RTVFormats[0] = rtvFormat;
        return desc;
    };

    {
        D3D12_GRAPHICS_PIPELINE_STATE_DESC desc =
            makePostDesc(bloomDownPs, DXGI_FORMAT_R16G16B16A16_FLOAT);
        ThrowIfFailed(device->CreateGraphicsPipelineState(
                          &desc, IID_PPV_ARGS(&pso_[static_cast<int>(EPso::BloomDown)])),
                      "CreateGraphicsPipelineState(BloomDown)");
    }
    {
        D3D12_GRAPHICS_PIPELINE_STATE_DESC desc =
            makePostDesc(bloomUpPs, DXGI_FORMAT_R16G16B16A16_FLOAT);
        desc.BlendState.RenderTarget[0].BlendEnable = TRUE;
        desc.BlendState.RenderTarget[0].SrcBlend = D3D12_BLEND_ONE;
        desc.BlendState.RenderTarget[0].DestBlend = D3D12_BLEND_ONE;
        desc.BlendState.RenderTarget[0].BlendOp = D3D12_BLEND_OP_ADD;
        ThrowIfFailed(device->CreateGraphicsPipelineState(
                          &desc, IID_PPV_ARGS(&pso_[static_cast<int>(EPso::BloomUp)])),
                      "CreateGraphicsPipelineState(BloomUp)");
    }
    {
        D3D12_GRAPHICS_PIPELINE_STATE_DESC desc =
            makePostDesc(tonemapPs, DXGI_FORMAT_R8G8B8A8_UNORM);
        ThrowIfFailed(device->CreateGraphicsPipelineState(
                          &desc, IID_PPV_ARGS(&pso_[static_cast<int>(EPso::Tonemap)])),
                      "CreateGraphicsPipelineState(Tonemap)");
    }
    {
        D3D12_GRAPHICS_PIPELINE_STATE_DESC desc =
            makePostDesc(fxaaPs, DXGI_FORMAT_R8G8B8A8_UNORM);
        ThrowIfFailed(device->CreateGraphicsPipelineState(
                          &desc, IID_PPV_ARGS(&pso_[static_cast<int>(EPso::Fxaa)])),
                      "CreateGraphicsPipelineState(Fxaa)");
    }

    // ---- v0.4.0 海水（不透明，写深度；不参与阴影 pass） ----
    {
        D3D12_GRAPHICS_PIPELINE_STATE_DESC desc = BaseGraphicsDesc(sceneRootSignature_.Get());
        desc.VS = {pbrVs->GetBufferPointer(), pbrVs->GetBufferSize()};
        desc.PS = {waterPs->GetBufferPointer(), waterPs->GetBufferSize()};
        desc.RasterizerState.CullMode = D3D12_CULL_MODE_BACK;
        desc.InputLayout = PbrInputLayout();
        ThrowIfFailed(device->CreateGraphicsPipelineState(
                          &desc, IID_PPV_ARGS(&pso_[static_cast<int>(EPso::Water)])),
                      "CreateGraphicsPipelineState(Water)");
    }

    // ---- v0.4.0 漂浮泡泡（预乘 alpha，深度只读，双面） ----
    {
        D3D12_GRAPHICS_PIPELINE_STATE_DESC desc = BaseGraphicsDesc(sceneRootSignature_.Get());
        desc.VS = {pbrVs->GetBufferPointer(), pbrVs->GetBufferSize()};
        desc.PS = {bubblePs->GetBufferPointer(), bubblePs->GetBufferSize()};
        desc.RasterizerState.CullMode = D3D12_CULL_MODE_NONE;
        desc.DepthStencilState.DepthWriteMask = D3D12_DEPTH_WRITE_MASK_ZERO;
        desc.BlendState.RenderTarget[0].BlendEnable = TRUE;
        desc.BlendState.RenderTarget[0].SrcBlend = D3D12_BLEND_ONE;
        desc.BlendState.RenderTarget[0].DestBlend = D3D12_BLEND_INV_SRC_ALPHA;
        desc.BlendState.RenderTarget[0].SrcBlendAlpha = D3D12_BLEND_ONE;
        desc.BlendState.RenderTarget[0].DestBlendAlpha = D3D12_BLEND_INV_SRC_ALPHA;
        desc.InputLayout = PbrInputLayout();
        ThrowIfFailed(device->CreateGraphicsPipelineState(
                          &desc, IID_PPV_ARGS(&pso_[static_cast<int>(EPso::Bubble)])),
                      "CreateGraphicsPipelineState(Bubble)");
    }

    log::Info("图形 PSO 全部创建成功：%d 个（不透明/双面/透明/阴影/天空/Bloom 下上/色调映射/FXAA/"
              "海水/泡泡）",
              static_cast<int>(EPso::Count));
}

void Pipeline::CreateComputePipelines(ID3D12Device* device, const std::wstring& shaderDir) {
    const std::wstring iblPath = shaderDir + L"\\Ibl.hlsl";
    struct Entry {
        const char* name;
        ECompute kernel;
    };
    const Entry entries[] = {
        {"CSEquirectToCube", ECompute::EquirectToCube},
        {"CSProceduralSky", ECompute::ProceduralSky},
        {"CSPrefilter", ECompute::Prefilter},
        {"CSIrrradiance", ECompute::Irradiance},
        {"CSDownsample", ECompute::Downsample},
    };
    for (const Entry& entry : entries) {
        ComPtr<ID3DBlob> cs = CompileShader(iblPath, entry.name, "cs_5_1");
        D3D12_COMPUTE_PIPELINE_STATE_DESC desc{};
        desc.pRootSignature = iblRootSignature_.Get();
        desc.CS = {cs->GetBufferPointer(), cs->GetBufferSize()};
        desc.NodeMask = 0;
        desc.Flags = D3D12_PIPELINE_STATE_FLAG_NONE;
        ThrowIfFailed(device->CreateComputePipelineState(
                          &desc, IID_PPV_ARGS(&computePso_[static_cast<int>(entry.kernel)])),
                      "CreateComputePipelineState");
    }
    log::Info("计算 PSO 全部创建成功：%d 个（等距柱状→cube / 程序化天空 / 预过滤 / irradiance / mip）",
              static_cast<int>(ECompute::Count));
}

void Pipeline::Init(ID3D12Device* device, const std::wstring& shaderDir) {
    CreateRootSignatures(device);
    CreateGraphicsPipelines(device, shaderDir);
    CreateComputePipelines(device, shaderDir);
}

void Pipeline::BindScene(ID3D12GraphicsCommandList* list) const {
    list->SetGraphicsRootSignature(sceneRootSignature_.Get());
    list->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
}

void Pipeline::BindPost(ID3D12GraphicsCommandList* list) const {
    list->SetGraphicsRootSignature(postRootSignature_.Get());
    list->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
}

void Pipeline::BindIbl(ID3D12GraphicsCommandList* list) const {
    list->SetComputeRootSignature(iblRootSignature_.Get());
}

void Pipeline::Shutdown() {
    for (int i = 0; i < static_cast<int>(EPso::Count); ++i) pso_[i].Reset();
    for (int i = 0; i < static_cast<int>(ECompute::Count); ++i) computePso_[i].Reset();
    iblRootSignature_.Reset();
    postRootSignature_.Reset();
    sceneRootSignature_.Reset();
}

} // namespace gfx
} // namespace lantern

#endif // _WIN32
