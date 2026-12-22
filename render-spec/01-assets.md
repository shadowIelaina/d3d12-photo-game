# d3d12-photo-game 美术资源清单（manifest）

- 生成时间：2026-12-22（沙箱实测）
- 资源根目录：`/home/trae/assets/d3d12-photo-game/`
- 目标工程：`d3d12-photo-game` / 子工程 `lantern-photographer`（本机检出为仓库根目录，源文件在 `src/`）
- 总占用：**94.8 MB**（props 39.7 MB + materials 44.9 MB + hdri 9.7 MB + characters 0.4 MB）
- 全部资产均为 **CC0 1.0**（Poly Haven / ambientCG / three.js 的 RobotExpressive），可商用、可修改、无需署名；下表仍记录作者，便于答辩与致谢。

---

## 1. 目录结构

```text
/home/trae/assets/d3d12-photo-game/
├── manifest.md                      ← 本文件
├── characters/
│   └── RobotExpressive.glb          ← 0.44 MB，带 idle/walk/run 等 14 段动画
├── props/                           ← 10 个环境道具（glTF 2.0 + 外置贴图）
│   ├── wooden_lantern_01/
│   │   ├── wooden_lantern_01_1k.gltf
│   │   └── textures/*.jpg
│   ├── street_lamp_01/
│   ├── rock_moss_set_01/
│   ├── stone_01/
│   ├── dead_quiver_trunk/
│   ├── tree_stump_01/
│   ├── modular_fort_01/
│   ├── large_iron_gate/
│   ├── wooden_barrels_01/
│   └── stone_fire_pit/
├── materials/                       ← 6 套 PBR 材质（ambientCG 1K JPG）
│   ├── Fabric012/                   ← 布
│   ├── Metal032/                    ← 金属
│   ├── Rock030/                     ← 石
│   ├── Wood051/                     ← 木
│   ├── PavingStones070/             ← 铺石地面
│   └── Ground037/                   ← 泥土/碎石地面
└── hdri/
    ├── moonless_golf_1k.hdr         ← 1024×512，夜景主 HDRI
    ├── moonless_golf_2k.hdr         ← 2048×1024，高质量备用
    └── satara_night_no_lamps_1k.hdr ← 1024×512，备选夜景（星空更亮）
```

---

## 2. 沙箱网络实测（决定"哪些源可用"）

测试方式：`curl -sSL -A "Mozilla/5.0" --max-time 25`，逐条记录 HTTP 状态码与实际字节数。

| 来源 | 测试 URL | 结果 | 结论 |
|---|---|---|---|
| Kenney | `https://kenney.nl/assets` | 无 UA → **403**；带浏览器 UA → **200**（22 KB） | 页面可读；**下载入口是表单/POST**，`…/nature-kit.zip` 直链返回 HTML 而非 zip，自动化不可靠 |
| Quaternius | `https://quaternius.com/` | **200**（82 KB） | 页面可读；下载按钮跳 **Google Drive 文件夹**（`drive.google.com/drive/folders/…`），需人工点选，不适合脚本 |
| Poly Haven 站点 | `https://polyhaven.com` | **200** | 可用 |
| Poly Haven API | `https://api.polyhaven.com/assets?t=models` | **200**（522 个模型 / 1005 张 HDRI） | 可用；**必须带 UA**，默认 `Python-urllib` 会 403 |
| Poly Haven 直链 | `https://dl.polyhaven.org/file/...` | **200**（逐个文件实测见下） | 可用，支持直链下载 |
| ambientCG | `https://ambientcg.com` | **200** | 可用 |
| ambientCG 直链 | `https://ambientcg.com/get?file=Fabric012_2K-JPG.zip` | **200**，21.3 MB | 可用，`/get?file=` 稳定 |
| Khronos glTF-Sample-Assets（raw） | `…/glTF-Sample-Assets/main/README.md` | **200** | 可用 |
| Khronos 样例模型（raw） | `…/Models/Lantern/glTF-Binary/Lantern.glb` | **200**，9.56 MB | 可用 |
| GitHub raw | `https://raw.githubusercontent.com/mrdoob/…` | **200** | 可用（首选 CDN 路径） |
| GitHub API | `https://api.github.com/...` | **403**（约 279 B 限流响应），`/rate_limit` 200 | API 易限流；**改用 raw / codeload** |
| GitHub codeload（整仓 tar.gz） | `…/glTF-Sample-Assets/tar.gz/refs/heads/main` | **200**，**416 MB** | 可用但过大，不推荐整仓拉取 |
| three.js examples | `https://threejs.org/examples/models/gltf/RobotExpressive/RobotExpressive.glb` | **200**，464 KB | 可用 |
| three.js 大模型 | `…/models/gltf/Xbot.glb` | **200 但 25 s 超时**（2.27/2.93 MB） | 大文件慢，建议改用 raw.githubusercontent |
| jsDelivr | `https://cdn.jsdelivr.net` | **301** | 可用（跟随重定向） |
| dl.polyhaven.org 根路径 | `https://dl.polyhaven.org` | **521** | 根路径无意义，直接取文件 URL 正常 |

