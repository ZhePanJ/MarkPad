#include "test_util.h"

#include <filesystem>
#include <fstream>
#include <string>

#include <unistd.h>

#include "app/config_store.h"

using markpad::AppConfig;
using markpad::ConfigStore;

namespace {

namespace fs = std::filesystem;

class TempDir {
public:
    TempDir()
    {
        path_ = fs::temp_directory_path() /
                ("markpad_config_test_" + std::to_string(static_cast<long>(::getpid())));
        std::error_code ec;
        fs::remove_all(path_, ec);
        fs::create_directories(path_);
    }

    ~TempDir()
    {
        std::error_code ec;
        fs::remove_all(path_, ec);
    }

    TempDir(const TempDir&) = delete;
    TempDir& operator=(const TempDir&) = delete;

    const fs::path& path() const { return path_; }

    std::string FilePath(const std::string& relativePath) const
    {
        return (path_ / fs::u8path(relativePath)).u8string();
    }

    std::string WriteFile(const std::string& relativePath, const std::string& content) const
    {
        const fs::path filePath = path_ / fs::u8path(relativePath);
        std::error_code ec;
        fs::create_directories(filePath.parent_path(), ec);
        std::ofstream out(filePath, std::ios::binary | std::ios::trunc);
        out.write(content.data(), static_cast<std::streamsize>(content.size()));
        out.close();
        return filePath.u8string();
    }

private:
    fs::path path_;
};

void CheckDefaults(const AppConfig& config)
{
    CHECK_EQ(config.lastWorkspace, std::string());
    CHECK_EQ(config.autoSnapshot, true);
    CHECK_EQ(config.historyVisible, true);
    CHECK_EQ(config.frameX, -1);
    CHECK_EQ(config.frameY, -1);
    CHECK_EQ(config.frameWidth, 1280);
    CHECK_EQ(config.frameHeight, 800);
    CHECK_EQ(config.leftWidth, 220);
    CHECK_EQ(config.rightWidth, 220);
    CHECK_EQ(config.historyHeight, 200);
}

void TestDefaultsAndMissingFile()
{
    TempDir temp;
    AppConfig defaults;
    CheckDefaults(defaults);

    const ConfigStore missing(temp.FilePath("nested/missing/config.ini"));
    CheckDefaults(missing.Load());
    CHECK(!fs::exists(fs::u8path(temp.FilePath("nested/missing/config.ini"))));
}

void TestRoundTrip()
{
    TempDir temp;
    const std::string filePath = temp.FilePath("深 层 目录/config.ini");
    const ConfigStore store(filePath);

    AppConfig expected;
    expected.lastWorkspace = "/Users/测试 用户/Documents/我的 笔记=2026";
    expected.autoSnapshot = false;
    expected.historyVisible = false;
    expected.frameX = 120;
    expected.frameY = -35;
    expected.frameWidth = 1440;
    expected.frameHeight = 900;
    expected.leftWidth = 260;
    expected.rightWidth = 310;
    expected.historyHeight = 240;

    CHECK(store.Save(expected));
    CHECK(fs::exists(fs::u8path(filePath)));

    const AppConfig actual = store.Load();
    CHECK_EQ(actual.lastWorkspace, expected.lastWorkspace);
    CHECK_EQ(actual.autoSnapshot, expected.autoSnapshot);
    CHECK_EQ(actual.historyVisible, expected.historyVisible);
    CHECK_EQ(actual.frameX, expected.frameX);
    CHECK_EQ(actual.frameY, expected.frameY);
    CHECK_EQ(actual.frameWidth, expected.frameWidth);
    CHECK_EQ(actual.frameHeight, expected.frameHeight);
    CHECK_EQ(actual.leftWidth, expected.leftWidth);
    CHECK_EQ(actual.rightWidth, expected.rightWidth);
    CHECK_EQ(actual.historyHeight, expected.historyHeight);
}

void TestUnknownKeysAndPartialConfig()
{
    TempDir temp;
    const std::string filePath = temp.WriteFile(
        "config.ini",
        "unknownKey=ignored\n"
        "frameWidth=1500\n"
        "autoSnapshot=false\n"
        "mystery=value=with=equals\n"
        "lastWorkspace=/tmp/中文 路径\n");

    const ConfigStore store(filePath);
    const AppConfig config = store.Load();
    CHECK_EQ(config.lastWorkspace, std::string("/tmp/中文 路径"));
    CHECK_EQ(config.autoSnapshot, false);
    CHECK_EQ(config.historyVisible, true);
    CHECK_EQ(config.frameX, -1);
    CHECK_EQ(config.frameY, -1);
    CHECK_EQ(config.frameWidth, 1500);
    CHECK_EQ(config.frameHeight, 800);
    CHECK_EQ(config.leftWidth, 220);
    CHECK_EQ(config.rightWidth, 220);
    CHECK_EQ(config.historyHeight, 200);
}

void TestCorruptAndInvalidValuesFallback()
{
    TempDir temp;
    const std::string filePath = temp.WriteFile(
        "config.ini",
        "this line has no equals sign\n"
        "\n"
        "frameX=abc\n"
        "frameY=12px\n"
        "frameWidth=\n"
        "frameHeight=999999999999999999999999\n"
        "leftWidth=-not-a-number\n"
        "rightWidth=123abc\n"
        "historyHeight=300\n"
        "autoSnapshot=maybe\n"
        "historyVisible=\n"
        "lastWorkspace=/tmp/ok\n"
        "=ignored\n");

    const ConfigStore store(filePath);
    const AppConfig config = store.Load();
    CHECK_EQ(config.lastWorkspace, std::string("/tmp/ok"));
    CHECK_EQ(config.frameX, -1);
    CHECK_EQ(config.frameY, -1);
    CHECK_EQ(config.frameWidth, 1280);
    CHECK_EQ(config.frameHeight, 800);
    CHECK_EQ(config.leftWidth, 220);
    CHECK_EQ(config.rightWidth, 220);
    CHECK_EQ(config.historyHeight, 300);
    CHECK_EQ(config.autoSnapshot, true);
    CHECK_EQ(config.historyVisible, true);
}

void TestBoolAndWhitespaceAndCrLfVariants()
{
    TempDir temp;
    const std::string filePath = temp.WriteFile(
        "config.ini",
        "\xEF\xBB\xBF" " lastWorkspace = /tmp/with space \r\n"
        " autoSnapshot = 0 \r\n"
        "historyVisible = TRUE\r\n"
        "frameX = +25\r\n"
        "frameY=-20\r\n"
        "frameWidth=1280\r\n"
        "frameHeight=800\r\n"
        "leftWidth=220\r\n"
        "rightWidth=220\r\n"
        "historyHeight=200\r\n");

    const ConfigStore store(filePath);
    const AppConfig config = store.Load();
    CHECK_EQ(config.lastWorkspace, std::string("/tmp/with space"));
    CHECK_EQ(config.autoSnapshot, false);
    CHECK_EQ(config.historyVisible, true);
    CHECK_EQ(config.frameX, 25);
    CHECK_EQ(config.frameY, -20);
}

void TestSaveFailure()
{
    TempDir temp;
    const std::string directoryPath = temp.FilePath("config.ini");
    std::error_code ec;
    fs::create_directory(fs::u8path(directoryPath), ec);
    CHECK(!ec);

    AppConfig config;
    const ConfigStore store(directoryPath);
    CHECK(!store.Save(config));

    const std::string blockerPath = temp.FilePath("blocker");
    temp.WriteFile("blocker", "file");
    const ConfigStore nestedStore(temp.FilePath("blocker/config.ini"));
    CHECK(!nestedStore.Save(config));
    CheckDefaults(nestedStore.Load());

    const ConfigStore emptyPathStore("");
    CHECK(!emptyPathStore.Save(config));
    CheckDefaults(emptyPathStore.Load());
}

}  // namespace

int main()
{
    TestDefaultsAndMissingFile();
    TestRoundTrip();
    TestUnknownKeysAndPartialConfig();
    TestCorruptAndInvalidValuesFallback();
    TestBoolAndWhitespaceAndCrLfVariants();
    TestSaveFailure();
    return TEST_MAIN_RESULT();
}
