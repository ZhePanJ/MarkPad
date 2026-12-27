#pragma once

#include <string>
#include <vector>

namespace markpad::git {

struct CommandResult {
    bool started = false;  // 进程是否成功启动
    int exitCode = -1;
    std::string out;  // stdout（原始字节，UTF-8）
    std::string err;  // stderr
    bool Ok() const { return started && exitCode == 0; }
};

// 以 argv 方式执行 git（禁止拼接 shell）；自动附加 -C repoDir、-c core.quotepath=false。
CommandResult RunGit(const std::string& repoDir, const std::vector<std::string>& args);

}  // namespace markpad::git