**一句话结论**：Poly Haven（API + dl 直链）、ambientCG（`/get?file=`）、GitHub raw、three.js examples 四个源完全可脚本化；Kenney 与 Quaternius 页面可访问但下载入口需要人工/表单，本轮不作为主来源，作为备选。

---

## 3. 角色：RobotExpressive（CC0）

| 项 | 值 |
|---|---|
| 文件 | `characters/RobotExpressive.glb` |
| 大小 | 463,988 B（0.44 MB，单文件 GLB，贴图内嵌为顶点色/材质因子，**无图片**） |
| 来源 | `https://raw.githubusercontent.com/mrdoob/three.js/dev/examples/models/gltf/RobotExpressive/RobotExpressive.glb` |
| 许可证 | **CC0 1.0**（作者 Tomás Laulhé / Quaternius，Don McCurdy 修改，见 three.js 仓库同目录 `README.md`） |
| 结构 | 74 nodes / 14 meshes / 3 materials / **2 skins × 43 joints** / 14 animations / 3,237 三角形 |
| 动画 | `Idle 3.333s`、`Walking 0.958s`、`Running 0.958s`、`Dance`、`Jump`、`Punch`、`Wave`、`Yes`、`No`、`ThumbsUp`、`Sitting`、`Standing`、`Death`、`WalkJump` |
| 包围盒 | 6.62 × 4.60 × 3.12（glTF 单位=米，需缩放 **0.38** 才等于工程里 1.75 m 高的角色） |
| 注意 | ①校验器报 **752 个 `ACCESSOR_WEIGHTS_NON_NORMALIZED`**（FBX2glTF 导出的蒙皮权重和 1.00~1.07），蒙皮时必须 `w /= dot(w,1)`；②无 TEXCOORD，无法做法线贴图；③无 TANGENT |

> 美术方向提示：这是一个"机器人"，和现在"提灯者（斗篷 + 灯芯 + 光环 + 飘带）"的剪影不同。建议**本周不改角色**（见 `03-asset-pipeline.md` 第 6 节），把它作为 v2 骨骼动画的试验资产。

---

## 4. 环境道具（10 个，全部 Poly Haven CC0，1K 贴图 glTF）

来源规则：`https://polyhaven.com/a/<asset>`；贴图与 glTF 直链由 `https://api.polyhaven.com/files/<asset>` 给出（`gltf.1k.gltf.url` + `include`）。

| # | 资产 | 文件 | 大小 | 三角形 | draw call | 材质 | 贴图 | 包围盒 (m) | 作者 | 用途 |
|---|---|---|---|---|---|---|---|---|---|---|
| 1 | wooden_lantern_01 | `wooden_lantern_01_1k.gltf` | 3.59 MB | 8,321 | 5 | 2 | 6 | 0.22 × 0.53 × 0.23 | James Ray Cock | **主角灯笼**（木框 + 玻璃罩，玻璃为 BLEND） |
| 2 | street_lamp_01 | `street_lamp_01_1k.gltf` | 2.07 MB | 30,610 | 3 | 3 | 4 | 0.70 × 3.87 × 0.39 | Josh Dean | 场景灯柱，夜景主光源的视觉锚点 |
| 3 | rock_moss_set_01 | `rock_moss_set_01_1k.gltf` | 1.85 MB | 63,127 | 6 | 1 | 3 | 8.00 × 1.77 × 6.95 | Kless Gyzen | 苔藓岩石组，中景层次 |
| 4 | stone_01 | `stone_01_1k.gltf` | 3.55 MB | 53,520 | 1 | 1 | 3 | 0.15 × 0.07 × 0.09 | Dario Barresi / Rico Cilliers | 碎石点缀（**原尺寸 15 cm，需缩放 8~15 倍**） |
| 5 | dead_quiver_trunk | `dead_quiver_trunk_1k.gltf` | 2.17 MB | 17,978 | 1 | 1 | 3 | 0.31 × 1.99 × 0.27 | James Ray Cock 等 | 枯树干，剪影/遮挡物 |
| 6 | tree_stump_01 | `tree_stump_01_1k.gltf` | 3.76 MB | 41,046 | 1 | 1 | 3 | 1.43 × 0.57 × 1.59 | Rob Tuytel | 树桩，近景坐具/台座 |
| 7 | modular_fort_01 | `modular_fort_01_1k.gltf` | 10.15 MB | 28,218 | **45** | 3 | 9 | 42.67 × 13.67 × 71.38 | Rico Cilliers | **废墟墙体套件**：22 个 node，需按 node 拆成零件使用 |
| 8 | large_iron_gate | `large_iron_gate_1k.gltf` | 2.98 MB | 38,140 | 4 | 1 | 3 | 2.95 × 2.93 × 0.10 | Josh Dean | 铁门，背景墙/取景框 |
| 9 | wooden_barrels_01 | `wooden_barrels_01_1k.gltf` | 7.14 MB | 33,142 | 19 | 3 | 9 | 4.44 × 0.96 × 3.34 | James Ray Cock | 木桶组，可拆开当散件 |
| 10 | stone_fire_pit | `stone_fire_pit_1k.gltf` | 2.42 MB | 3,887 | 1 | 1 | 3 | 1.45 × 0.39 × 1.43 | Sebastian Platen | 石火塘，可放自发光火堆 |

