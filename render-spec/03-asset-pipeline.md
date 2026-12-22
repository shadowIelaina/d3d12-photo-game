# 资产管线规格：glTF 进引擎、坐标系、卡顿与骨骼动画取舍

> 配套文档：`01-assets.md`（资源清单）、`02-render-spec.md`（渲染规格）。
> 本文回答三个问题：**运行时解析还是离线烘焙**、**数据结构与坐标怎么对齐**、**这周要不要做骨骼动画**。

---

## 1. 两条路线对比

| 维度 | A. 运行时 `cgltf` + `stb_image` | B. 离线烘焙为引擎自有格式（推荐） |
|---|---|---|
| 依赖 | 游戏 exe 里链接 cgltf / stb_image（约 6 千行 C，单头文件） | 只有**离线工具**链接 cgltf + DirectXTex；exe 零新增依赖 |
| 启动耗时（10 道具 / 45 张 1K 贴图） | JPEG 解码 + 生成 mip + BC 压缩（若运行时压）≈ **1.5~3.5 s**，峰值内存 +200 MB | 读 `.lmesh` + `.dds`（已带 mip）≈ **60~120 ms**，内存增量 ≈ 文件大小 |
| 卡顿风险 | 高：解码/压缩都在主线程或需要额外同步；纹理首次使用还会触发驱动内部格式转换 | 低：只有顺序 IO + `CopyTextureRegion`，可预算到毫秒级 |
| 迭代速度 | 高：改模型直接重跑，不用构建工具 | 中：需要跑一次 `asset_bake`（10 个模型 < 3 s，可接受） |
| 数据校验 | 每次启动都可能踩到坏文件 | 烘焙期校验一次，坏资产在 CI/本地就暴露 |
| 动画支持 | 好（动画采样本来就要运行时按时间取值） | 差：蒙皮动画需要额外自定义动画格式 |
| 实现工作量 | 加载器 ~2.5 人日（含贴图上传、mip、错误处理） | 加载器 1 人日 + 烘焙工具 1.5 人日 |
| 与现有工程风格 | 引入第三方头文件，和"裸写 D3D12"的 ADR 有摩擦 | 一致：运行时仍是手写资源管理 |

### 推荐：**B（离线烘焙）**，理由按重要性排序

1. **演示稳定性**：答辩现场最怕"点了开始，黑屏 3 秒"。离线烘焙把这段时间挪到构建期。
2. **贴图必须离线压缩**：BC7/BC5 压缩在运行时做要么引入 DirectXTex（新依赖），要么自己写（不现实）。
   既然贴图已经离线，模型也顺手离线，运行时就只剩"顺序读文件"。
3. **依赖隔离**：cgltf 只出现在 `tools/asset_bake/`，游戏 exe 的依赖仍是 `d3d12 / dxgi / d3dcompiler / dbghelp / user32`，不破坏现有 `CMakeLists.txt` 的取舍。
4. **可回退**：若时间不够，把 `SceneAssets` 内部实现换成"运行时 cgltf 直读"即可，**接口不变**（见第 3 节），渲染层完全不用改。

> 折中做法（如果非要省掉工具）：先实现 A 的运行时加载器，但**强制**在 loading 界面同步加载完所有资产，
> 并且贴图用未压缩 `R8G8B8A8`（不做 BC）。代价是显存 4 倍（45 张 1024² ≈ 240 MB）和启动 +2 s，
> 1050 级别显卡仍有风险。所以只在"离线上具被卡住"时启用。

---

## 2. 离线工具链

```text
tools/asset_bake/
├── main.cpp          # 命令行：asset_bake <in.gltf> <out_dir> [--scale 1.0] [--flip-z]
├── cgltf.h/.c        # 单头文件（MIT），只在这个工具里出现
├── stb_image.h       # 仅用于 .hdr（RGBE）解码；JPG/PNG 交给 DirectXTex
└── CMakeLists.txt    # 独立 target：asset_bake（不链接进游戏）
```

输出（每个模型一个目录）：

