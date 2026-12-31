// SPDX-License-Identifier: GPL-3.0-or-later
#ifdef NDEBUG
#undef NDEBUG
#endif
#include "../../src/render/glyph_outlines.hpp"
#include <algorithm>
#include <cassert>
#include <cmath>
#include <future>

using reamier::TextMask;
using reamier::detail::glyph_outlines;

int main() {
    TextMask m;
    m.width = 112; m.height = 64;
    m.alpha.resize(m.width * m.height);
    m.text = "O\xc3\xa9";
#ifdef _WIN32
    m.font = "Arial";
#else
    m.font = "DejaVu Sans";
#endif
    assert(!glyph_outlines(m)); // fully transparent mask
    for (int y = 6; y < 55; ++y)
        for (int x = 7; x < 100; ++x) m.alpha[y * m.width + x] = 255;

    auto invalid = m;
    invalid.text = "\xc0\xaf"; // overlong UTF-8
    assert(!glyph_outlines(invalid));
    invalid.text = std::string("A\0B",3);
    assert(!glyph_outlines(invalid));
    invalid.text = std::string(4097, 'A');
    assert(!glyph_outlines(invalid));
    invalid.text = " \n ";
    assert(!glyph_outlines(invalid));
    invalid = m;
    invalid.font = "ReaMierMissingFont-5012";
    assert(!glyph_outlines(invalid)); // preserve source mask on font substitution
    invalid = m;
    invalid.width = 1025;
    assert(!glyph_outlines(invalid));
    invalid = m;
    invalid.alpha.pop_back();
    assert(!glyph_outlines(invalid));

    auto path = glyph_outlines(m);
#if defined(_WIN32) || defined(REAMIER_FREETYPE_OUTLINES)
    assert(path && glyph_outlines(m) == path);
    int contours = 0, curves = 0;
    bool open = false;
    double minx = m.width, miny = m.height, maxx = 0, maxy = 0;
    for (const auto& p : *path) {
        if (p.op == 'M') {
            assert(!open);
            ++contours;
            open = true;
        } else {
            assert(open);
            if (p.op == 'Z') { open = false; continue; }
            if (p.op == 'C') {
                ++curves;
                assert(std::isfinite(p.cx + p.cy + p.dx + p.dy));
            } else assert(p.op == 'L');
        }
        minx = std::min(minx,p.x); miny = std::min(miny,p.y);
        maxx = std::max(maxx,p.x); maxy = std::max(maxy,p.y);
    }
    assert(!open && contours >= 4 && curves >= 4); // outer contours, counters and accent
    assert(std::abs(minx-7)<1 && std::abs(maxx-100)<1);
    assert(std::abs(miny-6)<1 && std::abs(maxy-55)<1);
    m.alpha[1] = 255;
    assert(glyph_outlines(m) != path);
    m.alpha[1] = 0;
    auto other = std::async(std::launch::async, [m] { return glyph_outlines(m); }).get();
    assert(other && other != path && other->size() == path->size());
#ifdef _WIN32
    for (const auto* face : {"Segoe UI Black", "Consolas"}) {
        auto caption = m;
        caption.text = "ReaMier";
        caption.font = face;
        assert(glyph_outlines(caption));
    }
#endif
    for (int i = 0; i < 40; ++i) {
        auto caption = m;
        caption.text = "Title " + std::to_string(i);
        assert(glyph_outlines(caption));
    }
    auto fresh = glyph_outlines(m);
    assert(fresh && fresh != path && fresh->size() == path->size());
#else
    assert(!path); // optional outline backend unavailable
#endif
}
