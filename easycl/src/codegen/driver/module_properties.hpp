#pragma once
#include <edk/bytes.hpp>
#include "easyc/types.hpp"
#include <set>
#include <vector>

namespace easyc::codegen {
struct Libraries;
class ModuleProperties {
  public:
    explicit ModuleProperties(const Libraries &libraries) : libraries_(libraries) {}
    void convert(edk::bytes &payload, const std::vector<u32> &oldIds,
                 const std::vector<u32> &newIds);

  private:
    const Libraries &libraries_;
    std::set<u32> initialized_;
};
}  // namespace easyc::codegen