合计：**10 个道具 / 39.7 MB / 45 张唯一贴图（1024×1024 JPEG）**。
draw call 合计 86，但**按材质合并后**（7、9 各 3 个材质）可降到 10~14 个。

---

## 5. PBR 材质（6 套，ambientCG CC0，1K JPG）

| 资产 | 目录 | 大小 | 提供贴图 | 用途 | 来源 |
|---|---|---|---|---|---|
| Fabric012 | `materials/Fabric012/` | 7.2 MB | Color / NormalGL / NormalDX / Roughness / Opacity / Displacement | 布：斗篷、旗帜、帷幕 | `https://ambientcg.com/get?file=Fabric012_1K-JPG.zip` |
| Metal032 | `materials/Metal032/` | 3.6 MB | Color / NormalGL / NormalDX / Roughness / Metalness | 金属：铁门、灯笼框、提灯环 | `…?file=Metal032_1K-JPG.zip` |
| Rock030 | `materials/Rock030/` | 9.3 MB | Color / NormalGL / NormalDX / Roughness / AO | 石：地台、方柱、废墟墙 | `…?file=Rock030_1K-JPG.zip` |
| Wood051 | `materials/Wood051/` | 6.5 MB | Color / NormalGL / NormalDX / Roughness | 木：木箱、木桶、栈道 | `…?file=Wood051_1K-JPG.zip` |
| PavingStones070 | `materials/PavingStones070/` | 8.7 MB | Color / NormalGL / NormalDX / Roughness / AO | 铺石地面（主地台） | `…?file=PavingStones070_1K-JPG.zip` |
| Ground037 | `materials/Ground037/` | 11.0 MB | Color / NormalGL / NormalDX / Roughness / AO | 泥土/碎石地面（外围） | `…?file=Ground037_1K-JPG.zip` |

**实测到的两个坑（写进规格里了）**：

1. ambientCG 的 Roughness / Metalness / AO 都是**单通道灰度图**（RGB 三通道数值相同），运行时要打包成一张 `ORM`（R=AO, G=Rough, B=Metal）才能省采样和显存；Fabric012 没有 Metalness、Metal032 没有 AO，缺失通道按常量 0/1 补。
2. 提供的是 `NormalGL`（Y+ 向上）与 `NormalDX`（Y- 向上）两份，**D3D12 一律用 NormalDX**，或采样时 `n.y = -n.y`（Poly Haven 的 glTF 只给 GL 版，必须转换）。

许可证：ambientCG 全站 CC0 1.0（作者 Lennart Demes），页面 `https://ambientcg.com/view?id=<ID>`。

---

## 6. HDRI（Poly Haven CC0）

| 文件 | 分辨率 | 大小 | 来源 | 用途 |
|---|---|---|---|---|
| `hdri/moonless_golf_1k.hdr` | 1024 × 512（RLE RGBE） | 1.67 MB | `https://dl.polyhaven.org/file/ph-assets/HDRIs/hdr/1k/moonless_golf_1k.hdr` | **主用**：无月夜的弱月光 + 星空，正好让灯笼成为唯一暖光源 |
| `hdri/moonless_golf_2k.hdr` | 2048 × 1024 | 6.69 MB | `…/hdr/2k/moonless_golf_2k.hdr` | 高质量备用（给答辩截图/宣传图） |
| `hdri/satara_night_no_lamps_1k.hdr` | 1024 × 512 | 1.86 MB | `…/hdr/1k/satara_night_no_lamps_1k.hdr` | 备选：星空更亮、银河可见，适合更"浪漫"的色调 |

- 作者：Greg Zaal；页面 `https://polyhaven.com/a/moonless_golf`、`https://polyhaven.com/a/satara_night_no_lamps`；许可证 **CC0**。
- 技术要点：Radiance `.hdr`（`32-bit_rle_rgbe`，GAMMA=1，非 sRGB），运行时解码成 `R16G16B16A16_FLOAT` 等距柱状图，再由 GPU 预过滤成 cubemap。
- **程序化天空替代方案**（下载不到或在无网机器上答辩时用）：不依赖任何文件，用 12 行 HLSL 生成"夜空渐变 + 星点 + 月盘"到 cubemap，再走同一套 IBL 预计算。公式与参数见 `02-render-spec.md` 第 6.4 节。

