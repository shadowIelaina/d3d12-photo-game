# 风险、工作量与降级路径

> 结论先行：整条升级链约 **7 人日**（单人一周偏紧，建议两人并行：一人 M1/M2 资产，一人 M3/M4/M5 渲染）。
> 按 L1→L3 三档交付，**任何一档都能独立演示**，卡住就停在上一档，不阻塞答辩。

---

## 1. 工作量估计（人日，不含沟通与评审）

| 里程碑 | 内容 | 人日 | 依赖 | 可独立演示 |
|---|---|---|---|---|
| M1 地基 | 新 `FrameConstants`(CBV) + `PbrVertex` + PBR 直出 + 多 PSO/根签名 | 1.5 | 无 | ✅ 白模但受光正确 |
| M2 贴图 | 离线 texconv + `TextureLoader`(DDS) + 材质块 + 法线贴图 | 1.5 | M1 | ✅ 木纹/石纹可辨 |
| M3 IBL | HDR 解码 + equirect→cube + GGX 预过滤 + irradiance + 天空盒 | 1.5 | M2（贴图格式先定） | ✅ 关灯也有环境光 |
| M4 阴影 | 2048² 阴影图 + PCF + 光源矩阵 | 0.5 | M1 | ✅ 有投影 |
| M5 后处理 | HDR RT + Bloom 5 级 + ACES + FXAA | 1.0 | M1 | ✅ 高光泛光 |
| M6 场景 | 按 `02` 文档第 13 节替换灰盒 + 曝光/雾/光照调参 + 验收 | 1.0 | M2~M5 | ✅ 最终画面 |
| **合计** | | **7.0** | | |

建议并行方式：

- 人 A（资产/工具）：M2 的离线 texconv 脚本 + ORM 打包 + `asset_bake`（`03` 文档第 2 节）→ 与 M1 无冲突；
- 人 B（渲染）：M1 → M4 → M5 → M3；
- M6 两人一起做，避免"各调各的曝光"。

---

## 2. 降级路径（按"能演示"分级，随时可停）

| 档位 | 包含 | 画面水平 | 触发降级的条件 |
|---|---|---|---|
| **L0 现状** | 纯色 + 方向光 + 边缘光 + 雾 | 灰盒 | 全部失败 |
| **L1 最低可演示** | M1 + M2（PBR + 贴图 + 法线） | 木/石/金属有材质，暖色灯笼自发光 | IBL 或后处理任一卡住 |
| **L2 推荐** | L1 + M5（HDR + Bloom + ACES + FXAA） | 有辉光、有电影感，暗部不糊 | IBL 卡住时用"单色环境光 + SH"顶替 |
| **L3 完整** | L2 + M3（IBL）+ M4（阴影） | 金属反射天空、投影与光斑 | — |

每档的开关都做成 `GameConfig` 字段或命令行参数（`--no-ibl`、`--no-shadow`、`--no-post`），
答辩时可以现场对比"逐层打开"，这本身就是加分项。

具体降级手法：

| 卡在哪 | 降级做法 |
|---|---|
| texconv 不可用（Linux 上跑不了） | 贴图先用 WIC 解码 + 未压缩 `R8G8B8A8`（显存 ×4），代码路径不变，仅 `TextureLoader` 内部分支 |
| BC7 压缩后有色带 | 换 `BC7_UNORM_SRGB` 的 `-pow2` / 提高 `-f BC6H` 不适用；先退回未压缩排查是不是压缩问题 |
| IBL compute 写不出来 | 用**常量环境光**（`skyColor * 0.35`）代替 irradiance，高光用 `EnvBRDFApprox` + 固定 `F0`；画面掉一档但不黑 |
| 预过滤 cube 的 mip 采样发黑 | 检查 UAV 是否只绑了 mip0、`SampleLevel` 的 mip 是否超出 `MipLevels-1`；临时改成只采 mip0 |
| 阴影 acne 严重 | 加大 `normalBias`（0.02 → 0.05）、`SlopeScaledDepthBias`（1.5 → 3.0），或临时关阴影（`gShadowParams.z = 0`） |
| FXAA 把 UI 也糊了 | FXAA 必须在 ImGui 之前、只处理 3D LDR RT；确认 ImGui 在 FXAA 之后画 |
| 帧率不到 50 | 先关 Bloom 的 2 个最小 mip、贴图降到 512、`rock_moss_set_01` 减面 |
| 一周做不完 | 交付 L1 + M4（阴影），IBL 用程序化天空 + 常量辐照度，Bloom 只做 3 级 |

