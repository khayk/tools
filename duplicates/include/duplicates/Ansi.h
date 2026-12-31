#pragma once

#include <format>
#include <string>
#include <string_view>

/**
 * @brief ANSI escape codes, a terminal obeys them instead of displaying
 */
namespace tools::dups::ansi {

inline constexpr std::string_view RESET = "\x1b[0m";
inline constexpr std::string_view BOLD = "\x1b[1m";
inline constexpr std::string_view DIM = "\x1b[2m";
inline constexpr std::string_view GREEN = "\x1b[32m";
inline constexpr std::string_view CYAN = "\x1b[36m";

inline constexpr std::string_view HIDE_CURSOR = "\x1b[?25l";
inline constexpr std::string_view SHOW_CURSOR = "\x1b[?25h";
inline constexpr std::string_view WRAP_OFF = "\x1b[?7l";
inline constexpr std::string_view WRAP_ON = "\x1b[?7h";
inline constexpr std::string_view ERASE_TO_LINE_END = "\x1b[K";

inline std::string bold(std::string_view text)
{
    return std::format("{}{}{}", BOLD, text, RESET);
}

inline std::string dim(std::string_view text)
{
    return std::format("{}{}{}", DIM, text, RESET);
}

inline std::string cyan(std::string_view text)
{
    return std::format("{}{}{}", CYAN, text, RESET);
}

} // namespace tools::dups::ansi
