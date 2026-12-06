#pragma once

#include "chaos/result.hpp"

#include <string_view>

namespace chaos {

[[nodiscard]] Result<void> copy_text(std::string_view text);

}  // namespace chaos
