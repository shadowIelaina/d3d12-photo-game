# 渲染升级规格：PBR + IBL + 阴影 + ACES/Bloom/FXAA

> 适用工程：`lantern-photographer`（Windows / D3D12 / VS2022 / CMake 3.20+）
> 目标：把「灰盒纯色 + 一盏方向光」升级为「metallic-roughness PBR + 法线贴图 + 预过滤 IBL + 单级联阴影 + ACES 色调映射 + Bloom + FXAA」，
> 画面达到可演示、可截图的质感，且**一周内可落地**。
> 本文所有结构体偏移、寄存器编号、堆索引都是**约定值**，实现时按此写，不要各自发挥。

---

## 0. 范围（做什么 / 不做什么）

| 做 | 不做（本周） |
|---|---|
| PBR metallic-roughness（GGX + Smith + Schlick） | 多层材质 / 次表面散射 / 布料 sheen |
| 法线贴图（切线空间，离线生成切线） | 视差 / 置换贴图 |
| IBL：HDRI → cubemap → 预过滤高光链 + 漫反射 irradiance | 实时反射探针、屏幕空间反射（SSR） |
| 单级联方向光阴影（2048²，3×3 PCF） | CSM 多级联、PCSS 软阴影 |
| HDR 渲染 + Bloom（5 级）+ ACES 色调映射 + FXAA | 自动曝光、景深、运动模糊、TAA |
| 固定曝光（可用 ImGui 调） | 后期体积光/泛光遮罩 |

**降级路径**见 `04-risks-and-plan.md`，任何一步卡住都能退回上一档而不阻塞演示。

---

## 1. 现状与差距（先看清要改什么）

| 现状 | 位置 | 升级后 |
|---|---|---|
| 单 PSO、`CBV` 用根常量 b0(36 float)+b1(24 float) | `Pipeline.cpp:98-142`、`D3D12Common.h:105-124` | b0 改 **CBV**（36→76 float 放不下根常量），b1 仍是 24 DWORD 根常量 |
| 顶点仅 position/normal/color/sway，44 B | `MeshBuilder.h:17-22` | 新增 `PbrVertex`（68 B，含 tangent/uv），**不改** `MeshBuilder` |
| 片元=纯色 + 方向光 + 边缘光 + 距离雾 | `Scene.hlsl` | 完整 PBR + IBL + 阴影 + 雾 |
| 后台缓冲直接当场景 RT，`BeginFrame` 清屏 | `GfxDevice.cpp:220-239` | 场景画到 **HDR RT**，后处理链最后写回后台缓冲 |
| SRV 堆 64 个，ImGui 字体占 index 0 | `GfxDevice.h:18`、`ImGuiLayer.cpp:21` | 堆扩到 **512**，index 0-15 留给 ImGui，纹理池从 16 开始 |
| 网格常驻 UPLOAD 堆 | `GpuMesh.h:26-27` | 静态网格走 DEFAULT 堆 + 一次性上传（顶点量从 ~2k 涨到 ~30 万） |
| 角色零骨骼、4 个零件 | `MeshBuilder.cpp:203-250` | 保留，改用 PBR 材质（见 `03-asset-pipeline.md`） |

> 关键结论：**根常量必须让位**。D3D12 规定一个根签名里所有根常量合计 ≤ 64 DWORD，现有 36+24=60 已接近上限，帧常量涨到 76 个 float 就再也塞不进去。这也是 `docs/ARCHITECTURE.md` ADR-5 预留的迁移点。

---

## 2. 总体结构（新增模块）

```text
src/render/d3d12/
├── D3D12Common.h        （改）常量结构体、格式常量、资源/描述符辅助
├── GfxDevice.h/.cpp     （改）HDR/LDR/Bloom RT、阴影图、CB 环形缓冲、堆扩容、Resize
├── Pipeline.h/.cpp      （改）3 套根签名 + 6 个 PSO
├── GpuMesh.h/.cpp       （改）DEFAULT 堆 + PbrVertex
├── Renderer.h/.cpp      （改）pass 编排、绘制列表、排序
├── Material.h           （新）材质块 + 描述符块句柄
├── TextureLoader.h/.cpp （新）DDS 解析 + HDR(RGBE) 解析 + 上传
├── SceneAssets.h/.cpp   （新）读取 .lmesh/.lmat（离线烘焙产物）或运行时 glTF
├── Ibl.h/.cpp           （新）等距柱状→cube、GGX 预过滤、irradiance、程序化天空
├── ShadowMap.h/.cpp     （新）光源矩阵、2048² 深度图、PCF 采样辅助
└── PostProcess.h/.cpp   （新）Bloom 下/上采样、ACES、FXAA

src/render/shaders/
├── Common.hlsli         （新）常量与工具函数（被所有 shader include）
├── Pbr.hlsl            （新，替代 Scene.hlsl 的主 pass：VSMain/PSSky/PSOpaque/PSTransparent）
├── Shadow.hlsl         （新）深度 only
├── Post.hlsl           （新）BloomDown/BloomUp/Tonemap/FXAA 四个入口
├── Ibl.hlsl            （新）EquirectToCube / Prefilter / Irradiance 三个 compute
└── Scene.hlsl          （保留，作为灰盒 debug pass 的兜底，不参与主流程）
```

PSO / 根签名清单：

| 名字 | 用途 | 顶点布局 | 混合 | 深度写 | 剔除 |
|---|---|---|---|---|---|
| `psoOpaque` | 不透明道具/角色/地台 | PbrVertex | 无 | 开 | `CULL_BACK`（双面材质走 `psoOpaqueTwoSided`） |
| `psoOpaqueTwoSided` | `doubleSided=true` 的道具 | PbrVertex | 无 | 开 | `CULL_NONE` |
| `psoTransparent` | 灯笼玻璃、灯罩玻璃 | PbrVertex | 预乘 alpha | 只读 | `CULL_NONE` |
| `psoShadow` | 阴影深度 | PbrVertex | 无 | 开 | `CULL_NONE`（双面材质必须） |
| `psoSky` | 天空盒全屏 | 无（SV_VertexID） | 无 | 关 | 无 |
| `psoBloomDown/Up` | 后处理 | 无 | 无 | 关 | 无 |
| `psoTonemap` | ACES→LDR | 无 | 无 | 关 | 无 |
| `psoFxaa` | LDR→后台缓冲 | 无 | 无 | 关 | 无 |

> 3 个双面/单面不透明 PSO 共用同一份 HLSL，用 `#define TWO_SIDED` + `SetPipelineState` 区分；D3DCompile 每个变体编译一次即可（当前编译耗时 < 200 ms，可接受）。

---

## 3. 常量缓冲布局（唯一真源）

### 3.1 每帧 `FrameConstants`（b0，CBV，320 B）