```text
assets/models/wooden_lantern_01/
├── wooden_lantern_01.lmesh      # 顶点 + 索引 + 子网格 + 包围盒
├── wooden_lantern_01.lmat       # 材质表（纯文本/JSON 或二进制都行，建议 JSON 便于手改）
└── textures/
    ├── wooden_lantern_01_diff.dds     # BC7_UNORM_SRGB + mips
    ├── wooden_lantern_01_nor.dds      # BC5_UNORM + mips
    ├── wooden_lantern_01_orm.dds      # BC7_UNORM + mips
    └── wooden_lantern_01_glass_*.dds
```

烘焙期要做的六件事（顺序不能乱）：

1. 解析 glTF（cgltf），展开 node 层级，把每个带 mesh 的 node 变成一个 **part**；
2. 把 part 的**世界矩阵烘焙进顶点**（道具全部是静态的），part 内部再按 material 拆 submesh；
3. 生成切线（4.3 节）；
4. 右手系 → 左手系（第 5 节）；
5. 按材质汇总贴图，调用 `texconv`（或 DirectXTex API）输出 DDS；
6. 写 `.lmesh` + `.lmat`，并打印一份"三角形数 / 材质数 / 贴图数 / 包围盒"日志，与 `01-assets.md` 的表格对照。

---

## 3. 数据结构

### 3.1 运行时可用的最小集合（`src/render/d3d12/SceneAssets.h`）

```cpp
struct MeshPart {
    std::string name;                  // glTF node 名，例如 "modular_fort_01_wall_1"
    ComPtr<ID3D12Resource> vertexBuffer;
    ComPtr<ID3D12Resource> indexBuffer;
    D3D12_VERTEX_BUFFER_VIEW vbView{};
    D3D12_INDEX_BUFFER_VIEW  ibView{};
    UINT indexCount = 0;
    int  baseVertex = 0;               // 合并顶点缓冲时用
    Aabb bounds;                       // 世界空间（已烘焙）
};

struct Material {
    std::string name;
    Vec3  baseColor{1, 1, 1};          // 线性
    float metallic = 1.0f;
    float roughness = 1.0f;
    Vec3  emissive{0, 0, 0};
    UINT  flags = 0;                   // MAT_* 位（见 02 文档 3.2）
    UINT  blockIndex = UINT_MAX;       // SRV 堆里 4 个连续描述符的起点
};

struct ModelAsset {
    std::string name;
    std::vector<MeshPart> parts;       // 每个 part 一次 draw
    std::vector<Material> materials;
};

// 场景实例（来自 core::SceneDefinition::props，纯数据）
struct PropInstance {
    const ModelAsset* model;
    const MeshPart*   part;            // nullptr = 整个模型
    Mat4  world;
    float emissiveScale = 0.0f;
};
```

### 3.2 `.lmesh` 二进制布局（小端，4 字节对齐）

```text
偏移  类型        字段
0     char[4]     "LMSH"
4     uint32      version = 1
8     uint32      partCount
12    uint32      vertexCount（所有 part 合计）
16    uint32      indexCount（所有 part 合计）
20    float[6]    整体 AABB (min.xyz, max.xyz)
44    uint32      materialCount
48    PartDesc[partCount]   { char name[64]; uint32 firstIndex; uint32 indexCount;
                              uint32 vertexOffset; float bounds[6]; uint32 materialIndex; }
...   PbrVertex[vertexCount]   68 字节/个
...   uint32[indexCount]
```

`PbrVertex` 与 `02-render-spec.md` 4 节完全一致（68 B）。读完之后**一次性**建 DEFAULT 堆资源，
顶点/索引各一块大 buffer（不要每个 part 一块，避免 20+ 次 `CreateCommittedResource`）。

### 3.3 `.lmat`（JSON，便于美术手改）

