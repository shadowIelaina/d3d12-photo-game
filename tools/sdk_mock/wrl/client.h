#pragma once
// 最小 ComPtr 模拟（仅用于 Linux 语法检查）
#include <cstddef>

namespace mock {
template <typename T>
class ComPtr {
public:
    using InterfaceType = T;

    ComPtr() = default;
    explicit ComPtr(T* ptr) : ptr_(ptr) {}

    T* Get() const { return ptr_; }
    T* operator->() const { return ptr_; }
    T** GetAddressOf() { return &ptr_; }
    explicit operator bool() const { return ptr_ != nullptr; }
    bool operator==(std::nullptr_t) const { return ptr_ == nullptr; }
    bool operator!=(std::nullptr_t) const { return ptr_ != nullptr; }
    void Reset() { ptr_ = nullptr; }
    void Reset(T* ptr) { ptr_ = ptr; }

    template <typename U>
    HRESULT As(ComPtr<U>* out) const {
        out->ptr_ = reinterpret_cast<U*>(ptr_);
        return 0;
    }

private:
    template <typename U>
    friend class ComPtr;

    T* ptr_ = nullptr;
};
} // namespace mock

namespace Microsoft {
namespace WRL {
using ::mock::ComPtr;
} // namespace WRL
} // namespace Microsoft
