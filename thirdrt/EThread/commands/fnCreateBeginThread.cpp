#include "../library.hpp"

// 命令 0「启动线程」

namespace {
void implement(abi::mdata_inf* result, std::int32_t argc, abi::mdata_inf* args) noexcept {
    if (!args || argc < 1) {
        edk_lib::ethread::write_bool_result(result, false);
        return;
    }

    const std::uintptr_t fn_addr = edk_lib::ethread::read_callable_addr(args[0]);
    const std::uintptr_t param = edk_lib::ethread::read_thread_param(args, argc);
    const bool has_handle_slot = (argc >= 3 && args[2].m_dtDataType != abi::sdt_null);
    const bool want_handle = has_handle_slot && (args[2].m_pUintptr != nullptr);

    std::uintptr_t handle = 0u;
    const bool ok = edk_lib::ethread::create_thread(fn_addr, param, want_handle, handle);
    if (has_handle_slot) {
        edk_lib::ethread::write_ptr_out(args[2], ok ? handle : 0u);
    }
    edk_lib::ethread::write_bool_result(result, ok);
}
} // namespace

#ifndef __E_STATIC_LIB
namespace {
const abi::arg_info arguments[] = {
    {
        .m_szName = "欲执行的子程序",
        .m_szExplain = "本参数提供创建线程时欲启动的子程序，根据是否需要传递参数数据，该子程序必须没有或具有一个整数型参数，否则将出错",
        .m_shtBitmapIndex = 0,
        .m_shtBitmapCount = 0,
        .m_dtType = abi::sdt_sub_ptr,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::None,
    },
    {
        .m_szName = "参数数据",
        .m_szExplain = "本参数提供线程被启动时传递到欲启动子程序的整数数据。如果本参数未被省略，此时被启动子程序必须接收一个整数型参数，否则将出错",
        .m_shtBitmapIndex = 0,
        .m_shtBitmapCount = 0,
        .m_dtType = abi::sdt_int,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::DefaultValueEmpty,
    },
    {
        .m_szName = "线程句柄",
        .m_szExplain = "如果提供了本参数，将向参数变量写入线程句柄（Windows下为HANDLE，Linux下为pthread_t），请在适当的时机关闭该句柄。如果不提供本参数接收线程句柄，内部将自动处理线程句柄。",
        .m_shtBitmapIndex = 0,
        .m_shtBitmapCount = 0,
        .m_dtType = edk_lib::ethread::kPtrSdt,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::DefaultValueEmpty | abi::ArgState::ReceiveVar,
    },
};

constexpr abi::cmd_info command{
    .m_szName = "启动线程",
    .m_szEgName = "CreateThread",
    .m_szExplain = "创建并启动一条线程，可重复使用以创建多条线程，成功返回真，失败返回假",
    .m_shtCategory = 1,
    .m_wState = static_cast<abi::CommandState>(abi::cmd_os(abi::os_win | abi::os_linux | abi::os_android)),
    .m_dtRetValType = abi::sdt_bool,
    .m_wReserved = 0,
    .m_shtUserLevel = abi::level::simple,
    .m_shtBitmapIndex = 0,
    .m_shtBitmapCount = 0,
    .m_nArgCount = static_cast<std::int32_t>(std::size(arguments)),
    .m_pBeginArgInfo = arguments,
};
} // namespace
#endif

EDK_DEFINE_NAMED_RAW_CMD(EThread, 0, ethread_fnCreateBeginThread,
    implement, command)
