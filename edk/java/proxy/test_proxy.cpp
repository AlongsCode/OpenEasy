#include <edk/abi.hpp>
#include <windows.h>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <string_view>

namespace fs = std::filesystem;
namespace abi = edk::abi;

#define CHECK(test) do { if (!(test)) { std::fprintf(stderr, "failed: %s\n", #test); return 1; } } while (false)

int wmain(int argc, wchar_t** argv) {
    CHECK(argc == 2);
    const auto lib = fs::absolute(L"测试安装/lib");
    const auto folder = lib / "android" / "device";
    const auto proxy = lib / (sizeof(void*) == 8 ? "win64" : "win32") / "device.fne";
    fs::create_directories(folder);
    fs::create_directories(proxy.parent_path());
    fs::copy_file(argv[1], proxy, fs::copy_options::overwrite_existing);
    auto open = [&]() { return LoadLibraryW(proxy.c_str()); };
    const auto metadata = [](HMODULE module) {
        return reinterpret_cast<abi::pfn_get_lib_info_t>(GetProcAddress(module, "GetNewInf"));
    };
    std::ofstream(folder / "manifest.json") << R"({
        "format":1,"id":"device","name":"安卓设备","major":1,"minor":2,
        "guid":"0102030405060708090a0b0c0d0e0f10",
        "commands":[{"slot":0,"name":"查询","method":"query",
            "descriptor":"(Landroid/content/Context;I[BLjava/lang/String;)Ljava/lang/String;",
            "params":[{"inject":"context"},{"name":"数量","default":"-2"},
                      {"name":"数据"},{"name":"前缀","default":"文本"}]},
            {"slot":1,"name":"关闭","method":"close",
             "descriptor":"(Landroid/app/Activity;)V","params":[{"inject":"activity"}]}]
    })";
    auto module = open();
    CHECK(module && metadata(module));
    const auto* info = metadata(module)();
    CHECK(info && info == metadata(module)() && info->m_nCmdCount == 2);
    CHECK(info->m_dwState == abi::lib_os(abi::OsFlag::Android));
    const auto& cmd = info->m_pBeginCmdInfo[0];
    CHECK(cmd.m_dtRetValType == abi::sdt_text && cmd.m_nArgCount == 3);
    CHECK(cmd.m_wState == abi::cmd_os(abi::OsFlag::Android));
    CHECK(cmd.m_pBeginArgInfo[0].m_nDefault == -2 && cmd.m_pBeginArgInfo[1].m_dtType == abi::sdt_bin);
    CHECK(std::string_view(reinterpret_cast<const char*>(cmd.m_pBeginArgInfo[2].m_nDefault)) == "文本");
    CHECK(!info->m_pBeginCmdInfo[1].m_nArgCount && !info->m_pBeginCmdInfo[1].m_dtRetValType);
    const auto names = info->m_pfnNotify(abi::NotifyLib::GetCmdFuncNames, 0, 0);
    const auto notify = info->m_pfnNotify(abi::NotifyLib::GetNotifyLibFuncName, 0, 0);
    CHECK(std::string_view(reinterpret_cast<const char* const*>(names)[1]) == "easy_java_device_1");
    CHECK(std::string_view(reinterpret_cast<const char*>(notify)) == "easy_java_device_notify");
    CHECK(FreeLibrary(module));

    std::ofstream(folder / "manifest.json") << R"({
        "format":1,"id":"device","name":"安卓设备","major":1,"minor":2,
        "guid":"0102030405060708090a0b0c0d0e0f10",
        "types":[{"slot":0,"name":"设备","owner":"demo/Device"}],
        "commands":[
          {"slot":0,"type":0,"kind":"set","name":"标题","owner":"demo/Device","method":"title",
           "descriptor":"(Ljava/lang/String;)V","params":[{"name":"值"}]},
          {"slot":1,"type":0,"kind":"get","name":"标题","owner":"demo/Device","method":"title",
           "descriptor":"()Ljava/lang/String;","params":[]},
          {"slot":2,"type":0,"kind":"get","name":"可用","owner":"demo/Device","method":"ready",
           "descriptor":"()Z","params":[]},
          {"slot":3,"type":0,"kind":"event","name":"完成","owner":"demo/Device","method":"onDone",
           "descriptor":"(Ldemo/Device$Listener;)V","params":[{"name":"回调"}],
           "eventIndex":0,"eventDescriptor":"(Ldemo/Device;I)V","eventParams":[{"name":"设备"},{"name":"状态"}]},
          {"slot":4,"type":0,"kind":"method","name":"查询","owner":"demo/Device","method":"query",
           "descriptor":"(Ldemo/Device;)I","params":[{"name":"目标"}],"fallible":true},
          {"slot":5,"name":"取设备","method":"select","descriptor":"([Ldemo/Device;)[Ldemo/Device;",
           "params":[{"name":"候选"}]}]
    })";
    module = open();
    CHECK(module && metadata(module));
    info = metadata(module)();
    CHECK(info && info->m_nCmdCount == 9 && info->m_nDataTypeCount == 1);
    const auto& device = info->m_pDataType[0];
    CHECK(device.m_nCmdCount == 8 && device.m_pnCmdsIndex[7] == 8);
    CHECK(device.m_nElementCount == 1 && device.m_pElementBegin->m_dwState == abi::ElementState::Hidden);
    CHECK(device.m_nPropertyCount == 2 && device.m_pPropertyBegin[0].m_shtType == abi::PropertyKind::Text);
    CHECK(!abi::HasFlag(device.m_pPropertyBegin[0].m_wState, abi::PropertyState::ReadOnly));
    CHECK(abi::HasFlag(device.m_pPropertyBegin[1].m_wState, abi::PropertyState::ReadOnly));
    CHECK(device.m_nEventCount == 1 && device.m_pEventBegin[0].m_nArgCount == 2);
    CHECK(device.m_pEventBegin[0].m_pEventArgInfo[0].m_dtDataType == abi::local_type(0));
    CHECK(device.m_pEventBegin[0].m_pEventArgInfo[1].m_dtDataType == abi::sdt_int);
    const auto* methods = info->m_pBeginCmdInfo;
    CHECK(methods[0].is_hidden() && std::string_view(methods[0].m_szEgName) == "easy_set_标题");
    CHECK(methods[1].is_hidden() && std::string_view(methods[1].m_szEgName) == "easy_get_标题");
    CHECK(!methods[3].is_hidden() && std::string_view(methods[3].m_szName) == "监听完成");
    CHECK(std::string_view(methods[3].m_szEgName) == "easy_event_0_0");
    CHECK(methods[3].m_pBeginArgInfo->m_dtType == abi::sdt_sub_ptr &&
          methods[3].m_pBeginArgInfo->m_dwState == abi::ArgState::DefaultValueEmpty);
    CHECK(methods[4].m_shtCategory == -1 && methods[4].m_dtRetValType == abi::sdt_int);
    CHECK(methods[4].m_pBeginArgInfo->m_dtType == abi::local_type(0));
    CHECK(abi::HasFlag(methods[4].m_wState, abi::CommandState::Async));
    CHECK(abi::HasFlag(methods[4].m_wState, abi::CommandState::Fallible));
    CHECK(methods[5].m_dtRetValType == abi::local_type(0) && methods[5].returns_array());
    CHECK(methods[5].m_pBeginArgInfo->m_dwState == abi::ArgState::ReceiveArrayData);
    CHECK(abi::HasFlag(methods[6].m_wState, abi::CommandState::ObjectConstruct));
    CHECK(abi::HasFlag(methods[7].m_wState, abi::CommandState::ObjectCopy) &&
          methods[7].m_nArgCount == 1 && methods[7].m_pBeginArgInfo->m_dtType == abi::local_type(0));
    CHECK(abi::HasFlag(methods[8].m_wState, abi::CommandState::ObjectFree));
    const auto symbols = info->m_pfnNotify(abi::NotifyLib::GetCmdFuncNames, 0, 0);
    CHECK(std::string_view(reinterpret_cast<const char* const*>(symbols)[7]) == "easy_java_device_7");
    CHECK(FreeLibrary(module));

    std::ofstream(folder / "manifest.json") << "{";
    module = open();
    CHECK(module && metadata(module) && !metadata(module)());
    CHECK(FreeLibrary(module));
    fs::remove(folder / "manifest.json");
    fs::remove(proxy);

    // 按库分目录包布局：libs/<name>/native/<arch>/<name>.fne -> libs/<name>/android/manifest.json
    const auto pkg = fs::absolute(L"测试安装/libs/device");
    const auto canonical_folder = pkg / "android";
    const auto canonical_proxy = pkg / "native" / (sizeof(void*) == 8 ? "win64" : "win32") / "device.fne";
    fs::create_directories(canonical_folder);
    fs::create_directories(canonical_proxy.parent_path());
    fs::copy_file(argv[1], canonical_proxy, fs::copy_options::overwrite_existing);
    std::ofstream(canonical_folder / "manifest.json") << R"({
        "format":1,"id":"device","name":"安卓设备","major":1,"minor":3,
        "guid":"0102030405060708090a0b0c0d0e0f10",
        "commands":[{"slot":0,"name":"查询","method":"query",
            "descriptor":"(Landroid/content/Context;I[BLjava/lang/String;)Ljava/lang/String;",
            "params":[{"inject":"context"},{"name":"数量","default":"-2"},
                      {"name":"数据"},{"name":"前缀","default":"文本"}]},
            {"slot":1,"name":"关闭","method":"close",
             "descriptor":"(Landroid/app/Activity;)V","params":[{"inject":"activity"}]}]
    })";
    module = LoadLibraryW(canonical_proxy.c_str());
    CHECK(module && metadata(module));
    info = metadata(module)();
    CHECK(info && info == metadata(module)() && info->m_nCmdCount == 2 && info->m_nMinorVersion == 3);
    CHECK(info->m_dwState == abi::lib_os(abi::OsFlag::Android));
    CHECK(info->m_pBeginCmdInfo[0].m_dtRetValType == abi::sdt_text && info->m_pBeginCmdInfo[0].m_nArgCount == 3);
    const auto canonical_names = info->m_pfnNotify(abi::NotifyLib::GetCmdFuncNames, 0, 0);
    const auto canonical_notify = info->m_pfnNotify(abi::NotifyLib::GetNotifyLibFuncName, 0, 0);
    CHECK(std::string_view(reinterpret_cast<const char* const*>(canonical_names)[1]) == "easy_java_device_1");
    CHECK(std::string_view(reinterpret_cast<const char*>(canonical_notify)) == "easy_java_device_notify");
    CHECK(FreeLibrary(module));

    std::ofstream(canonical_folder / "manifest.json") << "{";
    module = LoadLibraryW(canonical_proxy.c_str());
    CHECK(module && metadata(module) && !metadata(module)());
    CHECK(FreeLibrary(module));
    fs::remove(canonical_folder / "manifest.json");
    fs::remove(canonical_proxy);
}
