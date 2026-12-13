#pragma once

#include <string>
#include <string_view>
#include <vector>

namespace forge {

/// Levenshtein edit distance.
[[nodiscard]] std::size_t edit_distance(std::string_view a, std::string_view b);

/// The candidate closest to `name`, or an empty string when none is close
/// enough to be a plausible typo.
[[nodiscard]] std::string closest_match(std::string_view name, const std::vector<std::string>& candidates);

}  // namespace forge
