#pragma once

#include <optional>
#include <string>
#include <vector>

namespace markpad {

struct WorkspaceEntry {
    std::string name;      // 显示名（目录名或文件名）
    std::string path;      // 规范化后的绝对路径
    bool isDirectory = false;
    std::vector<WorkspaceEntry> children;  // 仅目录有子项
};

// 扫描 rootDir 下的 Markdown 文件，以及包含 Markdown 或为空白的目录。
// rootDir 不存在或不是目录返回 std::nullopt。
std::optional<WorkspaceEntry> ScanWorkspace(const std::string& rootDir);

}  // namespace markpad
