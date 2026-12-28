// SPDX-License-Identifier: GPL-3.0-or-later
#include "viewer_ram_transfer.hpp"
int main() {
    try {viewer_ram_test::verify();viewer_ram_test::verify(true);}
    catch(const std::exception& e) {std::cerr<<e.what()<<'\n';return 1;}
}
