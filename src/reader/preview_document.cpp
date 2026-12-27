#include "reader/preview_document.h"

#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>
#include <string_view>
#include <system_error>

#include "core/inline.h"
#include "reader/preview_style.h"

namespace markpad {
namespace {

bool IsAsciiAlpha(char c)
{
    return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z');
}

bool IsAsciiAlnum(char c)
{
    return IsAsciiAlpha(c) || (c >= '0' && c <= '9');
}

bool IsSpace(char c)
{
    return c == ' ' || c == '\t' || c == '\n' || c == '\r' || c == '\f';
}

char ToLower(char c)
{
    return (c >= 'A' && c <= 'Z') ? static_cast<char>(c - 'A' + 'a') : c;
}

bool EqualsIgnoreCase(std::string_view a, std::string_view b)
{
    if (a.size() != b.size()) {
        return false;
    }
    for (size_t i = 0; i < a.size(); ++i) {
        if (ToLower(a[i]) != ToLower(b[i])) {
            return false;
        }
    }
    return true;
}

std::string Base64Encode(std::string_view data)
{
    static constexpr char kAlphabet[] =
        "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    std::string out;
    out.reserve(((data.size() + 2) / 3) * 4);
    size_t i = 0;
    while (i + 3 <= data.size()) {
        const uint32_t value = (static_cast<uint32_t>(static_cast<unsigned char>(data[i])) << 16) |
                               (static_cast<uint32_t>(static_cast<unsigned char>(data[i + 1])) << 8) |
                               static_cast<uint32_t>(static_cast<unsigned char>(data[i + 2]));
        out.push_back(kAlphabet[(value >> 18) & 0x3f]);
        out.push_back(kAlphabet[(value >> 12) & 0x3f]);
        out.push_back(kAlphabet[(value >> 6) & 0x3f]);
        out.push_back(kAlphabet[value & 0x3f]);
        i += 3;
    }
    const size_t remaining = data.size() - i;
    if (remaining == 1) {
        const uint32_t value =
            static_cast<uint32_t>(static_cast<unsigned char>(data[i])) << 16;
        out.push_back(kAlphabet[(value >> 18) & 0x3f]);
        out.push_back(kAlphabet[(value >> 12) & 0x3f]);
        out += "==";
    } else if (remaining == 2) {
        const uint32_t value =
            (static_cast<uint32_t>(static_cast<unsigned char>(data[i])) << 16) |
            (static_cast<uint32_t>(static_cast<unsigned char>(data[i + 1])) << 8);
        out.push_back(kAlphabet[(value >> 18) & 0x3f]);
        out.push_back(kAlphabet[(value >> 12) & 0x3f]);
        out.push_back(kAlphabet[(value >> 6) & 0x3f]);
        out.push_back('=');
    }
    return out;
}

std::string UnescapeHtmlAttribute(std::string_view text)
{
    struct Entity {
        std::string_view name;
        char value;
    };
    static constexpr Entity kEntities[] = {
        {"&amp;", '&'},   {"&lt;", '<'},  {"&gt;", '>'},
        {"&quot;", '"'},  {"&#39;", '\''}, {"&#x27;", '\''},
        {"&apos;", '\''},
    };
    std::string out;
    out.reserve(text.size());
    for (size_t i = 0; i < text.size();) {
        if (text[i] == '&') {
            bool matched = false;
            for (const Entity& entity : kEntities) {
                if (text.substr(i, entity.name.size()) == entity.name) {
                    out.push_back(entity.value);
                    i += entity.name.size();
                    matched = true;
                    break;
                }
            }
            if (matched) {
                continue;
            }
        }
        out.push_back(text[i]);
        ++i;
    }
    return out;
}

int HexValue(char c)
{
    if (c >= '0' && c <= '9') {
        return c - '0';
    }
    if (c >= 'a' && c <= 'f') {
        return c - 'a' + 10;
    }
    if (c >= 'A' && c <= 'F') {
        return c - 'A' + 10;
    }
    return -1;
}

std::string PercentDecode(std::string_view text)
{
    std::string out;
    out.reserve(text.size());
    for (size_t i = 0; i < text.size(); ++i) {
        if (text[i] == '%' && i + 2 < text.size()) {
            const int hi = HexValue(text[i + 1]);
            const int lo = HexValue(text[i + 2]);
            if (hi >= 0 && lo >= 0) {
                out.push_back(static_cast<char>((hi << 4) | lo));
                i += 2;
                continue;
            }
        }
        out.push_back(text[i]);
    }
    return out;
}

std::string MimeTypeForPath(std::string_view path)
{
    const size_t slash = path.find_last_of('/');
    const size_t dot = path.find_last_of('.');
    if (dot == std::string_view::npos || (slash != std::string_view::npos && dot < slash)) {
        return "application/octet-stream";
    }
    std::string extension;
    for (char c : path.substr(dot + 1)) {
        extension.push_back(ToLower(c));
    }
    if (extension == "png") {
        return "image/png";
    }
    if (extension == "jpg" || extension == "jpeg") {
        return "image/jpeg";
    }
    if (extension == "gif") {
        return "image/gif";
    }
    if (extension == "webp") {
        return "image/webp";
    }
    if (extension == "svg") {
        return "image/svg+xml";
    }
    if (extension == "bmp") {
        return "image/bmp";
    }
    if (extension == "ico") {
        return "image/x-icon";
    }
    if (extension == "avif") {
        return "image/avif";
    }
    if (extension == "tif" || extension == "tiff") {
        return "image/tiff";
    }
    return "application/octet-stream";
}

// 仅接受相对路径：排除带 scheme（http:/https:/data:/file: 等）与以 / 开头的路径。
bool IsRelativeLocalSrc(std::string_view src)
{
    if (src.empty() || src.front() == '/' || src.front() == '\\') {
        return false;
    }
    if (IsAsciiAlpha(src.front())) {
        size_t i = 1;
        while (i < src.size() &&
               (IsAsciiAlnum(src[i]) || src[i] == '+' || src[i] == '.' || src[i] == '-')) {
            ++i;
        }
        if (i < src.size() && src[i] == ':') {
            return false;
        }
    }
    return true;
}

bool TryBuildImageDataUri(const std::string& src, const std::string& documentPath,
                          std::string& dataUri)
{
    if (documentPath.empty() || src.empty()) {
        return false;
    }
    std::string relative = src;
    const size_t cut = relative.find_first_of("?#");
    if (cut != std::string::npos) {
        relative.erase(cut);
    }
    relative = PercentDecode(relative);
    if (relative.empty()) {
        return false;
    }

    const std::filesystem::path documentFsPath = std::filesystem::u8path(documentPath);
    const std::filesystem::path imageFsPath =
        documentFsPath.parent_path() / std::filesystem::u8path(relative);
    std::error_code error;
    if (!std::filesystem::is_regular_file(imageFsPath, error) || error) {
        return false;
    }

    std::ifstream input(imageFsPath, std::ios::binary);
    if (!input.is_open()) {
        return false;
    }
    const std::string bytes((std::istreambuf_iterator<char>(input)),
                            std::istreambuf_iterator<char>());
    if (input.bad()) {
        return false;
    }

    dataUri = "data:" + MimeTypeForPath(relative) + ";base64," + Base64Encode(bytes);
    return true;
}

size_t FindTagEnd(std::string_view html, size_t start)
{
    for (size_t i = start; i < html.size(); ++i) {
        const char c = html[i];
        if (c == '"' || c == '\'') {
            const size_t closing = html.find(c, i + 1);
            if (closing == std::string_view::npos) {
                return std::string_view::npos;
            }
            i = closing;
        } else if (c == '>') {
            return i;
        }
    }
    return std::string_view::npos;
}

size_t FindImageTagStart(std::string_view html, size_t from)
{
    for (size_t i = from; i + 4 <= html.size(); ++i) {
        if (html[i] != '<') {
            continue;
        }
        if (!EqualsIgnoreCase(html.substr(i, 4), "<img")) {
            continue;
        }
        if (i + 4 == html.size()) {
            return i;
        }
        const char next = html[i + 4];
        if (IsSpace(next) || next == '>' || next == '/') {
            return i;
        }
    }
    return std::string_view::npos;
}

std::string RewriteImageTag(std::string_view tag, const std::string& documentPath)
{
    size_t i = 4;  // 跳过 "<img"
    while (i < tag.size()) {
        while (i < tag.size() && IsSpace(tag[i])) {
            ++i;
        }
        if (i >= tag.size() || tag[i] == '>' || tag[i] == '/') {
            break;
        }
        const size_t attrStart = i;
        while (i < tag.size() && !IsSpace(tag[i]) && tag[i] != '=' && tag[i] != '>' &&
               tag[i] != '/') {
            ++i;
        }
        const std::string_view attrName = tag.substr(attrStart, i - attrStart);
        while (i < tag.size() && IsSpace(tag[i])) {
            ++i;
        }
        if (i >= tag.size() || tag[i] != '=') {
            continue;
        }
        ++i;
        while (i < tag.size() && IsSpace(tag[i])) {
            ++i;
        }
        size_t valueStart = i;
        size_t valueEnd = i;
        if (i < tag.size() && (tag[i] == '"' || tag[i] == '\'')) {
            const char quote = tag[i];
            valueStart = i + 1;
            const size_t closing = tag.find(quote, valueStart);
            if (closing == std::string_view::npos) {
                return std::string(tag);
            }
            valueEnd = closing;
            i = closing + 1;
        } else {
            while (i < tag.size() && !IsSpace(tag[i]) && tag[i] != '>') {
                ++i;
            }
            valueEnd = i;
        }
        const size_t attrEnd = i;
        if (!EqualsIgnoreCase(attrName, "src")) {
            continue;
        }
        const std::string src =
            UnescapeHtmlAttribute(tag.substr(valueStart, valueEnd - valueStart));
        if (!IsRelativeLocalSrc(src)) {
            return std::string(tag);
        }
        std::string dataUri;
        if (!TryBuildImageDataUri(src, documentPath, dataUri)) {
            return std::string(tag);
        }
        std::string rewritten;
        rewritten.reserve(tag.size() + dataUri.size());
        rewritten.append(tag.substr(0, attrStart));
        rewritten += "src=\"";
        rewritten += dataUri;
        rewritten += "\"";
        rewritten.append(tag.substr(attrEnd));
        return rewritten;
    }
    return std::string(tag);
}

std::string InlineLocalImages(std::string_view html, const std::string& documentPath)
{
    if (documentPath.empty() || html.empty()) {
        return std::string(html);
    }
    std::string out;
    out.reserve(html.size());
    size_t pos = 0;
    while (pos < html.size()) {
        const size_t tagStart = FindImageTagStart(html, pos);
        if (tagStart == std::string_view::npos) {
            out.append(html.substr(pos));
            break;
        }
        const size_t tagEnd = FindTagEnd(html, tagStart + 4);
        if (tagEnd == std::string_view::npos) {
            out.append(html.substr(pos));
            break;
        }
        out.append(html.substr(pos, tagStart - pos));
        out += RewriteImageTag(html.substr(tagStart, tagEnd - tagStart + 1), documentPath);
        pos = tagEnd + 1;
    }
    return out;
}

}  // namespace

std::string BuildPreviewDocument(std::string_view bodyHtml, const std::string& title,
                                 const std::string& documentPath)
{
    const std::string inlinedBody = InlineLocalImages(bodyHtml, documentPath);

    std::string document;
    document.reserve(inlinedBody.size() + 4096);
    document += "<!DOCTYPE html>\n";
    document += "<html lang=\"zh-CN\">\n";
    document += "<head>\n";
    document += "<meta charset=\"utf-8\">\n";
    document += "<meta http-equiv=\"Content-Security-Policy\" content=\"";
    document += kPreviewCsp;
    document += "\">\n";
    document += "<meta name=\"viewport\" content=\"width=device-width, initial-scale=1\">\n";
    document += "<title>";
    document += EscapeHtml(title);
    document += "</title>\n";
    document += "<style>";
    document += kPreviewStyle;
    document += "</style>\n";
    document += "</head>\n";
    document += "<body>\n";
    document += "<div class=\"markpad-content\">\n";
    document += inlinedBody;
    document += "\n</div>\n";
    document += "<script>";
    document += kPreviewScript;
    document += "</script>\n";
    document += "</body>\n";
    document += "</html>\n";
    return document;
}

}  // namespace markpad
