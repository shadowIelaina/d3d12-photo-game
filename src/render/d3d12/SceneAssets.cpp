// =============================================================================
// SceneAssets.cpp —— .lmesh / .lmat 读取与 GPU 上传
// =============================================================================
#if defined(_WIN32)

#include "SceneAssets.h"

#include <cstdio>
#include <cstring>
#include <fstream>
#include <sstream>

namespace lantern {
namespace gfx {
namespace {

constexpr UINT kPartDescBytes = 104;  // name[64] + 4+4+4 + 6*4 + 4
constexpr UINT kLmeshHeaderBytes = 48;

UINT ReadU32(const std::vector<uint8_t>& bytes, size_t offset) {
    if (offset + 4 > bytes.size()) return 0;
    return static_cast<UINT>(bytes[offset]) | (static_cast<UINT>(bytes[offset + 1]) << 8) |
           (static_cast<UINT>(bytes[offset + 2]) << 16) |
           (static_cast<UINT>(bytes[offset + 3]) << 24);
}

float ReadF32(const std::vector<uint8_t>& bytes, size_t offset) {
    float value = 0.0f;
    if (offset + 4 <= bytes.size()) {
        std::memcpy(&value, bytes.data() + offset, 4);
    }
    return value;
}

bool ReadFileBytes(const std::string& path, std::vector<uint8_t>& out) {
    std::ifstream file(path.c_str(), std::ios::binary);
    if (!file) return false;
    file.seekg(0, std::ios::end);
    const std::streamoff size = file.tellg();
    if (size <= 0) return false;
    file.seekg(0, std::ios::beg);
    out.resize(static_cast<size_t>(size));
    file.read(reinterpret_cast<char*>(out.data()), size);
    return file.good() || file.eof();
}

PbrVertex ReadVertex(const std::vector<uint8_t>& bytes, size_t offset) {
    PbrVertex v{};
    v.position = Vec3(ReadF32(bytes, offset + 0), ReadF32(bytes, offset + 4),
                      ReadF32(bytes, offset + 8));
    v.normal = Vec3(ReadF32(bytes, offset + 12), ReadF32(bytes, offset + 16),
                    ReadF32(bytes, offset + 20));
    v.tangent[0] = ReadF32(bytes, offset + 24);
    v.tangent[1] = ReadF32(bytes, offset + 28);
    v.tangent[2] = ReadF32(bytes, offset + 32);
    v.tangent[3] = ReadF32(bytes, offset + 36);
    v.uv = Vec2(ReadF32(bytes, offset + 40), ReadF32(bytes, offset + 44));
    v.color = Vec3(ReadF32(bytes, offset + 48), ReadF32(bytes, offset + 52),
                   ReadF32(bytes, offset + 56));
    v.sway = Vec2(ReadF32(bytes, offset + 60), ReadF32(bytes, offset + 64));
    return v;
}

std::string Trim(const std::string& text) {
    size_t begin = 0;
    while (begin < text.size() && (text[begin] == ' ' || text[begin] == '\t' || text[begin] == '\r')) {
        ++begin;
    }
    size_t end = text.size();
    while (end > begin && (text[end - 1] == ' ' || text[end - 1] == '\t' || text[end - 1] == '\r')) {
        --end;
    }
    return text.substr(begin, end - begin);
}

} // namespace

void SceneAssets::Init(GfxDevice& gfx, TextureLoader& textures, MaterialTable& materials,
                       const std::string& assetsRoot) {
    gfx_ = &gfx;
    textures_ = &textures;
    materials_ = &materials;
    root_ = assetsRoot;
    meshBytes_ = 0;
    totalTriangles_ = 0;
    models_.clear();
    log::Info("场景资产：资源根目录 %s（.lmesh/.lmat/.dds 由 tools/asset_bake 离线生成）",
              root_.c_str());
}

void SceneAssets::Shutdown() {
    for (auto& model : models_) {
        model->mesh.Reset();
    }
    models_.clear();
    meshBytes_ = 0;
    totalTriangles_ = 0;
}

const ModelAsset* SceneAssets::Find(const std::string& modelName) const {
    for (const auto& model : models_) {
        if (model->name == modelName) return model.get();
    }
    return nullptr;
}

const ModelAsset* SceneAssets::Load(GfxDevice& gfx, const std::string& modelName) {
    if (const ModelAsset* cached = Find(modelName)) return cached;
    if (gfx_ == nullptr) return nullptr;

    auto model = std::make_unique<ModelAsset>();
    model->name = modelName;
    const std::string meshPath = root_ + "\\models\\" + modelName + "\\" + modelName + ".lmesh";
    log::Info("开始加载模型：%s（.lmesh：%s）", modelName.c_str(), meshPath.c_str());
    if (!LoadLmesh(gfx, meshPath, *model)) {
        log::Warn("模型不可用：%s（该实例回退为灰盒方块）", meshPath.c_str());
        return nullptr;
    }

    const std::string matPath = root_ + "\\models\\" + modelName + "\\" + modelName + ".lmat";
    std::vector<MaterialDesc> descs;
    if (!LoadLmat(matPath, descs) || descs.empty()) {
        log::Warn("材质表不可用：%s（整体退默认材质）", matPath.c_str());
        MaterialDesc fallback;
        fallback.name = modelName;
        fallback.roughness = 0.85f;
        descs.push_back(fallback);
    }

    // 材质贴图路径是相对模型目录的（"textures/xxx.dds"），这里统一加前缀
    for (MaterialDesc& desc : descs) {
        auto prefix = [&](std::string& path) {
            if (!path.empty()) {
                path = "models/" + modelName + "/" + path;
            }
        };
        prefix(desc.baseColorTex);
        prefix(desc.normalTex);
        prefix(desc.ormTex);
        prefix(desc.emissiveTex);
        model->materials.push_back(materials_->Create(gfx, *textures_, desc));
    }

    meshBytes_ += model->vertexBytes + model->indexBytes;
    for (const MeshPart& part : model->parts) {
        totalTriangles_ += part.indexCount / 3;
    }
    log::Info("模型加载完成：%s（%zu 个 part，%zu 个材质，%u 三角形）", modelName.c_str(),
              model->parts.size(), model->materials.size(), totalTriangles_);
    models_.push_back(std::move(model));
    return models_.back().get();
}

bool SceneAssets::LoadLmesh(GfxDevice& gfx, const std::string& path, ModelAsset& out) {
    std::vector<uint8_t> bytes;
    if (!ReadFileBytes(path, bytes)) {
        log::Warn("找不到 .lmesh：%s", path.c_str());
        return false;
    }
    if (bytes.size() < kLmeshHeaderBytes || std::memcmp(bytes.data(), "LMSH", 4) != 0) {
        log::Warn(".lmesh 头部非法（缺少 LMSH）：%s", path.c_str());
        return false;
    }
    const UINT version = ReadU32(bytes, 4);
    const UINT partCount = ReadU32(bytes, 8);
    const UINT vertexCount = ReadU32(bytes, 12);
    const UINT indexCount = ReadU32(bytes, 16);
    out.bounds = Aabb(Vec3(ReadF32(bytes, 20), ReadF32(bytes, 24), ReadF32(bytes, 28)),
                      Vec3(ReadF32(bytes, 32), ReadF32(bytes, 36), ReadF32(bytes, 40)));
    const UINT materialCount = ReadU32(bytes, 44);

    if (version != 1 || partCount == 0 || vertexCount == 0 || indexCount == 0) {
        log::Warn(".lmesh 字段异常（version=%u，part=%u，vertex=%u，index=%u）：%s", version,
                  partCount, vertexCount, indexCount, path.c_str());
        return false;
    }
    const size_t expected = static_cast<size_t>(kLmeshHeaderBytes) +
                            static_cast<size_t>(partCount) * kPartDescBytes +
                            static_cast<size_t>(vertexCount) * sizeof(PbrVertex) +
                            static_cast<size_t>(indexCount) * 4;
    log::Info("  .lmesh 头部：version %u，%u part，%u 顶点（%u B/顶点），%u 索引，文件 %zu 字节，"
              "按头部算应为 %zu 字节",
              version, partCount, vertexCount, static_cast<UINT>(sizeof(PbrVertex)), indexCount,
              bytes.size(), expected);
    if (bytes.size() != expected) {
        log::Error("网格校验失败，跳过该资产：%s（.lmesh 尺寸不匹配：期望 %zu 字节，实际 %zu）",
                   path.c_str(), expected, bytes.size());
        return false;
    }

    out.parts.clear();
    out.parts.reserve(partCount);
    for (UINT i = 0; i < partCount; ++i) {
        const size_t base = kLmeshHeaderBytes + static_cast<size_t>(i) * kPartDescBytes;
        MeshPart part;
        char name[65] = {0};
        std::memcpy(name, bytes.data() + base, 64);
        part.name = name;
        part.firstIndex = ReadU32(bytes, base + 64);
        part.indexCount = ReadU32(bytes, base + 68);
        part.vertexOffset = ReadU32(bytes, base + 72);
        part.bounds = Aabb(Vec3(ReadF32(bytes, base + 76), ReadF32(bytes, base + 80),
                                ReadF32(bytes, base + 84)),
                           Vec3(ReadF32(bytes, base + 88), ReadF32(bytes, base + 92),
                                ReadF32(bytes, base + 96)));
        part.materialIndex = static_cast<int>(ReadU32(bytes, base + 100));
        if (part.materialIndex < 0 || part.materialIndex >= static_cast<int>(materialCount)) {
            part.materialIndex = 0;
        }
        if (part.firstIndex + part.indexCount > indexCount) {
            log::Warn(".lmesh part %u 索引越界（first=%u，count=%u）：%s", i, part.firstIndex,
                      part.indexCount, path.c_str());
            return false;
        }
        out.parts.push_back(part);
    }

    const size_t vertexBase = kLmeshHeaderBytes + static_cast<size_t>(partCount) * kPartDescBytes;
    std::vector<PbrVertex> vertices(vertexCount);
    for (UINT i = 0; i < vertexCount; ++i) {
        vertices[i] = ReadVertex(bytes, vertexBase + static_cast<size_t>(i) * sizeof(PbrVertex));
    }
    const size_t indexBase = vertexBase + static_cast<size_t>(vertexCount) * sizeof(PbrVertex);
    std::vector<uint32_t> indices(indexCount);
    for (UINT i = 0; i < indexCount; ++i) {
        indices[i] = ReadU32(bytes, indexBase + static_cast<size_t>(i) * 4);
    }

    out.vertexBytes = static_cast<UINT64>(vertexCount) * sizeof(PbrVertex);
    out.indexBytes = static_cast<UINT64>(indexCount) * 4;
    out.mesh.Create(gfx, vertices.data(), vertexCount, indices.data(), indexCount);
    if (!out.mesh.Valid()) {
        log::Warn(".lmesh 上传失败（网格为空）：%s", path.c_str());
        return false;
    }
    log::Info(".lmesh 读取成功：%s（%u part，%u 顶点，%u 索引，%llu KB）", path.c_str(), partCount,
              vertexCount, indexCount,
              static_cast<unsigned long long>((out.vertexBytes + out.indexBytes) / 1024));
    return true;
}

UINT SceneAssets::LoadMaterialLibrary(GfxDevice& gfx, const std::string& relativePath) {
    std::string path = relativePath;
    for (char& c : path) {
        if (c == '/') c = '\\';
    }
    path = root_ + "\\" + path;
    log::Info("开始加载材质库：%s", path.c_str());
    std::vector<MaterialDesc> descs;
    if (!LoadLmat(path, descs)) {
        log::Warn("材质库不可用：%s（地标退默认材质）", path.c_str());
        return 0;
    }
    UINT count = 0;
    for (MaterialDesc& desc : descs) {
        // 材质库里的贴图路径已经是相对 assets 根目录的
        materials_->Create(gfx, *textures_, desc);
        ++count;
    }
    log::Info("材质库加载完成：%s（%u 套）", relativePath.c_str(), count);
    return count;
}

bool SceneAssets::LoadLmat(const std::string& path, std::vector<MaterialDesc>& out) {    std::ifstream file(path.c_str(), std::ios::binary);
    if (!file) {
        log::Warn("找不到 .lmat：%s", path.c_str());
        return false;
    }
    std::stringstream buffer;
    buffer << file.rdbuf();
    const std::string text = buffer.str();

    std::istringstream lines(text);
    std::string line;
    bool inMaterial = false;
    while (std::getline(lines, line)) {
        line = Trim(line);
        if (line.empty() || line[0] == '#') continue;
        if (line == "[material]") {
            inMaterial = true;
            out.push_back(MaterialDesc());
            continue;
        }
        if (!inMaterial) continue;
        const size_t equals = line.find('=');
        if (equals == std::string::npos) continue;
        const std::string key = Trim(line.substr(0, equals));
        const std::string value = Trim(line.substr(equals + 1));
        MaterialDesc& desc = out.back();
        if (key == "name") {
            desc.name = value;
        } else if (key == "baseColor") {
            float r = 1.0f, g = 1.0f, b = 1.0f;
            if (std::sscanf(value.c_str(), "%f %f %f", &r, &g, &b) == 3) {
                desc.baseColor = Vec3(r, g, b);
            }
        } else if (key == "metallic") {
            desc.metallic = static_cast<float>(std::atof(value.c_str()));
        } else if (key == "roughness") {
            desc.roughness = static_cast<float>(std::atof(value.c_str()));
        } else if (key == "emissive") {
            float r = 0.0f, g = 0.0f, b = 0.0f;
            if (std::sscanf(value.c_str(), "%f %f %f", &r, &g, &b) == 3) {
                desc.emissive = Vec3(r, g, b);
            }
        } else if (key == "emissiveScale") {
            desc.emissiveScale = static_cast<float>(std::atof(value.c_str()));
        } else if (key == "flags") {
            desc.flags = static_cast<UINT>(std::atoi(value.c_str()));
        } else if (key == "baseColorTex") {
            desc.baseColorTex = value;
        } else if (key == "normalTex") {
            desc.normalTex = value;
        } else if (key == "ormTex") {
            desc.ormTex = value;
        } else if (key == "emissiveTex") {
            desc.emissiveTex = value;
        }
    }
    return !out.empty();
}

} // namespace gfx
} // namespace lantern

#endif // _WIN32
