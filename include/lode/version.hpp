#pragma once

#include <string_view>

namespace lode {

/// Semantic version of the library, as a compile-time constant.
inline constexpr int kVersionMajor = 0;
inline constexpr int kVersionMinor = 1;
inline constexpr int kVersionPatch = 0;

/// Human-readable version string, e.g. "0.1.0".
[[nodiscard]] std::string_view version() noexcept;

}  // namespace lode