---

## 3. 风险清单

| # | 风险 | 概率 | 影响 | 预防 | 兜底 |
|---|---|---|---|---|---|
| R1 | **根常量超限**：想把新字段继续塞 b0/b1，编译或运行直接失败 | 高 | 阻塞 M1 | 按 `02` 文档 3.1 改成 CBV；`static_assert` 锁尺寸 | 保留旧 `Scene.hlsl` 路径，一键回退 |
| R2 | **HLSL 与 C++ 常量错位**（少一个 float、顺序不同）→ 花屏/矩阵错乱 | 高 | 画面全黑或几何乱飞 | 常量结构体只在 `D3D12Common.h` 定义一次；HLSL 用 `Common.hlsli`；两边都写 `static_assert`/注释标注 offset；用"只输出 UV"的调试 PS 验证 | 用 RenderDoc 抓一帧看常量 |
| R3 | **描述符堆冲突**：纹理占了 ImGui 字体的槽 → HUD 全黑 | 中 | 演示时没有 UI | `0..15` 保留给 ImGui，`nextSrvIndex_` 加上限断言；`02` 文档 5.2 的表 | 把字体 SRV 固定到 index 0 并 `CopyDescriptors` 复制 |
| R4 | **法线贴图方向反了**（GL/DX 或切线手性） | 高 | 看着"塑料/凹陷"，很难自查 | 统一 shader 里 `tn.y = -tn.y`；用一面墙验证；烘焙期固定切线手性 | 临时关法线贴图（`flags &= ~MAT_NORMAL_TEX`），退回纯几何法线 |
| R5 | **右手 → 左手绕序搞反**，单面物体（铁门）整面消失 | 中 | 局部缺面 | 第一版 `CULL_NONE` + `SV_IsFrontFace` 翻法线；最后再开 `CULL_BACK` | 永久 `CULL_NONE`（性能损失 < 1 ms） |
| R6 | **IBL compute 的 UAV 格式不支持** | 低 | IBL 起不来 | `R16G16B16A16_FLOAT` 在 FL11_0 支持 typed UAV；创建时检查 `CheckFeatureSupport` | 退回 `R11G11B10_FLOAT` 或常量环境光 |
| R7 | **透明排序错误**导致玻璃发黑/发光异常 | 中 | 灯笼玻璃观感差 | 透明队列按距离降序；玻璃单独 PSO（深度只读、预乘 alpha） | 直接把玻璃 `alphaMode` 当不透明（`baseColor.a=1`），损失一点通透感 |
| R8 | **启动时间变长**（45 张 DDS + 30 万顶点） | 低 | 感知差 | 单次提交 + 一次 fence；预算 < 150 ms | 显示"加载中"一帧，或把远景道具延后加载 |
| R9 | **角色资产不匹配**（机器人 vs 提灯者） | 高 | 美术方向混乱 | 本周不动角色（`03` 文档第 7 节），只升级材质 | 用 `RobotExpressive × 0.38` 当 NPC/彩蛋 |
| R10 | **ImGui 在 FXAA 之后画导致 UI 被锐化** | 中 | 文字发毛 | pass 顺序固定：FXAA → ImGui（`02` 文档第 9 节） | FXAA 改为只对 3D 区域做（用 stencil 裁 UI 区） |
| R11 | **显存超预算**（4K 贴图/未压缩） | 低 | 低端机掉帧 | 只用 1K + BC；`PavingStones070` 若太大换 512 | 贴图按距离分组，远景 512 |
| R12 | **D3D12 调试层报错**（barrier 状态不匹配） | 中 | 偶发设备移除 | 每个 pass 前后统一 `TransitionBarrier` 辅助函数；**Debug 构建必须开调试层跑一遍** | Release 下调试层不启用，先演示 Release |