---

## 7. 校验记录（可复现）

工具：`node gltf-validator`（Khronos 官方校验器 2.0.0-dev.3.x）+ 自写 GLB 结构检查 + Pillow 通道统计。

```text
校验命令（示例）
  node validate_gltf.js props/wooden_lantern_01/wooden_lantern_01_1k.gltf
  （externalResourceFunction 从磁盘读 textures/*.jpg，缺失会报错）
```

| 资产 | 校验结果 | 备注 |
|---|---|---|
| 10 个道具 | **errors = 0**，仅 `MESH_PRIMITIVE_GENERATED_TANGENT_SPACE` 警告 | 警告含义：材质用了法线贴图但网格没给 TANGENT → **必须运行时或离线生成切线** |
| RobotExpressive.glb | errors = 752，全部是 `ACCESSOR_WEIGHTS_NON_NORMALIZED` | 权重和 1.00~1.07；四个警告是 skinned mesh 非根节点（正常） |
| 全部 JPG | 1024×1024，RGB，JPEG 基线 | 可直接 `LoadFromWICFile` / texconv |
| ARM 通道（木灯笼） | R 均值 126 / G 190 / B 56 | 证明 **R=AO、G=Roughness、B=Metallic** 的打包约定 |
| rock_moss_set_01 | 只有 `rough_1k.jpg`（灰度），材质 `metallicFactor = 0` | 没有金属通道，B 通道是垃圾值，**必须靠 metallicFactor=0 压掉** |
| 3 张 HDR | 头部 `#?RADIANCE / FORMAT=32-bit_rle_rgbe`，`-Y 512 +X 1024` | 等距柱状投影，1k=1024×512，2k=2048×1024 |
| 所有 glTF 的 `images[].uri` | 全部命中磁盘文件 | 无缺图 |

**额外发现（影响实现）**：
- 所有道具的材质 `doubleSided = true`（除铁门）→ 渲染时不能全局背面剔除，否则墙体会缺面。
- `street_lamp_01` 的 `images[3]` 与 `images[1]` 是同一张 diff（URI 相同），按路径去重后 45 张 → 61 张声明缩到 45 张。
- `modular_fort_01` 有 `TEXCOORD_1`（第二套 UV，原本给烘焙用），PBR 管线只取 TEXCOORD_0。
- 所有道具无 `extensionsUsed`，无 Draco / KTX2 / 稀疏访问器，**cgltf + 自写解码足够**。

---

## 8. 拿不到 / 主动放弃的，以及备选

| 项 | 情况 | 备选 |
|---|---|---|
| Kenney Nature Kit（低多边形树/石，和机器人风格最搭） | 页面需带 UA 才能 200；下载按钮是表单提交，脚本拿到的是 HTML | ①人工在浏览器下载 `nature-kit.zip` 放到 `props/`；②用 itch.io 镜像 `https://kenney.itch.io/nature-kit`（同样需人工）；③**当前用 Poly Haven 写实资产顶替**（已下载） |
| Quaternius 的 stylized 角色/道具包 | 下载走 Google Drive 文件夹，无法直链 | ①人工下载；②直接复用已下载的 RobotExpressive（同为 Quaternius 风格）；③Khronos Sample Assets 里的 `CesiumMan`/`Lantern` 作技术验证 |
| Poly Haven `tree_small_02` | **已下载后剔除**：`.bin` 95 MB（百万级三角形），不适合当道具 | 用 `dead_quiver_trunk` + `tree_stump_01` 替代；需要真树时建议人工下 Kenney/Quaternius 低模 |
| 高精度废墟/城堡套件（Quaternius Ultimate Modular Ruins） | 同上（Drive） | `modular_fort_01`（已下载，22 个 node 可拼墙）+ `large_iron_gate` 覆盖"废墟感" |
| 1024 以上分辨率的道具贴图 | 已确认 Poly Haven 提供 2k/4k/8k，脚本只拉了 1k（显存/体积考虑） | 需要特写时把 URL 里的 `1k` 换成 `2k` 重下即可，命名规则一致 |

---

## 9. 致谢（CC0 不强制，答辩建议列）

- Poly Haven（Greg Zaal / James Ray Cock / Josh Dean / Rob Tuytel / Rico Cilliers / Kless Gyzen / Dario Barresi / Sebastian Platen）— CC0
- ambientCG（Lennart Demes）— CC0
- RobotExpressive：Tomás Laulhé（Quaternius），Don McCurdy 修改 — CC0
