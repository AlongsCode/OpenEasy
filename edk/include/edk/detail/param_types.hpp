#pragma once

// 支持库命令高层参数与对象包装类型（byref / array_view / any_arg / variadic / self）。

#include <cstddef>
#include <cstdint>
#include <cstring>
#include <string>
#include <string_view>
#include <type_traits>

#include "../abi.hpp"
#include "byte_types.hpp"
#include "host_bridge.hpp"

namespace edk {

struct date_time {
    double value = 0.0; // OLE DATE
};

// Platform pointer-sized integer argument (SDT_INT on x86, SDT_INT64 on x64; reads m_uintptr)
struct ptr_arg {
    std::uintptr_t value = 0;
    template<typename T> const T* as() const noexcept { return reinterpret_cast<const T*>(value); }
};

// Explicit platform integer / raw pointer types (SDT_INT_PTR = 0x80000a01, SDT_PTR = 0x80000b01)
struct int_ptr_val { std::intptr_t  value = 0; };
struct ptr_val     { std::uintptr_t value = 0; };

// Easy Language binary payload helper
inline bytes_view bin_to_span(const abi::byte_t* raw) noexcept {
    if (!raw) return {};
    std::int32_t len = 0;
    std::memcpy(&len, raw + 4, 4);
    if (len <= 0) return {};
    return { raw + 8, static_cast<std::size_t>(len) };
}

// Reference parameter wrapper (maps to AS_RECEIVE_VAR automatically)
template<typename T>
class byref {
public:
    explicit byref(abi::mdata_inf* slot) noexcept : slot_(slot) {}

    T get() const {
        if constexpr (std::is_same_v<T, std::int32_t>)       return (slot_ && slot_->m_pInt) ? *slot_->m_pInt : 0;
        else if constexpr (std::is_same_v<T, std::uint32_t>) return (slot_ && slot_->m_pUInt) ? *slot_->m_pUInt : 0u;
        else if constexpr (std::is_same_v<T, std::int64_t>)  return (slot_ && slot_->m_pInt64) ? *slot_->m_pInt64 : 0;
        else if constexpr (std::is_same_v<T, std::uint64_t>) return (slot_ && slot_->m_pUInt64) ? *slot_->m_pUInt64 : 0u;
        else if constexpr (std::is_same_v<T, std::int16_t>)  return (slot_ && slot_->m_pShort) ? *slot_->m_pShort : 0;
        else if constexpr (std::is_same_v<T, std::uint16_t>) return (slot_ && slot_->m_pUInt16) ? *slot_->m_pUInt16 : 0;
        else if constexpr (std::is_same_v<T, std::uint8_t>)  return (slot_ && slot_->m_pByte) ? *slot_->m_pByte : 0;
        else if constexpr (std::is_same_v<T, float>)         return (slot_ && slot_->m_pFloat) ? *slot_->m_pFloat : 0.0f;
        else if constexpr (std::is_same_v<T, double>)        return (slot_ && slot_->m_pDouble) ? *slot_->m_pDouble : 0.0;
        else if constexpr (std::is_same_v<T, bool>)          return (slot_ && slot_->m_pBool) ? (*slot_->m_pBool != 0) : false;
        else if constexpr (std::is_same_v<T, date_time>)     return date_time{ (slot_ && slot_->m_pDate) ? *slot_->m_pDate : 0.0 };
        else if constexpr (std::is_same_v<T, int_ptr_val>)   return int_ptr_val{ (slot_ && slot_->m_pIntptr) ? *slot_->m_pIntptr : 0 };
        else if constexpr (std::is_same_v<T, ptr_val>)       return ptr_val{ (slot_ && slot_->m_pUintptr) ? *slot_->m_pUintptr : 0 };
        else if constexpr (std::is_same_v<T, std::string>)   return (slot_ && slot_->m_ppText && *slot_->m_ppText) ? std::string(*slot_->m_ppText) : std::string{};
        else if constexpr (std::is_same_v<T, bytes>) {
            auto sp = (slot_ && slot_->m_ppBin) ? bin_to_span(*slot_->m_ppBin) : bytes_view{};
#if EDK_HAS_RICH_BYTES
            return bytes(sp.data(), sp.size());
#else
            return bytes(sp.begin(), sp.end());
#endif
        }
        else if constexpr (std::is_same_v<T, abi::hjson_t>) {
            return (slot_ && slot_->m_ppJson) ? *slot_->m_ppJson : nullptr;
        }
    }

