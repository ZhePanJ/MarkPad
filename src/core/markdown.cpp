#include "core/markdown.h"

#include <algorithm>
#include <cctype>
#include <cstddef>
#include <numeric>
#include <string>
#include <string_view>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>

#include "core/inline.h"

namespace markpad {
namespace {

bool IsSpaceOrTab(char c)
{
    return c == ' ' || c == '\t';
}

bool IsBlank(std::string_view line)
{
    for (char c : line) {
        if (!IsSpaceOrTab(c)) {
            return false;
        }
    }
    return true;
}

int IndentColumns(std::string_view line)
{
    int col = 0;
    for (char c : line) {
        if (c == ' ') {
            ++col;
        } else if (c == '\t') {
            col += 4 - (col % 4);
        } else {
            break;
        }
    }
    return col;
}

std::string_view StripIndent(std::string_view line, int cols)
{
    int col = 0;
    size_t idx = 0;
    while (idx < line.size() && col < cols) {
        char c = line[idx];
        if (c == ' ') {
            ++col;
            ++idx;
        } else if (c == '\t') {
            int width = 4 - (col % 4);
            if (col + width > cols) {
                ++idx;
                col = cols;
                break;
            }
            col += width;
            ++idx;
        } else {
            break;
        }
    }
    return line.substr(idx);
}

std::string Trim(std::string_view s)
{
    size_t b = 0;
    size_t e = s.size();
    while (b < e && IsSpaceOrTab(s[b])) {
        ++b;
    }
    while (e > b && IsSpaceOrTab(s[e - 1])) {
        --e;
    }
    return std::string(s.substr(b, e - b));
}

std::string FirstWord(std::string_view s)
{
    size_t b = 0;
    while (b < s.size() && (IsSpaceOrTab(s[b]) || s[b] == '\n' || s[b] == '\r')) {
        ++b;
    }
    size_t e = b;
    while (e < s.size() && !IsSpaceOrTab(s[e]) && s[e] != '\n' && s[e] != '\r') {
        ++e;
    }
    return std::string(s.substr(b, e - b));
}

std::vector<std::string> SplitLines(std::string_view input,
                                    std::vector<size_t>* lineStarts = nullptr)
{
    std::vector<std::string> lines;
    if (lineStarts) {
        lineStarts->clear();
    }
    size_t start = 0;
    size_t i = 0;
    while (i < input.size()) {
        char c = input[i];
        if (c == '\n' || c == '\r') {
            lines.emplace_back(input.substr(start, i - start));
            if (lineStarts) {
                lineStarts->push_back(start);
            }
            if (c == '\r' && i + 1 < input.size() && input[i + 1] == '\n') {
                ++i;
            }
            ++i;
            start = i;
        } else {
            ++i;
        }
    }
    if (start < input.size()) {
        lines.emplace_back(input.substr(start));
        if (lineStarts) {
            lineStarts->push_back(start);
        }
    }
    return lines;
}

struct FenceInfo {
    char ch = 0;
    int len = 0;
    std::string info;
};

bool TryFenceStart(std::string_view line, FenceInfo* out)
{
    int indent = IndentColumns(line);
    if (indent > 3) {
        return false;
    }
    std::string_view s = StripIndent(line, indent);
    if (s.size() < 3) {
        return false;
    }
    char ch = s[0];
    if (ch != '`' && ch != '~') {
        return false;
    }
    size_t n = 0;
    while (n < s.size() && s[n] == ch) {
        ++n;
    }
    if (n < 3) {
        return false;
    }
    std::string_view info = s.substr(n);
    if (ch == '`' && info.find('`') != std::string_view::npos) {
        return false;
    }
    out->ch = ch;
    out->len = static_cast<int>(n);
    out->info = Trim(info);
    return true;
}

bool IsFenceClose(std::string_view line, char ch, int len)
{
    int indent = IndentColumns(line);
    if (indent > 3) {
        return false;
    }
    std::string_view s = StripIndent(line, indent);
    size_t n = 0;
    while (n < s.size() && s[n] == ch) {
        ++n;
    }
    if (n < static_cast<size_t>(len)) {
        return false;
    }
    for (size_t k = n; k < s.size(); ++k) {
        if (!IsSpaceOrTab(s[k])) {
            return false;
        }
    }
    return true;
}

bool TryAtxHeading(std::string_view line, int* level, std::string* content)
{
    int indent = IndentColumns(line);
    if (indent > 3) {
        return false;
    }
    std::string_view s = StripIndent(line, indent);
    size_t hashes = 0;
    while (hashes < s.size() && s[hashes] == '#') {
        ++hashes;
    }
    if (hashes == 0 || hashes > 6) {
        return false;
    }
    if (hashes < s.size() && !IsSpaceOrTab(s[hashes])) {
        return false;
    }
    std::string_view rest = s.substr(hashes);
    size_t b = 0;
    while (b < rest.size() && IsSpaceOrTab(rest[b])) {
        ++b;
    }
    rest = rest.substr(b);
    while (!rest.empty() && IsSpaceOrTab(rest.back())) {
        rest.remove_suffix(1);
    }
    size_t end = rest.size();
    while (end > 0 && rest[end - 1] == '#') {
        --end;
    }
    if (end < rest.size()) {
        if (end == 0) {
            rest = std::string_view();
        } else if (IsSpaceOrTab(rest[end - 1])) {
            size_t e2 = end;
            while (e2 > 0 && IsSpaceOrTab(rest[e2 - 1])) {
                --e2;
            }
            rest = rest.substr(0, e2);
        }
    }
    *level = static_cast<int>(hashes);
    *content = std::string(rest);
    return true;
}

bool IsHorizontalRule(std::string_view line)
{
    int indent = IndentColumns(line);
    if (indent > 3) {
        return false;
    }
    std::string_view s = StripIndent(line, indent);
    char mark = 0;
    int count = 0;
    for (char c : s) {
        if (IsSpaceOrTab(c)) {
            continue;
        }
        if (c != '-' && c != '*' && c != '_') {
            return false;
        }
        if (mark == 0) {
            mark = c;
        } else if (c != mark) {
            return false;
        }
        ++count;
    }
    return count >= 3;
}

bool TryBlockQuoteLine(std::string_view line, std::string* inner)
{
    int indent = IndentColumns(line);
    if (indent > 3) {
        return false;
    }
    std::string_view s = StripIndent(line, indent);
    if (s.empty() || s[0] != '>') {
        return false;
    }
    s.remove_prefix(1);
    if (!s.empty() && IsSpaceOrTab(s[0])) {
        s.remove_prefix(1);
    }
    *inner = std::string(s);
    return true;
}

struct ListMarkerInfo {
    bool ordered = false;
    int indent = 0;
    int contentIndent = 0;
    std::string content;
};

bool TryListMarker(std::string_view line, ListMarkerInfo* out)
{
    int indent = IndentColumns(line);
    if (indent > 3) {
        return false;
    }
    std::string_view s = StripIndent(line, indent);
    if (s.empty()) {
        return false;
    }
    char c = s[0];
    size_t markerLen = 0;
    bool ordered = false;
    if (c == '-' || c == '*' || c == '+') {
        markerLen = 1;
    } else if (std::isdigit(static_cast<unsigned char>(c))) {
        size_t d = 0;
        while (d < s.size() && std::isdigit(static_cast<unsigned char>(s[d]))) {
            ++d;
        }
        if (d == 0 || d > 9) {
            return false;
        }
        if (d >= s.size() || (s[d] != '.' && s[d] != ')')) {
            return false;
        }
        markerLen = d + 1;
        ordered = true;
    } else {
        return false;
    }
    if (markerLen < s.size() && !IsSpaceOrTab(s[markerLen])) {
        return false;
    }
    size_t p = markerLen;
    size_t spaces = 0;
    while (p < s.size() && IsSpaceOrTab(s[p])) {
        ++p;
        ++spaces;
    }
    if (spaces > 4) {
        p = markerLen + 1;
        spaces = 1;
    }
    out->ordered = ordered;
    out->indent = indent;
    out->contentIndent = indent + static_cast<int>(markerLen) +
                         static_cast<int>(spaces == 0 ? 1 : spaces);
    out->content = std::string(s.substr(p));
    return true;
}

bool IsBlockStartLine(std::string_view line)
{
    int indent = IndentColumns(line);
    if (indent > 3) {
        return false;
    }
    int level = 0;
    std::string content;
    if (TryAtxHeading(line, &level, &content)) {
        return true;
    }
    FenceInfo fence;
    if (TryFenceStart(line, &fence)) {
        return true;
    }
    if (IsHorizontalRule(line)) {
        return true;
    }
    std::string inner;
    if (TryBlockQuoteLine(line, &inner)) {
        return true;
    }
    ListMarkerInfo marker;
    if (TryListMarker(line, &marker)) {
        return true;
    }
    return false;
}

struct SlugState {
    std::unordered_map<std::string, int> nextSuffix;
    std::unordered_set<std::string> used;

