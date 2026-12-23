#pragma once

#include <edk/abi.hpp>
#include <edk/bytes.hpp>
#include "packaging/form_serializer.h"
#include <vector>

namespace easyc::codegen {

PackageFormEvent SdkEvent(const edk::abi::event_info *old, const edk::abi::event_info2 *modern,
                          unsigned lib, int index, int language);

void RestoreSourceEventNames(const edk::bytes &auxiliary,
                             const std::vector<PackageSourceForm> &forms,
                             const std::vector<PackageFormTypeEvents> &types,
                             const std::vector<PackageFormEvent> &builtins,
                             std::vector<PackageFormHandler> &handlers);

std::vector<PackageFormEvent> BuiltinEvents();

} // namespace easyc::codegen