```cpp
// src/render/d3d12/D3D12Common.h
struct FrameConstants {
    float viewProj[16];       //   0  view * proj（行主序，行向量）
    float shadowViewProj[16]; //  64  光源 view * proj（含 XY 从 [-1,1] 到 [0,1] 的偏置）
    float cameraPos[4];       // 128  xyz + w=1
    float cameraRight[4];     // 144  xyz
    float cameraUp[4];        // 160  xyz
    float cameraForward[4];   // 176  xyz + w=tan(fovY/2)
    float lightDir[4];        // 192  xyz=光线传播方向（指向地面）+ w=强度
    float lightColor[4];      // 208  rgb=线性颜色 + w=阴影强度(0..1)
    float skyColor[4];        // 224  rgb=雾/天空基色 + w=雾密度
    float iblParams[4];       // 240  x=环境光强度 y=高光强度 z=曝光EV w=时间(秒)
    float screenParams[4];    // 256  x=1/宽 y=1/高 z=near w=far
    float shadowParams[4];    // 272  x=1/阴影图边长 y=法线偏移(米) z=启用(1)/禁用(0) w=保留
    float fogParams[4];       // 288  x=雾起点 y=雾终点 z=高度衰减 w=未用
};
static_assert(sizeof(FrameConstants) == 304, "FrameConstants 必须 304 字节");
static_assert(sizeof(FrameConstants) % 16 == 0, "必须 16 字节对齐");
```

> **不要加 `invViewProj`**：天空射线用 `cameraRight/Up/Forward + tanHalfFov` 重建即可，
> 少一个 4×4 求逆（`LanternMath.h` 目前没有 `Inverse`，也就不用为它动 core 层）。

`tanHalfFovX = tanHalfFovY * aspect`。

### 3.2 每物体 `ObjectConstants`（b1，根常量 24 DWORD）

```cpp
struct ObjectConstants {
    float world[16];     //  0  世界矩阵（行主序）
    float baseColor[4];  // 64  rgb 线性 + w=alpha（BLEND 时用）
    float material[4];   // 80  x=metallic y=roughness z=emissive 强度 w=标志位
};
static_assert(sizeof(ObjectConstants) == 96, "ObjectConstants 必须 24 个 DWORD");
constexpr UINT kObjectConstantCount = 24;  // 沿用现有名字
```

`material.w` 位标志（HLSL 里 `#define` 同名常量）：

| bit | 含义 |
|---|---|
| 0 | 有 baseColor 贴图 |
| 1 | 有法线贴图 |
| 2 | 有 ORM 贴图（R=AO,G=Roughness,B=Metallic） |
| 3 | 有自发光贴图 |
| 4 | 双面（仅调试用，实际靠 PSO 剔除模式） |
| 5 | 透明（进透明队列，alpha 用 baseColor.w） |

保留 24 DWORD 的好处：`Renderer::DrawObject` 里 `SetGraphicsRoot32BitConstants` 只需改结构体内容，
根签名参数个数不变，老代码路径（灰盒）可以平滑迁移。

### 3.3 后处理参数（b0 根常量，12 DWORD，仅 `RS_Post` 用）

```cpp
struct PostConstants {
    float texel[2];      //  0 输入 RT 的 1/宽, 1/高
    float threshold;     //  8 Bloom 阈值（线性 HDR，建议 1.0）
    float knee;          // 12 阈值软过渡（0.5）
    float exposure;      // 16 曝光倍数（= 2^EV，由 CPU 算好）
    float bloomStrength; // 20 Bloom 叠加强度（0.08）
    float bloomMipCount; // 24 实际使用的 mip 数（5）
    float fxaaSubpix;    // 28 FXAA 0.75
    float fxaaEdge;      // 32 FXAA 0.166
    float unused[3];     // 36 补齐到 12 个 DWORD
};
static_assert(sizeof(PostConstants) == 48, "PostConstants 必须 12 个 DWORD");
constexpr UINT kPostConstantCount = 12;
```

### 3.4 HLSL 侧（`Common.hlsli`，所有 shader 共用）

```hlsl
// 与 D3D12Common.h 严格一一对应，改一边必须改另一边
cbuffer FrameCB : register(b0)
{
    row_major float4x4 gViewProj;
    row_major float4x4 gShadowViewProj;
    float4 gCameraPos;
    float4 gCameraRight;
    float4 gCameraUp;
    float4 gCameraForward;   // w = tanHalfFovY
    float4 gLightDir;        // xyz 传播方向, w 强度
    float4 gLightColor;      // rgb, w 阴影强度
    float4 gSkyColor;        // rgb, w 雾密度
    float4 gIblParams;       // x 环境 y 高光 z 曝光EV w 时间
    float4 gScreenParams;    // 1/w, 1/h, near, far
    float4 gShadowParams;    // 1/size, normalBias, enabled, -
    float4 gFogParams;       // start, end, heightFalloff, -
};

cbuffer ObjectCB : register(b1)
{
    row_major float4x4 gWorld;
    float4 gBaseColor;
    float4 gMaterial;        // x metallic, y roughness, z emissive, w flags
};

#define MAT_BASECOLOR_TEX 1
#define MAT_NORMAL_TEX   2
#define MAT_ORM_TEX      4
#define MAT_EMISSIVE_TEX 8
#define MAT_TWO_SIDED   16
#define MAT_TRANSPARENT 32

// 材质表（t0..t3）——每 draw 切换
Texture2D<float4> gBaseColor : register(t0);
Texture2D<float4> gNormalMap : register(t1);
Texture2D<float4> gOrm       : register(t2);
Texture2D<float4> gEmissive  : register(t3);

// 全局表（t4..t7）——每帧绑定一次
Texture2D<float>    gShadowMap  : register(t4);
TextureCube<float4> gIrradiance : register(t5);
TextureCube<float4> gPrefilter  : register(t6);
TextureCube<float4> gEnvCube    : register(t7);

SamplerState            gSamWrap   : register(s0);   // 各向异性 wrap，材质贴图
SamplerState            gSamClamp  : register(s1);   // 线性 clamp，IBL
SamplerComparisonState  gSamShadow : register(s2);   // 比较采样，PCF
```

---

## 4. 顶点与网格布局

`MeshBuilder`（core 层，被测试覆盖）**不动**。渲染层新增独立顶点类型：

```cpp
// src/render/d3d12/GpuMesh.h
struct PbrVertex {
    Vec3  position;  //  0
    Vec3  normal;    // 12
    float tangent[4];// 24  xyz + w=手性(±1)
    Vec2  uv;        // 40
    Vec3  color;     // 48  程序化几何的顶点色（道具为 1,1,1）
    Vec2  sway;      // 60  x=权重 y=相位（程序化角色用）
};                   // 68 字节
static_assert(sizeof(PbrVertex) == 68, "");
```

输入布局（`Pipeline.cpp`）：

```cpp
static const D3D12_INPUT_ELEMENT_DESC kPbrElements[] = {
    {"POSITION", 0, DXGI_FORMAT_R32G32B32_FLOAT,    0, offsetof(PbrVertex, position),  D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0},
    {"NORMAL",   0, DXGI_FORMAT_R32G32B32_FLOAT,    0, offsetof(PbrVertex, normal),    D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0},
    {"TANGENT",  0, DXGI_FORMAT_R32G32B32A32_FLOAT, 0, offsetof(PbrVertex, tangent),   D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0},
    {"TEXCOORD", 0, DXGI_FORMAT_R32G32_FLOAT,       0, offsetof(PbrVertex, uv),        D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0},
    {"COLOR",    0, DXGI_FORMAT_R32G32B32_FLOAT,    0, offsetof(PbrVertex, color),     D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0},
    {"TEXCOORD", 1, DXGI_FORMAT_R32G32_FLOAT,       0, offsetof(PbrVertex, sway),      D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0},
};
```