    void set(const T& val) const noexcept {
        if (!slot_) return;
        if constexpr (std::is_same_v<T, std::int32_t>)       { if (slot_->m_pInt) *slot_->m_pInt = val; }
        else if constexpr (std::is_same_v<T, std::uint32_t>) { if (slot_->m_pUInt) *slot_->m_pUInt = val; }
        else if constexpr (std::is_same_v<T, std::int64_t>)  { if (slot_->m_pInt64) *slot_->m_pInt64 = val; }
        else if constexpr (std::is_same_v<T, std::uint64_t>) { if (slot_->m_pUInt64) *slot_->m_pUInt64 = val; }
        else if constexpr (std::is_same_v<T, std::int16_t>)  { if (slot_->m_pShort) *slot_->m_pShort = val; }
        else if constexpr (std::is_same_v<T, std::uint16_t>) { if (slot_->m_pUInt16) *slot_->m_pUInt16 = val; }
        else if constexpr (std::is_same_v<T, std::uint8_t>)  { if (slot_->m_pByte) *slot_->m_pByte = val; }
        else if constexpr (std::is_same_v<T, float>)         { if (slot_->m_pFloat) *slot_->m_pFloat = val; }
        else if constexpr (std::is_same_v<T, double>)        { if (slot_->m_pDouble) *slot_->m_pDouble = val; }
        else if constexpr (std::is_same_v<T, bool>)          { if (slot_->m_pBool) *slot_->m_pBool = val ? 1 : 0; }
        else if constexpr (std::is_same_v<T, date_time>)     { if (slot_->m_pDate) *slot_->m_pDate = val.value; }
        else if constexpr (std::is_same_v<T, int_ptr_val>)   { if (slot_->m_pIntptr) *slot_->m_pIntptr = val.value; }
        else if constexpr (std::is_same_v<T, ptr_val>)       { if (slot_->m_pUintptr) *slot_->m_pUintptr = val.value; }
        else if constexpr (std::is_same_v<T, std::string>) {
            if (slot_->m_ppText) {
                host::free(*slot_->m_ppText);
                *slot_->m_ppText = host::clone_text(val);
            }
        }
        else if constexpr (std::is_same_v<T, bytes>) {
            if (slot_->m_ppBin) {
                host::free(*slot_->m_ppBin);
                *slot_->m_ppBin = host::clone_bin(val);
            }
        }
        else if constexpr (std::is_same_v<T, abi::hjson_t>) {
            if (slot_->m_ppJson && *slot_->m_ppJson && val != *slot_->m_ppJson) {
                abi::json_box* dst = *slot_->m_ppJson;
                abi::json_handle* new_handle = val ? val->handle : nullptr;
                if (val) {
                    val->handle = nullptr;
                    host::free(val);
                }
                if (dst->handle && dst->handle->vtable) {
                    dst->handle->vtable->release(dst->handle);
                }
                dst->handle = new_handle;
            }
        }
    }

    byref& operator=(const T& val) noexcept { set(val); return *this; }
    operator T() const { return get(); }

private:
    abi::mdata_inf* slot_;
};

// Read-only view over an Easy Language array argument (maps to AS_RECEIVE_ARRAY_DATA)
template<typename T>
class array_view {
public:
    explicit array_view(void* raw) noexcept {
        if (!raw) return;
        const auto* hdr = static_cast<const std::int32_t*>(raw);
        const std::int32_t dims = hdr[0];
        if (dims <= 0 || dims > 16) return;
        std::size_t total = 1;
        for (std::int32_t d = 0; d < dims; ++d) {
            if (hdr[1 + d] <= 0) { total = 0; break; }
            total *= static_cast<std::size_t>(hdr[1 + d]);
        }
        count_ = total;
        data_  = reinterpret_cast<const std::uint8_t*>(hdr + 1 + dims);
    }

    std::size_t size() const noexcept { return count_; }
    bool empty() const noexcept { return count_ == 0; }

