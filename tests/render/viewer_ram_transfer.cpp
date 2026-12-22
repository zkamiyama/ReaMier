// SPDX-License-Identifier: GPL-3.0-or-later
#include "viewer_ram_transfer.hpp"
int main() {
    try {viewer_ram_test::verify();}
    catch(const std::exception& e) {std::cerr<<e.what()<<'\n';return 1;}
}
