#include "workspace/workspace_model.h"

#include <algorithm>
#include <cctype>
#include <filesystem>
#include <system_error>

namespace markpad {

namespace {

namespace fs = std::filesystem;

std::string CanonicalPath(const fs::path& path)
{
    std::error_code ec;
    const fs::path canonical = fs::weakly_canonical(path, ec);
    if (ec) {
        return path.u8string();
    }
    return canonical.u8string();
}

bool IsHiddenName(const std::string& name)
{
    return name.empty() || name.front() == '.';
}

std::string LowerAscii(std::string value)
{
    std::transform(value.begin(), value.end(), value.begin(),
                   [](unsigned char ch) { return static_cast<char>(std::tolower(ch)); });
    return value;
}

bool HasMarkdownExtension(const fs::path& path)
{
    const std::string ext = LowerAscii(path.extension().u8string());
    return ext == ".md" || ext == ".markdown";
}

bool NameLess(const std::string& left, const std::string& right)
{
    const std::string leftLower = LowerAscii(left);
    const std::string rightLower = LowerAscii(right);
    if (leftLower != rightLower) {
        return leftLower < rightLower;
    }
    return left < right;
}

void SortEntries(std::vector<WorkspaceEntry>& entries)
{
    std::sort(entries.begin(), entries.end(),
              [](const WorkspaceEntry& left, const WorkspaceEntry& right) {
                  if (left.isDirectory != right.isDirectory) {
                      return left.isDirectory;
                  }
                  return NameLess(left.name, right.name);
              });
}

enum class DirectoryScanState {
    Unreadable,
    Empty,
    HasEntries,
};

DirectoryScanState ScanDirectory(const fs::path& directoryPath,
                                 std::vector<WorkspaceEntry>& out)
{
    std::error_code ec;
    fs::directory_iterator iterator(directoryPath, ec);
    if (ec) {
        return DirectoryScanState::Unreadable;
    }

    bool hasNonHiddenEntries = false;
    const fs::directory_iterator end;
    for (; iterator != end; iterator.increment(ec)) {
        if (ec) {
            break;
        }
        const fs::directory_entry& entry = *iterator;

        const std::string name = entry.path().filename().u8string();
        if (IsHiddenName(name)) {
            continue;
        }
        hasNonHiddenEntries = true;

        std::error_code entryEc;
        if (entry.is_symlink(entryEc) || entryEc) {
            continue;
        }

        if (entry.is_directory(entryEc)) {
            if (entryEc) {
                continue;
            }
            std::vector<WorkspaceEntry> children;
            const DirectoryScanState childState = ScanDirectory(entry.path(), children);
            if (childState == DirectoryScanState::Unreadable) {
                continue;
            }
            if (childState == DirectoryScanState::HasEntries && children.empty()) {
                continue;
            }
            WorkspaceEntry dirEntry;
            dirEntry.name = name;
            dirEntry.path = CanonicalPath(entry.path());
            dirEntry.isDirectory = true;
            dirEntry.children = std::move(children);
            out.push_back(std::move(dirEntry));
        } else if (entry.is_regular_file(entryEc)) {
            if (entryEc || !HasMarkdownExtension(entry.path())) {
                continue;
            }
            WorkspaceEntry fileEntry;
            fileEntry.name = name;
            fileEntry.path = CanonicalPath(entry.path());
            fileEntry.isDirectory = false;
            out.push_back(std::move(fileEntry));
        }
    }

    SortEntries(out);
    return hasNonHiddenEntries ? DirectoryScanState::HasEntries : DirectoryScanState::Empty;
}

}  // namespace

std::optional<WorkspaceEntry> ScanWorkspace(const std::string& rootDir)
{
    if (rootDir.empty()) {
        return std::nullopt;
    }
    const fs::path inputPath = fs::u8path(rootDir);
    std::error_code ec;
    if (!fs::is_directory(inputPath, ec) || ec) {
        return std::nullopt;
    }

    fs::path rootPath = fs::weakly_canonical(inputPath, ec);
    if (ec) {
        ec.clear();
        rootPath = fs::absolute(inputPath, ec);
        if (ec) {
            rootPath = inputPath;
        }
    }

    WorkspaceEntry root;
    root.name = rootPath.filename().u8string();
    if (root.name.empty()) {
        root.name = rootPath.u8string();
    }
    root.path = rootPath.u8string();
    root.isDirectory = true;
    ScanDirectory(rootPath, root.children);
    return root;
}

}  // namespace markpad
