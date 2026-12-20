// SPDX-License-Identifier: GPL-3.0-or-later
#include "../../src/render/backend_retry.hpp"
using reamier::detail::retry_software;
static_assert(retry_software(true,false));
static_assert(!retry_software(true,true));
static_assert(!retry_software(false,false));
static_assert(!retry_software(false,true));
int main() {}
