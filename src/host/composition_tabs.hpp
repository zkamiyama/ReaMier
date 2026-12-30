// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <optional>
namespace rm_tabs {
constexpr bool keep_scope(bool root,bool defined) {return root || defined;}
constexpr bool keep_selection(bool same,bool mixed) {return same || mixed;}
constexpr bool capture_allowed(bool loading,bool recording) {return !loading && !recording;}
constexpr bool remember_transport(bool borrowed,bool seen) {return !borrowed || !seen;}
constexpr bool allowed(bool sameDoc,bool present,bool loading,bool busy) {
    return sameDoc && present && !loading && !busy;
}
constexpr bool restore_transport(bool playing,bool recording) {
    return !playing && !recording;
}
constexpr bool visible(bool root,bool same,bool mixed,bool originallyVisible) {
    return (same || mixed) && (!root || originallyVisible);
}
template<class Id> Id after_close(const Id& current,const Id& closed,const Id& parent,bool parentLive) {
    return closed!=Id{} && current==closed ? (parentLive ? parent : Id{}) : current;
}
template<class Id> std::optional<Id> after_pin_close(const std::optional<Id>& pin,const Id& closed) {
    return closed!=Id{} && pin==closed ? std::optional<Id>{} : pin;
}
}
