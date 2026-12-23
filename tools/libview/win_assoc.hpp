#pragma once

// Windows 外壳文件关联（HKCU，免 UAC）与原生文件对话框：
// .fne/.fnl/.ec -> EasyLibView.exe；.eproj/.e/.ez -> EasyLens.exe。

#include <filesystem>
#include <string>

namespace libview {

[[nodiscard]] std::filesystem::path current_executable_path();

// Returns true if HKCU `.fne` AND `.ec` currently point to this EasyLibView.exe.
[[nodiscard]] bool is_viewer_associated_to_self();

// Registers `.fne`, `.fnl`, and `.ec` under HKCU\Software\Classes pointing to EasyLibView.exe.
[[nodiscard]] bool register_viewer_associations(std::string* out_error = nullptr);
[[nodiscard]] bool unregister_viewer_associations(std::string* out_error = nullptr);

// Individual registrations (for CLI fine control)
[[nodiscard]] bool register_fne_association(std::string* out_error = nullptr);
[[nodiscard]] bool unregister_fne_association(std::string* out_error = nullptr);
[[nodiscard]] bool register_ec_association(std::string* out_error = nullptr);
[[nodiscard]] bool unregister_ec_association(std::string* out_error = nullptr);

// Registers the complete EasyMaxCore suite under HKCU\Software\Classes:
//   .eproj / .e / .ez -> <install_root>\EasyLens.exe "%1"
//   .fne / .fnl       -> <install_root>\EasyLibView.exe "%1"
//   .ec               -> <install_root>\EasyLibView.exe "%1"
[[nodiscard]] bool register_suite_associations(const std::filesystem::path& install_root,
                                               std::string* out_error = nullptr);
[[nodiscard]] bool unregister_suite_associations(std::string* out_error = nullptr);

// Opens native Win32 file picker for `.fne`, `.fnl`, `.ec`, or `*.meta.json`.
[[nodiscard]] std::filesystem::path show_open_library_dialog(void* owner_hwnd = nullptr);

// Opens native Win32 Save-As dialog for exporting JSON metadata/summary.
[[nodiscard]] std::filesystem::path show_save_json_dialog(void* owner_hwnd,
                                                          const std::string& default_filename_utf8);

} // namespace libview
