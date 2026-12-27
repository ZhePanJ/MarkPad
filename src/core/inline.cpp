#include "core/inline.h"

#include <cctype>
#include <cstddef>
#include <string>
#include <string_view>

namespace markpad {
namespace {

constexpr size_t kNpos = std::string_view::npos;

bool IsSpaceOrTab(char c)
{
    return c == ' ' || c == '\t';
}

bool IsAsciiAlphaNum(char c)
{
    return std::isalnum(static_cast<unsigned char>(c)) != 0;
}

bool IsAsciiPunctuation(char c)
{
    return (c >= '!' && c <= '/') || (c >= ':' && c <= '@') ||
           (c >= '[' && c <= '`') || (c >= '{' && c <= '~');
}

std::string ToLowerAscii(std::string_view s)
{
    std::string out;
    out.reserve(s.size());
    for (char c : s) {
        out.push_back((c >= 'A' && c <= 'Z') ? static_cast<char>(c - 'A' + 'a') : c);
    }
    return out;
}

// 返回小写 scheme；相对 URL 或不是合法 scheme 时返回空串。
std::string ExtractScheme(std::string_view url)
{
    size_t i = 0;
    while (i < url.size()) {
        char c = url[i];
        if (c == ':') {
            break;
        }
        if (i == 0) {
            if (!std::isalpha(static_cast<unsigned char>(c))) {
                return "";
            }
        } else if (!(IsAsciiAlphaNum(c) || c == '+' || c == '-' || c == '.')) {
            return "";
        } else if (c == '/' || c == '?' || c == '#') {
            return "";
        }
        ++i;
    }
    if (i == 0 || i >= url.size()) {
        return "";
    }
    return ToLowerAscii(url.substr(0, i));
}

bool IsSafeLinkUrl(std::string_view url)
{
    std::string scheme = ExtractScheme(url);
    return scheme.empty() || scheme == "http" || scheme == "https" || scheme == "mailto";
}

bool IsSafeImageUrl(std::string_view url)
{
    std::string scheme = ExtractScheme(url);
    if (scheme.empty() || scheme == "http" || scheme == "https") {
        return true;
    }
    if (scheme == "data") {
        std::string prefix = ToLowerAscii(url.substr(0, url.size() < 11 ? url.size() : 11));
        return prefix == "data:image/";
    }
    return false;
}

class InlineParser {
public:
    InlineParser(std::string_view text, bool plain) : text_(text), plain_(plain) {}

    std::string Parse()
    {
        std::string out;
        out.reserve(text_.size());
        size_t i = 0;
        while (i < text_.size()) {
            char c = text_[i];
            if (c == '\\') {
                i = HandleBackslash(i, out);
                continue;
            }
            if (c == '`') {
                i = HandleCode(i, out);
                continue;
            }
            if (c == '!' && i + 1 < text_.size() && text_[i + 1] == '[') {
                size_t next = TryHandleLink(i + 1, true, out);
                if (next != kNpos) {
                    i = next;
                    continue;
                }
                AppendChar('!', out);
                ++i;
                continue;
            }
            if (c == '[') {
                size_t next = TryHandleLink(i, false, out);
                if (next != kNpos) {
                    i = next;
                    continue;
                }
                AppendChar('[', out);
                ++i;
                continue;
            }
            if (c == '*' || c == '_' || c == '~') {
                size_t next = TryHandleEmphasis(i, out);
                if (next != kNpos) {
                    i = next;
                    continue;
                }
                AppendChar(c, out);
                ++i;
                continue;
            }
            if (c == '\n') {
                HandleNewline(i, out);
                ++i;
                continue;
            }
            AppendChar(c, out);
            ++i;
        }
        return out;
    }

private:
    void AppendChar(char c, std::string& out) const
    {
        if (plain_) {
            out.push_back(c);
            return;
        }
        switch (c) {
        case '&': out += "&amp;"; break;
        case '<': out += "&lt;"; break;
        case '>': out += "&gt;"; break;
        case '"': out += "&quot;"; break;
        default: out.push_back(c); break;
        }
    }

    void HandleNewline(size_t i, std::string& out)
    {
        bool hardBreak = i >= 2 && text_[i - 1] == ' ' && text_[i - 2] == ' ';
        if (hardBreak) {
            while (!out.empty() && out.back() == ' ') {
                out.pop_back();
            }
            out += plain_ ? " " : "<br>\n";
        } else {
            out += plain_ ? " " : "\n";
        }
    }

    size_t HandleBackslash(size_t i, std::string& out)
    {
        if (i + 1 >= text_.size()) {
            AppendChar('\\', out);
            return i + 1;
        }
        char next = text_[i + 1];
        if (next == '\n') {
            out += plain_ ? " " : "<br>\n";
            return i + 2;
        }
        if (IsAsciiPunctuation(next)) {
            AppendChar(next, out);
            return i + 2;
        }
        AppendChar('\\', out);
        return i + 1;
    }

