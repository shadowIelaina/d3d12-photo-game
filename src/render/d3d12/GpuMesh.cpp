// =============================================================================
// GpuMesh.cpp —— 网格上传实现（DEFAULT 堆 + 一次性 staging）
// =============================================================================
#if defined(_WIN32)

#include "GpuMesh.h"

#include <cmath>
#include <cstring>
#include <vector>

namespace lantern {
namespace gfx {
namespace {

// 世界坐标 box 映射：按法线主轴选 UV 平面，1 米 = 1 次平铺（再乘 uvScale）
Vec2 BoxUv(const Vec3& p, const Vec3& n, float uvScale) {
    const float ax = std::fabs(n.x);
    const float ay = std::fabs(n.y);
    const float az = std::fabs(n.z);
    Vec2 uv;
    if (ay >= ax && ay >= az) {
        uv = Vec2(p.x, p.z);
    } else if (ax >= az) {
        uv = Vec2(p.z, p.y);
    } else {
        uv = Vec2(p.x, p.y);
    }
    return Vec2(uv.x * uvScale, uv.y * uvScale);
}

ComPtr<ID3D12Resource> CreateUploadBuffer(ID3D12Device* device, const void* data, UINT64 size) {
    ComPtr<ID3D12Resource> resource;
    const D3D12_RESOURCE_DESC desc = BufferDesc(size);
    const D3D12_HEAP_PROPERTIES heap = HeapProps(D3D12_HEAP_TYPE_UPLOAD);
    ThrowIfFailed(device->CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE, &desc,
                                                  D3D12_RESOURCE_STATE_GENERIC_READ, nullptr,
                                                  IID_PPV_ARGS(&resource)),
                  "CreateCommittedResource(Upload)");
    void* mapped = nullptr;
    ThrowIfFailed(resource->Map(0, nullptr, &mapped), "Resource::Map");
    std::memcpy(mapped, data, static_cast<size_t>(size));
    resource->Unmap(0, nullptr);
    return resource;
}

} // namespace

void ConvertProceduralMesh(const ProceduralMesh& mesh, float uvScale,
                           std::vector<PbrVertex>& outVertices,
                           std::vector<uint32_t>& outIndices) {
    outVertices.clear();
    outVertices.reserve(mesh.vertices.size());
    for (const MeshVertex& v : mesh.vertices) {
        PbrVertex out{};
        out.position = v.position;
        out.normal = Normalize(v.normal);
        out.tangent[0] = 1.0f;
        out.tangent[1] = 0.0f;
        out.tangent[2] = 0.0f;
        out.tangent[3] = 1.0f;
        out.uv = BoxUv(v.position, out.normal, uvScale);
        out.color = v.color;
        out.sway = v.sway;
        outVertices.push_back(out);
    }
    outIndices = mesh.indices;
}

void GpuMesh::Reset() {
    vertexBuffer.Reset();
    indexBuffer.Reset();
    vertexView = {};
    indexView = {};
    indexCount = 0;
    vertexCount = 0;
}

void GpuMesh::Create(GfxDevice& gfx, const ProceduralMesh& mesh, float uvScale) {
    Reset();
    if (mesh.Empty()) return;

    std::vector<PbrVertex> vertices;
    std::vector<uint32_t> indices;
    ConvertProceduralMesh(mesh, uvScale, vertices, indices);
    Upload(gfx, vertices.data(), static_cast<UINT64>(vertices.size()) * sizeof(PbrVertex),
           sizeof(PbrVertex), indices.data(), static_cast<UINT>(indices.size()));
    log::Info("网格上传成功：%s，%llu 顶点 / %u 索引（PbrVertex 68 B，DEFAULT 堆）",
              mesh.name.c_str(), static_cast<unsigned long long>(vertices.size()), indexCount);
}

void GpuMesh::Create(GfxDevice& gfx, const PbrVertex* vertices, UINT vertexTotal,
                     const uint32_t* indices, UINT indexTotal) {
    Reset();
    if (vertexTotal == 0 || indexTotal == 0) return;
    Upload(gfx, vertices, static_cast<UINT64>(vertexTotal) * sizeof(PbrVertex), sizeof(PbrVertex),
           indices, indexTotal);
}

void GpuMesh::Upload(GfxDevice& gfx, const void* vertexData, UINT64 vertexBytes, UINT stride,
                     const uint32_t* indexData, UINT indexTotal) {
    ID3D12Device* device = gfx.Device();
    const UINT64 indexBytes = static_cast<UINT64>(indexTotal) * sizeof(uint32_t);

    const D3D12_HEAP_PROPERTIES heap = HeapProps(D3D12_HEAP_TYPE_DEFAULT);
    const D3D12_RESOURCE_DESC vbDesc = BufferDesc(vertexBytes);
    ThrowIfFailed(device->CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE, &vbDesc,
                                                  D3D12_RESOURCE_STATE_COPY_DEST, nullptr,
                                                  IID_PPV_ARGS(&vertexBuffer)),
                  "CreateCommittedResource(VertexBuffer)");
    const D3D12_RESOURCE_DESC ibDesc = BufferDesc(indexBytes);
    ThrowIfFailed(device->CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE, &ibDesc,
                                                  D3D12_RESOURCE_STATE_COPY_DEST, nullptr,
                                                  IID_PPV_ARGS(&indexBuffer)),
                  "CreateCommittedResource(IndexBuffer)");

    // staging 只在本次 Immediate 期间存活：函数返回时 GPU 已经执行完
    ComPtr<ID3D12Resource> stagingV = CreateUploadBuffer(device, vertexData, vertexBytes);
    ComPtr<ID3D12Resource> stagingI = CreateUploadBuffer(device, indexData, indexBytes);

    gfx.Immediate([&](ID3D12GraphicsCommandList* list) {
        list->CopyBufferRegion(vertexBuffer.Get(), 0, stagingV.Get(), 0, vertexBytes);
        list->CopyBufferRegion(indexBuffer.Get(), 0, stagingI.Get(), 0, indexBytes);
        D3D12_RESOURCE_BARRIER barriers[2] = {
            TransitionBarrier(vertexBuffer.Get(), D3D12_RESOURCE_STATE_COPY_DEST,
                              D3D12_RESOURCE_STATE_VERTEX_AND_CONSTANT_BUFFER),
            TransitionBarrier(indexBuffer.Get(), D3D12_RESOURCE_STATE_COPY_DEST,
                              D3D12_RESOURCE_STATE_INDEX_BUFFER)};
        list->ResourceBarrier(2, barriers);
    });

    vertexView.BufferLocation = vertexBuffer->GetGPUVirtualAddress();
    vertexView.SizeInBytes = static_cast<UINT>(vertexBytes);
    vertexView.StrideInBytes = stride;

    indexView.BufferLocation = indexBuffer->GetGPUVirtualAddress();
    indexView.SizeInBytes = static_cast<UINT>(indexBytes);
    indexView.Format = DXGI_FORMAT_R32_UINT;

    indexCount = indexTotal;
    vertexCount = stride > 0 ? static_cast<UINT>(vertexBytes / stride) : 0;
}

} // namespace gfx
} // namespace lantern

#endif // _WIN32
