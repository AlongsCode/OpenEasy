#include <edk/lib_package.hpp>

#include <cassert>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <string>

namespace fs = std::filesystem;

static void touch(const fs::path& p, const char* content = "x") {
    fs::create_directories(p.parent_path());
    std::ofstream ofs(p, std::ios::binary);
    ofs << content;
}

int main() {
    const fs::path tmp = fs::temp_directory_path() / "edk_test_lib_package";
    std::error_code ec;
    fs::remove_all(tmp, ec);

    // 按库分目录包布局
    const fs::path root = tmp / "modern";
    touch(root / "libs/ert/lib.meta.json", "{}");
    touch(root / "libs/ert/native/win32/ert.fne");
    touch(root / "libs/ert/native/win32/ert_static.lib");
    touch(root / "libs/ert/native/win64/ert.fne");
    touch(root / "libs/ert/native/win64/ert_static.lib");
    touch(root / "libs/ert/native/linux-x64-glibc/libert_static.a");
    touch(root / "libs/ert/native/android-arm64-v8a/libert_static.a");
    touch(root / "libs/win32/lib.meta.json", "{}");
    touch(root / "libs/win32/native/win32/win32.fne");
    touch(root / "libs/win32/native/win32/win32_static.lib");
    touch(root / "libs/win32/native/win32/win32_static.res");
    touch(root / "libs/internet/lib.meta.json", "{}");
    touch(root / "libs/internet/native/win32/internet.fnl");
    touch(root / "libs/internet/native/win32/internet.fne");
    touch(root / "libs/internet/android/manifest.json", "{}");
    touch(root / "sysroot/linux-x64-glibc/libc.so");

    assert(edk::pkg::is_package_libs_root(root / "libs"));
    assert(edk::pkg::has_core_ert(root / "libs", "win32"));
    assert(edk::pkg::has_core_ert(root / "libs", "win64"));
    assert(edk::pkg::has_core_ert(root, "win32"));
    assert(edk::pkg::resolve_preferred_lib_dir(root, "win32") == root / "libs");

    // .fnl preferred over .fne inside package
    const fs::path inet32 = edk::pkg::find_fne_in_root(root / "libs", "INTERNET", "win32");
    assert(inet32 == root / "libs/internet/native/win32/internet.fnl");

    const fs::path ert64 = edk::pkg::find_fne_in_root(root, "ert", "win64");
    assert(ert64 == root / "libs/ert/native/win64/ert.fne");

    // Static libraries & resources
    assert(edk::pkg::find_static_lib(root, "ert", "win32", true) ==
           root / "libs/ert/native/win32/ert_static.lib");
    assert(edk::pkg::find_static_lib(root, "ert", "linux-x64-glibc", false) ==
           root / "libs/ert/native/linux-x64-glibc/libert_static.a");
    assert(edk::pkg::find_static_lib(root, "ert", "android-arm64-v8a", false) ==
           root / "libs/ert/native/android-arm64-v8a/libert_static.a");
    assert(edk::pkg::find_static_res(root, "win32", "win32") ==
           root / "libs/win32/native/win32/win32_static.res");

    // Android bundle & sysroot
    assert(edk::pkg::find_android_bundle_dir(root, "internet") == root / "libs/internet/android");
    assert(edk::pkg::find_sysroot_dir(root, "linux-x64-glibc") == root / "sysroot/linux-x64-glibc");

    // Meta JSON discovery from both package root and nested binary path
    assert(edk::pkg::find_meta_json(root / "libs", "ert") == root / "libs/ert/lib.meta.json");
    assert(edk::pkg::find_meta_json(ert64) == root / "libs/ert/lib.meta.json");

    // install_root_from_lib_dir across all canonical & legacy shapes
    assert(edk::pkg::install_root_from_lib_dir(root / "libs") == root);
    assert(edk::pkg::install_root_from_lib_dir(root / "libs/ert/native/win32") == root);
    assert(edk::pkg::install_root_from_lib_dir(root / "lib/win32") == root);
    assert(edk::pkg::install_root_from_lib_dir(root / "lib/win64") == root);
    assert(edk::pkg::install_root_from_lib_dir(root) == root);

    // Scanning package native binaries
    const auto win32_bins = edk::pkg::scan_package_native_binaries(root / "libs", "win32");
    assert(win32_bins.size() == 4u); // ert.fne, internet.fne, internet.fnl, win32.fne

    // 2. Legacy flat fallback
    const fs::path legacy = tmp / "legacy";
    touch(legacy / "lib/win32/ert.fne");
    touch(legacy / "lib/android/internet/manifest.json", "{}");
    touch(legacy / "static_lib/win32/ert_static.lib");
    touch(legacy / "static_lib/linux-x64-glibc/libc.so");

    assert(!edk::pkg::is_package_libs_root(legacy / "lib/win32"));
    assert(edk::pkg::has_core_ert(legacy / "lib/win32", "win32"));
    assert(edk::pkg::find_static_lib(legacy, "ert", "win32", true) ==
           legacy / "static_lib/win32/ert_static.lib");
    assert(edk::pkg::find_android_bundle_dir(legacy, "internet") ==
           legacy / "lib/android/internet");
    assert(edk::pkg::find_sysroot_dir(legacy, "linux-x64-glibc") ==
           legacy / "static_lib/linux-x64-glibc");

    fs::remove_all(tmp, ec);
    std::puts("[test_edk_lib_package] ALL PASS");
    return 0;
}
