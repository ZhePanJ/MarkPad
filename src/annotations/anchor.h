#pragma once

#include <cstddef>
#include <string>
#include <string_view>
#include <vector>

#include "core/markdown.h"

namespace markpad {

struct AnnotationAnchor {
    std::string quote;
    std::string prefix;
    std::string suffix;
    size_t startOffset = 0;
    size_t endOffset = 0;
    int startLine = 0;
    std::vector<std::string> headingPath;
    int blockIndex = 0;
    std::string contentHash;
};

enum class ReanchorStatus { Attached, Orphan };

struct ReanchorResult {
    ReanchorStatus status = ReanchorStatus::Orphan;
    size_t start = 0;
    size_t end = 0;
    double score = 0.0;
    AnnotationAnchor anchor;
};

std::string NormalizeLf(std::string_view text);
std::string ContentFingerprint(std::string_view normalizedContent);
size_t CodePointCount(std::string_view utf8);
double NormalizedLevenshteinSimilarity(const std::string& a, const std::string& b);

AnnotationAnchor BuildAnchor(const std::string& normalizedContent, size_t startByte,
                             size_t endByte);
ReanchorResult ReanchorAnnotation(const AnnotationAnchor& anchor,
                                  const std::string& normalizedContent);

std::vector<std::string> HeadingPathAt(const std::string& normalizedContent, size_t byteOffset);
bool FindEnclosingBlock(const std::string& normalizedContent, size_t startByte, size_t endByte,
                        BlockSpan* out);

}  // namespace markpad
