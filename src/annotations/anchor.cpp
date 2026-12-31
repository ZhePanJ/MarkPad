#include "annotations/anchor.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <limits>
#include <set>
#include <string>
#include <string_view>
#include <vector>

namespace markpad {
namespace {

constexpr size_t kContextCodePoints = 64;
constexpr double kDistanceScale = 1024.0;

struct Utf8Index {
    std::u32string cps;
    std::vector<size_t> bytes;  // cps.size() + 1 个码点的字节偏移
};

bool DecodeOne(std::string_view text, size_t pos, char32_t& cp, size_t& length)
{
    if (pos >= text.size()) {
        return false;
    }
    const unsigned char c = static_cast<unsigned char>(text[pos]);
    if (c < 0x80) {
        cp = c;
        length = 1;
        return true;
    }
    size_t extra = 0;
    char32_t value = 0;
    if ((c & 0xE0) == 0xC0) {
        extra = 1;
        value = c & 0x1F;
    } else if ((c & 0xF0) == 0xE0) {
        extra = 2;
        value = c & 0x0F;
    } else if ((c & 0xF8) == 0xF0) {
        extra = 3;
        value = c & 0x07;
    } else {
        cp = 0xFFFD;
        length = 1;
        return true;
    }
    if (pos + extra >= text.size()) {
        cp = 0xFFFD;
        length = 1;
        return true;
    }
    for (size_t k = 1; k <= extra; ++k) {
        const unsigned char cc = static_cast<unsigned char>(text[pos + k]);
        if ((cc & 0xC0) != 0x80) {
            cp = 0xFFFD;
            length = 1;
            return true;
        }
        value = (value << 6) | (cc & 0x3F);
    }
    cp = value;
    length = extra + 1;
    return true;
}

Utf8Index BuildIndex(std::string_view text)
{
    Utf8Index index;
    index.bytes.push_back(0);
    size_t i = 0;
    while (i < text.size()) {
        char32_t cp = 0;
        size_t len = 0;
        DecodeOne(text, i, cp, len);
        index.cps.push_back(cp);
        i += len;
        index.bytes.push_back(i);
    }
    return index;
}

size_t CpIndexForByte(const Utf8Index& index, size_t byteOffset)
{
    if (byteOffset >= index.bytes.back()) {
        return index.cps.size();
    }
    const auto it = std::lower_bound(index.bytes.begin(), index.bytes.end(), byteOffset);
    const size_t cp = static_cast<size_t>(it - index.bytes.begin());
    return std::min(cp, index.cps.size());
}

size_t Levenshtein(const std::u32string& a, const std::u32string& b)
{
    const size_t n = a.size();
    const size_t m = b.size();
    std::vector<size_t> prev(m + 1);
    std::vector<size_t> cur(m + 1);
    for (size_t j = 0; j <= m; ++j) {
        prev[j] = j;
    }
    for (size_t i = 1; i <= n; ++i) {
        cur[0] = i;
        for (size_t j = 1; j <= m; ++j) {
            const size_t cost = a[i - 1] == b[j - 1] ? 0 : 1;
            cur[j] = std::min({ prev[j] + 1, cur[j - 1] + 1, prev[j - 1] + cost });
        }
        std::swap(prev, cur);
    }
    return prev[m];
}

double Similarity(const std::u32string& a, const std::u32string& b)
{
    const size_t maxLen = std::max(a.size(), b.size());
    if (maxLen == 0) {
        return 1.0;
    }
    const size_t dist = Levenshtein(a, b);
    return 1.0 - static_cast<double>(dist) / static_cast<double>(maxLen);
}

int LineNumberForByte(std::string_view content, size_t byteOffset)
{
    const size_t limit = std::min(byteOffset, content.size());
    return static_cast<int>(std::count(content.begin(), content.begin() + limit, '\n'));
}

std::vector<size_t> ComputeLineStarts(std::string_view content)
{
    std::vector<size_t> starts;
    starts.push_back(0);
    for (size_t i = 0; i < content.size(); ++i) {
        if (content[i] == '\n') {
            starts.push_back(i + 1);
        }
    }
    return starts;
}

std::vector<std::string> HeadingPathForLine(const std::vector<Heading>& outline, int line)
{
    struct Frame {
        int level;
        std::string text;
    };
    std::vector<Frame> stack;
    for (const Heading& heading : outline) {
        if (heading.line > line) {
            continue;
        }
        while (!stack.empty() && stack.back().level >= heading.level) {
            stack.pop_back();
        }
        stack.push_back(Frame{heading.level, heading.text});
    }
    std::vector<std::string> path;
    path.reserve(stack.size());
    for (const Frame& frame : stack) {
        path.push_back(frame.text);
    }
    return path;
}

double StructureScore(const std::vector<std::string>& stored, const std::vector<std::string>& cand)
{
    if (stored.empty() && cand.empty()) {
        return 1.0;
    }
    if (stored == cand) {
        return 1.0;
    }
    if (!stored.empty() && !cand.empty() && !stored.front().empty() && stored.front() == cand.front()) {
        return 0.5;
    }
    return 0.0;
}

bool FindEnclosingBlockIn(const std::vector<BlockSpan>& blocks, size_t startByte, size_t endByte,
                          BlockSpan* out)
{
    bool found = false;
    BlockSpan best;
    size_t bestSize = std::numeric_limits<size_t>::max();
    for (const BlockSpan& block : blocks) {
        if (block.start <= startByte && block.end >= endByte && block.end > block.start) {
            const size_t size = block.end - block.start;
            if (!found || size < bestSize) {
                found = true;
                best = block;
                bestSize = size;
            }
        }
    }
    if (found && out) {
        *out = best;
    }
    return found;
}

}  // namespace

std::string NormalizeLf(std::string_view text)
{
    std::string out;
    out.reserve(text.size());
    for (size_t i = 0; i < text.size(); ++i) {
        if (text[i] == '\r') {
            if (i + 1 < text.size() && text[i + 1] == '\n') {
                ++i;
            }
            out.push_back('\n');
        } else {
            out.push_back(text[i]);
        }
    }
    return out;
}

std::string ContentFingerprint(std::string_view normalizedContent)
{
    uint64_t hash = 1469598103934665603ULL;
    for (unsigned char c : normalizedContent) {
        hash ^= static_cast<uint64_t>(c);
        hash *= 1099511628211ULL;
    }
    char buffer[17];
    std::snprintf(buffer, sizeof(buffer), "%016llx", static_cast<unsigned long long>(hash));
    return std::string(buffer);
}

size_t CodePointCount(std::string_view utf8)
{
    size_t count = 0;
    size_t i = 0;
    while (i < utf8.size()) {
        char32_t cp = 0;
        size_t len = 0;
        DecodeOne(utf8, i, cp, len);
        i += len;
        ++count;
    }
    return count;
}

double NormalizedLevenshteinSimilarity(const std::string& a, const std::string& b)
{
    return Similarity(BuildIndex(a).cps, BuildIndex(b).cps);
}

std::vector<std::string> HeadingPathAt(const std::string& normalizedContent, size_t byteOffset)
{
    const RenderResult rendered = RenderMarkdown(normalizedContent, false);
    return HeadingPathForLine(rendered.outline, LineNumberForByte(normalizedContent, byteOffset));
}

bool FindEnclosingBlock(const std::string& normalizedContent, size_t startByte, size_t endByte,
                        BlockSpan* out)
{
    const RenderResult rendered = RenderMarkdown(normalizedContent, false);
    return FindEnclosingBlockIn(rendered.blocks, startByte, endByte, out);
}

AnnotationAnchor BuildAnchor(const std::string& normalizedContent, size_t startByte,
                             size_t endByte)
{
    AnnotationAnchor anchor;
    const Utf8Index index = BuildIndex(normalizedContent);
    const size_t clampedStart = std::min(startByte, normalizedContent.size());
    const size_t clampedEnd = std::min(std::max(endByte, clampedStart), normalizedContent.size());
    const size_t startCp = CpIndexForByte(index, clampedStart);
    const size_t endCp = std::max(startCp, CpIndexForByte(index, clampedEnd));
    const size_t start = index.bytes[startCp];
    const size_t end = index.bytes[endCp];

    anchor.quote = normalizedContent.substr(start, end - start);
    const size_t prefixStartCp = startCp > kContextCodePoints ? startCp - kContextCodePoints : 0;
    anchor.prefix = normalizedContent.substr(index.bytes[prefixStartCp],
                                             index.bytes[startCp] - index.bytes[prefixStartCp]);
    const size_t suffixEndCp = std::min(index.cps.size(), endCp + kContextCodePoints);
    anchor.suffix = normalizedContent.substr(index.bytes[endCp],
                                             index.bytes[suffixEndCp] - index.bytes[endCp]);
    anchor.startOffset = start;
    anchor.endOffset = end;
    anchor.startLine = LineNumberForByte(normalizedContent, start);
    anchor.contentHash = ContentFingerprint(normalizedContent);

    const RenderResult rendered = RenderMarkdown(normalizedContent, false);
    anchor.headingPath = HeadingPathForLine(rendered.outline, anchor.startLine);

    int headingLine = -1;
    for (const Heading& heading : rendered.outline) {
        if (heading.line <= anchor.startLine && heading.line >= headingLine) {
            headingLine = heading.line;
        }
    }
    size_t headingStartByte = 0;
    if (headingLine >= 0) {
        const std::vector<size_t> lineStarts = ComputeLineStarts(normalizedContent);
        if (static_cast<size_t>(headingLine) < lineStarts.size()) {
            headingStartByte = lineStarts[static_cast<size_t>(headingLine)];
        }
    }
    BlockSpan enclosing;
    if (FindEnclosingBlockIn(rendered.blocks, start, end, &enclosing)) {
        std::set<size_t> seenStarts;
        int blockIndex = 0;
        for (const BlockSpan& block : rendered.blocks) {
            if (block.start >= headingStartByte && block.start < enclosing.start &&
                seenStarts.insert(block.start).second) {
                ++blockIndex;
            }
        }
        anchor.blockIndex = blockIndex;
    }
    return anchor;
}

ReanchorResult ReanchorAnnotation(const AnnotationAnchor& anchor,
                                  const std::string& normalizedContent)
{
    ReanchorResult result;
    result.anchor = anchor;
    if (anchor.quote.empty()) {
        return result;
    }

    if (ContentFingerprint(normalizedContent) == anchor.contentHash &&
        anchor.startOffset <= anchor.endOffset && anchor.endOffset <= normalizedContent.size() &&
        normalizedContent.compare(anchor.startOffset, anchor.endOffset - anchor.startOffset,
                                  anchor.quote) == 0) {
        result.status = ReanchorStatus::Attached;
        result.start = anchor.startOffset;
        result.end = anchor.endOffset;
        result.score = 1.0;
        return result;
    }

    const Utf8Index index = BuildIndex(normalizedContent);
    const std::u32string quote = BuildIndex(anchor.quote).cps;
    if (quote.empty() || quote.size() > index.cps.size()) {
        return result;
    }
    const Utf8Index prefixIndex = BuildIndex(anchor.prefix);
    const Utf8Index suffixIndex = BuildIndex(anchor.suffix);
    const size_t prefixLen = prefixIndex.cps.size();
    const size_t suffixLen = suffixIndex.cps.size();
    const RenderResult rendered = RenderMarkdown(normalizedContent, false);
    const size_t oldStartCp = CpIndexForByte(index, anchor.startOffset);

    double best = -1.0;
    double second = -1.0;
    size_t bestCp = 0;
    const size_t lastStart = index.cps.size() - quote.size();
    for (size_t i = 0; i <= lastStart; ++i) {
        if (!std::equal(quote.begin(), quote.end(), index.cps.begin() + static_cast<ptrdiff_t>(i))) {
            continue;
        }

        double prefSim = 0.0;
        if (prefixLen > 0) {
            const size_t available = std::min(prefixLen, i);
            if (available > 0) {
                const std::u32string stored(
                    prefixIndex.cps.end() - static_cast<ptrdiff_t>(available),
                    prefixIndex.cps.end());
                const std::u32string actual(index.cps.begin() + static_cast<ptrdiff_t>(i - available),
                                            index.cps.begin() + static_cast<ptrdiff_t>(i));
                prefSim = Similarity(stored, actual);
            }
        }
        double sufSim = 0.0;
        if (suffixLen > 0) {
            const size_t quoteEnd = i + quote.size();
            const size_t available = std::min(suffixLen, index.cps.size() - quoteEnd);
            if (available > 0) {
                const std::u32string stored(suffixIndex.cps.begin(),
                                            suffixIndex.cps.begin() + static_cast<ptrdiff_t>(available));
                const std::u32string actual(
                    index.cps.begin() + static_cast<ptrdiff_t>(quoteEnd),
                    index.cps.begin() + static_cast<ptrdiff_t>(quoteEnd + available));
                sufSim = Similarity(stored, actual);
            }
        }
        const double context =
            (prefixLen + suffixLen) > 0
                ? (static_cast<double>(prefixLen) * prefSim +
                   static_cast<double>(suffixLen) * sufSim) /
                      static_cast<double>(prefixLen + suffixLen)
                : 0.5;

        const double distance =
            std::exp(-std::fabs(static_cast<double>(i) - static_cast<double>(oldStartCp)) /
                     kDistanceScale);

        const size_t candByteStart = index.bytes[i];
        const int candLine = LineNumberForByte(normalizedContent, candByteStart);
        const std::vector<std::string> candPath = HeadingPathForLine(rendered.outline, candLine);
        const double structure = StructureScore(anchor.headingPath, candPath);
        const double score = 0.65 * context + 0.25 * distance + 0.10 * structure;

        if (score > best) {
            second = best;
            best = score;
            bestCp = i;
        } else if (score > second) {
            second = score;
        }
    }

    if (best < 0.0) {
        return result;
    }
    const bool accepted =
        best >= 0.70 && (second < 0.0 || (best - second) >= 0.15);
    if (!accepted) {
        result.score = best;
        return result;
    }

    const size_t bestStart = index.bytes[bestCp];
    const size_t bestEnd = index.bytes[bestCp + quote.size()];
    result.status = ReanchorStatus::Attached;
    result.start = bestStart;
    result.end = bestEnd;
    result.score = best;
    result.anchor = BuildAnchor(normalizedContent, bestStart, bestEnd);
    return result;
}

}  // namespace markpad
