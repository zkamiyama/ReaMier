// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <charconv>
#include <cstdint>
#include <string_view>

namespace rm_toolbar {
constexpr bool auto_register(bool valid,bool installed,bool opted_out,bool idle,bool free) {
    return valid && !installed && !opted_out && idle && free;
}
constexpr int free_slot(std::uint32_t occupied) {
    for (int i = 0; i < 32; ++i)
        if (!(occupied & (std::uint32_t{1} << i))) return i + 1;
    return 0;
}

struct Menu {
    std::uint32_t occupied = 0;
    int installed = 0;
    bool valid = true;
};

inline std::string_view trim(std::string_view text) {
    const auto start = text.find_first_not_of(" \t\r");
    if (start == text.npos) return {};
    return text.substr(start, text.find_last_not_of(" \t\r") - start + 1);
}

inline bool starts(std::string_view text, std::string_view lowercase) {
    if (text.size() < lowercase.size()) return false;
    for (std::size_t i = 0; i < lowercase.size(); ++i) {
        const char c = text[i];
        if ((c >= 'A' && c <= 'Z' ? c + 32 : c) != lowercase[i]) return false;
    }
    return true;
}

// REAPER's menu file can contain arbitrary bytes in labels. Only interpret
// section names, the preset title and command IDs. Never reserialize it.
inline Menu scan(std::string_view text) {
    if (text.find('\0') != text.npos) return {0, 0, false};
    if (text.substr(0, 3) == "\xEF\xBB\xBF") text.remove_prefix(3);
    Menu result;
    int slot = 0;
    bool title = false, command = false;
    auto finish = [&] {
        if (slot && title && command)
            result.installed = result.installed ? -1 : slot;
    };
    while (!text.empty()) {
        const auto eol = text.find_first_of("\r\n");
        auto line = trim(text.substr(0, eol));
        text.remove_prefix(eol == text.npos ? text.size() : eol + 1);
        if (line.empty()) continue;
        if (line.front() == '[') {
            finish();
            title = command = false;
            slot = 0;
            if (line.back() != ']') return {0, 0, false};
            const auto name = trim(line.substr(1, line.size() - 2));
            constexpr std::string_view prefix = "floating toolbar ";
            if (!starts(name, prefix)) continue;
            auto digits = trim(name.substr(prefix.size()));
            if (digits.empty()) return {0, 0, false};
            const auto end = digits.data() + digits.size();
            const auto n = std::from_chars(digits.data(), end, slot);
            if (n.ec != std::errc{} || n.ptr != end || slot < 1 || slot > 32)
                return {0, 0, false};
            const auto bit = std::uint32_t{1} << (slot - 1);
            if (result.occupied & bit) return {0, 0, false};
            result.occupied |= bit;
        } else if (slot) {
            const auto sep = line.find('=');
            if (sep == line.npos) continue;
            const auto key = trim(line.substr(0, sep));
            const auto value = trim(line.substr(sep + 1));
            if (key.size() == 5 && starts(key, "title")) title = value == "ReaMier";
            if (starts(key, "item_") && key.size() > 5 &&
                key.find_first_not_of("0123456789", 5) == key.npos &&
                value.size() > 9 && starts(value, "_reamier_")) command = true;
        }
    }
    finish();
    if (result.installed < 0) result.valid = false;
    return result;
}

inline int installed_slot(std::string_view text) {
    const auto menu = scan(text);
    return menu.valid ? menu.installed : 0;
}
} // namespace rm_toolbar