    auto operator[](std::size_t i) const noexcept {
        if constexpr (std::is_same_v<T, std::string_view> || std::is_same_v<T, std::string>) {
            const auto* ptrs = reinterpret_cast<const char* const*>(data_);
            return std::string_view(ptrs[i] ? ptrs[i] : "");
        } else if constexpr (std::is_same_v<T, bytes_view> || std::is_same_v<T, bytes>) {
            const auto* ptrs = reinterpret_cast<const abi::byte_t* const*>(data_);
            return bin_to_span(ptrs[i]);
        } else if constexpr (std::is_same_v<T, bool>) {
            const auto* vals = reinterpret_cast<const abi::bool_t*>(data_);
            return vals[i] != 0;
        } else {
            const auto* vals = reinterpret_cast<const T*>(data_);
            return vals[i];
        }
    }

private:
    const std::uint8_t* data_  = nullptr;
    std::size_t         count_ = 0;
};

// Mutable binary span wrapper (for commands like 置字节集内整数 that mutate SDT_BIN in place)
struct mutable_bytes_view {
    std::uint8_t* data_ = nullptr;
    std::size_t   size_ = 0;
    std::uint8_t* data() const noexcept { return data_; }
    std::size_t   size() const noexcept { return size_; }
    bool          empty() const noexcept { return size_ == 0; }
};

// Dynamic _SDT_ALL argument wrapper
class any_arg {
public:
    explicit any_arg(const abi::mdata_inf* slot) noexcept : slot_(slot) {}
    abi::data_type_t type() const noexcept { return slot_ ? slot_->m_dtDataType : abi::sdt_null; }
    bool is_null() const noexcept { return type() == abi::sdt_null; }
    std::int32_t as_int() const noexcept { return slot_ ? slot_->m_int : 0; }
    std::int64_t as_int64() const noexcept { return slot_ ? slot_->m_int64 : 0; }
    std::intptr_t as_intptr() const noexcept { return slot_ ? slot_->m_intptr : 0; }
    std::uintptr_t as_uintptr() const noexcept { return slot_ ? slot_->m_uintptr : 0; }
    std::uintptr_t as_sub_ptr() const noexcept { return slot_ ? slot_->m_dwSubCodeAdr : 0; }
    double as_double() const noexcept { return slot_ ? slot_->m_double : 0.0; }
    bool as_bool() const noexcept { return slot_ ? (slot_->m_bool != 0) : false; }
    std::string_view as_text() const noexcept { return (slot_ && slot_->m_pText) ? std::string_view(slot_->m_pText) : std::string_view{}; }
    bytes_view as_bytes() const noexcept { return slot_ ? bin_to_span(slot_->m_pBin) : bytes_view{}; }
    bool is_json() const noexcept { return (type() & ~abi::dt_is_var) == abi::kJsonDataType; }
    abi::hjson_t as_json() const noexcept { return slot_ ? host::json_from_arg(*slot_) : nullptr; }
    std::string dumps_json(std::int32_t indent = 0) const { return host::json_dumps(as_json(), indent); }
    const abi::mdata_inf* raw() const noexcept { return slot_; }
private:
    const abi::mdata_inf* slot_;
};

// Trailing variadic parameter wrapper (automatically sets CT_ALLOW_APPEND_NEW_ARG).
template<typename T>
class variadic {
public:
    variadic(abi::mdata_inf* begin, std::size_t count) noexcept : begin_(begin), count_(count) {}
    std::size_t size() const noexcept { return count_; }
    bool empty() const noexcept { return count_ == 0; }
    T operator[](std::size_t i) const;
private:
    abi::mdata_inf* begin_;
    std::size_t     count_;
};

// Object pointer wrapper for custom C++ class types bound to Easy Language
// Easy Language stores a single pointer-sized handle (void*) as the object's compound data.
template<typename T>
struct object_box {
    T* ptr = nullptr;
};

template<typename T>
class self {
public:
    explicit self(abi::mdata_inf* slot) noexcept : raw_slot_(slot) {}

    object_box<T>* box() const noexcept {
        return raw_slot_ ? static_cast<object_box<T>*>(raw_slot_->m_pCompoundData) : nullptr;
    }

    T& ensure() const {
        auto* b = box();
        if (!b) throw runtime_error("null object instance");
        if (!b->ptr) b->ptr = new T();
        return *b->ptr;
    }

    T* get() const noexcept {
        auto* b = box();
        return b ? b->ptr : nullptr;
    }

    T* operator->() const { return &ensure(); }
    T& operator*() const  { return ensure(); }

private:
    abi::mdata_inf* raw_slot_;
};

} // namespace edk