迁移策略：

1. 灰盒 / 程序化角色（`ProceduralMesh`）在 `GpuMesh::Create` 里转成 `PbrVertex`：`uv=0`、`tangent=(1,0,0,1)`、材质标志只开 `MAT_BASECOLOR_TEX=0` 用 1×1 白图 + `gBaseColor`。
2. 道具直接由离线工具输出 `PbrVertex` 二进制，**切线在烘焙期生成**（见 `03-asset-pipeline.md` 4.3）。
3. `MeshVertex`（44 B）保留给 `Scene.hlsl` 兜底路径，测试不受影响。

静态网格改用 DEFAULT 堆（30 万三角形，UPLOAD 堆常驻会白占带宽）：

```cpp
// 一次性上传：CreateCommittedResource(DEFAULT) + 中间 UPLOAD buffer + CopyBufferRegion
// 每个网格记录 (ID3D12Resource*, D3D12_VERTEX_BUFFER_VIEW, INDEX_BUFFER_VIEW, indexCount)
```

---

## 5. 描述符堆规划（最容易踩坑的一节）

### 5.1 容量

| 堆 | 类型 | 现状 | 改为 | 理由 |
|---|---|---|---|---|
| RTV | 非着色器可见 | 3 | **16** | 3 后台缓冲 + HDR 1 + LDR 1 + Bloom 5 = 10，留 6 余量 |
| DSV | 非着色器可见 | 1 | **2** | 场景深度 + 阴影深度 |
| CBV_SRV_UAV | 着色器可见 | 64 | **512** | 45 张道具贴图 + 18 张材质 + IBL 4 + RT 8 + 材质块 63×4 + 默认块 4 + ImGui 预留 16 |

### 5.2 SRV 堆索引表（`GfxDevice.h` 里写成 `constexpr`）

```cpp
static constexpr UINT kSrvHeapSize        = 512;
static constexpr UINT kSrvImGuiReserved   = 16;   // 0..15 给 ImGui 字体/预留
static constexpr UINT kSrvDefaultMaterial = 16;   // 16..19 默认材质块（白/平法线/默认 ORM）
static constexpr UINT kSrvMaterialBase    = 20;   // 材质块起点
static constexpr UINT kSrvMaterialStride  = 4;    // 每材质 4 个连续描述符
static constexpr UINT kSrvMaterialCount   = 63;   // 20..271
static constexpr UINT kSrvGlobalBase      = 272;  // 全局 8 个
static constexpr UINT kSrvTargetBase      = 280;  // RT / 调试用 SRV
```

| 区间 | 内容 |
|---|---|
| `0 .. 15` | ImGui 字体（`AllocateSrv()` 从 0 开始发，必须保证 ImGui 先初始化；`nextSrvIndex_` 加上限断言 16） |
| `16 .. 19` | **默认材质块**：1×1 白 baseColor、平法线 `(128,128,255)`、ORM `(255,128,0)`、1×1 黑自发光 |
| `20 .. 271` | **材质块**：每块 4 个 **连续** 描述符 = `t0` baseColor、`t1` normal、`t2` ORM、`t3` emissive（63 块）。此区间由 `TexturePool` 顺序分配，**不复用不回收** |
| `272 .. 279` | 全局块，连续 4+4：`t4` shadowMap、`t5` irradianceCube、`t6` prefilteredCube、`t7` envCube（余 4 个留给 BRDF LUT / 调试视图） |
| `280 .. 295` | HDR、LDR、Bloom0..4、equirect（仅烘焙期）、调试 RT 的 SRV |

**为什么材质必须 4 个连续**：`SetGraphicsRootDescriptorTable` 只能绑定一段连续区间。
把每个材质的 4 张贴图在堆里排成连续 4 格，就可以每 draw 只改一个 offset，
**不要**每帧 `CopyDescriptors` 拷 4 个描述符（那是 20+ 次冗余拷贝/帧，且容易和 ImGui 打架）。

缺贴图时统一指向 `kSrvDefaultMaterial`（索引 16）上的默认块，
这样 HLSL 不用分支也能采样，标志位只用于省采样。

### 5.3 根签名（`Pipeline.cpp` 重写 `CreateRootSignature`）

```cpp
// RS_Scene：3D 主 pass / 阴影 pass 共用
D3D12_ROOT_PARAMETER p[4]{};

p[0].ParameterType = D3D12_ROOT_PARAMETER_TYPE_CBV;      // b0 帧常量（CBV）
p[0].Descriptor.ShaderRegister = 0;
p[0].Descriptor.RegisterSpace  = 0;
p[0].ShaderVisibility = D3D12_SHADER_VISIBILITY_ALL;

p[1].ParameterType = D3D12_ROOT_PARAMETER_TYPE_32BIT_CONSTANTS;  // b1 物体常量
p[1].Constants.ShaderRegister   = 1;
p[1].Constants.RegisterSpace    = 0;
p[1].Constants.Num32BitValues   = kObjectConstantCount;          // 24
p[1].ShaderVisibility = D3D12_SHADER_VISIBILITY_ALL;

D3D12_DESCRIPTOR_RANGE matRange{};                     // t0..t3 材质贴图
matRange.RangeType = D3D12_DESCRIPTOR_RANGE_TYPE_SRV;
matRange.NumDescriptors = 4;
matRange.BaseShaderRegister = 0;
matRange.RegisterSpace = 0;
matRange.OffsetInDescriptorsFromTableStart = 0;
p[2].ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;
p[2].DescriptorTable.NumDescriptorRanges = 1;
p[2].DescriptorTable.pDescriptorRanges = &matRange;
p[2].ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;

D3D12_DESCRIPTOR_RANGE globRange{};                    // t4..t7 全局（阴影/IBL）
globRange.RangeType = D3D12_DESCRIPTOR_RANGE_TYPE_SRV;
globRange.NumDescriptors = 4;
globRange.BaseShaderRegister = 4;
p[3].ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;
p[3].DescriptorTable.NumDescriptorRanges = 1;
p[3].DescriptorTable.pDescriptorRanges = &globRange;
p[3].ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;

// 静态采样器：线性 wrap（贴图）/ 线性 clamp（IBL、阴影对比）
D3D12_STATIC_SAMPLER_DESC s[3]{};
s[0] = /* FILTER_ANISOTROPIC, MaxAnisotropy=8, WRAP,        s0, PIXEL */;
s[1] = /* FILTER_MIN_MAG_MIP_LINEAR, CLAMP,                 s1, PIXEL */;
s[2] = /* FILTER_COMPARISON_MIN_MAG_LINEAR_MIP_POINT,
          ComparisonFunc = D3D12_COMPARISON_FUNC_LESS_EQUAL, CLAMP, s2, PIXEL */;
```

```cpp
// RS_Post：全屏 pass（Bloom / Tonemap / FXAA）
// p0 = 32bit constants b0 (12 DWORD)
// p1 = descriptor table t0..t3（SRV，4 个：src / bloomA / bloomB / -）
// 无静态采样器时用 s0 线性 clamp（Bloom/色调），FXAA 用 s1 point clamp
```

