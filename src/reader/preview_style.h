#pragma once

namespace markpad {

// 预览页内容安全策略：禁止外部资源加载与框架嵌套，仅允许内联样式/脚本及图片。
// macOS WKWebView 的 RunScript 通过页面 eval 执行，缺少 'unsafe-eval' 会被 CSP 拒绝，
// 故 script-src 额外允许 'unsafe-eval'（仍禁止任何远程脚本）。
inline constexpr char kPreviewCsp[] =
    "default-src 'none'; img-src file: data: http: https:; style-src 'unsafe-inline'; "
    "script-src 'unsafe-inline' 'unsafe-eval'";

inline constexpr char kPreviewStyle[] = R"css(
:root {
    color-scheme: light;
}
* {
    box-sizing: border-box;
}
html {
    -webkit-text-size-adjust: 100%;
}
body {
    margin: 0;
    padding: 28px 40px 96px;
    color: #24292f;
    background: #ffffff;
    font-family: -apple-system, BlinkMacSystemFont, "Helvetica Neue", "PingFang SC",
        "Hiragino Sans GB", "Microsoft YaHei", "Segoe UI", sans-serif;
    font-size: 16px;
    line-height: 1.7;
    overflow-wrap: break-word;
    -webkit-font-smoothing: antialiased;
}
.markpad-content {
    max-width: 860px;
    margin: 0 auto;
}
h1, h2, h3, h4, h5, h6 {
    margin: 1.6em 0 0.6em;
    font-weight: 600;
    line-height: 1.3;
    scroll-margin-top: 16px;
}
h1 {
    margin-top: 0.4em;
    font-size: 2em;
    padding-bottom: 0.3em;
    border-bottom: 1px solid #d8dee4;
}
h2 {
    font-size: 1.5em;
    padding-bottom: 0.25em;
    border-bottom: 1px solid #d8dee4;
}
h3 { font-size: 1.25em; }
h4 { font-size: 1.05em; }
h5 { font-size: 0.95em; }
h6 { font-size: 0.9em; color: #57606a; }
p { margin: 0 0 1em; }
a {
    color: #0969da;
    text-decoration: none;
}
a:hover { text-decoration: underline; }
strong { font-weight: 600; }
del { color: #57606a; }
hr {
    height: 1px;
    margin: 2em 0;
    border: 0;
    background: #d8dee4;
}
blockquote {
    margin: 0 0 1em;
    padding: 0.2em 1em;
    color: #57606a;
    border-left: 4px solid #d0d7de;
}
blockquote > :last-child { margin-bottom: 0; }
code {
    padding: 0.15em 0.4em;
    font-family: "SF Mono", Menlo, Consolas, "Liberation Mono", monospace;
    font-size: 0.88em;
    background: #f6f8fa;
    border-radius: 4px;
}
pre {
    margin: 0 0 1em;
    padding: 14px 16px;
    overflow-x: auto;
    line-height: 1.5;
    background: #f6f8fa;
    border: 1px solid #eaeef2;
    border-radius: 6px;
}
pre code {
    padding: 0;
    font-size: 0.88em;
    background: transparent;
    border-radius: 0;
    white-space: pre;
}
img {
    max-width: 100%;
    height: auto;
    vertical-align: middle;
}
ul, ol {
    margin: 0 0 1em;
    padding-left: 2em;
}
li { margin: 0.25em 0; }
li > ul, li > ol { margin-bottom: 0; }
li.task-list-item {
    list-style: none;
    margin-left: -1.4em;
}
li.task-list-item input[type="checkbox"] {
    margin: 0 0.5em 0 0;
    vertical-align: middle;
}
table {
    display: block;
    width: max-content;
    max-width: 100%;
    margin: 0 0 1em;
    overflow-x: auto;
    border-collapse: collapse;
}
th, td {
    padding: 6px 13px;
    border: 1px solid #d0d7de;
}
th {
    font-weight: 600;
    background: #f6f8fa;
}
tr:nth-child(2n) td { background: #f6f8fa; }
)css";

// 滚动监听脚本：把当前可见标题 id 回报给宿主（优先 wxWebView 脚本消息通道），
// 同时把最新 id 写入 window.markpadActiveHeading 供轮询兜底。
inline constexpr char kPreviewScript[] = R"js(
(function () {
    'use strict';

    var lastId = null;
    window.markpadActiveHeading = '';

    function headingElements() {
        return document.querySelectorAll('h1[id], h2[id], h3[id], h4[id], h5[id], h6[id]');
    }

    function currentHeadingId() {
        var headings = headingElements();
        if (!headings.length) {
            return '';
        }
        var root = document.documentElement;
        var scrollHeight = Math.max(root.scrollHeight, document.body ? document.body.scrollHeight : 0);
        if (headings.length > 1 && scrollHeight > window.innerHeight + 4 &&
            window.innerHeight + window.scrollY >= scrollHeight - 4) {
            return headings[headings.length - 1].id;
        }
        var threshold = 96;
        var active = '';
        for (var i = 0; i < headings.length; i++) {
            var top = headings[i].getBoundingClientRect().top;
            if (top <= threshold) {
                active = headings[i].id;
            } else {
                break;
            }
        }
        if (active) {
            return active;
        }
        for (var j = 0; j < headings.length; j++) {
            var rect = headings[j].getBoundingClientRect();
            if (rect.top < window.innerHeight && rect.bottom > 0) {
                return headings[j].id;
            }
        }
        return '';
    }

    function postMessageToHost(message) {
        var targets = [];
        if (window.wx && typeof window.wx.postMessage === 'function') {
            targets.push(window.wx);
        }
        if (window.markpad && typeof window.markpad.postMessage === 'function') {
            targets.push(window.markpad);
        }
        if (window.webkit && window.webkit.messageHandlers && window.webkit.messageHandlers.wx) {
            targets.push(window.webkit.messageHandlers.wx);
        }
        for (var i = 0; i < targets.length; i++) {
            try {
                targets[i].postMessage(message);
                return;
            } catch (e) {
                // 尝试下一个通道
            }
        }
    }

    function report(force) {
        var id = currentHeadingId();
        window.markpadActiveHeading = id;
        if (force || id !== lastId) {
            lastId = id;
            postMessageToHost(id);
        }
    }

    var scheduled = false;
    function onScroll() {
        if (scheduled) {
            return;
        }
        scheduled = true;
        var run = function () {
            scheduled = false;
            report(false);
        };
        if (window.requestAnimationFrame) {
            window.requestAnimationFrame(run);
        } else {
            setTimeout(run, 16);
        }
    }

    window.markpadScrollToHeading = function (id) {
        if (!id) {
            return false;
        }
        var element = document.getElementById(id);
        if (!element) {
            return false;
        }
        element.scrollIntoView({ behavior: 'smooth', block: 'start' });
        return true;
    };

    window.addEventListener('scroll', onScroll, { passive: true });
    window.addEventListener('resize', onScroll);

    if (document.readyState === 'loading') {
        document.addEventListener('DOMContentLoaded', function () { report(true); });
    } else {
        report(true);
    }
    window.addEventListener('load', function () { report(true); });
})();
)js";

}  // namespace markpad
