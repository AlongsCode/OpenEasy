#include "../library.hpp"

// 命令 130「取缓冲区」

namespace {
void implement(
    abi::mdata_inf* result, std::int32_t argc,
    abi::mdata_inf* args) {
    co::cmd_BinObj_GetBuffer(result, argc, args);
}
} // namespace

#ifndef __E_STATIC_LIB
namespace {
const abi::arg_info arguments[] = {
    {
        .m_szName = "缓冲区大小",
        .m_szExplain = "应大于零并小于“最大可用内存”。如果本参数被省略，默认为当前数据长度。",
        .m_shtBitmapIndex = 0,
        .m_shtBitmapCount = 0,
        .m_dtType = abi::sdt_int,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::DefaultValueEmpty,
    },
};

constexpr abi::cmd_info command{
    .m_szName = "取缓冲区",
    .m_szEgName = "GetBuffer",
    .m_szExplain = "返回指定大小的缓冲区内存首地址，该地址同时也是内部数据指针。如果不能获取足够大小的缓冲区，将返回0。可以向该缓冲区直接写入数据，注意写入数据时请不要写到缓冲区之外。如果改变了缓冲区中数据的长度，必须及时调用“释放缓冲区()”。",
    .m_shtCategory = -1,
    .m_wState = static_cast<abi::CommandState>(abi::cmd_os(abi::os_win | abi::os_linux)),
    .m_dtRetValType = co::kPtrSdt,
    .m_wReserved = 0,
    .m_shtUserLevel = abi::level::high,
    .m_shtBitmapIndex = 0,
    .m_shtBitmapCount = 0,
    .m_nArgCount = static_cast<std::int32_t>(std::size(arguments)),
    .m_pBeginArgInfo = arguments,
};
} // namespace
#endif

EDK_DEFINE_NAMED_RAW_CMD(commobj, 130, commobj_fn_BinObj_GetBuffer,
    implement, command)
