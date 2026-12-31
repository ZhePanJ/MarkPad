#include "annotations/annotation_store.h"

#include <cerrno>
#include <climits>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <map>
#include <string>
#include <string_view>
#include <system_error>

namespace markpad {
namespace {

namespace fs = std::filesystem;

struct JsonValue {
    enum class Type { Null, Bool, Number, String, Array, Object };
    Type type = Type::Null;
    bool boolValue = false;
    double numberValue = 0.0;
    std::string stringValue;
    std::vector<JsonValue> arrayValue;
    std::map<std::string, JsonValue> objectValue;

    const JsonValue* Find(const std::string& key) const
    {
        if (type != Type::Object) {
            return nullptr;
        }
        const auto it = objectValue.find(key);
        return it == objectValue.end() ? nullptr : &it->second;
    }
};

void AppendUtf8(std::string& out, unsigned int cp)
{
    if (cp <= 0x7F) {
        out.push_back(static_cast<char>(cp));
    } else if (cp <= 0x7FF) {
        out.push_back(static_cast<char>(0xC0 | ((cp >> 6) & 0x1F)));
        out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
    } else if (cp <= 0xFFFF) {
        out.push_back(static_cast<char>(0xE0 | ((cp >> 12) & 0x0F)));
        out.push_back(static_cast<char>(0x80 | ((cp >> 6) & 0x3F)));
        out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
    } else {
        out.push_back(static_cast<char>(0xF0 | ((cp >> 18) & 0x07)));
        out.push_back(static_cast<char>(0x80 | ((cp >> 12) & 0x3F)));
        out.push_back(static_cast<char>(0x80 | ((cp >> 6) & 0x3F)));
        out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
    }
}

int HexDigit(char c)
{
    if (c >= '0' && c <= '9') {
        return c - '0';
    }
    if (c >= 'a' && c <= 'f') {
        return c - 'a' + 10;
    }
    if (c >= 'A' && c <= 'F') {
        return c - 'A' + 10;
    }
    return -1;
}

class JsonParser {
public:
    explicit JsonParser(std::string_view text)
        : text_(text)
    {
    }

    bool Parse(JsonValue& out)
    {
        SkipWhitespace();
        if (!ParseValue(out, 0)) {
            return false;
        }
        SkipWhitespace();
        return pos_ == text_.size();
    }

private:
    void SkipWhitespace()
    {
        while (pos_ < text_.size()) {
            const char c = text_[pos_];
            if (c == ' ' || c == '\t' || c == '\n' || c == '\r') {
                ++pos_;
            } else {
                break;
            }
        }
    }

    bool ParseValue(JsonValue& out, int depth)
    {
        if (depth > 64 || pos_ >= text_.size()) {
            return false;
        }
        const char c = text_[pos_];
        if (c == '{') {
            return ParseObject(out, depth + 1);
        }
        if (c == '[') {
            return ParseArray(out, depth + 1);
        }
        if (c == '"') {
            out = JsonValue{};
            out.type = JsonValue::Type::String;
            return ParseString(out.stringValue);
        }
        if (c == 't' && text_.substr(pos_, 4) == "true") {
            pos_ += 4;
            out = JsonValue{};
            out.type = JsonValue::Type::Bool;
            out.boolValue = true;
            return true;
        }
        if (c == 'f' && text_.substr(pos_, 5) == "false") {
            pos_ += 5;
            out = JsonValue{};
            out.type = JsonValue::Type::Bool;
            out.boolValue = false;
            return true;
        }
        if (c == 'n' && text_.substr(pos_, 4) == "null") {
            pos_ += 4;
            out = JsonValue{};
            return true;
        }
        if (c == '-' || (c >= '0' && c <= '9')) {
            return ParseNumber(out);
        }
        return false;
    }