    std::string MakeUnique(const std::string& base)
    {
        if (used.insert(base).second) {
            return base;
        }
        int& suffix = nextSuffix[base];
        if (suffix < 1) {
            suffix = 1;
        }
        while (true) {
            std::string candidate = base + "-" + std::to_string(suffix++);
            if (used.insert(candidate).second) {
                return candidate;
            }
        }
    }
};

struct ParseContext {
    std::vector<Heading> outline;
    std::vector<BlockSpan> blocks;
    SlugState slugs;
    std::string_view source;
    const std::vector<size_t>* lineStarts = nullptr;
    bool withSourceRanges = false;
};

std::string BlockAttrs(ParseContext& ctx, int firstSourceLine, int lastSourceLine)
{
    if (!ctx.lineStarts || firstSourceLine < 0 || lastSourceLine < firstSourceLine) {
        return "";
    }
    const std::vector<size_t>& starts = *ctx.lineStarts;
    if (static_cast<size_t>(firstSourceLine) >= starts.size() ||
        static_cast<size_t>(lastSourceLine) + 1 >= starts.size()) {
        return "";
    }
    size_t start = starts[static_cast<size_t>(firstSourceLine)];
    size_t end = starts[static_cast<size_t>(lastSourceLine) + 1];
    while (end > start && (ctx.source[end - 1] == '\n' || ctx.source[end - 1] == '\r')) {
        --end;
    }
    ctx.blocks.push_back(BlockSpan{start, end});
    if (!ctx.withSourceRanges) {
        return "";
    }
    return " data-source-start=\"" + std::to_string(start) + "\" data-source-end=\"" +
           std::to_string(end) + "\"";
}

std::string ParseBlocks(const std::vector<std::string>& lines,
                        const std::vector<int>& sourceLines, ParseContext& ctx,
                        bool tightParagraphs);

std::vector<std::string> SplitTableRow(std::string_view line)
{
    size_t b = 0;
    size_t e = line.size();
    while (b < e && IsSpaceOrTab(line[b])) {
        ++b;
    }
    while (e > b && IsSpaceOrTab(line[e - 1])) {
        --e;
    }
    line = line.substr(b, e - b);
    if (!line.empty() && line.front() == '|') {
        line.remove_prefix(1);
    }
    if (!line.empty() && line.back() == '|') {
        line.remove_suffix(1);
    }
    std::vector<std::string> cells;
    std::string current;
    for (char c : line) {
        if (c == '|') {
            cells.push_back(Trim(current));
            current.clear();
        } else {
            current.push_back(c);
        }
    }
    cells.push_back(Trim(current));
    return cells;
}

bool ParseDelimiterCell(std::string_view cell, std::string* alignStyle)
{
    if (cell.empty()) {
        return false;
    }
    bool left = false;
    bool right = false;
    size_t b = 0;
    size_t e = cell.size();
    if (cell[b] == ':') {
        left = true;
        ++b;
    }
    if (e > b && cell[e - 1] == ':') {
        right = true;
        --e;
    }
    if (b >= e) {
        return false;
    }
    for (size_t k = b; k < e; ++k) {
        if (cell[k] != '-') {
            return false;
        }
    }
    if (left && right) {
        *alignStyle = "center";
    } else if (left) {
        alignStyle->assign("left");
    } else if (right) {
        *alignStyle = "right";
    } else {
        alignStyle->clear();
    }
    return true;
}

bool TryParseTable(const std::vector<std::string>& lines,
                   const std::vector<int>& sourceLines, size_t& i, ParseContext& ctx,
                   std::string& out)
{
    if (i + 1 >= lines.size()) {
        return false;
    }
    const std::string& headerLine = lines[i];
    if (headerLine.find('|') == std::string::npos) {
        return false;
    }
    std::vector<std::string> headerCells = SplitTableRow(headerLine);
    std::vector<std::string> delimCells = SplitTableRow(lines[i + 1]);
    if (headerCells.empty() || delimCells.size() != headerCells.size()) {
        return false;
    }
    std::vector<std::string> aligns(headerCells.size());
    for (size_t c = 0; c < delimCells.size(); ++c) {
        if (!ParseDelimiterCell(delimCells[c], &aligns[c])) {
            return false;
        }
    }
    const int firstSourceLine = sourceLines[i];
    std::string html = "<thead>\n<tr>";
    for (size_t c = 0; c < headerCells.size(); ++c) {
        html += "<th";
        if (!aligns[c].empty()) {
            html += " style=\"text-align:" + aligns[c] + "\"";
        }
        html += ">";
        html += RenderInline(Trim(headerCells[c]));
        html += "</th>";
    }
    html += "</tr>\n</thead>\n<tbody>\n";
    size_t j = i + 2;
    while (j < lines.size()) {
        if (IsBlank(lines[j]) || lines[j].find('|') == std::string::npos) {
            break;
        }
        std::vector<std::string> cells = SplitTableRow(lines[j]);
        if (cells.size() > headerCells.size()) {
            cells.resize(headerCells.size());
        }
        while (cells.size() < headerCells.size()) {
            cells.emplace_back();
        }
        html += "<tr>";
        for (size_t c = 0; c < cells.size(); ++c) {
            html += "<td";
            if (!aligns[c].empty()) {
                html += " style=\"text-align:" + aligns[c] + "\"";
            }
            html += ">";
            html += RenderInline(Trim(cells[c]));
            html += "</td>";
        }
        html += "</tr>\n";
        ++j;
    }
    html += "</tbody>\n";
    const std::string attrs = BlockAttrs(ctx, firstSourceLine, sourceLines[j - 1]);
    out += "<table" + attrs + ">\n" + html + "</table>\n";
    i = j;
    return true;
}

bool IsTaskMarker(const std::string& line, bool* checked, std::string* rest)
{
    if (line.size() < 3 || line[0] != '[' || line[2] != ']') {
        return false;
    }
    char mark = line[1];
    if (mark != ' ' && mark != 'x' && mark != 'X') {
        return false;
    }
    if (line.size() > 3 && !IsSpaceOrTab(line[3])) {
        return false;
    }
    size_t p = 3;
    while (p < line.size() && IsSpaceOrTab(line[p])) {
        ++p;
    }
    *checked = mark == 'x' || mark == 'X';
    *rest = line.substr(p);
    return true;
}

bool ParseList(const std::vector<std::string>& lines, const std::vector<int>& sourceLines,
               size_t& i, ParseContext& ctx, std::string& out)
{
    ListMarkerInfo base;
    if (!TryListMarker(lines[i], &base)) {
        return false;
    }
    const int listFirstSourceLine = sourceLines[i];
    struct RawItem {
        int contentIndent = 0;
        std::string firstLine;
        int firstSourceLine = 0;
        std::vector<std::string> continuation;
        std::vector<int> continuationSourceLines;
    };
    std::vector<RawItem> items;
    bool pendingBlank = false;
    const size_t n = lines.size();
    while (i < n) {
        std::string_view line = lines[i];
        if (IsBlank(line)) {
            if (!items.empty()) {
                items.back().continuation.emplace_back();
                items.back().continuationSourceLines.push_back(sourceLines[i]);
            }
            pendingBlank = true;
            ++i;
            continue;
        }
        int indent = IndentColumns(line);
        ListMarkerInfo marker;
        bool isMarker = TryListMarker(line, &marker);
        if (isMarker && marker.indent == base.indent) {
            if (marker.ordered != base.ordered) {
                break;
            }
            RawItem item;
            item.contentIndent = marker.contentIndent;
            item.firstLine = marker.content;
            item.firstSourceLine = sourceLines[i];
            items.push_back(std::move(item));
            pendingBlank = false;
            ++i;
            continue;
        }
        if (indent <= base.indent) {
            if (pendingBlank || IsBlockStartLine(line)) {
                break;
            }
            items.back().continuation.emplace_back(
                std::string(StripIndent(line, base.indent)));
            items.back().continuationSourceLines.push_back(sourceLines[i]);
            pendingBlank = false;
            ++i;
            continue;
        }
        items.back().continuation.emplace_back(
            std::string(StripIndent(line, items.back().contentIndent)));
        items.back().continuationSourceLines.push_back(sourceLines[i]);
        pendingBlank = false;
        ++i;
    }

    const std::string listAttrs =
        BlockAttrs(ctx, listFirstSourceLine, sourceLines[i - 1]);
    std::string result = base.ordered ? "<ol" : "<ul";
    result += listAttrs;
    result += ">\n";
    for (auto& raw : items) {
        while (!raw.continuation.empty() && IsBlank(raw.continuation.back())) {
            raw.continuation.pop_back();
            raw.continuationSourceLines.pop_back();
        }
        bool isTask = false;
        bool checked = false;
        std::string first = raw.firstLine;
        std::string rest;
        if (IsTaskMarker(first, &checked, &rest)) {
            isTask = true;
            first = rest;
        }
        std::vector<std::string> itemLines;
        itemLines.push_back(first);
        std::vector<int> itemSourceLines;
        itemSourceLines.push_back(raw.firstSourceLine);
        for (size_t k = 0; k < raw.continuation.size(); ++k) {
            itemLines.push_back(raw.continuation[k]);
            itemSourceLines.push_back(raw.continuationSourceLines[k]);
        }
        std::string inner = ParseBlocks(itemLines, itemSourceLines, ctx, true);
        while (!inner.empty() && inner.back() == '\n') {
            inner.pop_back();
        }
        result += "<li";
        if (isTask) {
            result += " class=\"task-list-item\"";
        }
        result += BlockAttrs(ctx, itemSourceLines.front(), itemSourceLines.back());
        result += ">";
        if (isTask) {
            result += "<input type=\"checkbox\" disabled";
            if (checked) {
                result += " checked";
            }
            result += ">";
            if (!inner.empty()) {
                result += " ";
            }
        }
        result += inner;
        result += "</li>\n";
    }
    result += base.ordered ? "</ol>\n" : "</ul>\n";
    out += result;
    return true;
}

std::string ParseBlocks(const std::vector<std::string>& lines,
                        const std::vector<int>& sourceLines, ParseContext& ctx,
                        bool tightParagraphs)
{
    std::string out;
    const size_t n = lines.size();
    size_t i = 0;
    while (i < n) {
        if (IsBlank(lines[i])) {
            ++i;
            continue;
        }
        FenceInfo fence;
        if (TryFenceStart(lines[i], &fence)) {
            size_t j = i + 1;
            std::string code;
            while (j < n && !IsFenceClose(lines[j], fence.ch, fence.len)) {
                code += lines[j];
                code += '\n';
                ++j;
            }
            if (j < n) {
                ++j;
            }
            const std::string attrs = BlockAttrs(ctx, sourceLines[i], sourceLines[j - 1]);
            std::string lang = FirstWord(fence.info);
            out += "<pre" + attrs + "><code";
            if (!lang.empty()) {
                out += " class=\"language-";
                out += EscapeHtml(lang);
                out += "\"";
            }
            out += ">";
            out += EscapeHtml(code);
            out += "</code></pre>\n";
            i = j;
            continue;
        }
        int level = 0;
        std::string headingContent;
        if (TryAtxHeading(lines[i], &level, &headingContent)) {
            std::string plain = InlinePlainText(headingContent);
            std::string slug = ctx.slugs.MakeUnique(Slugify(plain));
            std::string html = RenderInline(headingContent);
            std::string tag = "h" + std::to_string(level);
            const std::string attrs = BlockAttrs(ctx, sourceLines[i], sourceLines[i]);
            out += "<" + tag + " id=\"" + EscapeHtml(slug) + "\"" + attrs + ">" + html + "</" +
                   tag + ">\n";
            ctx.outline.push_back(Heading{level, plain, slug, sourceLines[i]});
            ++i;
            continue;
        }
        if (IsHorizontalRule(lines[i])) {
            const std::string attrs = BlockAttrs(ctx, sourceLines[i], sourceLines[i]);
            out += "<hr" + attrs + ">\n";
            ++i;
            continue;
        }
        std::string quoteLine;
        if (TryBlockQuoteLine(lines[i], &quoteLine)) {
            std::vector<std::string> innerLines;
            std::vector<int> innerSourceLines;
            size_t j = i;
            std::string stripped;
            while (j < n && TryBlockQuoteLine(lines[j], &stripped)) {
                innerLines.push_back(stripped);
                innerSourceLines.push_back(sourceLines[j]);
                ++j;
            }
            std::string inner = ParseBlocks(innerLines, innerSourceLines, ctx, false);
            const std::string attrs = BlockAttrs(ctx, sourceLines[i], sourceLines[j - 1]);
            out += "<blockquote" + attrs + ">\n";
            out += inner;
            out += "</blockquote>\n";
            i = j;
            continue;
        }
        ListMarkerInfo listMarker;
        if (TryListMarker(lines[i], &listMarker)) {
            size_t before = i;
            if (ParseList(lines, sourceLines, i, ctx, out)) {
                if (i == before) {
                    ++i;
                }
                continue;
            }
        }
        if (TryParseTable(lines, sourceLines, i, ctx, out)) {
            continue;
        }
        std::vector<std::string> paraLines;
        size_t j = i;
        while (j < n && !IsBlank(lines[j])) {
            if (j > i && IsBlockStartLine(lines[j])) {
                break;
            }
            int ind = IndentColumns(lines[j]);
            paraLines.emplace_back(StripIndent(lines[j], std::min(ind, 3)));
            ++j;
        }
        std::string joined;
        for (size_t k = 0; k < paraLines.size(); ++k) {
            if (k > 0) {
                joined += '\n';
            }
            joined += paraLines[k];
        }
        std::string inlineHtml = RenderInline(joined);
        if (tightParagraphs) {
            out += inlineHtml;
            out += '\n';
        } else {
            const std::string attrs = BlockAttrs(ctx, sourceLines[i], sourceLines[j - 1]);
            out += "<p" + attrs + ">";
            out += inlineHtml;
            out += "</p>\n";
        }
        i = j;
    }
    return out;
}

}  // namespace

std::string Slugify(std::string_view text)
{
    std::string out;
    out.reserve(text.size());
    bool pendingHyphen = false;
    auto flushHyphen = [&]() {
        if (pendingHyphen && !out.empty() && out.back() != '-') {
            out.push_back('-');
        }
        pendingHyphen = false;
    };
    for (unsigned char uc : text) {
        char c = static_cast<char>(uc);
        if (c == ' ' || c == '\t' || c == '\n' || c == '\r' || c == '-') {
            pendingHyphen = true;
            continue;
        }
        if (uc >= 0x80) {
            flushHyphen();
            out.push_back(c);
            continue;
        }
        if (std::isalnum(uc)) {
            flushHyphen();
            out.push_back(static_cast<char>(std::tolower(uc)));
            continue;
        }
        if (c == '_') {
            flushHyphen();
            out.push_back('_');
            continue;
        }
    }
    while (!out.empty() && out.back() == '-') {
        out.pop_back();
    }
    if (out.empty()) {
        return "section";
    }
    return out;
}

RenderResult RenderMarkdown(std::string_view markdown, bool withSourceRanges)
{
    ParseContext ctx;
    std::vector<size_t> lineStarts;
    std::vector<std::string> lines = SplitLines(markdown, &lineStarts);
    lineStarts.push_back(markdown.size());
    std::vector<int> sourceLines(lines.size());
    std::iota(sourceLines.begin(), sourceLines.end(), 0);
    ctx.source = markdown;
    ctx.lineStarts = &lineStarts;
    ctx.withSourceRanges = withSourceRanges;
    RenderResult result;
    result.html = ParseBlocks(lines, sourceLines, ctx, false);
    result.outline = std::move(ctx.outline);
    result.blocks = std::move(ctx.blocks);
    return result;
}

}  // namespace markpad