```json
{
  "materials": [
    { "name": "wooden_lantern_01", "baseColor": [1,1,1], "metallic": 0.0, "roughness": 0.85,
      "emissive": [0,0,0], "flags": 7, "doubleSided": true,
      "baseColorTex": "textures/wooden_lantern_01_diff.dds",
      "normalTex":    "textures/wooden_lantern_01_nor.dds",
      "ormTex":       "textures/wooden_lantern_01_orm.dds" }
  ]
}
```

`flags` 直接用 `MAT_*` 位值（1 baseColor / 2 normal / 4 ORM / 8 emissive / 16 doubleSided / 32 transparent），
和 HLSL 的 `#define` 保持一致，**不要**在运行时重新解释。

---

## 4. 节点层级、材质映射、切线

### 4.1 节点层级

- glTF 的 `scene → nodes[] → children[]` 是一棵树；`node.matrix` 或 `node.translation/rotation/scale`。
- 道具全部是静态的 → **把世界矩阵烘焙进顶点**，运行时每个 part 的世界矩阵是单位阵（便于合批）。
- 需要"同一个 kit 拆件摆放"的资产（`modular_fort_01` 22 个 node、`wooden_barrels_01` 19 个 node）：
  烘焙时**保留 part 边界与 node 名**，`SceneDefinition.props` 里用 `part` 字段按名字取件。
  `modular_fort_01` 的原始包围盒是 42.67 × 13.67 × 71.38 m（kit 摊开摆放），**绝不能整包当一个道具用**。
- 蒙皮网格（`skins`）的 node 变换在 glTF 规范里**不生效**（由关节矩阵决定），将来做蒙皮时不要重复乘。

### 4.2 材质映射（glTF → 引擎）

| glTF 字段 | 引擎字段 | 说明 |
|---|---|---|
| `material.pbrMetallicRoughness.baseColorFactor` | `baseColor` | 已是线性值，直接拷；alpha 放进 `baseColor.a` |
| `…baseColorTexture` | `t0` SRV | DDS `BC7_UNORM_SRGB` |
| `…metallicFactor`（缺省 1.0） | `metallic` | `rock_moss_set_01` 缺省 0.0，必须尊重 |
| `…roughnessFactor`（缺省 1.0） | `roughness` | 有贴图时作为乘子 |
| `…metallicRoughnessTexture` | `t2` SRV（ORM） | **G=roughness，B=metallic**；Poly Haven 的 `_arm` 文件 R=AO 也一并利用（省一张 AO 图） |
| `material.normalTexture` | `t1` SRV | `BC5_UNORM`；`scale` 不支持，若要调强度在烘焙期乘进法线 |
| `material.occlusionTexture` | 复用 ORM 的 R | 我们的资产没有独立 occlusion，R 通道就是 AO |
| `material.emissiveFactor` / `emissiveTexture` | `emissive` / `t3` | 道具没有；灯笼玻璃用常量自发光即可 |
| `material.alphaMode == "BLEND"` | `MAT_TRANSPARENT` | 进透明队列，`baseColor.a` 当不透明度 |
| `material.alphaMode == "MASK"` | 暂不支持 | 我们的资产没有 alphaTest，若将来加，用 `clip(a - cutoff)` |
| `material.doubleSided` | `MAT_TWO_SIDED` | 影响 PSO 剔除模式；**多数 Poly Haven 资产为 true** |
| `KHR_texture_transform` | 不支持 | 我们的资产没有该扩展（已校验 `extensionsUsed = null`） |

### 4.3 切线生成（必须做，否则法线贴图全错）

我们的 glTF **没有一个带 TANGENT**（校验器 45 条 `GENERATED_TANGENT_SPACE` 警告），
必须在烘焙期按 Lengyel 方法生成（逐三角形累加，再正交化）：

```cpp
// 每个三角形
Vec3 e1 = p1 - p0, e2 = p2 - p0;
Vec2 d1 = uv1 - uv0, d2 = uv2 - uv0;
float r = d1.x * d2.y - d2.x * d1.y;
if (std::abs(r) < 1e-8f) continue;          // UV 退化，跳过
r = 1.0f / r;
Vec3 t = (e1 * d2.y - e2 * d1.y) * r;
// 累加到三个顶点
// 循环结束后：t = normalize(t - n * dot(n, t))，w = (dot(cross(n, t), b) < 0) ? -1 : +1
```