    bool ParseNumber(JsonValue& out)
    {
        const size_t start = pos_;
        if (text_[pos_] == '-') {
            ++pos_;
        }
        if (pos_ >= text_.size() || text_[pos_] < '0' || text_[pos_] > '9') {
            return false;
        }
        while (pos_ < text_.size() && text_[pos_] >= '0' && text_[pos_] <= '9') {
            ++pos_;
        }
        if (pos_ < text_.size() && text_[pos_] == '.') {
            ++pos_;
            const size_t digitsStart = pos_;
            while (pos_ < text_.size() && text_[pos_] >= '0' && text_[pos_] <= '9') {
                ++pos_;
            }
            if (pos_ == digitsStart) {
                return false;
            }
        }
        if (pos_ < text_.size() && (text_[pos_] == 'e' || text_[pos_] == 'E')) {
            ++pos_;
            if (pos_ < text_.size() && (text_[pos_] == '+' || text_[pos_] == '-')) {
                ++pos_;
            }
            const size_t digitsStart = pos_;
            while (pos_ < text_.size() && text_[pos_] >= '0' && text_[pos_] <= '9') {
                ++pos_;
            }
            if (pos_ == digitsStart) {
                return false;
            }
        }
        const std::string number(text_.substr(start, pos_ - start));
        errno = 0;
        char* end = nullptr;
        const double value = std::strtod(number.c_str(), &end);
        if (errno == ERANGE || end != number.c_str() + number.size() || !std::isfinite(value)) {
            return false;
        }
        out = JsonValue{};
        out.type = JsonValue::Type::Number;
        out.numberValue = value;
        return true;
    }

    bool ParseString(std::string& out)
    {
        if (pos_ >= text_.size() || text_[pos_] != '"') {
            return false;
        }
        ++pos_;
        out.clear();
        while (pos_ < text_.size()) {
            const unsigned char c = static_cast<unsigned char>(text_[pos_++]);
            if (c == '"') {
                return true;
            }
            if (c < 0x20) {
                return false;
            }
            if (c != '\\') {
                out.push_back(static_cast<char>(c));
                continue;
            }
            if (pos_ >= text_.size()) {
                return false;
            }
            const char esc = text_[pos_++];
            switch (esc) {
            case '"': out.push_back('"'); break;
            case '\\': out.push_back('\\'); break;
            case '/': out.push_back('/'); break;
            case 'b': out.push_back('\b'); break;
            case 'f': out.push_back('\f'); break;
            case 'n': out.push_back('\n'); break;
            case 'r': out.push_back('\r'); break;
            case 't': out.push_back('\t'); break;
            case 'u': {
                unsigned int cp = 0;
                if (!ParseHex4(cp)) {
                    return false;
                }
                if (cp >= 0xD800 && cp <= 0xDBFF) {
                    if (pos_ + 2 <= text_.size() && text_[pos_] == '\\' &&
                        text_[pos_ + 1] == 'u') {
                        const size_t saved = pos_;
                        pos_ += 2;
                        unsigned int low = 0;
                        if (ParseHex4(low) && low >= 0xDC00 && low <= 0xDFFF) {
                            cp = 0x10000 + ((cp - 0xD800) << 10) + (low - 0xDC00);
                        } else {
                            pos_ = saved;
                            cp = 0xFFFD;
                        }
                    } else {
                        cp = 0xFFFD;
                    }
                } else if (cp >= 0xDC00 && cp <= 0xDFFF) {
                    cp = 0xFFFD;
                }
                AppendUtf8(out, cp);
                break;
            }
            default:
                return false;
            }
        }
        return false;
    }

    bool ParseHex4(unsigned int& out)
    {
        if (pos_ + 4 > text_.size()) {
            return false;
        }
        unsigned int value = 0;
        for (int i = 0; i < 4; ++i) {
            const int digit = HexDigit(text_[pos_ + static_cast<size_t>(i)]);
            if (digit < 0) {
                return false;
            }
            value = (value << 4) | static_cast<unsigned int>(digit);
        }
        pos_ += 4;
        out = value;
        return true;
    }