    size_t HandleCode(size_t i, std::string& out)
    {
        size_t run = 0;
        while (i + run < text_.size() && text_[i + run] == '`') {
            ++run;
        }
        size_t j = i + run;
        size_t close = kNpos;
        size_t closeEnd = kNpos;
        while (j < text_.size()) {
            if (text_[j] == '`') {
                size_t r = 0;
                while (j + r < text_.size() && text_[j + r] == '`') {
                    ++r;
                }
                if (r == run) {
                    close = j;
                    closeEnd = j + r;
                    break;
                }
                j += r;
            } else {
                ++j;
            }
        }
        if (close == kNpos) {
            for (size_t k = 0; k < run; ++k) {
                AppendChar('`', out);
            }
            return i + run;
        }
        std::string content(text_.substr(i + run, close - (i + run)));
        for (char& c : content) {
            if (c == '\n') {
                c = ' ';
            }
        }
        if (content.size() >= 2 && content.front() == ' ' && content.back() == ' ' &&
            content.find_first_not_of(' ') != std::string::npos) {
            content = content.substr(1, content.size() - 2);
        }
        if (plain_) {
            out += content;
        } else {
            out += "<code>";
            out += EscapeHtml(content);
            out += "</code>";
        }
        return closeEnd;
    }

    size_t TryHandleLink(size_t open, bool isImage, std::string& out)
    {
        size_t j = open + 1;
        int depth = 1;
        size_t close = kNpos;
        while (j < text_.size()) {
            char c = text_[j];
            if (c == '\\') {
                j += 2;
                continue;
            }
            if (c == '`') {
                size_t r = 0;
                while (j + r < text_.size() && text_[j + r] == '`') {
                    ++r;
                }
                size_t k = j + r;
                bool found = false;
                while (k < text_.size()) {
                    if (text_[k] == '`') {
                        size_t r2 = 0;
                        while (k + r2 < text_.size() && text_[k + r2] == '`') {
                            ++r2;
                        }
                        if (r2 == r) {
                            k += r2;
                            found = true;
                            break;
                        }
                        k += r2;
                    } else {
                        ++k;
                    }
                }
                j = found ? k : j + r;
                continue;
            }
            if (c == '[') {
                ++depth;
            } else if (c == ']') {
                --depth;
                if (depth == 0) {
                    close = j;
                    break;
                }
            }
            ++j;
        }
        if (close == kNpos || close + 1 >= text_.size() || text_[close + 1] != '(') {
            return kNpos;
        }
        size_t k = close + 2;
        while (k < text_.size() && (IsSpaceOrTab(text_[k]) || text_[k] == '\n')) {
            ++k;
        }
        std::string url;
        if (k < text_.size() && text_[k] == '<') {
            ++k;
            size_t start = k;
            while (k < text_.size() && text_[k] != '>' && text_[k] != '\n') {
                ++k;
            }
            if (k >= text_.size() || text_[k] != '>') {
                return kNpos;
            }
            url = std::string(text_.substr(start, k - start));
            ++k;
        } else {
            int parenDepth = 0;
            while (k < text_.size()) {
                char c = text_[k];
                if (c == '\\' && k + 1 < text_.size()) {
                    url.push_back(text_[k + 1]);
                    k += 2;
                    continue;
                }
                if (IsSpaceOrTab(c) || c == '\n') {
                    break;
                }
                if (c == '(') {
                    ++parenDepth;
                    url.push_back(c);
                    ++k;
                    continue;
                }
                if (c == ')') {
                    if (parenDepth == 0) {
                        break;
                    }
                    --parenDepth;
                    url.push_back(c);
                    ++k;
                    continue;
                }
                url.push_back(c);
                ++k;
            }
        }
        while (k < text_.size() && (IsSpaceOrTab(text_[k]) || text_[k] == '\n')) {
            ++k;
        }
        std::string title;
        bool hasTitle = false;
        if (k < text_.size() && (text_[k] == '"' || text_[k] == '\'' || text_[k] == '(')) {
            char opener = text_[k];
            char closer = opener == '(' ? ')' : opener;
            ++k;
            size_t start = k;
            while (k < text_.size() && text_[k] != closer) {
                ++k;
            }
            if (k >= text_.size()) {
                return kNpos;
            }
            title = std::string(text_.substr(start, k - start));
            hasTitle = true;
            ++k;
            while (k < text_.size() && (IsSpaceOrTab(text_[k]) || text_[k] == '\n')) {
                ++k;
            }
        }
        if (k >= text_.size() || text_[k] != ')') {
            return kNpos;
        }
        size_t end = k + 1;
        std::string label(text_.substr(open + 1, close - open - 1));
        if (isImage) {
            std::string alt = InlinePlainText(label);
            if (plain_) {
                out += alt;
                return end;
            }
            if (!IsSafeImageUrl(url)) {
                out += EscapeHtml(alt);
                return end;
            }
            out += "<img src=\"";
            out += EscapeHtml(url);
            out += "\" alt=\"";
            out += EscapeHtml(alt);
            out += "\"";
            if (hasTitle) {
                out += " title=\"";
                out += EscapeHtml(title);
                out += "\"";
            }
            out += ">";
            return end;
        }
        std::string child = plain_ ? InlinePlainText(label) : RenderInline(label);
        if (plain_) {
            out += child;
            return end;
        }
        if (IsSafeLinkUrl(url)) {
            out += "<a href=\"";
            out += EscapeHtml(url);
            out += "\"";
            if (hasTitle) {
                out += " title=\"";
                out += EscapeHtml(title);
                out += "\"";
            }
            out += ">";
            out += child;
            out += "</a>";
        } else {
            out += "<a>";
            out += child;
            out += "</a>";
        }
        return end;
    }

