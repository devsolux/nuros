#pragma once

// Supported UI locales. The numeric value is persisted in Preferences::locale;
// append new locales at the end and never reorder existing values.

#include <cstdint>

namespace nuros {

enum class Locale : uint8_t {
    English,             // en (default and fallback)
    German,              // de
    French,              // fr
    Italian,             // it
    Dutch,               // nl
    Spanish,             // es
    Turkish,             // tr
    Arabic,              // ar (right-to-left)
    Indonesian,          // id
    ChineseSimplified,   // zh-CN
    Count,
};

constexpr uint8_t kLocaleCount = static_cast<uint8_t>(Locale::Count);

}  // namespace nuros
