#pragma once
#include <edk.hpp>

namespace abi = edk::abi;

namespace wnet {
enum class Command {
    Construct, Destruct, Shared, Servers, Speed, Map, Cancel,
    MapDialog, DisconnectDialog, GetPath, Universal, Error
};

struct Api;
const Api& system_api() noexcept;
void execute(const Api& api, Command command, abi::mdata_inf* result, int argc,
             abi::mdata_inf* args) noexcept;

template<Command command>
void invoke(abi::mdata_inf* result, int argc, abi::mdata_inf* args) noexcept {
    execute(system_api(), command, result, argc, args);
}
} // namespace wnet
