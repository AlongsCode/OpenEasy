#pragma once

#include <edk.hpp>
// GCC 13 headers can target newer glibc than our Linux 2.28 sysroot.
#ifdef __GLIBC__
# if !__GLIBC_PREREQ(2, 30)
#  undef _GLIBCXX_USE_PTHREAD_COND_CLOCKWAIT
#  undef _GLIBCXX_USE_PTHREAD_MUTEX_CLOCKLOCK
# endif
#endif
#include <memory>

namespace abi = edk::abi;

namespace conversion {
using Status = std::optional<edk::byref<bool>>;

struct FreeBin {
    void operator()(abi::byte_t* p) const noexcept { edk::host::free(p); }
};

// Keep ownership until the EDK thunk actually accepts the result.
struct Output {
    mutable std::unique_ptr<abi::byte_t, FreeBin> bin;
};

Output convert(edk::bytes_view bytes, const char* from, const char* to, Status ok);
Output convert(std::int32_t id, edk::bytes_view bytes, Status ok);
std::int32_t open(const char* from, const char* to);
bool close(std::int32_t id);
void clear();
} // namespace conversion

template<> struct edk::detail::scalar_traits<conversion::Output> {
    static constexpr abi::data_type_t sdt = abi::sdt_bin;
    static void write(abi::mdata_inf& result, const conversion::Output& out) noexcept {
        result.m_pBin = out.bin.release();
    }
};