退化 UV（同一条缝、柱面接缝）处的切线会突变 → 表现是接缝一条亮线。
可以接受（本来就是接缝），或用 MikkTSpace 统一（多一个依赖，不必要）。

### 4.4 从右手系到左手系

工程约定（`docs/ARCHITECTURE.md` 第 6 节）：**左手系、Y 上、+Z 前、行主序 + 行向量、米**。
glTF 是**右手系、Y 上、-Z 前、米**。转换只需一个 Z 镜像：

```cpp
p.z = -p.z;
n.z = -n.z;
t.z = -t.z;
t.w = -t.w;        // 镜像翻转手性，切线手性要取反，否则法线贴图的 Y 方向看起来是反的
```

**绕序（正面/背面）不要靠猜**，按下面三步落地，零风险：

1. 第一版 PSO 用 `CULL_NONE`（现状就是 `D3D12_CULL_MODE_NONE`），PS 里用 `SV_IsFrontFace`
   翻转背面法线：`if (!isFrontFace) N = -N;`。这样即使绕序反了，画面也正确，只是多画了背面。
2. 用 `large_iron_gate`（唯一 `doubleSided=false` 的资产）做验证：正面看有细节，反面看是黑的 → 正确。
3. 确认无误后，再把单面材质切到 `CULL_BACK`，若整面消失则把索引 `(i1,i2)` 交换（或把
   `FrontCounterClockwise` 设 `TRUE`）。**这一步只影响性能，不影响正确性，可以留到最后做。**

### 4.5 单位与尺度

- glTF 单位就是米，工程单位也是米 → **默认 scale = 1**，不要整体缩放。
- 但个别资产本身尺度不对，必须按 `01-assets.md` 的包围盒校正：

| 资产 | 实测尺寸 | 建议缩放 | 说明 |
|---|---|---|---|
| `stone_01` | 0.15 × 0.07 × 0.09 | **×10 ~ ×15** | 真实尺寸是"一块小碎石" |
| `street_lamp_01` | 0.70 × 3.87 × 0.39 | ×1 | 3.87 m 高，正好当路灯 |
| `wooden_lantern_01` | 0.22 × 0.53 × 0.23 | ×1（或 ×1.4 上镜） | 手持灯笼尺寸 |
| `large_iron_gate` | 2.95 × 2.93 × 0.10 | ×2 | 当前场景背景墙是 12 m 宽，门要放大才不显小 |
| `modular_fort_01` | 42.67 × 13.67 × 71.38（整包） | 按 part 单独定 | kit 摊开摆放，单件通常 2~6 m |
| `RobotExpressive` | 6.62 × 4.60 × 3.12 | **×0.38** | 工程角色高 1.75 m |

- 角色脚底对齐：所有实例的 `world` 平移用 `y = -bounds.min.y * scale`（让脚底贴 y=0），
  避免"悬空/陷地"，这也是灰盒地标换成道具后最容易出戏的地方。

---

## 5. 材质与显存预算（按实际资产算）

| 项 | 估算 | 备注 |
|---|---|---|
| 45 张 1024² BC7（含 mip） | 45 × 1.33 MB ≈ **60 MB** | 若全部改用 BC5/BC4 可降到 45 MB |
| 顶点（31.8 万三角形，约 22 万顶点 × 68 B） | ≈ **15 MB** | 索引 ≈ 3.8 MB |
| IBL（equirect 4 MB + env/prefilter cube 各 ~1 MB + irradiance 0.05 MB） | ≈ **6 MB** | 128² cube 7 mip |
| HDR/LDR/Bloom RT（1080p） | ≈ 27 MB | HDR 8 MB + Boom 5 级 10 MB + LDR 8 MB |
| 合计 | **≈ 115 MB** | 远低于 1050 的 2 GB，留足余量 |