    size_t TryHandleEmphasis(size_t i, std::string& out)
    {
        char ch = text_[i];
        size_t run = 0;
        while (i + run < text_.size() && text_[i + run] == ch) {
            ++run;
        }
        if (ch == '~') {
            if (run < 2) {
                return kNpos;
            }
            return MatchEmphasis(i, 2, "<del>", "</del>", out);
        }
        if (run >= 3) {
            size_t next = MatchEmphasis(i, 3, "<strong><em>", "</em></strong>", out);
            if (next != kNpos) {
                return next;
            }
        }
        if (run >= 2) {
            size_t next = MatchEmphasis(i, 2, "<strong>", "</strong>", out);
            if (next != kNpos) {
                return next;
            }
        }
        return MatchEmphasis(i, 1, "<em>", "</em>", out);
    }

    size_t MatchEmphasis(size_t i, int delimLen, std::string_view openTag,
                         std::string_view closeTag, std::string& out)
    {
        char ch = text_[i];
        size_t contentStart = i + static_cast<size_t>(delimLen);
        if (contentStart >= text_.size()) {
            return kNpos;
        }
        char first = text_[contentStart];
        if (first == ' ' || first == '\t' || first == '\n') {
            return kNpos;
        }
        if (ch == '_' && i > 0 && IsAsciiAlphaNum(text_[i - 1])) {
            return kNpos;
        }
        size_t j = contentStart;
        while (j < text_.size()) {
            char c = text_[j];
            if (c == '\\') {
                j += 2;
                continue;
            }
            if (c == '`') {
                size_t r = 0;
                while (j + r < text_.size() && text_[j + r] == '`') {
                    ++r;
                }
                size_t k = j + r;
                while (k < text_.size()) {
                    if (text_[k] == '`') {
                        size_t r2 = 0;
                        while (k + r2 < text_.size() && text_[k + r2] == '`') {
                            ++r2;
                        }
                        if (r2 == r) {
                            k += r2;
                            break;
                        }
                        k += r2;
                    } else {
                        ++k;
                    }
                }
                j = k;
                continue;
            }
            if (c == ch) {
                size_t run = 0;
                while (j + run < text_.size() && text_[j + run] == ch) {
                    ++run;
                }
                bool canClose = false;
                if (static_cast<int>(run) >= delimLen && j > contentStart) {
                    if (!(delimLen == 1 && run > 1)) {
                        char before = text_[j - 1];
                        bool beforeNonSpace = !(before == ' ' || before == '\t' || before == '\n');
                        canClose = beforeNonSpace;
                        if (canClose && ch == '_') {
                            char after = (j + run < text_.size()) ? text_[j + run] : '\0';
                            if (after != '\0' && IsAsciiAlphaNum(after)) {
                                canClose = false;
                            }
                        }
                    }
                }
                if (canClose) {
                    std::string_view content = text_.substr(contentStart, j - contentStart);
                    std::string inner = plain_ ? InlinePlainText(content) : RenderInline(content);
                    if (plain_) {
                        out += inner;
                    } else {
                        out += openTag;
                        out += inner;
                        out += closeTag;
                    }
                    return j + static_cast<size_t>(delimLen);
                }
                j += run;
                continue;
            }
            ++j;
        }
        return kNpos;
    }

    std::string_view text_;
    bool plain_;
};

}  // namespace

std::string EscapeHtml(std::string_view text)
{
    std::string out;
    out.reserve(text.size());
    for (char c : text) {
        switch (c) {
        case '&': out += "&amp;"; break;
        case '<': out += "&lt;"; break;
        case '>': out += "&gt;"; break;
        case '"': out += "&quot;"; break;
        default: out.push_back(c); break;
        }
    }
    return out;
}

std::string RenderInline(std::string_view text)
{
    return InlineParser(text, false).Parse();
}

std::string InlinePlainText(std::string_view text)
{
    return InlineParser(text, true).Parse();
}

}  // namespace markpad
