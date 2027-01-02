// Deliberately no dependency on the test machine's C++ runtime.
#include <edk/abi.hpp>
#include <cstdio>
#include <cstdlib>
#include <cstring>

namespace a = edk::abi;
using V = a::mdata_inf;

extern "C" a::notify_ret_t dp1_ProcessNotifyLib(a::NotifyLib, a::notify_param_t, a::notify_param_t);
extern "C" void dp1_fnCompress(V*, int, V*);
extern "C" void dp1_fnUncompress(V*, int, V*);
extern "C" void dp1_fnGetMD5(V*, int, V*);
extern "C" void dp1_fnEncrypt(V*, int, V*);
extern "C" void dp1_fnDecrypt(V*, int, V*);

static a::notify_ret_t notify(a::NotifySys m, a::notify_param_t p, a::notify_param_t) {
    if (m == a::NotifySys::NrsMalloc) return reinterpret_cast<a::notify_ret_t>(calloc(1, p ? p : 1));
    if (m == a::NotifySys::NrsMfree) free(reinterpret_cast<void*>(p));
    return 0;
}

static a::byte_t* make_bin(const void* data, int len) {
    auto* raw = static_cast<a::byte_t*>(malloc(8 + static_cast<size_t>(len)));
    int hdr[2] = {1, len};
    memcpy(raw, hdr, 8);
    if (len > 0) memcpy(raw + 8, data, static_cast<size_t>(len));
    return raw;
}

static int bin_len(const a::byte_t* bin) {
    if (!bin) return 0;
    int len = 0;
    memcpy(&len, bin + 4, 4);
    return len;
}

int main() {
    dp1_ProcessNotifyLib(a::NotifyLib::SysNotifyFunction, reinterpret_cast<a::notify_param_t>(notify), 0);

    // 1. MD5("hello")
    a::byte_t* hello = make_bin("hello", 5);
    V arg{};
    arg.m_dtDataType = a::sdt_bin;
    arg.m_pBin = hello;
    V r_md5{};
    dp1_fnGetMD5(&r_md5, 1, &arg);
    if (!r_md5.m_pText || strcmp(r_md5.m_pText, "5d41402abc4b2a76b9719d911017c592") != 0) {
        fprintf(stderr, "MD5 mismatch: %s\n", r_md5.m_pText ? r_md5.m_pText : "(null)");
        return 1;
    }
    free(r_md5.m_pText);

    // 2. Zlib compress + uncompress
    const char payload[] = "OpenEasy Linux glibc 2.28 dp1 zlib roundtrip payload 0123456789! OpenEasy Linux!";
    const int plen = static_cast<int>(strlen(payload));
    a::byte_t* pbin = make_bin(payload, plen);
    arg.m_pBin = pbin;
    V r_comp{};
    dp1_fnCompress(&r_comp, 1, &arg);
    if (!r_comp.m_pBin || bin_len(r_comp.m_pBin) <= 8) return 2;

    V c_arg{};
    c_arg.m_dtDataType = a::sdt_bin;
    c_arg.m_pBin = r_comp.m_pBin;
    V r_uncomp{};
    dp1_fnUncompress(&r_uncomp, 1, &c_arg);
    if (!r_uncomp.m_pBin || bin_len(r_uncomp.m_pBin) != plen ||
        memcmp(r_uncomp.m_pBin + 8, payload, static_cast<size_t>(plen)) != 0) {
        return 3;
    }
    free(r_comp.m_pBin);
    free(r_uncomp.m_pBin);

    // 3. DES (mode 1) + RC4 (mode 2) encrypt + decrypt
    char pwd[] = "secret_key";
    for (int mode = 1; mode <= 2; ++mode) {
        V eargs[3]{};
        eargs[0].m_dtDataType = a::sdt_bin;
        eargs[0].m_pBin = pbin;
        eargs[1].m_dtDataType = a::sdt_text;
        eargs[1].m_pText = pwd;
        eargs[2].m_dtDataType = a::sdt_int;
        eargs[2].m_int = mode;

        V r_enc{};
        dp1_fnEncrypt(&r_enc, 3, eargs);
        if (!r_enc.m_pBin || bin_len(r_enc.m_pBin) == 0) return 4;

        eargs[0].m_pBin = r_enc.m_pBin;
        V r_dec{};
        dp1_fnDecrypt(&r_dec, 3, eargs);
        if (!r_dec.m_pBin || bin_len(r_dec.m_pBin) != plen ||
            memcmp(r_dec.m_pBin + 8, payload, static_cast<size_t>(plen)) != 0) {
            return 5;
        }
        free(r_enc.m_pBin);
        free(r_dec.m_pBin);
    }

    free(pbin);
    free(hello);
    printf("dp1 glibc basic test OK\n");
    return 0;
}