优化顺序（不够再降）：
1. 先把 `stone_01`（53k 三角形，只当碎石）和 `rock_moss_set_01`（63k）做离线减面（`meshoptimizer` 或 Blender decimate）；
2. 贴图从 1024 降到 512（远景道具，比如树桩、碎石）；
3. 合并同一材质的 part（`modular_fort_01` 45 draw → 3 draw）。

---

## 6. 避免运行时卡顿

| 措施 | 做法 |
|---|---|
| 全部在 loading 阶段完成 | `Win32App::Initialize` 里 `renderer_.Init(...)` 之后、进入主循环之前，显示一帧"加载中"（ImGui 或静态文字），再同步加载 |
| IO 顺序化 | 目录遍历 → 按大小排序 → 一次性分配 staging buffer → 连续 `ReadFile`；不要"打开-关闭"上千次 |
| 单次提交 | 所有 `CopyBufferRegion` / `CopyTextureRegion` 记在**一个**命令列表里，`ExecuteCommandLists` 一次 + 一次 fence |
| 不在渲染循环里分配 | 所有 `ComPtr`、`std::vector` 在 Init 期构造完；`DrawScene` 里只做排序（复用 buffer）和设置常量 |
| PSO 预创建 | 所有 PSO（含透明/双面/阴影/后处理 8 个）在 `Pipeline::Init` 里创建完。D3D12 首次用某 PSO 时驱动可能还要做内部编译，第一次进拍照模式会掉帧 |
| 纹理池预分配 | SRV 堆 512 个一次性创建；材质块在加载时按顺序分配，运行时不再 `CreateShaderResourceView` |
| 描述符不做拷贝 | 材质 4 个描述符连续排布，draw 时只传 offset（`02` 文档 5.2） |
| 首帧预热 | Init 末尾做一次"空提交"（提交一个只清屏的命令列表 + fence），把驱动懒初始化提前 |
| 若必须运行时加载 | 后台线程 `cgltf_parse` + 解码 → 主线程只做 `CreateCommittedResource` + 拷贝（2~4 ms/张），并限制"每帧最多上传 2 张"，避免掉帧 |

---

## 7. 骨骼动画：这周不做，理由与替代

### 7.1 结论

**本周不做蒙皮骨骼动画**，保留现有"零骨骼提灯者 + 顶点摆动"，把 RobotExpressive 作为 v2 的试验资产。
原因不是"做不了"，而是**投入产出比在这一周里不划算**：

1. **资产不匹配**：RobotExpressive 是机器人，和"斗篷 + 灯芯 + 光环 + 飘带"的提灯者剪影冲突；
   换角色等于同时改美术方向、判定用的主体包围盒（`GameConfig::subjectHalfExtents`）、以及 HUD 文案。
2. **数据有坑**：该模型有 **752 个 `ACCESSOR_WEIGHTS_NON_NORMALIZED`**（权重和 1.00~1.07），
   蒙皮前必须在 CPU 归一化，否则关节处会"膨胀"。这是一个容易被忽略、排查成本很高的 bug。
3. **管线成本**：需要 ①骨架子集上传（43 关节 × 64 B = 2752 B/帧，超出根常量，必须走 StructuredBuffer 或 CBV）、
   ②第二套 VS（带 `SKINNED` 宏）、③动画采样器（STEP/LINEAR/CUBICSPLINE 三种插值）、
   ④权重归一化与 4 影响裁剪、⑤动画状态机（idle↔walk 交叉淡入）。合计 **2.5~3 人日**，
   会把 PBR/IBL/后处理的调参时间挤没。
4. **画面收益有限**：游戏里角色主要出现在"站立被拍"和"走动"两个状态，程序化摆动 + 呼吸缩放
   已经能给出"活着"的感觉；真正决定质感的是**材质、光照、后处理**。

### 7.2 替代方案（按性价比排序）

**方案 1（推荐，半天）：强化现有程序化角色**

