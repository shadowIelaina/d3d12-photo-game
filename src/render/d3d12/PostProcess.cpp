// =============================================================================
// PostProcess.cpp
// =============================================================================
#if defined(_WIN32)

#include "PostProcess.h"

#include <cmath>

namespace lantern {
namespace gfx {

void PostProcess::Init(GfxDevice& gfx, Pipeline& pipeline) {
    (void)pipeline;  // PSO 由 Pipeline::Init 统一创建
    CreateInputBlocks(gfx);
    log::Info("后处理初始化：Bloom %u 级 + ACES + FXAA，输入块 SRV %u（HDR/LDR/Bloom×%u）",
              kBloomMipCount, kSrvPostBlockBase, kBloomMipCount);
}

void PostProcess::CreateInputBlocks(GfxDevice& gfx) {
    const DXGI_FORMAT hdrFormat = DXGI_FORMAT_R16G16B16A16_FLOAT;
    const DXGI_FORMAT ldrFormat = gfx.BackBufferFormat();

    // HDR 源：{hdr, bloom0, bloom1, bloom2}
    blockHdr_ = kSrvPostBlockBase;
    gfx.WriteSrvTexture2D(gfx.HdrTarget(), hdrFormat, 1, blockHdr_ + 0);
    for (UINT i = 0; i < 3; ++i) {
        gfx.WriteSrvTexture2D(gfx.BloomTarget(i), hdrFormat, 1, blockHdr_ + 1 + i);
    }

    // LDR 源：{ldr, bloom0, bloom1, bloom2}
    blockLdr_ = kSrvPostBlockBase + 4;
    gfx.WriteSrvTexture2D(gfx.LdrTarget(), ldrFormat, 1, blockLdr_ + 0);
    for (UINT i = 0; i < 3; ++i) {
        gfx.WriteSrvTexture2D(gfx.BloomTarget(i), hdrFormat, 1, blockLdr_ + 1 + i);
    }

    // 每个 Bloom 级作为源：{bloom[i], hdr, bloom0, bloom1}
    for (UINT i = 0; i < kBloomMipCount; ++i) {
        blockBloom_[i] = kSrvPostBlockBase + 8 + i * 4;
        gfx.WriteSrvTexture2D(gfx.BloomTarget(i), hdrFormat, 1, blockBloom_[i] + 0);
        gfx.WriteSrvTexture2D(gfx.HdrTarget(), hdrFormat, 1, blockBloom_[i] + 1);
        gfx.WriteSrvTexture2D(gfx.BloomTarget(0), hdrFormat, 1, blockBloom_[i] + 2);
        gfx.WriteSrvTexture2D(gfx.BloomTarget(1), hdrFormat, 1, blockBloom_[i] + 3);
    }
}

void PostProcess::SetViewport(ID3D12GraphicsCommandList* list, UINT width, UINT height) const {
    D3D12_VIEWPORT viewport{0.0f, 0.0f, static_cast<float>(width), static_cast<float>(height), 0.0f,
                            1.0f};
    D3D12_RECT scissor{0, 0, static_cast<LONG>(width), static_cast<LONG>(height)};
    list->RSSetViewports(1, &viewport);
    list->RSSetScissorRects(1, &scissor);
}

void PostProcess::DrawFullscreen(ID3D12GraphicsCommandList* list) const {
    list->DrawInstanced(3, 1, 0, 0);
}

void PostProcess::Draw(GfxDevice& gfx, Pipeline& pipeline, const Settings& settings) {
    ID3D12GraphicsCommandList* list = gfx.CommandList();
    pipeline.BindPost(list);

    const float exposure = std::pow(2.0f, settings.exposureEV);
    const float fxaaEdge = settings.fxaaEnabled ? settings.fxaaEdge : 1.0e6f;

    // ---- 1. HDR 从 RENDER_TARGET 转到可采样 ----
    D3D12_RESOURCE_BARRIER barrier = TransitionBarrier(
        gfx.HdrTarget(), D3D12_RESOURCE_STATE_RENDER_TARGET,
        D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);
    list->ResourceBarrier(1, &barrier);

    UINT srcWidth = gfx.Width();
    UINT srcHeight = gfx.Height();
    UINT srcBlock = blockHdr_;

    // ---- 2. Bloom 下采样（首级带阈值） ----
    if (settings.bloomEnabled) {
        list->SetPipelineState(pipeline.Pso(EPso::BloomDown));
        for (UINT mip = 0; mip < kBloomMipCount; ++mip) {
            D3D12_CPU_DESCRIPTOR_HANDLE rtv = gfx.BloomRtv(mip);
            list->OMSetRenderTargets(1, &rtv, FALSE, nullptr);
            SetViewport(list, gfx.BloomWidth(mip), gfx.BloomHeight(mip));

            PostConstants constants{};
            constants.texel[0] = 1.0f / static_cast<float>(srcWidth);
            constants.texel[1] = 1.0f / static_cast<float>(srcHeight);
            constants.threshold = (mip == 0) ? settings.bloomThreshold : 0.0f;
            constants.knee = settings.knee;
            constants.exposure = exposure;
            constants.bloomStrength = settings.bloomStrength;
            constants.bloomMipCount = static_cast<float>(kBloomMipCount);
            constants.fxaaSubpix = settings.fxaaSubpix;
            constants.fxaaEdge = fxaaEdge;
            list->SetGraphicsRoot32BitConstants(0, kPostConstantCount, &constants, 0);
            list->SetGraphicsRootDescriptorTable(1, gfx.SrvGpu(srcBlock));
            DrawFullscreen(list);

            // 刚写好的这一级成为下一级的源
            D3D12_RESOURCE_BARRIER toSrv = TransitionBarrier(
                gfx.BloomTarget(mip), D3D12_RESOURCE_STATE_RENDER_TARGET,
                D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);
            list->ResourceBarrier(1, &toSrv);
            srcWidth = gfx.BloomWidth(mip);
            srcHeight = gfx.BloomHeight(mip);
            srcBlock = blockBloom_[mip];
        }

        // ---- 3. Bloom 上采样（9-tap 帐篷滤波 + 加法混合） ----
        list->SetPipelineState(pipeline.Pso(EPso::BloomUp));
        for (int mip = static_cast<int>(kBloomMipCount) - 2; mip >= 0; --mip) {
            D3D12_RESOURCE_BARRIER toRt = TransitionBarrier(
                gfx.BloomTarget(static_cast<UINT>(mip)),
                D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE, D3D12_RESOURCE_STATE_RENDER_TARGET);
            list->ResourceBarrier(1, &toRt);

            D3D12_CPU_DESCRIPTOR_HANDLE rtv = gfx.BloomRtv(static_cast<UINT>(mip));
            list->OMSetRenderTargets(1, &rtv, FALSE, nullptr);
            SetViewport(list, gfx.BloomWidth(static_cast<UINT>(mip)),
                        gfx.BloomHeight(static_cast<UINT>(mip)));

            PostConstants constants{};
            constants.texel[0] = 1.0f / static_cast<float>(
                                            gfx.BloomWidth(static_cast<UINT>(mip) + 1));
            constants.texel[1] = 1.0f / static_cast<float>(
                                            gfx.BloomHeight(static_cast<UINT>(mip) + 1));
            constants.threshold = 0.0f;
            constants.knee = settings.knee;
            constants.exposure = exposure;
            constants.bloomStrength = settings.bloomStrength;
            constants.bloomMipCount = static_cast<float>(kBloomMipCount);
            constants.fxaaSubpix = settings.fxaaSubpix;
            constants.fxaaEdge = fxaaEdge;
            list->SetGraphicsRoot32BitConstants(0, kPostConstantCount, &constants, 0);
            list->SetGraphicsRootDescriptorTable(
                1, gfx.SrvGpu(blockBloom_[static_cast<UINT>(mip) + 1]));
            DrawFullscreen(list);

            if (mip > 0) {
                D3D12_RESOURCE_BARRIER toSrv = TransitionBarrier(
                    gfx.BloomTarget(static_cast<UINT>(mip)),
                    D3D12_RESOURCE_STATE_RENDER_TARGET,
                    D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);
                list->ResourceBarrier(1, &toSrv);
            }
        }
    }

    // Bloom[0] 现在要么是上采样结果（RENDER_TARGET），要么是没动过的初始状态
    {
        D3D12_RESOURCE_BARRIER toSrv =
            TransitionBarrier(gfx.BloomTarget(0), D3D12_RESOURCE_STATE_RENDER_TARGET,
                              D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);
        list->ResourceBarrier(1, &toSrv);
    }

    // ---- 4. 色调映射（HDR + Bloom → LDR） ----
    {
        D3D12_CPU_DESCRIPTOR_HANDLE rtv = gfx.LdrRtv();
        list->OMSetRenderTargets(1, &rtv, FALSE, nullptr);
        SetViewport(list, gfx.Width(), gfx.Height());

        PostConstants constants{};
        constants.texel[0] = 1.0f / static_cast<float>(gfx.Width());
        constants.texel[1] = 1.0f / static_cast<float>(gfx.Height());
        constants.threshold = 0.0f;
        constants.knee = settings.knee;
        constants.exposure = exposure;
        constants.bloomStrength = settings.bloomEnabled ? settings.bloomStrength : 0.0f;
        constants.bloomMipCount = static_cast<float>(kBloomMipCount);
        constants.fxaaSubpix = settings.fxaaSubpix;
        constants.fxaaEdge = fxaaEdge;
        list->SetPipelineState(pipeline.Pso(EPso::Tonemap));
        list->SetGraphicsRoot32BitConstants(0, kPostConstantCount, &constants, 0);
        list->SetGraphicsRootDescriptorTable(1, gfx.SrvGpu(blockHdr_));
        DrawFullscreen(list);

        D3D12_RESOURCE_BARRIER toSrv = TransitionBarrier(
            gfx.LdrTarget(), D3D12_RESOURCE_STATE_RENDER_TARGET,
            D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);
        list->ResourceBarrier(1, &toSrv);
    }

    // ---- 5. FXAA → 后台缓冲（ImGui 之后画，所以 UI 不会被锐化） ----
    {
        D3D12_CPU_DESCRIPTOR_HANDLE rtv = gfx.CurrentRtv();
        list->OMSetRenderTargets(1, &rtv, FALSE, nullptr);
        SetViewport(list, gfx.Width(), gfx.Height());

        PostConstants constants{};
        constants.texel[0] = 1.0f / static_cast<float>(gfx.Width());
        constants.texel[1] = 1.0f / static_cast<float>(gfx.Height());
        constants.threshold = 0.0f;
        constants.knee = settings.knee;
        constants.exposure = exposure;
        constants.bloomStrength = 0.0f;
        constants.bloomMipCount = static_cast<float>(kBloomMipCount);
        constants.fxaaSubpix = settings.fxaaSubpix;
        constants.fxaaEdge = fxaaEdge;
        list->SetPipelineState(pipeline.Pso(EPso::Fxaa));
        list->SetGraphicsRoot32BitConstants(0, kPostConstantCount, &constants, 0);
        list->SetGraphicsRootDescriptorTable(1, gfx.SrvGpu(blockLdr_));
        DrawFullscreen(list);
    }

    // ---- 6. 把本帧读过的目标复位成"下一帧的写入态" ----
    // D3D12 的子资源状态是跨帧延续的：HDR / Bloom / LDR 在本帧末尾都是
    // PIXEL_SHADER_RESOURCE，如果直接留给下一帧当 RTV 用就是非法状态
    // （第一帧正常、第二帧调试层报 ERROR，实机上可能花屏或设备移除）。
    {
        D3D12_RESOURCE_BARRIER reset[1 + kBloomMipCount + 1];
        UINT count = 0;
        reset[count++] = TransitionBarrier(gfx.HdrTarget(),
                                           D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE,
                                           D3D12_RESOURCE_STATE_RENDER_TARGET);
        if (settings.bloomEnabled) {
            for (UINT mip = 0; mip < kBloomMipCount; ++mip) {
                reset[count++] = TransitionBarrier(gfx.BloomTarget(mip),
                                                   D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE,
                                                   D3D12_RESOURCE_STATE_RENDER_TARGET);
            }
        }
        reset[count++] = TransitionBarrier(gfx.LdrTarget(),
                                           D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE,
                                           D3D12_RESOURCE_STATE_RENDER_TARGET);
        list->ResourceBarrier(count, reset);
    }
}

void PostProcess::Shutdown() {
    blockHdr_ = 0;
    blockLdr_ = 0;
    for (UINT i = 0; i < kBloomMipCount; ++i) blockBloom_[i] = 0;
}

} // namespace gfx
} // namespace lantern

#endif // _WIN32