```cpp
// RS_Ibl（compute）：p0 = 32bit constants b0 (8 DWORD: roughness/faceSize/srcSize/sampleCount)
// p1 = descriptor table u0..u1（UAV：目标 cube 数组 6 面）
// p2 = descriptor table t0..t0（SRV：源 cube / 源 equirect）
```

### 5.4 CB 环形缓冲（替换 b0 根常量）

```cpp
// GfxDevice.h
static constexpr UINT kFrameConstantBytes = 304;
static constexpr UINT kMaxObjectsPerFrame = 256;
// 每帧一块 64 KB 的 UPLOAD 堆，按 256 字节对齐切给"帧常量 + 每 pass 常量"
// 3 帧飞行 → 3 块，BeginFrame 里只重置写指针（fence 已保证 GPU 用完上一轮）
```

- `ID3D12Resource* frameCbRing_[kFrameCount]`，`Map` 一次、常驻映射指针。
- `AllocConstants(size)` 返回 `D3D12_GPU_VIRTUAL_ADDRESS`，256 字节对齐。
- 每帧只写一次 `FrameConstants`（阴影、主 pass 共用）。

---

## 6. 纹理加载、mip 与 sRGB

### 6.1 结论先行

| 环节 | 方案 | 理由 |
|---|---|---|
| JPEG/PNG 解码 | **离线** `texconv.exe -f BC7_UNORM(_SRGB) -m 0` → `.dds` | 运行时零解码、零 mip 生成、显存/带宽降 4~6 倍 |
| mip | **离线**生成（`-m 0` 生成完整链） | 避免运行期每张图 1~3 ms 的 mip 生成 + 上传放大 33% |
| 运行时读盘 | 自写 **DDS 头解析**（约 120 行） | 不引入 DirectXTex / WIC 依赖，和"裸写 D3D12"的取舍一致 |
| HDR | 运行时解析 Radiance `.hdr`（RGBE + RLE）→ `R16G16B16A16_FLOAT` | 只有 1 张，且必须保留 HDR 值域给 IBL |
| 降级（拿不到 texconv） | WIC（`IWICImagingFactory`）解码 → 运行时 box filter 生成 mip | Windows 自带，零第三方；代价是启动 +1.5~3 s |

### 6.2 格式与色彩空间对照（写死在 `TextureLoader`）

| 用途 | DDS 格式 | SRV 是否 `_SRGB` | 说明 |
|---|---|---|---|
| baseColor（diff） | `BC7_UNORM_SRGB` | 是 | 采样后自动线性化 |
| normal | `BC5_UNORM` | 否 | 只有 RG；`z = sqrt(1-x²-y²)`。同为 8 bpp，但 RG 双通道各自成块压缩，法线精度明显优于 BC7 |
| ORM（AO/Rough/Metal） | `BC7_UNORM` | 否 | 三通道都要，BC1 会把 B 通道压坏 |
| 单通道粗糙度 | `BC4_UNORM` | 否 | 只有 roughness（如 rock_moss_set_01） |
| 自发光 mask | `BC4_UNORM` 或 `BC7_UNORM_SRGB` | 视文件 | 我们的道具没有，留默认黑图 |
| HDR 等距柱状 | `R16G16B16A16_FLOAT` | 否 | 线性 HDR，**绝对不能**走 sRGB |
| cubemap / irradiance / prefilter | `R16G16B16A16_FLOAT` | 否 | 线性 HDR |

**sRGB 三条铁律**：
1. `_SRGB` 只给 baseColor / emissive / 任何"美术看到的颜色图"；normal / ORM / roughness / mask 一律 `UNORM`。
2. 后台缓冲保持 `R8G8B8A8_UNORM`（现状 `GfxDevice.h:66`），因此色调映射 pass **必须自己写 gamma**（`pow(c, 1/2.2)`）。不要改交换链为 `_SRGB`，否则 ImGui 的 HUD 会整体发灰。
3. 顶点色 / `gBaseColor` 一律按**线性**理解；glTF 的 `baseColorFactor` 本身就是线性值，直接拷。

### 6.3 DDS 解析要点（`TextureLoader.cpp`）

```text
读 4 字节 magic "DDS "
DDS_HEADER（124 B）：size=124, flags, height, width, pitchOrLinearSize, mipMapCount, pf
  - 若 pf.fourCC == 'DX10' → 继续读 DDS_HEADER_DXT10（20 B）：dxgiFormat, resourceDimension,
    miscFlag(CUBEMAP=0x4), arraySize, miscFlags2
  - 不支持 DXT1/3/5 旧 fourCC：统一让美术用 -f 输出 DX10 头（texconv 默认就是 DX10）
校验 resourceDimension == TEXTURE2D
按 mip 逐级 CopyTextureRegion：
  numRows   = max(1, height >> mip)
  rowPitch  = ((width >> mip) * bitsPerPixel + 7) / 8   // BC 格式用块尺寸
  BC 格式：numRows = max(1, (height>>mip + 3) / 4)，rowPitch = max(1,(width>>mip + 3)/4) * blockBytes
上传：所有 mip 先 CopyTextureRegion 到一张 UPLOAD 暂存纹理，再 CopyResource 到 DEFAULT，
      或直接按 subresource 逐个 CopyTextureRegion（推荐，省一张大暂存）
```

### 6.4 离线转换命令（写进 `tools/bake_textures.cmd`）

```bat
rem 需要 texconv.exe（DirectXTex Releases，MIT，单文件绿色工具，不进构建）
set TEXCONV=third_party\texconv\texconv.exe

rem baseColor → BC7 sRGB + 完整 mip 链
%TEXCONV% -f BC7_UNORM_SRGB -m 0 -y -o out\  in\*_diff_1k.jpg
%TEXCONV% -f BC7_UNORM_SRGB -m 0 -y -o out\  in\*_Color.jpg

rem normal（GL，Y+）→ BC5 线性；**不要**在这里翻 Y，统一在 shader 里翻（见 6.5）
%TEXCONV% -f BC5_UNORM -m 0 -y -o out\  in\*_nor_gl_1k.jpg
%TEXCONV% -f BC5_UNORM -m 0 -y -o out\  in\*_NormalGL.jpg

rem ORM（R=AO G=Rough B=Metal）→ BC7 线性
%TEXCONV% -f BC7_UNORM -m 0 -y -o out\  in\*_arm_1k.jpg

rem ambientCG 的单通道 roughness → BC4
%TEXCONV% -f BC4_UNORM -m 0 -y -o out\  in\*_Roughness.jpg
```

ambientCG 的 `Color/Normal/Roughness/Metalness/AO` 是**分离**文件，需要先合成 ORM。
用 15 行 Python（PIL）或 `texassemble` 合成后再走上面的 BC7 命令，脚本放 `tools/pack_orm.py`：

```python
# R=AO, G=Roughness, B=Metalness；缺哪个通道就用常量补（AO=255, Rough=128, Metal=0）
```

### 6.5 法线贴图方向（必须统一）

- Poly Haven 的 glTF 只提供 `*_nor_gl`（OpenGL 约定，G 通道 Y+ 向上）；ambientCG 同时给 `NormalGL` / `NormalDX`。
- D3D12 用 **DirectX 约定（Y-）**。两种做法：
  1. **统一用 GL 原图 + shader 里翻**（本文采用）：`tn.y = -tn.y;`，一个乘法，零工具风险；
  2. 离线 `texconv` 翻 G 通道（不同版本参数名不一致，容易翻错且难排查）。