    bool ParseArray(JsonValue& out, int depth)
    {
        ++pos_;  // [
        out = JsonValue{};
        out.type = JsonValue::Type::Array;
        SkipWhitespace();
        if (pos_ < text_.size() && text_[pos_] == ']') {
            ++pos_;
            return true;
        }
        while (pos_ < text_.size()) {
            JsonValue item;
            SkipWhitespace();
            if (!ParseValue(item, depth)) {
                return false;
            }
            out.arrayValue.push_back(std::move(item));
            SkipWhitespace();
            if (pos_ >= text_.size()) {
                return false;
            }
            if (text_[pos_] == ']') {
                ++pos_;
                return true;
            }
            if (text_[pos_] != ',') {
                return false;
            }
            ++pos_;
        }
        return false;
    }

    bool ParseObject(JsonValue& out, int depth)
    {
        ++pos_;  // {
        out = JsonValue{};
        out.type = JsonValue::Type::Object;
        SkipWhitespace();
        if (pos_ < text_.size() && text_[pos_] == '}') {
            ++pos_;
            return true;
        }
        while (pos_ < text_.size()) {
            SkipWhitespace();
            std::string key;
            if (!ParseString(key)) {
                return false;
            }
            SkipWhitespace();
            if (pos_ >= text_.size() || text_[pos_] != ':') {
                return false;
            }
            ++pos_;
            SkipWhitespace();
            JsonValue value;
            if (!ParseValue(value, depth)) {
                return false;
            }
            out.objectValue[key] = std::move(value);
            SkipWhitespace();
            if (pos_ >= text_.size()) {
                return false;
            }
            if (text_[pos_] == '}') {
                ++pos_;
                return true;
            }
            if (text_[pos_] != ',') {
                return false;
            }
            ++pos_;
        }
        return false;
    }

