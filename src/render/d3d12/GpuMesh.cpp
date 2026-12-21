// =============================================================================
// GpuMesh.cpp
// =============================================================================
#if defined(_WIN32)

#include "GpuMesh.h"

#include <cstring>

namespace lantern {
namespace gfx {
namespace {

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

void GpuMesh::Reset() {
    vertexBuffer.Reset();
    indexBuffer.Reset();
    vertexView = {};
    indexView = {};
    indexCount = 0;
}

void GpuMesh::Create(ID3D12Device* device, const ProceduralMesh& mesh) {
    Reset();
    if (mesh.vertices.empty() || mesh.indices.empty()) return;

    const UINT64 vertexBytes = static_cast<UINT64>(mesh.vertices.size()) * sizeof(MeshVertex);
    const UINT64 indexBytes = static_cast<UINT64>(mesh.indices.size()) * sizeof(uint32_t);

    vertexBuffer = CreateUploadBuffer(device, mesh.vertices.data(), vertexBytes);
    indexBuffer = CreateUploadBuffer(device, mesh.indices.data(), indexBytes);

    vertexView.BufferLocation = vertexBuffer->GetGPUVirtualAddress();
    vertexView.SizeInBytes = static_cast<UINT>(vertexBytes);
    vertexView.StrideInBytes = sizeof(MeshVertex);

    indexView.BufferLocation = indexBuffer->GetGPUVirtualAddress();
    indexView.SizeInBytes = static_cast<UINT>(indexBytes);
    indexView.Format = DXGI_FORMAT_R32_UINT;

    indexCount = static_cast<UINT>(mesh.indices.size());
    log::Info("网格上传成功：%s，%llu 顶点 / %u 索引，约 %llu KB", mesh.name.c_str(),
              static_cast<unsigned long long>(mesh.vertices.size()), indexCount,
              static_cast<unsigned long long>((vertexBytes + indexBytes) / 1024ull));
}

} // namespace gfx
} // namespace lantern

#endif // _WIN32
