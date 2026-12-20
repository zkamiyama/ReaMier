// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <string>
namespace reamier::detail {
// WindowsRuntime publishes these before renderer threads start and clears
// them after the last worker joins. Never publish them to the host process.
inline std::string private_repository, private_data;
}
