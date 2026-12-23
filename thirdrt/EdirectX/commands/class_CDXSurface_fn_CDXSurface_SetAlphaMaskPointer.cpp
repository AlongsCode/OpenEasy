#include "../library.hpp"

// 命令 179「置透明掩体」
// 所属类 support_types::CDXSurface

#ifndef __E_STATIC_LIB
namespace dx_meta_179 {
    bool signature(edk::self<support_types::CDXSurface> self, edk::array_view<std::uint8_t> 透明掩体数据);
}
#endif

EDK_DETAIL_CMD_ENTRY(edirectx_fn_CDXSurface_SetAlphaMaskPointer, dx::entry<179>)
EDK_DETAIL_NAMED_CMD_METADATA(EdirectX, 179, edirectx_fn_CDXSurface_SetAlphaMaskPointer, dx_meta_179::signature,
    (edk::command_desc{"置透明掩体", "SetAlphaMaskPointer",
        "设置当前页面的透明掩体，设置页面上面的每一个点的透明比例", -1, static_cast<abi::CommandState>(abi::cmd_os(abi::os_win))}),
    edk::arg("透明掩体数据", "数组大小为页面的宽度和高度的乘积，也就是所有的象素点都对应一个透明值"))
