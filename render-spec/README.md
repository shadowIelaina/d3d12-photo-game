# 渲染升级方案（提灯者 · D3D12 拍照游戏）

本目录是**调研 + 规格**，不含代码改动。目标：把灰盒原型提升到有质感、可演示的画面，
并给出开发可直接照做的实现规格。

| 文档 | 内容 |
|---|---|
| [01-assets.md](01-assets.md) | 沙箱网络实测、10 个道具 / 1 个角色 / 6 套材质 / 3 张 HDRI 的清单、许可证、校验结果、拿不到项的备选 |
| [02-render-spec.md](02-render-spec.md) | PBR + 法线 + IBL + 阴影 + ACES + Bloom + FXAA 的完整规格：常量布局、堆规划、贴图/mip/sRGB、IBL 预计算、每帧 pass 顺序、要改的文件、HLSL 片段 |
| [03-asset-pipeline.md](03-asset-pipeline.md) | 运行时 cgltf/stb vs 离线烘焙的对比与推荐、数据结构、节点层级、材质映射、坐标系与单位、防卡顿、骨骼动画取舍 |
| [04-risks-and-plan.md](04-risks-and-plan.md) | 工作量（7 人日）、L0~L3 降级路径、12 条风险与兜底、验收清单、与现有架构约束的对照 |
| `tools/` | 本次核查用的三个小脚本：`validate_gltf.js`（Khronos 校验器 + 本地贴图解析）、`asset_check.py`（包围盒/材质/贴图尺寸）、`tex_stats.py`（贴图通道统计，验证 ARM 打包） |

---

## 一、资源就位情况

- 已下载到 **`/home/trae/assets/d3d12-photo-game/`**（团队共享持久盘，不在 Git 仓库内），
  清单与校验记录见 [01-assets.md](01-assets.md) 和 `manifest.md`。
- 规模：**94.8 MB**，`props/` 10 个 glTF（31.8 万三角形、45 张唯一贴图）、
  `characters/RobotExpressive.glb`、`materials/` 6 套 ambientCG、`hdri/` 3 张。
- 许可证：**全部 CC0 1.0**（Poly Haven / ambientCG / three.js 的 RobotExpressive）。
- 校验：10 个道具 **glTF-Validator 0 error**；RobotExpressive 有 752 条
  `ACCESSOR_WEIGHTS_NON_NORMALIZED`（蒙皮前必须归一化，已写进规格）。
- 不可脚本化获取：Kenney（表单下载）、Quaternius（Google Drive）→ 已给人工下载与替代方案。

取用方式（沙箱内）：

```bash
cp -r /home/trae/assets/d3d12-photo-game ./art_source     # 原始 glTF / JPG / HDR
# 建议 art_source/ 不进 Git，运行时资产由 tools/asset_bake 产出到 assets/
```

复跑校验（`01-assets.md` 第 7 节的数字就是这么来的）：

```bash
npm i gltf-validator
node render-spec/tools/validate_gltf.js art_source/props/*/*.gltf          # 逐资产 0 error
python3 -m venv .venv && .venv/bin/pip install pillow
.venv/bin/python render-spec/tools/asset_check.py art_source/props/*/*.gltf # 包围盒/材质/贴图尺寸
.venv/bin/python render-spec/tools/tex_stats.py art_source/props/*/textures/*arm*.jpg  # R=AO G=Rough B=Metal
```

---

## 二、三条核心结论

1. **根常量必须让位给 CBV**。现有 b0(36 float)+b1(24 float)=60 DWORD，已接近 D3D12 的 64 DWORD 上限；
   帧常量要涨到 76 float，只能改 `CBV b0 + 根常量 b1(24) + 根常量 b2(12)`。
   这是 `ARCHITECTURE.md` ADR-5 预留的迁移点，不是推翻设计。
2. **资产走离线烘焙，运行时零第三方依赖**。贴图必须离线 BC7/BC5（否则显存和启动时间都超标），
   既然贴图离线，模型也一并烘焙成 `.lmesh` + `.lmat`；`cgltf` 只出现在 `tools/asset_bake/` 里，
   游戏 exe 的依赖保持 `d3d12/dxgi/d3dcompiler/dbghelp/user32` 不变。
3. **这周不做骨骼动画**。RobotExpressive 是机器人、剪影与"提灯者"冲突，且权重未归一化、
   43 关节需要 StructuredBuffer、要第二套 PSO + 动画采样器，约 2.5~3 人日。
   改用"程序化摆动升级 + 灯笼节点摆动"，把画面预算全部投给材质 / IBL / 后处理。

---

## 三、一周怎么排

| 顺序 | 里程碑 | 人日 | 产出 |
|---|---|---|---|
| 1 | M1 地基（CBV + PbrVertex + PBR 直出） | 1.5 | 白模但受光正确，测试仍全绿 |
| 2 | M2 贴图（texconv + DDS + 材质块 + 法线） | 1.5 | 木/石/金属可辨 |
| 3 | M4 阴影（2048² + PCF） | 0.5 | 有投影 |
| 4 | M5 后处理（HDR + Bloom + ACES + FXAA） | 1.0 | 有辉光、电影感 |
| 5 | M3 IBL（HDR + 3 个 compute + 天空盒） | 1.5 | 金属反射天空 |
| 6 | M6 场景替换 + 调参 + 验收 | 1.0 | 可演示画面 |

建议两人并行：A 做 M2 的离线工具链，B 做 M1→M4→M5→M3；M6 一起调曝光与摆放。
**每个里程碑都能单独演示**，卡住就停在上一档（详见 [04-risks-and-plan.md](04-risks-and-plan.md) 第 2 节）。

---

## 四、开工前必须先对齐的三件事

1. **贴图工具**：能否在美术/构建机上放 `texconv.exe`（DirectXTex 发布的绿色单文件，MIT）。
   不能的话走 WIC 降级（显存 ×4、启动 +2 s），规格里已留分支。
2. **资源根目录**：`assets/` 是进 Git 还是由 `--assets` 指向外部目录（建议后者，避免仓库膨胀）。
3. **接口变更**：`SceneDefinition` 追加 `props` / `environmentMap` / `exposure` 三个字段，
   属于公开数据结构变更，需要同步 `docs/INTERFACES.md` 与场景作者。
