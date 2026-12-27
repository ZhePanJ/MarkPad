#pragma once

#include <string>
#include <string_view>

namespace markpad {

std::string EscapeHtml(std::string_view text);
std::string RenderInline(std::string_view text);
std::string InlinePlainText(std::string_view text);

}  // namespace markpad
