// Deliberately no dependency on the test machine's C++ runtime.
#include <edk/abi.hpp>
#include <cstdio>
#include <cstdlib>
#include <cstring>

namespace a = edk::abi;
using V = a::mdata_inf;

extern "C" a::notify_ret_t commobj_ProcessNotifyLib(a::NotifyLib, a::notify_param_t, a::notify_param_t);
extern "C" void commobj_fn_StrObj_Constructor(V*, int, V*);
extern "C" void commobj_fn_StrObj_Destructor(V*, int, V*);
extern "C" void commobj_fn_StrObj_SetMemLength(V*, int, V*);
extern "C" void commobj_fn_StrObj_AppendData(V*, int, V*);
extern "C" void commobj_fn_StrObj_GetLength(V*, int, V*);
extern "C" void commobj_fn_StrObj_UpperCase(V*, int, V*);
extern "C" void commobj_fn_StrObj_GetText(V*, int, V*);
extern "C" void commobj_fn_BinObj_Constructor(V*, int, V*);
extern "C" void commobj_fn_BinObj_Destructor(V*, int, V*);
extern "C" void commobj_fn_BinObj_AppendData(V*, int, V*);
extern "C" void commobj_fn_BinObj_GetLength(V*, int, V*);

static a::notify_ret_t notify(a::NotifySys m, a::notify_param_t p, a::notify_param_t) {
    if (m == a::NotifySys::NrsMalloc) return reinterpret_cast<a::notify_ret_t>(calloc(1, p ? p : 1));
    if (m == a::NotifySys::NrsMfree) free(reinterpret_cast<void*>(p));
    return 0;
}

int main() {
    commobj_ProcessNotifyLib(a::NotifyLib::SysNotifyFunction, reinterpret_cast<a::notify_param_t>(notify), 0);

    // 1. RapidString object (x64 storage = 44 bytes)
    alignas(8) unsigned char str_slot[44]{};
    V args[3]{}, r{};
    args[0].m_pCompoundData = str_slot;
    commobj_fn_StrObj_Constructor(&r, 1, args);

    // SetMemLength(4096, 8192) and append 10,000 bytes (verifies soft-cap growth)
    args[1].m_dtDataType = a::sdt_int;
    args[1].m_int = 4096;
    args[2].m_dtDataType = a::sdt_int;
    args[2].m_int = 8192;
    commobj_fn_StrObj_SetMemLength(&r, 3, args);
    if (!r.m_bool) return 1;

    char chunk[] = "abcde12345";
    args[1].m_dtDataType = a::sdt_text;
    args[1].m_pText = chunk;
    for (int i = 0; i < 1000; ++i) {
        commobj_fn_StrObj_AppendData(&r, 2, args);
    }
    commobj_fn_StrObj_GetLength(&r, 1, args);
    if (r.m_int != 10000) {
        fprintf(stderr, "StrObj len=%d expected 10000\n", r.m_int);
        return 2;
    }

    args[1].m_dtDataType = a::sdt_int;
    args[1].m_int = 1;
    args[2].m_dtDataType = a::sdt_int;
    args[2].m_int = 5;
    commobj_fn_StrObj_UpperCase(&r, 3, args);
    commobj_fn_StrObj_GetText(&r, 3, args);
    if (!r.m_pText || strcmp(r.m_pText, "ABCDE") != 0) {
        fprintf(stderr, "StrObj text=%s expected ABCDE\n", r.m_pText ? r.m_pText : "(null)");
        return 3;
    }
    free(r.m_pText);
    commobj_fn_StrObj_Destructor(&r, 1, args);

    // 2. RapidBinary object
    alignas(8) unsigned char bin_slot[44]{};
    args[0].m_pCompoundData = bin_slot;
    commobj_fn_BinObj_Constructor(&r, 1, args);
    args[1].m_dtDataType = a::sdt_int;
    args[1].m_int = 0x12345678;
    commobj_fn_BinObj_AppendData(&r, 2, args);
    commobj_fn_BinObj_GetLength(&r, 1, args);
    if (r.m_int != 4) return 4;
    commobj_fn_BinObj_Destructor(&r, 1, args);

    printf("commobj glibc basic test OK\n");
    return 0;
}
