#pragma once
// =============================================================================
// LanternRenderMath.h —— 只在渲染层用的小数学工具
// 遵循 core/LanternMath.h 的约定：行主序 + 行向量（v' = v * M）、左手系、NDC z∈[0,1]。
// 这些东西（正交投影、阴影偏置矩阵）不影响玩法，所以放在渲染层，
// 避免 core 层被渲染需求污染（render-spec/02 第 8 节的要求）。
// =============================================================================
#if defined(_WIN32)

#include "../../core/LanternMath.h"

namespace lantern {
namespace gfx {

// 左手系正交投影，NDC 与 D3D 一致（z ∈ [0,1]）
inline Mat4 OrthoLH(float left, float right, float bottom, float top, float nearZ, float farZ) {
    Mat4 m;
    const float width = (right - left) != 0.0f ? (right - left) : 1.0f;
    const float height = (top - bottom) != 0.0f ? (top - bottom) : 1.0f;
    const float range = (farZ - nearZ) != 0.0f ? (farZ - nearZ) : 1.0f;
    m.m[0] = 2.0f / width;
    m.m[5] = 2.0f / height;
    m.m[10] = 1.0f / range;
    m.m[12] = -(right + left) / width;
    m.m[13] = -(top + bottom) / height;
    m.m[14] = -nearZ / range;
    m.m[15] = 1.0f;
    return m;
}

// 把 NDC（x,y ∈ [-1,1]）偏置到纹理空间（[0,1]，V 向下），z 保持 [0,1]
inline Mat4 ShadowBiasMatrix() {
    Mat4 bias;
    bias.m[0] = 0.5f;
    bias.m[5] = -0.5f;
    bias.m[10] = 1.0f;
    bias.m[12] = 0.5f;
    bias.m[13] = 0.5f;
    return bias;
}

} // namespace gfx
} // namespace lantern

#endif // _WIN32