- 若用 BC5 + shader 翻：先翻再重建 `z`，顺序不能反：
  ```hlsl
  float2 xy = gNormalMap.Sample(gSamWrap, uv).xy * 2.0 - 1.0;
  xy.y = -xy.y;                        // GL → D3D
  float z = sqrt(saturate(1.0 - dot(xy, xy)));
  float3 tn = float3(xy, z);
  ```
- **验收方法**：正对一面墙打光，法线贴图凹凸的受光方向必须与几何法线一致；若看起来"反了"，99% 是 Y 没翻或切线手性错了。

### 6.6 上传与卡顿

- 所有纹理解码/BC 转换都在**离线**完成，运行时只做 `CreateCommittedResource` + `CopyTextureRegion`。
- 45 张 1024² BC7 ≈ 45 × 1.33 MB ≈ **60 MB 显存**；加载 ≈ 45 次 PCIe 拷贝，合计 < 80 ms。
- 上传用一张 16 MB 的 UPLOAD 环形缓冲，批量记命令 → 一次 `ExecuteCommandLists` → 一次 fence，
  **不要**每张纹理一次 fence（那是 45 次 GPU 空转，启动多花 1 s 以上）。

---

## 7. IBL：从 HDRI 到可采样的 cubemap

### 7.1 资源清单（全部启动期生成一次）

| 资源 | 尺寸 | 格式 | 用途 |
|---|---|---|---|
| `equirect` | 1024×512 | R16G16B16A16_FLOAT | HDRI 解码后的中间结果（可复用为天空 LOD 源） |
| `envCube` | 128×128 ×6，7 级 mip | R16G16B16A16_FLOAT | 天空盒背景（采样 mip0）+ 预过滤源 |
| `prefilterCube` | 128×128 ×6，7 级 mip（128→2） | R16G16B16A16_FLOAT | 高光反射，mip 由 roughness 选择 |
| `irradianceCube` | 32×32 ×6，1 级 | R16G16B16A16_FLOAT | 漫反射环境光 |
| BRDF LUT | — | — | **不建**，用 Karis 解析近似（省一张图 + 一个 pass） |

### 7.2 五个步骤

```text
S1  解码 .hdr（CPU，RGBE+RLE）→ 上传 equirect
S2  全屏/Compute：equirect → envCube mip0（6 面，按方向采样等距柱状图）
S3  Compute：对 envCube mip0 做 GGX 重要性采样，逐 mip 写 prefilterCube
      mip0 roughness=0，mip6 roughness=1，每级 64 样本
S4  Compute：对 envCube mip0 做余弦加权卷积 → irradianceCube（32²，256 样本）
S5  生成 envCube 的 mip 链（box filter，给天空背景用；也可复用 S3 的 mip 结果）
```

### 7.3 S2/S3/S4 的 compute 骨架（`Ibl.hlsl`）

```hlsl
// ---- 面索引 → 方向 ----
float3 CubeDir(uint face, float2 uv)   // uv ∈ [-1,1]
{
    // D3D 的 cubemap 面序：+X,-X,+Y,-Y,+Z,-Z
    if (face == 0) return normalize(float3( 1, -uv.y, -uv.x));
    if (face == 1) return normalize(float3(-1, -uv.y,  uv.x));
    if (face == 2) return normalize(float3(uv.x,  1,     uv.y));
    if (face == 3) return normalize(float3(uv.x, -1,    -uv.y));
    if (face == 4) return normalize(float3(uv.x, -uv.y,  1));
    return              normalize(float3(-uv.x, -uv.y, -1));
}

Texture2D<float4> gEquirect : register(t0);
TextureCube<float4> gEnv    : register(t0);
RWTexture2DArray<float4> gOut : register(u0);
SamplerState gSam : register(s0);

cbuffer IblCB : register(b0) { float gRoughness; float gFaceSize; float gSrcSize; float gSamples; };

// 等距柱状采样
float2 DirToEquirectUV(float3 d)
{
    return float2(atan2(d.z, d.x) / (2 * PI) + 0.5, acos(clamp(-d.y, -1, 1)) / PI);
}

RWTexture2DArray 的输出：**每个 mip 建一个 UAV**（`D3D12_TEX2DARRAY_UAV`，
`MipSlice = mip`，`FirstArraySlice = 0`，`ArraySize = 6`），Dispatch 时 `z = 6`，
shader 里用 `gOut[uint3(x, y, face)]` 写入——不要为每个面建一个 UAV，否则 dispatch 次数翻 6 倍。
```

GGX 重要性采样（与 UE4/Filament 同款）：

```hlsl
float3 ImportanceSampleGGX(float2 Xi, float3 N, float roughness)
{
    float a = roughness * roughness;
    float phi = 2 * PI * Xi.x;
    float cosTheta = sqrt((1 - Xi.y) / (1 + (a * a - 1) * Xi.y));
    float sinTheta = sqrt(1 - cosTheta * cosTheta);
    float3 H = float3(cos(phi) * sinTheta, sin(phi) * sinTheta, cosTheta);
    float3 up = abs(N.z) < 0.999 ? float3(0, 0, 1) : float3(1, 0, 0);
    float3 T = normalize(cross(up, N));
    float3 B = cross(N, T);
    return normalize(T * H.x + B * H.y + N * H.z);
}

[numthreads(8, 8, 6)]
void CSPrefilter(uint3 id : SV_DispatchThreadID)
{
    if (id.x >= (uint)gFaceSize || id.y >= (uint)gFaceSize) return;
    float2 uv = (id.xy + 0.5) / gFaceSize * 2.0 - 1.0;
    float3 N = CubeDir(id.z, uv);
    float3 R = N; float3 V = N;
    float3 sum = 0; float wsum = 0;
    for (uint i = 0; i < (uint)gSamples; ++i)
    {
        float2 Xi = Hammersley(i, gSamples);
        float3 H = ImportanceSampleGGX(Xi, N, gRoughness);
        float3 L = normalize(2.0 * dot(V, H) * H - V);
        float ndl = saturate(dot(N, L));
        if (ndl > 0)
        {
            sum  += gEnv.SampleLevel(gSam, L, 0).rgb * ndl;
            wsum += ndl;
        }
    }
    gOut[uint3(id.xy, id.z)] = float4(sum / max(wsum, 1e-4), 1);
}
```

> 每个 mip 单独 `Dispatch`：`mipSize = max(1, 128 >> mip)`，`Dispatch(ceil(mipSize/8), ceil(mipSize/8), 6)`，
> 并在 dispatch 前后做 `UAV → UAV` 无屏障（不同 mip 不冲突）或统一在最后一次性转到
> `PIXEL_SHADER_RESOURCE`。

**成本实测估算**：`6 × (128² + 64² + … + 2²) × 64` ≈ 700 万次采样 + irradiance 32²×6×256 ≈ 160 万 → 主流独显 < 15 ms，集显 < 60 ms，放 loading 阶段完全可接受。

### 7.4 着色器里怎么用（拆分求和）

