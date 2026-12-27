#include "app/config_store.h"

#include <cerrno>
#include <climits>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <string>
#include <system_error>

namespace markpad {

namespace {

namespace fs = std::filesystem;

std::string TrimAscii(const std::string& value)
{
    size_t begin = 0;
    while (begin < value.size() &&
           (value[begin] == ' ' || value[begin] == '\t' || value[begin] == '\r' ||
            value[begin] == '\n')) {
        ++begin;
    }
    size_t end = value.size();
    while (end > begin &&
           (value[end - 1] == ' ' || value[end - 1] == '\t' || value[end - 1] == '\r' ||
            value[end - 1] == '\n')) {
        --end;
    }
    return value.substr(begin, end - begin);
}

bool ParseInt(const std::string& text, int& out)
{
    const std::string trimmed = TrimAscii(text);
    if (trimmed.empty()) {
        return false;
    }
    errno = 0;
    char* end = nullptr;
    const long long value = std::strtoll(trimmed.c_str(), &end, 10);
    if (errno == ERANGE || end == trimmed.c_str() || *end != '\0' || value < INT_MIN ||
        value > INT_MAX) {
        return false;
    }
    out = static_cast<int>(value);
    return true;
}

bool ParseBool(const std::string& text, bool& out)
{
    std::string trimmed = TrimAscii(text);
    for (char& ch : trimmed) {
        if (ch >= 'A' && ch <= 'Z') {
            ch = static_cast<char>(ch - 'A' + 'a');
        }
    }
    if (trimmed == "true" || trimmed == "1") {
        out = true;
        return true;
    }
    if (trimmed == "false" || trimmed == "0") {
        out = false;
        return true;
    }
    return false;
}

std::string BoolToString(bool value)
{
    return value ? "true" : "false";
}

}  // namespace

ConfigStore::ConfigStore(const std::string& filePath)
    : m_filePath(filePath)
{
}

AppConfig ConfigStore::Load() const
{
    AppConfig config;
    if (m_filePath.empty()) {
        return config;
    }
    std::ifstream input(fs::u8path(m_filePath), std::ios::binary);
    if (!input.is_open()) {
        return config;
    }

    std::string line;
    bool firstLine = true;
    while (std::getline(input, line)) {
        if (firstLine) {
            firstLine = false;
            if (line.size() >= 3 && static_cast<unsigned char>(line[0]) == 0xEF &&
                static_cast<unsigned char>(line[1]) == 0xBB &&
                static_cast<unsigned char>(line[2]) == 0xBF) {
                line.erase(0, 3);
            }
        }
        if (!line.empty() && line.back() == '\r') {
            line.pop_back();
        }
        const size_t equalsPos = line.find('=');
        if (equalsPos == std::string::npos) {
            continue;
        }
        const std::string key = TrimAscii(line.substr(0, equalsPos));
        const std::string value = TrimAscii(line.substr(equalsPos + 1));
        if (key.empty()) {
            continue;
        }

        if (key == "lastWorkspace") {
            config.lastWorkspace = value;
        } else if (key == "autoSnapshot") {
            bool parsed = config.autoSnapshot;
            if (ParseBool(value, parsed)) {
                config.autoSnapshot = parsed;
            }
        } else if (key == "historyVisible") {
            bool parsed = config.historyVisible;
            if (ParseBool(value, parsed)) {
                config.historyVisible = parsed;
            }
        } else if (key == "frameX") {
            int parsed = config.frameX;
            if (ParseInt(value, parsed)) {
                config.frameX = parsed;
            }
        } else if (key == "frameY") {
            int parsed = config.frameY;
            if (ParseInt(value, parsed)) {
                config.frameY = parsed;
            }
        } else if (key == "frameWidth") {
            int parsed = config.frameWidth;
            if (ParseInt(value, parsed)) {
                config.frameWidth = parsed;
            }
        } else if (key == "frameHeight") {
            int parsed = config.frameHeight;
            if (ParseInt(value, parsed)) {
                config.frameHeight = parsed;
            }
        } else if (key == "leftWidth") {
            int parsed = config.leftWidth;
            if (ParseInt(value, parsed)) {
                config.leftWidth = parsed;
            }
        } else if (key == "rightWidth") {
            int parsed = config.rightWidth;
            if (ParseInt(value, parsed)) {
                config.rightWidth = parsed;
            }
        } else if (key == "historyHeight") {
            int parsed = config.historyHeight;
            if (ParseInt(value, parsed)) {
                config.historyHeight = parsed;
            }
        }
        // 未知键忽略。
    }
    return config;
}

bool ConfigStore::Save(const AppConfig& config) const
{
    if (m_filePath.empty()) {
        return false;
    }
    const fs::path path = fs::u8path(m_filePath);
    const fs::path parent = path.parent_path();
    if (!parent.empty()) {
        std::error_code ec;
        fs::create_directories(parent, ec);
        if (ec) {
            return false;
        }
    }

    std::ofstream output(path, std::ios::binary | std::ios::trunc);
    if (!output.is_open()) {
        return false;
    }
    output << "lastWorkspace=" << config.lastWorkspace << '\n';
    output << "autoSnapshot=" << BoolToString(config.autoSnapshot) << '\n';
    output << "historyVisible=" << BoolToString(config.historyVisible) << '\n';
    output << "frameX=" << config.frameX << '\n';
    output << "frameY=" << config.frameY << '\n';
    output << "frameWidth=" << config.frameWidth << '\n';
    output << "frameHeight=" << config.frameHeight << '\n';
    output << "leftWidth=" << config.leftWidth << '\n';
    output << "rightWidth=" << config.rightWidth << '\n';
    output << "historyHeight=" << config.historyHeight << '\n';
    output.flush();
    if (!output.good()) {
        return false;
    }
    output.close();
    return output.good();
}

}  // namespace markpad
