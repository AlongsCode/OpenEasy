#pragma once

// EasyLibView Sandbox Client — Isolated 32/64-bit .fne Metadata Prober
// Never calls LoadLibrary on target .fne inside EasyLibView.exe!
// Instead:
//   1. Inspects PE header directly to detect 32-bit (x86) vs 64-bit (x64).
//   2. Computes SHA-256 of the binary for provenance display.
//   3. Spawns `easy_fne_host32.exe` or `easy_fne_host64.exe` inside a
//      RestrictedToken + JobObject (UI restrictions + kill-on-close) over
//      a unique named pipe + tiny shared memory region.
//   4. Sends RpcOp::ProbeMetaJson (24), receives full UTF-8 EDK v2 JSON,
//      sends RpcOp::Shutdown, and tears down the child process cleanly.

#include <cstdint>
#include <filesystem>
#include <string>

namespace libview {

struct PeProbeInfo {
    bool          valid_pe = false;
    std::uint32_t bitness  = 0; // 32 or 64
    std::uint64_t bytes    = 0;
    std::string   machine_name;
};

struct SandboxProbeResult {
    bool          ok = false;
    bool          sandbox_isolated = false;
    std::uint32_t bitness = 0;
    std::string   meta_json;
    std::string   error;
};

[[nodiscard]] PeProbeInfo inspect_pe_file(const std::filesystem::path& path);
[[nodiscard]] std::string compute_file_sha256_hex(const std::filesystem::path& path);

[[nodiscard]] std::filesystem::path find_fne_host_exe(const std::filesystem::path& exe_dir,
                                                      std::uint32_t bitness);

[[nodiscard]] SandboxProbeResult probe_fne_in_sandbox(const std::filesystem::path& fne_path,
                                                      const std::filesystem::path& exe_dir,
                                                      bool pretty_json = true,
                                                      std::uint32_t timeout_ms = 12000);

} // namespace libview
