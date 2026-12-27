#pragma once

#include <string>
#include <string_view>

namespace markpad {

// 生成完整预览 HTML：<meta charset>、CSP、内嵌 CSS、滚动监听脚本、body 片段。
// 将 body 中相对路径的本地图片读取并内联为 data: URI（读取失败保留原 src）。
std::string BuildPreviewDocument(std::string_view bodyHtml,
                                 const std::string& title,
                                 const std::string& documentPath);

}  // namespace markpad
