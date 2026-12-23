#include <edk/platform.hpp>

#include <cassert>
#include <cstdio>

namespace abi = edk::abi;
namespace plat = edk::platform;

int main() {
    // 旧 32 位 OsFlag 与 64 位 ExtOs 互转与格式化
    {
        assert(plat::from_legacy_bits(abi::os_all) == plat::Raw(plat::ExtOs::LegacyAll));
        assert(plat::to_legacy_bits(plat::Raw(plat::ExtOs::Windows | plat::ExtOs::Android | plat::ExtOs::HarmonyOS)) ==
               (abi::os_win | abi::os_android));
        assert(plat::from_legacy_cmd_state(abi::cmd_os(abi::os_android)) == plat::Raw(plat::ExtOs::Android));
        assert(plat::from_legacy_event_state(abi::event_os(abi::os_linux)) == plat::Raw(plat::ExtOs::Linux));
        assert(plat::format_os_list(plat::Raw(plat::ExtOs::Windows | plat::ExtOs::Android | plat::ExtOs::HarmonyOS)) ==
               "Windows/Android/HarmonyOS");
        assert(plat::format_os_list(plat::Raw(plat::ExtOs::HarmonyOS | plat::ExtOs::iOS), "、") == "HarmonyOS、iOS");
    }

    // 无 platform_support_table 时保持原版行为（空位默认 Windows）
    {
        assert(plat::resolve_library_os(0u, nullptr) == plat::Raw(plat::ExtOs::Windows));
        const auto unmarked = plat::resolve_command_os(0u, 0u, nullptr);
        assert(!unmarked.explicit_mask && unmarked.mask == 0ull);
        const auto androidCmd = plat::resolve_command_os(abi::cmd_os(abi::os_win | abi::os_android), 0u, nullptr);
        assert(androidCmd.explicit_mask &&
               androidCmd.mask == plat::Raw(plat::ExtOs::Windows | plat::ExtOs::Android));
    }

    // DefaultsRequireLegacyAndroid + Exclude / Include 覆盖与 WindowUnit 继承规则
    {
        static constexpr plat::platform_override kOverrides[] = {
            {static_cast<std::uint32_t>(plat::EntryKind::Command), 2u,
             static_cast<std::uint32_t>(plat::OverrideMode::Exclude), 0u, plat::Raw(plat::ExtOs::HarmonyOS)},
            {static_cast<std::uint32_t>(plat::EntryKind::Command), 3u,
             static_cast<std::uint32_t>(plat::OverrideMode::Include), 0u, plat::Raw(plat::ExtOs::HarmonyOS)},
            {static_cast<std::uint32_t>(plat::EntryKind::DataType), 1u,
             static_cast<std::uint32_t>(plat::OverrideMode::Exclude), 0u, plat::Raw(plat::ExtOs::HarmonyOS)},
        };
        const auto tbl = plat::make_table(
            plat::ExtOs::HarmonyOS, plat::ExtOs::HarmonyOS, plat::ExtOs::HarmonyOS,
            plat::TableFlags::DefaultsRequireLegacyAndroid, kOverrides, 3u);
        assert(plat::is_valid_table(&tbl));

        const auto libMask = plat::resolve_library_os(abi::os_win | abi::os_linux | abi::os_android, &tbl);
        assert(plat::HasOs(libMask, plat::ExtOs::Windows) &&
               plat::HasOs(libMask, plat::ExtOs::HarmonyOS) &&
               !plat::HasOs(libMask, plat::ExtOs::iOS));

        // 0: 含 Android -> 继承 HarmonyOS；1: 仅 Win -> 不继承；2: 显式排除；3: 显式包含
        assert(plat::HasOs(plat::resolve_command_os(abi::cmd_os(abi::os_win | abi::os_android), 0u, &tbl).mask,
                           plat::ExtOs::HarmonyOS));
        assert(!plat::HasOs(plat::resolve_command_os(abi::cmd_os(abi::os_win), 1u, &tbl).mask,
                            plat::ExtOs::HarmonyOS));
        assert(!plat::HasOs(plat::resolve_command_os(abi::cmd_os(abi::os_win | abi::os_android), 2u, &tbl).mask,
                            plat::ExtOs::HarmonyOS));
        assert(plat::HasOs(plat::resolve_command_os(abi::cmd_os(abi::os_win), 3u, &tbl).mask,
                           plat::ExtOs::HarmonyOS));

        // 通用组件（UniversalUnit）及其属性/事件继承扩展平台；旧 Win32 窗口组件不自动继承
        const auto universal = abi::os_win | abi::os_android |
                               abi::Raw(abi::DataTypeState::WindowUnit | abi::DataTypeState::UniversalUnit);
        const auto t0 = plat::resolve_type_os(universal, 0u, &tbl);
        assert(t0.explicit_mask && plat::HasOs(t0.mask, plat::ExtOs::HarmonyOS));
        assert(plat::HasOs(plat::resolve_property_os(abi::cmd_os(abi::os_win | abi::os_android), t0.mask).mask,
                           plat::ExtOs::HarmonyOS));
        assert(plat::HasOs(plat::resolve_event_os(abi::event_os(abi::os_win | abi::os_android), t0.mask).mask,
                           plat::ExtOs::HarmonyOS));
        assert(!plat::HasOs(plat::resolve_type_os(abi::os_win | abi::os_android, 1u, &tbl).mask,
                            plat::ExtOs::HarmonyOS));
        const auto legacyWinUnit = abi::os_win | abi::os_android | abi::Raw(abi::DataTypeState::WindowUnit);
        assert(!plat::HasOs(plat::resolve_type_os(legacyWinUnit, 2u, &tbl).mask, plat::ExtOs::HarmonyOS));
    }

    // 仅扩展平台库（旧 OS 位全 0）不能误回退到 Windows；Replace 覆盖生效
    {
        static constexpr plat::platform_override kReplace[] = {
            {static_cast<std::uint32_t>(plat::EntryKind::Command), 1u,
             static_cast<std::uint32_t>(plat::OverrideMode::Replace), 0u, 0ull},
        };
        const auto tbl = plat::make_table(
            plat::ExtOs::HarmonyOS, plat::ExtOs::HarmonyOS, plat::ExtOs::HarmonyOS,
            plat::TableFlags::None, kReplace, 1u);
        const auto snap = plat::TableSnapshot::from_abi_table(tbl);
        const auto rt = snap.as_abi_table();

        assert(plat::resolve_library_os(0u, &rt) == plat::Raw(plat::ExtOs::HarmonyOS));
        assert(plat::resolve_command_os(0u, 0u, &rt).mask == plat::Raw(plat::ExtOs::HarmonyOS));
        const auto c1 = plat::resolve_command_os(0u, 1u, &rt);
        assert(c1.explicit_mask && c1.mask == 0ull);
    }

    // 拒绝非法表
    {
        plat::platform_support_table bad{};
        assert(!plat::is_valid_table(&bad));
        bad.abi_version = plat::kPlatformTableAbiVersion;
        bad.struct_size = sizeof(bad);
        bad.override_count = 1u;
        assert(!plat::is_valid_table(&bad));
        bad.override_count = plat::kMaxPlatformOverrides + 1u;
        assert(!plat::is_valid_table(&bad));
    }

    std::puts("[test_edk_platform] PASS");
    return 0;
}
