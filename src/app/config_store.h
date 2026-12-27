#pragma once

#include <string>

namespace markpad {

struct AppConfig {
    std::string lastWorkspace;       // 上次打开的工作区路径，默认 ""
    bool autoSnapshot = true;        // 保存时自动快照
    bool historyVisible = true;      // 版本历史面板是否显示
    int frameX = -1;
    int frameY = -1;                 // 窗口位置（-1 = 默认居中）
    int frameWidth = 1280;
    int frameHeight = 800;
    int leftWidth = 220;             // 左侧文件树宽度
    int rightWidth = 220;            // 右侧大纲宽度
    int historyHeight = 200;         // 底部历史面板高度
};

class ConfigStore {
public:
    explicit ConfigStore(const std::string& filePath);

    AppConfig Load() const;          // 文件缺失/损坏/字段非法时回退默认值
    bool Save(const AppConfig& config) const;

private:
    std::string m_filePath;
};

}  // namespace markpad
