#pragma once
// SPDX-License-Identifier: Unlicense
#include "reamier/renderer.hpp"
#include <cmath>
#include <set>

namespace reamier::detail {
inline void validate_opacity(double amount) {
    if (!std::isfinite(amount) || amount < 0 || amount > 1)
        throw RenderError(RenderErrorCode::invalid_scene, "Opacity must be finite and between 0 and 1");
}
inline double parameter(const Effect& effect, const char* name, double default_value, double low, double high) {
    const auto found = effect.parameters.find(name);
    const double value = found == effect.parameters.end() ? default_value : found->second;
    if (!std::isfinite(value) || value < low || value > high)
        throw RenderError(RenderErrorCode::unsupported_effect, "Invalid parameter " + effect.service + ":" + name);
    return value;
}
inline void check_parameters(const Effect& effect, const std::set<std::string>& allowed) {
    if (!effect.properties.empty())
        throw RenderError(RenderErrorCode::unsupported_effect, "Unsupported effect properties: " + effect.service);
    for (const auto& item : effect.parameters)
        if (!allowed.count(item.first))
            throw RenderError(RenderErrorCode::unsupported_effect, "Unsupported parameter: " + item.first);
}
} // namespace reamier::detail
