// SPDX-License-Identifier: GPL-3.0-or-later
#include "ui_theme_tokens.hpp"
#include <iostream>
#include <sstream>
#include <string>

int main() {
    using namespace reamier::appearance;
    if (std::string_view(section) != "ReaMier.Appearance" || std::string_view(key) != "theme") return 1;
    unsigned count = 0;
    for(std::string line;std::getline(std::cin,line);++count){
        std::istringstream fields(line);
        std::string raw,expected,desired,write;
        if(!std::getline(fields,raw,'\t') || !std::getline(fields,expected,'\t')
            || !std::getline(fields,desired,'\t') || !std::getline(fields,write)) return 1;
        if(wire(parse(raw)) != expected || should_write(raw,parse(desired)) != (write=="1")) return 2;
    }
    return count==22 ? 0 : 3;
}
