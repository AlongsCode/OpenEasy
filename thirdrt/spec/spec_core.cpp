#include "library.hpp"

#include <array>
#include <cstddef>
#include <cstring>
#include <limits>
#include <mutex>

namespace edk_lib::spec {

namespace {

struct cleanup_registry {
    std::mutex mutex;
    std::array<cleanup_fn_t, 16> callbacks{};
    std::size_t count = 0;
};

cleanup_registry& get_cleanup_registry() noexcept {
    static cleanup_registry instance;
    return instance;
}

} // namespace

void write_ptr_result(edk::abi::mdata_inf* result, std::uintptr_t addr) noexcept {
    if (!result) {
        return;
    }
    *result = {};
    result->m_uintptr = addr;
}

std::uintptr_t read_ptr_arg(const edk::abi::mdata_inf& arg) noexcept {
    if constexpr (sizeof(void*) == 8) {
        switch (arg.m_dtDataType) {
        case edk::abi::sdt_int:
        case edk::abi::sdt_uint32:
            return static_cast<std::uintptr_t>(arg.m_uint);
        default:
            return arg.m_uintptr;
        }
    } else {
        return arg.m_uintptr;
    }
}

edk::abi::notify_param_t read_optional_notify_param(
    const edk::abi::mdata_inf* args, std::int32_t argc, std::int32_t index) noexcept {
    if (!args || index < 0 || index >= argc) {
        return 0u;
    }
    const auto& arg = args[index];
    switch (arg.m_dtDataType) {
    case edk::abi::sdt_int:
        if constexpr (sizeof(void*) == 8) {
            return static_cast<edk::abi::notify_param_t>(static_cast<std::intptr_t>(arg.m_int));
        } else {
            return static_cast<edk::abi::notify_param_t>(arg.m_uint);
        }
    case edk::abi::sdt_uint32:
        return static_cast<edk::abi::notify_param_t>(arg.m_uint);
    case edk::abi::sdt_ptr:
    case edk::abi::sdt_int_ptr:
    case edk::abi::sdt_int64:
    case edk::abi::sdt_uint64:
    case edk::abi::sdt_sub_ptr:
        return arg.m_uintptr;
    default:
        return 0u;
    }
}

std::uintptr_t resolve_var_address(const edk::abi::mdata_inf& arg) noexcept {
    return arg.m_uintptr;
}

// 与原版 spec.fne 保持一致，附带空指针与整数乘法溢出检查：
//   - 数组 (DT_IS_ARY)：跳过 [dims][d0..d_{dims-1}] 头部后的首元素地址，空数组返回 0；
//   - SDT_TEXT：非空字符串返回 char* 首地址，否则返回 0；
//   - SDT_BIN：长度大于 0 时返回 byte_t* + 8 数据首地址，否则返回 0；
//   - 其余类型：与“取变量地址”相同。
std::uintptr_t resolve_var_data_addr(const edk::abi::mdata_inf& arg) noexcept {
    if ((arg.m_dtDataType & edk::abi::dt_is_ary) != 0u) {
        if (!arg.m_ppAryData || !*arg.m_ppAryData) {
            return 0u;
        }
        const auto* hdr = static_cast<const std::int32_t*>(*arg.m_ppAryData);
        const std::int32_t dims = hdr[0];
        if (dims <= 0 || dims > 64) {
            return 0u;
        }
        std::size_t elem_count = 1u;
        for (std::int32_t d = 0; d < dims; ++d) {
            const std::int32_t dim_len = hdr[1 + d];
            if (dim_len <= 0) {
                return 0u;
            }
            const auto u_dim = static_cast<std::size_t>(dim_len);
            if (elem_count > (std::numeric_limits<std::size_t>::max)() / u_dim) {
                return 0u;
            }
            elem_count *= u_dim;
        }
        return reinterpret_cast<std::uintptr_t>(hdr + 1 + dims);
    }

    switch (arg.m_dtDataType) {
    case edk::abi::sdt_text: {
        if (!arg.m_ppText) {
            return 0u;
        }
        const char* text = *arg.m_ppText;
        if (!text || *text == '\0') {
            return 0u;
        }
        return reinterpret_cast<std::uintptr_t>(text);
    }
    case edk::abi::sdt_bin: {
        if (!arg.m_ppBin) {
            return 0u;
        }
        const edk::abi::byte_t* bin = *arg.m_ppBin;
        if (!bin) {
            return 0u;
        }
        std::int32_t len = 0;
        std::memcpy(&len, bin + sizeof(std::int32_t), sizeof(len));
        if (len <= 0) {
            return 0u;
        }
        return reinterpret_cast<std::uintptr_t>(bin + 2 * sizeof(std::int32_t));
    }
    default:
        return arg.m_uintptr;
    }
}

std::uintptr_t alloc_runtime_mem(std::int32_t size, bool zero_fill) noexcept {
    if (size <= 0) {
        return 0u;
    }
    const auto alloc_bytes = static_cast<std::size_t>(size);
    const auto ptr = edk::host::notify(
        edk::abi::NotifySys::NrsMalloc,
        static_cast<edk::abi::notify_param_t>(alloc_bytes),
        1u);
    if (ptr == 0u) {
        return 0u;
    }
    if (zero_fill) {
        std::memset(reinterpret_cast<void*>(ptr), 0, alloc_bytes);
    }
    return static_cast<std::uintptr_t>(ptr);
}

void free_runtime_mem(std::uintptr_t addr) noexcept {
    if (addr == 0u) {
        return;
    }
    edk::host::notify(
        edk::abi::NotifySys::NrsMfree,
        static_cast<edk::abi::notify_param_t>(addr),
        0u);
}

void register_cleanup(cleanup_fn_t fn) noexcept {
    if (!fn) {
        return;
    }
    auto& reg = get_cleanup_registry();
    std::lock_guard<std::mutex> lock(reg.mutex);
    for (std::size_t i = 0; i < reg.count; ++i) {
        if (reg.callbacks[i] == fn) {
            return;
        }
    }
    if (reg.count < reg.callbacks.size()) {
        reg.callbacks[reg.count++] = fn;
    }
}

void run_cleanups() noexcept {
    std::array<cleanup_fn_t, 16> snapshot{};
    std::size_t count = 0;
    {
        auto& reg = get_cleanup_registry();
        std::lock_guard<std::mutex> lock(reg.mutex);
        snapshot = reg.callbacks;
        count = reg.count;
    }
    for (std::size_t i = count; i > 0; --i) {
        if (snapshot[i - 1]) {
            snapshot[i - 1]();
        }
    }
}

} // namespace edk_lib::spec
