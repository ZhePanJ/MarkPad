#pragma once

#include <cstddef>
#include <string>
#include <vector>

#include "annotations/anchor.h"

namespace markpad {

struct Annotation {
    std::string id;
    std::string comment;
    std::string createdAt;
    std::string updatedAt;
    AnnotationAnchor anchor;

    // 运行时状态，不写入旁路文件。
    ReanchorStatus status = ReanchorStatus::Attached;
    size_t resolvedStart = 0;
    size_t resolvedEnd = 0;
};

struct AnnotationLoadResult {
    bool exists = false;
    bool corrupted = false;
    std::vector<Annotation> annotations;
};

std::string ResolveAnnotationSidecarPath(const std::string& documentPath,
                                         const std::string& workspaceRoot,
                                         const std::string& fallbackDataDir);
AnnotationLoadResult LoadAnnotations(const std::string& filePath);
bool SaveAnnotations(const std::string& filePath, const std::string& documentLabel,
                     const std::vector<Annotation>& annotations);

}  // namespace markpad
