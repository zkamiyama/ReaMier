// SPDX-License-Identifier: Unlicense
#include "composition_graph.hpp"
#include <stdexcept>
using namespace reamier::host;
static void check(bool value) { if (!value) throw std::runtime_error("graph invariant"); }
int main() {
    CompositionGraph g;
    g.link("", "a"); g.link("", "b"); g.link("a","c"); g.link("b","c");
    check(g.descendants("")==std::set<std::string>{"a","b","c"});
    check(g.can_insert("b","c") && !g.can_insert("a","a") && !g.can_insert("c","a"));
    g.link("c","d");
    check(!g.can_insert("d","a") && !g.can_insert("d","b"));
    g.replace("a", {"x"});
    check(g.can_insert("d","a") && !g.can_insert("d","b"));
    g.link("d","b");
    check(!g.valid());
    CompositionGraph deep;
    for (int i=0;i<32;++i) deep.link(i ? std::to_string(i) : "",std::to_string(i+1));
    check(deep.valid() && !deep.can_insert("32","33"));
}