```hlsl
float3 EnvBRDFApprox(float3 f0, float rough, float NoV)
{
    const float4 c0 = float4(-1, -0.0275, -0.572, 0.022);
    const float4 c1 = float4( 1,  0.0425,  1.04, -0.04);
    float4 r = rough * c0 + c1;
    float a004 = min(r.x * r.x, exp2(-9.28 * NoV)) * r.x + r.y;
    float2 AB = float2(-1.04, 1.04) * a004 + r.zw;
    return f0 * AB.x + AB.y;
}

float3 specIBL = gPrefilter.SampleLevel(gSamClamp, R, rough * (mipCount - 1)).rgb
               * EnvBRDFApprox(F0, rough, NoV) * gIblParams.y;
float3 diffIBL = gIrradiance.SampleLevel(gSamClamp, N, 0).rgb * albedo * gIblParams.x;
```

`NoV` 用 `saturate(dot(N, V))`；`F0 = lerp(0.04, albedo, metallic)`。

### 7.5 程序化天空替代方案（无 HDRI 时）

不依赖任何文件，直接把下面这份"夜空 + 星点 + 月盘"渲染到 `envCube`，之后 S3/S4 完全复用：

```hlsl
float hash13(float3 p) { p = frac(p * 0.1031); p += dot(p, p.yzx + 33.33); return frac((p.x + p.y) * p.z); }

float3 ProceduralNightSky(float3 d)
{
    float3 zenith  = float3(0.006, 0.010, 0.026);
    float3 horizon = float3(0.030, 0.040, 0.070);
    float3 ground  = float3(0.010, 0.010, 0.012);
    float3 sky = lerp(horizon, zenith, pow(saturate(d.y), 0.65));
    sky = lerp(ground, sky, smoothstep(-0.04, 0.05, d.y));

    // 星点：只在 y>0 出现，避免地面反光
    float star = step(0.9975, hash13(floor(d * 420.0))) * saturate(d.y * 3.0);
    // 月亮：一个小而亮的盘 + 柔光晕
    float3 moonDir = normalize(float3(0.35, 0.40, -0.85));
    float  md      = saturate(dot(d, moonDir));
    float  moon    = pow(md, 2200.0) * 12.0 + pow(md, 40.0) * 0.05;

    return sky + star * 0.8 + moon;
}
```

调参入口放 `SceneDefinition`（`skyColor` 已有，可加 `skyType` 枚举），避免写死。

---

## 8. 阴影

| 项 | 取值 |
|---|---|
| 分辨率 | 2048 × 2048，`D32_FLOAT` |
| 覆盖范围 | 正交投影，中心 `(0, 0, 0)`，XY 半宽 **18 m**（覆盖 30×30 地台 + 角色活动半径 6 m） |
| 深度范围 | near 1，far 60 |
| 光源方向 | `scene.lightDirection` 归一化后用 `LookToLH` 构造 |
| 偏置 | 法线偏移 `normalBias = 0.02 m`；`SlopeScaledDepthBias = 1.5`、`DepthBias = 100` |
| 过滤 | 3×3 PCF，`SampleCmpLevelZero`（比较采样器 s2） |
| 阴影强度 | `gLightColor.w`（默认 0.85，可调） |

```cpp
// ShadowMap.cpp —— 光源矩阵（行向量约定，与现有 Mat4 一致）
const Vec3 lightPos = sceneCenter - Normalize(scene.lightDirection) * 30.0f;
const Mat4 view = LookToLH(lightPos, Normalize(scene.lightDirection), Vec3(0,1,0));
const Mat4 proj = OrthoLH(-18, 18, -18, 18, 1.0f, 60.0f);   // 需要新增 OrthoLH（约 12 行，纯数学）
Mat4 bias;                          // 行主序 m[row*4+col]，行向量约定
bias.m[0] = 0.5f;  bias.m[5] = -0.5f;
bias.m[12] = 0.5f; bias.m[13] = 0.5f;   // x' = 0.5x+0.5, y' = -0.5y+0.5, z 保持 [0,1]
shadowViewProj = view * proj * bias;
```

> `LookToLH` 已在 `LanternMath.h`；`OrthoLH` 和 `InvertX/Transpose` 这类小工具建议放在
> **渲染层**（`src/render/d3d12/LanternRenderMath.h`），不要动 core 层，避免影响 Linux 测试。

采样（HLSL）：

```hlsl
float SampleShadow(float3 worldPos, float3 N, float NoL)
{
    if (gShadowParams.z < 0.5) return 1.0;
    float3 offsetPos = worldPos + N * gShadowParams.y * (2.0 - NoL);
    float4 sp = mul(float4(offsetPos, 1.0), gShadowViewProj);
    if (sp.w <= 0) return 1.0;
    float2 uv = sp.xy / sp.w;
    if (any(uv < 0) || any(uv > 1)) return 1.0;
    float z = sp.z / sp.w - 0.0015;
    float2 texel = gShadowParams.xx;
    float sum = 0;
    [unroll] for (int y = -1; y <= 1; ++y)
        [unroll] for (int x = -1; x <= 1; ++x)
            sum += gShadowMap.SampleCmpLevelZero(gSamShadow, uv + float2(x, y) * texel, z);
    return sum / 9.0;
}
```

阴影 pass 只画不透明物体（透明玻璃不投影），并且**必须 `CULL_NONE`**（大多数道具是双面材质，背面剔除会漏面导致漏光）。

---

## 9. 每帧 pass 顺序（照抄这张表）

| # | Pass | RT / DSV | 内容 | 屏障 |
|---|---|---|---|---|
| 1 | **Shadow** | `shadowDSV`，清深度 1.0 | 不透明道具 + 角色 + 地台，`psoShadow`，视口 2048² | 结束后 `DEPTH_WRITE → PIXEL_SHADER_RESOURCE` |
| 2 | **Sky** | HDR RTV + 场景 DSV（深度只读） | 全屏三角形，按 NDC 反算方向采样 `envCube`，写入 HDR；不写深度 | HDR: `RENDER_TARGET`（开始） |
| 3 | **Opaque** | HDR + DSV（深度写） | 按材质排序（同一材质连续），`psoOpaque` / `psoOpaqueTwoSided` | — |
| 4 | **Transparent** | HDR + DSV（深度只读） | 灯笼玻璃等，按相机距离**从远到近**，`psoTransparent` | — |
| 5 | **Bloom Down ×5** | bloom[0..4] | 第 1 级带阈值，后 4 级纯降采样（13-tap） | HDR: `RENDER_TARGET → PIXEL_SHADER_RESOURCE` |
| 6 | **Bloom Up ×4** | bloom[0..3] | 9-tap 帐篷滤波，加法混合叠回上一级 | 每级前后 `PS_RESOURCE ↔ RENDER_TARGET` |
| 7 | **Tonemap** | LDR RTV | `hdr + bloom * strength` → 曝光 → ACES → gamma 2.2 → 抖动 | LDR: `RENDER_TARGET` |
| 8 | **FXAA** | 后台缓冲 RTV | 采 LDR，输出到后台缓冲 | 后台缓冲已在 `RENDER_TARGET` |
| 9 | **ImGui** | 后台缓冲 | HUD/取景框（`ImGuiLayer::Draw` 已自己绑堆与根签名） | — |
| 10 | Present | — | `GfxDevice::EndFrame` 现有逻辑 | `RENDER_TARGET → PRESENT` |

