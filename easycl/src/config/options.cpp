#include "easyc/config/options.hpp"

#include <mutex>

namespace easyc {

namespace {
std::mutex g_optionsMutex;
bool g_optionsSet = false;
CompileOptions g_options;
}  // namespace

bool SetGlobalOptions(CompileOptions options) {
    std::lock_guard<std::mutex> lock(g_optionsMutex);
    if (g_optionsSet)
        return false;
    g_options = options;
    g_optionsSet = true;
    return true;
}

const CompileOptions& GlobalOptions() { return g_options; }

}  // namespace easyc
