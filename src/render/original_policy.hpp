// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <cstdint>
namespace reamier::original {
constexpr bool presentation_arrived(std::int64_t target,std::int64_t next) {return next<=target;}
constexpr bool presentation_advances(std::int64_t current,std::int64_t next) {return current<next;}
}