要点：

- `GfxDevice::BeginFrame()` 里**删掉** `ClearRenderTargetView` 与 `OMSetRenderTargets(后台缓冲)`，
  只保留 `Present → RENDER_TARGET` 屏障、分配器/命令列表 Reset。
  清屏交给 pass 2（HDR 清成天空色/黑，深度清 1.0）。
- 每帧只在 pass 1 之前写一次 `FrameConstants`。
- 描述符堆：`SetDescriptorHeaps` 只需在 pass 1 之前设置一次（ImGui 会再设一次，无害）。
- 透明物体**不写深度、读深度**，且必须在 Bloom 之前，否则玻璃后面的 Bloom 会被截断。
- 如果只有 FXAA，不需要 MSAA，HDR RT 用 `SampleDesc.Count = 1`。

---

## 10. 后处理细节

### 10.1 Bloom（5 级，半分辨率起步）

```hlsl
// BloomDown：13-tap（COD:AW 权重），首级加阈值 + 软膝
float3 Prefilter(float3 c)
{
    float br = max(c.r, max(c.g, c.b));
    float soft = clamp(br - gCB.threshold + gCB.knee, 0, 2 * gCB.knee);
    soft = soft * soft / (4 * gCB.knee + 1e-4);
    float contrib = max(soft, br - gCB.threshold) / max(br, 1e-4);
    return c * contrib;
}
```

- 5 级：`960×540 → 480×270 → 240×135 → 120×68 → 60×34`（1080p 下）。
- Up 级用加法混合（`BLEND_ONE / BLEND_ONE`），最终强度 0.08（夜景别开太大，否则糊）。

### 10.2 ACES（Hill 拟合，必须在 gamma 之前）

```hlsl
static const float3x3 ACESInput = float3x3(
     0.59719, 0.35458, 0.04823,
     0.07600, 0.90834, 0.01566,
     0.02840, 0.13383, 0.83777);
static const float3x3 ACESOutput = float3x3(
     1.60475, -0.53108, -0.07367,
    -0.10208,  1.10813, -0.00605,
    -0.00327, -0.07276,  1.07602);

float3 RRTAndODTFit(float3 v)
{
    float3 a = v * (v + 0.0245786) - 0.000090537;
    float3 b = v * (0.983729 * v + 0.4329510) + 0.238081;
    return a / b;
}

float3 ACESFitted(float3 c)
{
    c = mul(ACESInput, c);
    c = RRTAndODTFit(c);
    c = mul(ACESOutput, c);
    return saturate(c);
}
```

注意 HLSL 的 `mul(M, v)` 与这里的矩阵是按**行主序字面量**写的组合，两者要匹配；
若结果整体偏灰/偏绿，先检查矩阵乘顺序（`mul(v, M)` vs `mul(M, v)`）。

### 10.3 FXAA（3.11 console 版，够用且便宜）

```hlsl
float Luma(float3 c) { return dot(c, float3(0.299, 0.587, 0.114)); }
// 采样 3x3 的 luma → 求 min/max → 对比度检测 → 边缘方向 → 沿边缘方向 ±1.5 texel 采样混合
// 参数：subpix=0.75，edgeThreshold=0.166，edgeThresholdMin=0.0831
```

放在 LDR（gamma 之后）上做，别在 HDR 上做（HDR 高光会让 luma 阈值失效）。

---

## 11. 绘制与排序

```cpp
struct DrawItem {
    uint32_t firstIndex, indexCount;
    int32_t  baseVertex;
    Mat4     world;
    uint32_t materialBlock;   // SRV 堆索引（4 个连续描述符的起点）
    uint16_t flags;           // MAT_* 位
    float    sortKey;         // 不透明：到相机距离（近→远）；透明：远→近
};
```

- 不透明队列：按 `materialBlock` 分组（减少描述符表切换），组内按距离升序（早深度剔除）。
- 透明队列：严格按距离降序。
- 每个 draw：`SetGraphicsRoot32BitConstants(1, 24, &obj, 0)` + `SetGraphicsRootDescriptorTable(2, matGpu)`，全局表每帧设一次。
- 空网格/无效索引要跳过（沿用现有 `GpuMesh::Valid()` 风格）。

---

## 12. 要改 / 新增的文件（逐个说清改什么）

### 12.1 修改现有文件

| 文件 | 改动 |
|---|---|
| `src/render/d3d12/D3D12Common.h` | 用新的 `FrameConstants`(304B)/`ObjectConstants`(96B)/`PostConstants` 替换旧的 36/24 float；加 `static_assert`；加 `Texture2DDesc(w,h,fmt,mips,arraySize,flags)` 重载、`OrthoLH`/`LookToLH` 包装、SRV/UAV 描述辅助 |
| `src/render/d3d12/GfxDevice.h` | `kSrvHeapSize = 512`；新增 `kSrv*Base` 常量；新增 HDR/LDR/Bloom 资源与 RTV、`shadowMap_` 与 DSV、CB 环形缓冲接口 `AllocConstants()`、`FrameCbAddress()`；DSV 堆 2 个句柄 |
| `src/render/d3d12/GfxDevice.cpp` | `CreateDescriptorHeaps` 扩容量；新增 `CreateHdrTargets()`/`CreateBloomChain()`/`CreateLdrTarget()`/`CreateShadowMap()`/`CreateConstantRing()`；`Resize` 里重建全部尺寸相关资源；`BeginFrame` 去掉清屏与 RTV 绑定；`Shutdown` 释放新增资源 |
| `src/render/d3d12/Pipeline.h/.cpp` | `CreateRootSignature` 拆成 `RS_Scene` / `RS_Post` / `RS_Ibl`；`CreatePipeline` 改成多 PSO 工厂（`PsoDesc` + `CreatePso`）；PSO 全部在 `Init` 里创建（避免首帧卡顿）；输入布局换成 `PbrVertex` |
| `src/render/d3d12/GpuMesh.h/.cpp` | `PbrVertex`、DEFAULT 堆上传、`MeshFromProcedural()` 转换、`Reset()` 释放 |
| `src/render/d3d12/Renderer.h/.cpp` | 持有 `SceneAssets`/`Ibl`/`ShadowMap`/`PostProcess`；`DrawScene` 改成按第 9 节顺序编排；`DrawObject` 支持材质块与标志位 |
| `src/render/d3d12/ImGuiLayer.cpp` | 只需确认它仍在最后画、仍自己 `SetDescriptorHeaps`；`AllocateSrv` 的新索引上限断言在 `GfxDevice` 里 |
| `src/core/SceneTypes.h` | `SceneDefinition` 增加**纯数据**的 `std::vector<PropPlacement> props;`（模型名、位置、yaw、缩放、发光强度），并加 `std::string environmentMap;` 与 `float exposure = 0.0f;`。不引任何 D3D12 类型，Linux 测试照样能编译 |
| `src/core/SceneLibrary.cpp` | 灰盒场景里填 8~10 条 `PropPlacement`（见第 13 节表格），地台改用 `PavingStones070` 材质标记 |
| `CMakeLists.txt` | `LanternPhotographer` 目标加新 .cpp；`POST_BUILD` 增加把 `assets/` 拷到输出目录（或运行时用 `--assets` 指定路径） |

### 12.2 新增文件