    std::string_view text_;
    size_t pos_ = 0;
};

bool GetString(const JsonValue& obj, const char* key, std::string& out)
{
    const JsonValue* value = obj.Find(key);
    if (!value || value->type != JsonValue::Type::String) {
        return false;
    }
    out = value->stringValue;
    return true;
}

bool GetSize(const JsonValue& obj, const char* key, size_t& out)
{
    const JsonValue* value = obj.Find(key);
    if (!value || value->type != JsonValue::Type::Number || value->numberValue < 0.0 ||
        value->numberValue > 9.0e15 || std::floor(value->numberValue) != value->numberValue) {
        return false;
    }
    out = static_cast<size_t>(value->numberValue);
    return true;
}

bool GetInt(const JsonValue& obj, const char* key, int& out)
{
    const JsonValue* value = obj.Find(key);
    if (!value || value->type != JsonValue::Type::Number || value->numberValue < 0.0 ||
        value->numberValue > static_cast<double>(INT_MAX) ||
        std::floor(value->numberValue) != value->numberValue) {
        return false;
    }
    out = static_cast<int>(value->numberValue);
    return true;
}

bool ParseAnnotation(const JsonValue& value, Annotation& out)
{
    if (value.type != JsonValue::Type::Object) {
        return false;
    }
    if (!GetString(value, "id", out.id) || out.id.empty()) {
        return false;
    }
    if (!GetString(value, "comment", out.comment)) {
        out.comment.clear();
    }
    if (!GetString(value, "createdAt", out.createdAt)) {
        out.createdAt.clear();
    }
    if (!GetString(value, "updatedAt", out.updatedAt)) {
        out.updatedAt.clear();
    }
    const JsonValue* anchorValue = value.Find("anchor");
    if (!anchorValue || anchorValue->type != JsonValue::Type::Object) {
        return false;
    }
    AnnotationAnchor& anchor = out.anchor;
    if (!GetString(*anchorValue, "quote", anchor.quote) ||
        !GetString(*anchorValue, "prefix", anchor.prefix) ||
        !GetString(*anchorValue, "suffix", anchor.suffix) ||
        !GetString(*anchorValue, "contentHash", anchor.contentHash) ||
        !GetSize(*anchorValue, "startOffset", anchor.startOffset) ||
        !GetSize(*anchorValue, "endOffset", anchor.endOffset) ||
        !GetInt(*anchorValue, "startLine", anchor.startLine) ||
        !GetInt(*anchorValue, "blockIndex", anchor.blockIndex)) {
        return false;
    }
    const JsonValue* pathValue = anchorValue->Find("headingPath");
    if (!pathValue || pathValue->type != JsonValue::Type::Array) {
        return false;
    }
    anchor.headingPath.clear();
    for (const JsonValue& item : pathValue->arrayValue) {
        if (item.type != JsonValue::Type::String) {
            return false;
        }
        anchor.headingPath.push_back(item.stringValue);
    }
    if (anchor.endOffset < anchor.startOffset) {
        return false;
    }
    out.status = ReanchorStatus::Attached;
    out.resolvedStart = anchor.startOffset;
    out.resolvedEnd = anchor.endOffset;
    return true;
}

std::string EscapeJsonString(std::string_view text)
{
    std::string out;
    out.reserve(text.size() + 8);
    for (unsigned char c : text) {
        switch (c) {
        case '"': out += "\\\""; break;
        case '\\': out += "\\\\"; break;
        case '\b': out += "\\b"; break;
        case '\f': out += "\\f"; break;
        case '\n': out += "\\n"; break;
        case '\r': out += "\\r"; break;
        case '\t': out += "\\t"; break;
        default:
            if (c < 0x20) {
                char buffer[7];
                std::snprintf(buffer, sizeof(buffer), "\\u%04x", static_cast<unsigned int>(c));
                out += buffer;
            } else {
                out.push_back(static_cast<char>(c));
            }
            break;
        }
    }
    return out;
}

}  // namespace

std::string ResolveAnnotationSidecarPath(const std::string& documentPath,
                                         const std::string& workspaceRoot,
                                         const std::string& fallbackDataDir)
{
    if (!documentPath.empty() && !workspaceRoot.empty()) {
        std::error_code ec;
        const fs::path rootPath =
            fs::weakly_canonical(fs::u8path(workspaceRoot), ec);
        if (!ec) {
            ec.clear();
            const fs::path docPath =
                fs::weakly_canonical(fs::u8path(documentPath), ec);
            if (!ec) {
                ec.clear();
                const fs::path relative = fs::relative(docPath, rootPath, ec);
                if (!ec && !relative.empty() && !relative.is_absolute()) {
                    const fs::path first = *relative.begin();
                    if (first != fs::path("..")) {
                        fs::path sidecar = rootPath / ".markpad" / "annotations" / relative;
                        sidecar += ".json";
                        return sidecar.u8string();
                    }
                }
            }
        }
    }
    const std::string key = ContentFingerprint(NormalizeLf(documentPath));
    fs::path base = fallbackDataDir.empty() ? fs::path("annotations")
                                            : fs::u8path(fallbackDataDir) / "annotations";
    base /= key + ".json";
    return base.u8string();
}

AnnotationLoadResult LoadAnnotations(const std::string& filePath)
{
    AnnotationLoadResult result;
    if (filePath.empty()) {
        return result;
    }
    std::ifstream input(fs::u8path(filePath), std::ios::binary);
    if (!input.is_open()) {
        return result;
    }
    result.exists = true;
    const std::string text((std::istreambuf_iterator<char>(input)),
                           std::istreambuf_iterator<char>());
    if (input.bad()) {
        result.corrupted = true;
        return result;
    }
    JsonValue root;
    JsonParser parser(text);
    if (!parser.Parse(root) || root.type != JsonValue::Type::Object) {
        result.corrupted = true;
        return result;
    }
    const JsonValue* versionValue = root.Find("version");
    if (!versionValue || versionValue->type != JsonValue::Type::Number ||
        versionValue->numberValue != 1.0) {
        result.corrupted = true;
        return result;
    }
    const JsonValue* annotationsValue = root.Find("annotations");
    if (!annotationsValue || annotationsValue->type != JsonValue::Type::Array) {
        result.corrupted = true;
        return result;
    }
    for (const JsonValue& item : annotationsValue->arrayValue) {
        Annotation annotation;
        if (!ParseAnnotation(item, annotation)) {
            result.corrupted = true;
            result.annotations.clear();
            return result;
        }
        result.annotations.push_back(std::move(annotation));
    }
    return result;
}

bool SaveAnnotations(const std::string& filePath, const std::string& documentLabel,
                     const std::vector<Annotation>& annotations)
{
    if (filePath.empty()) {
        return false;
    }
    std::string json;
    json += "{\n";
    json += "  \"version\": 1,\n";
    json += "  \"document\": \"" + EscapeJsonString(documentLabel) + "\",\n";
    json += "  \"annotations\": [";
    for (size_t i = 0; i < annotations.size(); ++i) {
        const Annotation& annotation = annotations[i];
        const AnnotationAnchor& anchor = annotation.anchor;
        json += "\n    {\n";
        json += "      \"id\": \"" + EscapeJsonString(annotation.id) + "\",\n";
        json += "      \"comment\": \"" + EscapeJsonString(annotation.comment) + "\",\n";
        json += "      \"createdAt\": \"" + EscapeJsonString(annotation.createdAt) + "\",\n";
        json += "      \"updatedAt\": \"" + EscapeJsonString(annotation.updatedAt) + "\",\n";
        json += "      \"anchor\": {\n";
        json += "        \"quote\": \"" + EscapeJsonString(anchor.quote) + "\",\n";
        json += "        \"prefix\": \"" + EscapeJsonString(anchor.prefix) + "\",\n";
        json += "        \"suffix\": \"" + EscapeJsonString(anchor.suffix) + "\",\n";
        json += "        \"startOffset\": " + std::to_string(anchor.startOffset) + ",\n";
        json += "        \"endOffset\": " + std::to_string(anchor.endOffset) + ",\n";
        json += "        \"startLine\": " + std::to_string(anchor.startLine) + ",\n";
        json += "        \"blockIndex\": " + std::to_string(anchor.blockIndex) + ",\n";
        json += "        \"contentHash\": \"" + EscapeJsonString(anchor.contentHash) + "\",\n";
        json += "        \"headingPath\": [";
        for (size_t h = 0; h < anchor.headingPath.size(); ++h) {
            if (h > 0) {
                json += ", ";
            }
            json += "\"" + EscapeJsonString(anchor.headingPath[h]) + "\"";
        }
        json += "]\n";
        json += "      }\n";
        json += "    }";
        if (i + 1 < annotations.size()) {
            json += ",";
        }
    }
    json += annotations.empty() ? "]\n" : "\n  ]\n";
    json += "}\n";

    const fs::path path = fs::u8path(filePath);
    const fs::path parent = path.parent_path();
    if (!parent.empty()) {
        std::error_code ec;
        fs::create_directories(parent, ec);
        if (ec) {
            return false;
        }
    }
    const std::string tempPath = filePath + ".tmp";
    {
        std::ofstream output(fs::u8path(tempPath), std::ios::binary | std::ios::trunc);
        if (!output.is_open()) {
            return false;
        }
        output.write(json.data(), static_cast<std::streamsize>(json.size()));
        output.flush();
        if (!output.good()) {
            output.close();
            std::error_code ec;
            fs::remove(fs::u8path(tempPath), ec);
            return false;
        }
    }
    std::error_code ec;
    fs::rename(fs::u8path(tempPath), path, ec);
    if (ec) {
        fs::remove(fs::u8path(tempPath), ec);
        return false;
    }
    return true;
}

}  // namespace markpad