> R2 和 R3 是"最容易发生、最难排查"的两条，建议在 M1 阶段就写好调试工具：
> ①打印每个 pass 的 RT 格式/尺寸；②一个"只画描述符表内容"的调试 PS（输出 UV 或法线）；
> ③把 `FrameConstants` 的 `sizeof` 和每个字段 `offsetof` 打一条日志。

---

## 4. 验收清单（做完逐条打勾）

### 4.1 构建与回归

- [ ] `cmake --build build --config Release` 通过，无新增警告（`/W4`）
- [ ] Linux 下 `ctest` 全绿（`lantern_logic_tests` 不受渲染改动影响，`MeshBuilder`/`MeshVertex` 未改）
- [ ] Debug 构建开启 D3D12 调试层运行 60 s，输出窗口无 `ERROR`/`WARNING`（尤其 barrier 与描述符）
- [ ] 连续缩放窗口 10 次（`WM_SIZE`）不崩、不拉伸、不黑屏（HDR/LDR/Bloom/阴影图都要跟着重建）

### 4.2 画面（对照 `02` 文档第 13 节）

- [ ] 木灯笼：木纹清晰、法线有凹凸、玻璃半透、内部暖光外溢
- [ ] 石/砖地面：法线与粗糙度可见，近处不糊、远处不闪
- [ ] 铁门：金属感（有天空反射），不是"灰塑料"
- [ ] 方向光投影：道具与角色有影子，移动时影子跟手，无 acne / peter-panning
- [ ] 灯笼高光有柔和 Bloom，暗部（阴影内）仍能看清轮廓
- [ ] 边缘无锯齿（FXAA 生效）；HUD 文字清晰（未被 FXAA 处理）
- [ ] 关闭 IBL 开关后画面明显变"平" → 证明 IBL 真的在工作
- [ ] 关闭 Bloom 后高光变成硬边 → 证明 Bloom 真的在工作

### 4.3 性能

- [ ] 1080p 稳定 60 fps（`vsync` 打开时 `Present` 不超时）
- [ ] 阴影 pass / 主 pass / 后处理 的 GPU 时间可用查询统计（建议加 D3D12 timestamp query，非必需）
- [ ] 显存占用 < 400 MB（任务管理器"专用 GPU 内存"观察）
- [ ] 启动到首帧 < 2 s

### 4.4 工程规范

- [ ] 新增文件都进了 `CMakeLists.txt`，`POST_BUILD` 把 `shaders/` 与 `assets/` 拷到输出目录
- [ ] 资源路径可配置（`--assets`），不写死绝对路径
- [ ] `docs/INTERFACES.md` 补充 `SceneDefinition::props` 字段说明（接口变更必须同步）
- [ ] 代码注释中文、错误路径统一走 `ThrowIfFailed`（沿用现有风格）
- [ ] 未提交 `art_source/`、`build/`、`.dds` 中间产物之外的临时文件

---

## 5. 与现有架构约束的对照（评审用）

| 约束（`docs/ARCHITECTURE.md`） | 本规格是否遵守 | 说明 |
|---|---|---|
| core 层不含 `<windows.h>` / `<d3d12.h>` | ✅ | `SceneTypes.h` 只加纯数据 `PropPlacement`；`OrthoLH` 等工具放渲染层 |
| 渲染层只读 `SessionSnapshot` | ✅ | 所有新增内容都从 `snapshot` + `SceneDefinition` 读 |
| 根常量 64 DWORD 上限 | ✅ | b0 改 CBV，b1 保持 24 DWORD，b2 后处理 12 DWORD（合计 36） |
| 单一 HLSL / 单 PSO 的简化 | ⚠️ 有意突破 | 拆成 3 根签名 + 8 PSO，理由：材质/透明/阴影/后处理的状态差异无法用常量区分；PSO 在 Init 期全部创建，无运行时编译 |
| 行主序 + 行向量 | ✅ | 所有新矩阵沿用 `Mat4`，HLSL 保持 `row_major` + `mul(v, M)` |
| 左手系、米、NDC [0,1] | ✅ | 镜像 Z 转换 glTF；`PerspectiveLH` 不变 |
| 四人并行、接口稳定 | ✅ | 新增的只有 `SceneDefinition::props`（追加字段，不改旧字段），渲染层新文件互不干扰 |