| 文件 | 内容 |
|---|---|
| `src/render/d3d12/Material.h` | `struct Material { UINT blockIndex; Vec3 baseColor; float metallic, roughness, emissive; UINT flags; }` + `MaterialTable`（分配/查找/默认材质） |
| `src/render/d3d12/TextureLoader.h/.cpp` | `LoadDds(path) -> Texture`、`LoadHdr(path) -> equirect texture`、`UploadTexture()`（含 mip 逐级拷贝、UAV 支持标志参数） |
| `src/render/d3d12/SceneAssets.h/.cpp` | 读 `.lmesh`（顶点/索引/子网格）+ `.lmat`（材质参数）+ 实例摆放，产 `std::vector<DrawItem>` 基础数据 |
| `src/render/d3d12/Ibl.h/.cpp` | `BakeFromHdr()` / `BakeProcedural()`：S1~S5 的 dispatch 与资源管理 |
| `src/render/d3d12/ShadowMap.h/.cpp` | 光源矩阵、DSV/SRV、`BeginPass/EndPass` |
| `src/render/d3d12/PostProcess.h/.cpp` | Bloom 链、Tonemap、FXAA 的 PSO 与 dispatch/draw 封装 |
| `src/render/shaders/Common.hlsli` | 常量、`MAT_*`、`PbrSurface` 结构、工具函数 |
| `src/render/shaders/Pbr.hlsl` | 主 pass（VS 含 sway、PS 含 PBR/IBL/阴影/雾/自发光） |
| `src/render/shaders/Shadow.hlsl` | 深度 only（VS 复用 sway） |
| `src/render/shaders/Post.hlsl` | `BloomDown/BloomUp/Tonemap/FXAA` 四个入口，各自 `#pragma` 不必，靠 `D3DCompileFromFile` 的 entryPoint 区分 |
| `src/render/shaders/Ibl.hlsl` | `CSEquirectToCube` / `CSPrefilter` / `CSIrrradiance` |
| `tools/bake_textures.cmd`、`tools/pack_orm.py` | 离线贴图转换与 ORM 打包 |
| `tools/asset_bake/`（可选） | glTF → `.lmesh/.lmat`（详见 `03-asset-pipeline.md`） |

---

## 13. 场景内容接线（最小改动、最大观感）

当前 `greybox_01` 有 8 个 `Landmark`（方块）+ 1 个光圈。建议**保留碰撞盒**，把可见方块换成道具
（`Landmark` 仍是碰撞/遮挡真源，道具只是它的"皮肤"）：

| 现有地标（位置/半尺寸） | 换成 | 缩放 | 备注 |
|---|---|---|---|
| 地台 `(0,-0.1,0) ± (15,0.1,15)` | 30×30 平面 + `PavingStones070` | 1 | 平面 UV 平铺 12 次 |
| 左方柱 `(-5,1.5,2.5)` | `modular_fort_01` 的墙段 ×2 | 0.9 | 按 node 取墙段 |
| 右方柱 `(5.5,1.2,1.5)` | `modular_fort_01` 塔段（或 `tree_stump_01` 放大） | 1.0 | |
| 背景墙 `(0,1,8) ± (6,1,0.4)` | `large_iron_gate` | 2.0 | 铁门当取景框，夜景很出片 |
| 南侧遮挡柱 `(2.3,1.6,-2.4)` | `dead_quiver_trunk` | 1.0 | 枯树剪影，贴近就挡镜头，正好复用遮挡判定 |
| 西北高台 `(-7,2.4,-5)` | `modular_fort_01` 墙角塔 + `street_lamp_01` 在旁 | 1.0 | 灯柱当远景光源锚点 |
| 东北台阶 `(-2.8,0.25,-3.5)` | `rock_moss_set_01` | 0.5 | 苔藓岩石压平当台阶 |
| 暖色石块 `(3.2,0.35,3.4)` | `stone_fire_pit` + `wooden_lantern_01` 放在里面 | 1.0 | 自发光 0.6，作为第二个暖光源 |
| 定点光圈（torus） | 保留 | 1.0 | 自发光材质，PBR 下依然清晰 |
| — | `wooden_barrels_01` 拆 3 个散件放地台边缘 | 1.0 | 丰富中景 |
| — | `stone_01` ×6，随机散布 | 10~15 | 原尺寸只有 15 cm，必须放大 |

同时把 `SceneDefinition.lightDirection` 调成更"低角度月光"（例如 `(-0.35, -0.55, -0.75)`），
曝光 `exposure ≈ -0.3 EV`，`skyColor` 用 HDRI 的均值（`moonless_golf` 约 `(0.020, 0.026, 0.040)`），
让灯笼成为画面里唯一的暖色高光——这是"质感"最省力的来源。

---

## 14. 实施顺序（每步都可单独验收）

| 里程碑 | 内容 | 验收标准 |
|---|---|---|
| **M1 地基** | 新 `FrameConstants`（CBV）+ `PbrVertex` + PBR 直出（无贴图、无 IBL） | 灰盒仍能跑，道具用白模显示且受光正确；所有测试仍 `ctest` 通过 |
| **M2 贴图** | 离线 DDS + `TextureLoader` + 材质块 + 法线贴图 | 木灯笼能看到木纹/法线凹凸，颜色不过曝不偏灰 |
| **M3 IBL** | HDR 解码 + 3 个 compute + 天空盒 | 关闭方向光后场景仍有环境光；金属反射有天空层次 |
| **M4 阴影** | 2048 阴影图 + PCF | 道具在地上投影，移动角色影子跟随，无 acne |
| **M5 后处理** | HDR RT + Bloom + ACES + FXAA | 灯笼高光有柔和辉光，暗部不糊，边缘无锯齿 |
| **M6 场景** | 按第 13 节换掉灰盒 | 站在定点光圈里能拍出一张"可发朋友圈"的图 |

M1 完成后就应合并主干（保持可运行），M2~M5 每个里程碑都可单独开关（用 `GameConfig` 里的布尔项或命令行参数），
避免"改到一半全是黑的"。

---

## 15. 性能预算（1080p / 60 fps / GTX 1050 级别）

| 项 | 预算 | 说明 |
|---|---|---|
| 场景三角形 | ~32 万 | 道具 31.8 万 + 角色 3 千 + 灰盒少量；可接受，若要更稳可对 `rock_moss_set_01`/`stone_01` 做离线简化 |
| 不透明 draw call | ≤ 40 | 按材质合并后 10 个道具约 14 个 draw |
| 阴影 pass | ≤ 2 ms | 只画不透明，2048²，深度 only |
| 主 pass | ≤ 6 ms | PBR + IBL + 3×3 PCF |
| Bloom 链 | ≤ 1.5 ms | 5 级 13-tap/9-tap |
| Tonemap + FXAA | ≤ 0.8 ms | 全屏各一次 |
| 显存 | ≤ 350 MB | 贴图 60 MB + 网格 25 MB + RT/IBL 约 60 MB + 后台缓冲 |

调试开关（建议加进 ImGui，答辩时能当场演示"管线逐层打开"）：
`只显示 baseColor / 只显示法线 / 只显示 AO / 关闭 IBL / 关闭阴影 / 关闭 Bloom / 显示阴影图 / 显示 Bloom 各级`。