- 现有顶点属性 `sway.x/sway.y` 已在 `Scene.hlsl:45-51` 做正弦摆动，把它升级为：
  - 飘带：双频摆动（`sin(t*1.7) + 0.35*sin(t*4.3)`），振幅随高度衰减；
  - 灯芯球：呼吸缩放 `1 + 0.03*sin(t*2.1)`，配合自发光 `0.65 + 0.15*sin(t*2.1)`；
  - 走动时整体上下起伏 `y += 0.02 * sin(t*8.0) * moveSpeed01`（`moveSpeed01` 从 `SessionSnapshot` 拿速度比例）；
  - 光环：绕 Y 缓慢自转（`Mat4::RotationY(t*0.6)`），比骨骼更符合"悬浮法器"的设定。
- 视觉上"有生命"，代码量 < 100 行，零新依赖。

**方案 2（1 人日）：节点动画驱动道具**

- 灯笼用 `PropInstance` 的 world 矩阵做摆动：`RotationX(0.06*sin(t*1.3))`；
- 火塘的自发光强度用时间函数脉动，配合一个小的自发光面片当"火苗"；
- 这套"节点动画"（TRS 关键帧或纯代码正弦）不需要骨骼、不需要采样器，将来要接 glTF 的
  `animations`（如果某个道具真有节点动画）也只是读 `channel.target.node` 的 TRS。

**方案 3（v2，2.5~3 人日）：完整蒙皮**

真要做时按这个顺序（已踩过的坑都标出来了）：

1. `cgltf` 读 `skins[0].joints`（43 个节点），构建关节索引 → 世界矩阵数组；
2. 每个顶点 `JOINTS_0`/`WEIGHTS_0` 存成 `ubyte4` + `unorm4`（共 8 B），
   **烘焙期做权重归一化与 top-4 裁剪**（顺手解决那 752 个错误）；
3. 骨骼矩阵上传：`StructuredBuffer<float4x3> gBones : register(t8)`，每帧写 43 × 48 B = 2064 B；
   用 `float4x3` 而不是 `float4x4` 省 25% 带宽；
4. 第二套 VS：
   ```hlsl
   float4x3 skin = gBones[JOINTS_0.x] * WEIGHTS_0.x + ...;
   float3 pos = mul(float4(input.position, 1), skin);
   ```
5. 动画采样：按 `sampler.input`（时间）和 `output`（值）在 CPU 侧插值（LINEAR 用 `lerp`，
   `CUBICSPLINE` 用 Hermite），每帧只算 43 个节点，CPU 成本可忽略；
6. 状态机：`Idle`(3.333 s) ↔ `Walking`(0.958 s) 交叉淡入 0.2 s，速度 > 0.1 m/s 时切走。

### 7.3 如果这周一定要"上机器人"

最低成本的做法：**离线烘焙一个静态姿势**（比如 `Idle` 第 0 帧）成 `.lmesh`，当普通静态模型渲染，
零蒙皮代码。缺点是它不会动；优点是不破坏任何管线，还能马上验证"外部角色资产能不能进引擎"。
用 `RobotExpressive × 0.38` 摆到定点光圈旁边当"摄影助手 NPC"，作为彩蛋。

---

## 8. 目录与命名约定（建议写进 README）

```text
assets/
├── models/<asset>/<asset>.lmesh | .lmat | textures/*.dds
├── materials/<id>/<id>_{base,normal,orm}.dds
├── env/moonless_golf_1k.hdr
└── README.md    ← 来源、许可证、烘焙命令（从 01-assets.md 精简）
```

- 全部小写下划线，禁止中文文件名（MSVC 对非 UTF-8 路径的处理容易翻车）。
- `.lmesh` / `.dds` 进 Git（总量约 60~80 MB，可接受）；原始 glTF/JPEG 放 `art_source/` 并加 `.gitignore` 例外，
  或者干脆不进仓库，由 `01-assets.md` 记录下载来源。
- 游戏运行时用 `--assets <dir>` 指定资源根目录，默认 `<exe 目录>/assets`；不要把绝对路径写死
  （`Win32App` 已有 `ExecutableDirectory()`，复用它）。
