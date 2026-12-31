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
    padding: 34px 46px 64px;
    color: #303b4c;
    background: #ffffff;
    font-family: -apple-system, BlinkMacSystemFont, "Helvetica Neue", "PingFang SC",
        "Hiragino Sans GB", "Microsoft YaHei", "Segoe UI", sans-serif;
    font-size: 15px;
    line-height: 1.85;
    overflow-wrap: break-word;
    -webkit-font-smoothing: antialiased;
    scrollbar-width: thin;
    scrollbar-color: #d4dce8 transparent;
}
.markpad-content {
    max-width: 710px;
    margin: 0 auto;
}
.markpad-content > :first-child {
    margin-top: 0 !important;
}
h1, h2, h3, h4, h5, h6 {
    color: #141c29;
    line-height: 1.35;
    scroll-margin-top: 20px;
}
h1 {
    margin: 0 0 16px;
    font-size: 30px;
    line-height: 1.28;
    font-weight: 720;
    letter-spacing: -0.022em;
}
h2 {
    margin: 32px 0 10px;
    font-size: 20px;
    line-height: 1.35;
    font-weight: 680;
    letter-spacing: -0.01em;
}
h3 {
    margin: 23px 0 8px;
    font-size: 16px;
    line-height: 1.4;
    font-weight: 650;
}
h4 { margin: 18px 0 6px; font-size: 14.5px; font-weight: 650; }
h5 { margin: 16px 0 6px; font-size: 13.5px; font-weight: 650; }
h6 { margin: 14px 0 6px; font-size: 13px; font-weight: 600; color: #586578; }
p { margin: 11px 0; }
a {
    color: #2f6fed;
    text-decoration: none;
    border-bottom: 1px solid rgba(47, 111, 237, 0.28);
}
a:hover { border-bottom-color: #2f6fed; }
strong { color: #1b2432; font-weight: 650; }
del { color: #8c96a7; }
hr {
    height: 1px;
    margin: 26px 0;
    border: 0;
    background: #e4e8f0;
}
blockquote {
    margin: 18px 0;
    padding: 11px 16px;
    border-left: 3px solid #6c95f5;
    border-radius: 0 8px 8px 0;
    background: #f4f7ff;
    color: #53637b;
}
blockquote p { margin: 0; }
blockquote > :last-child { margin-bottom: 0; }
code {
    padding: 1px 5px;
    border: 1px solid #e5eaf2;
    border-radius: 5px;
    background: #f5f7fb;
    color: #354256;
    font-family: "SF Mono", Menlo, Consolas, "Liberation Mono", monospace;
    font-size: 0.87em;
}
pre {
    margin: 16px 0;
    padding: 13px 16px;
    overflow-x: auto;
    line-height: 1.65;
    background: #f7f9fc;
    border: 1px solid #e2e8f1;
    border-radius: 10px;
}
pre code {
    padding: 0;
    border: 0;
    background: transparent;
    color: #334155;
    font-size: 12.5px;
    border-radius: 0;
    white-space: pre;
}
img {
    max-width: 100%;
    height: auto;
    vertical-align: middle;
}
ul, ol {
    margin: 10px 0;
    padding-left: 22px;
}
li { margin: 6px 0; padding-left: 2px; }
li::marker { color: #7d97c9; }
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
    margin: 16px 0;
    overflow-x: auto;
    border-collapse: collapse;
    font-size: 13.5px;
    line-height: 1.5;
    border: 1px solid #e4e8f0;
    border-radius: 10px;
}
th, td {
    padding: 9px 12px;
    border: 1px solid #e4e8f0;
}
th {
    padding: 8px 12px;
    font-size: 12px;
    font-weight: 600;
    color: #5a687c;
    text-align: left;
    background: #f7f9fc;
}
td { color: #3d4a5c; }
tr:nth-child(2n) td { background: #fbfcfe; }
mark.markpad-annotation {
    background: rgba(255, 214, 102, 0.45);
    border-bottom: 2px solid #e0a82e;
    border-radius: 2px;
    color: inherit;
    padding: 0;
    cursor: pointer;
}
mark.markpad-annotation:hover {
    background: rgba(255, 205, 80, 0.65);
}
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

    function collectBlockAncestors(node) {
        var list = [];
        var element = node && node.nodeType === 3 ? node.parentElement : node;
        while (element && element.nodeType === 1) {
            if (element.hasAttribute('data-source-start') &&
                element.hasAttribute('data-source-end')) {
                list.push(element);
            }
            element = element.parentElement;
        }
        return list;
    }

    window.markpadGetSelectionInfo = function () {
        var selection = window.getSelection();
        if (!selection || selection.rangeCount === 0 || selection.isCollapsed) {
            return '';
        }
        var text = '';
        try {
            text = selection.toString();
        } catch (e) {
            return '';
        }
        if (!text) {
            return '';
        }
        var range = selection.getRangeAt(0);
        var startBlocks = collectBlockAncestors(range.startContainer);
        var endBlocks = collectBlockAncestors(range.endContainer);
        var common = null;
        for (var i = 0; i < startBlocks.length && !common; i++) {
            for (var j = 0; j < endBlocks.length; j++) {
                if (startBlocks[i] === endBlocks[j]) {
                    common = startBlocks[i];
                    break;
                }
            }
        }
        if (!common) {
            return 'cross';
        }
        return common.getAttribute('data-source-start') + '|' +
               common.getAttribute('data-source-end') + '|' + encodeURIComponent(text);
    };

    function unwrapAnnotationMarks() {
        var marks = document.querySelectorAll('mark.markpad-annotation');
        for (var i = 0; i < marks.length; i++) {
            var mark = marks[i];
            var parent = mark.parentNode;
            if (!parent) {
                continue;
            }
            while (mark.firstChild) {
                parent.insertBefore(mark.firstChild, mark);
            }
            parent.removeChild(mark);
            parent.normalize();
        }
    }

    function collectTextNodes(root) {
        var nodes = [];
        var walker = document.createTreeWalker(root, NodeFilter.SHOW_TEXT, null, false);
        var node = walker.nextNode();
        while (node) {
            nodes.push(node);
            node = walker.nextNode();
        }
        return nodes;
    }

    function findOccurrences(haystack, needle) {
        var result = [];
        if (!needle) {
            return result;
        }
        var pos = 0;
        while (pos <= haystack.length - needle.length) {
            var found = haystack.indexOf(needle, pos);
            if (found < 0) {
                break;
            }
            result.push(found);
            pos = found + 1;
        }
        return result;
    }

    function wrapTextRange(nodes, rangeStart, rangeEnd, annotationId) {
        var segments = [];
        var pos = 0;
        for (var i = 0; i < nodes.length; i++) {
            var node = nodes[i];
            var len = node.nodeValue ? node.nodeValue.length : 0;
            var nodeStart = pos;
            var nodeEnd = pos + len;
            var start = Math.max(rangeStart, nodeStart);
            var end = Math.min(rangeEnd, nodeEnd);
            if (end > start) {
                segments.push({ node: node, localStart: start - nodeStart, localEnd: end - nodeStart });
            }
            pos = nodeEnd;
        }
        for (var k = 0; k < segments.length; k++) {
            var segment = segments[k];
            var target = segment.node;
            var localStart = segment.localStart;
            var localEnd = segment.localEnd;
            if (!target.parentNode) {
                continue;
            }
            if (localStart > 0) {
                target = target.splitText(localStart);
                localEnd -= localStart;
            }
            if (localEnd < (target.nodeValue ? target.nodeValue.length : 0)) {
                target.splitText(localEnd);
            }
            var mark = document.createElement('mark');
            mark.className = 'markpad-annotation';
            mark.setAttribute('data-annotation-id', annotationId);
            mark.addEventListener('click', (function (id) {
                return function (event) {
                    event.preventDefault();
                    event.stopPropagation();
                    postMessageToHost('annotation:' + id);
                };
            })(annotationId));
            target.parentNode.insertBefore(mark, target);
            mark.appendChild(target);
        }
    }

    function applyAnnotation(annotation) {
        if (!annotation || !annotation.id) {
            return;
        }
        var blocks = document.querySelectorAll('[data-source-start][data-source-end]');
        var bestBlock = null;
        var bestSpan = Infinity;
        for (var i = 0; i < blocks.length; i++) {
            var blockStart = parseInt(blocks[i].getAttribute('data-source-start'), 10);
            var blockEnd = parseInt(blocks[i].getAttribute('data-source-end'), 10);
            if (isNaN(blockStart) || isNaN(blockEnd)) {
                continue;
            }
            if (blockStart <= annotation.start && blockEnd >= annotation.end) {
                var span = blockEnd - blockStart;
                if (span < bestSpan) {
                    bestSpan = span;
                    bestBlock = blocks[i];
                }
            }
        }
        if (!bestBlock || bestSpan <= 0) {
            return;
        }
        var nodes = collectTextNodes(bestBlock);
        var full = '';
        for (var n = 0; n < nodes.length; n++) {
            full += nodes[n].nodeValue || '';
        }
        if (!full) {
            return;
        }
        var rangeStart = 0;
        var rangeEnd = full.length;
        var quote = annotation.quote || '';
        var occurrences = findOccurrences(full, quote);
        if (occurrences.length > 0) {
            var blockStartValue = parseInt(bestBlock.getAttribute('data-source-start'), 10);
            var blockEndValue = parseInt(bestBlock.getAttribute('data-source-end'), 10);
            var ratio = blockEndValue > blockStartValue
                ? (annotation.start - blockStartValue) / (blockEndValue - blockStartValue)
                : 0;
            var targetIndex = Math.round(ratio * full.length);
            var chosen = occurrences[0];
            var chosenDistance = Math.abs(chosen - targetIndex);
            for (var o = 1; o < occurrences.length; o++) {
                var distance = Math.abs(occurrences[o] - targetIndex);
                if (distance < chosenDistance) {
                    chosen = occurrences[o];
                    chosenDistance = distance;
                }
            }
            rangeStart = chosen;
            rangeEnd = chosen + quote.length;
        }
        if (rangeEnd <= rangeStart) {
            return;
        }
        wrapTextRange(nodes, rangeStart, rangeEnd, annotation.id);
    }

    window.markpadSetAnnotations = function (list) {
        unwrapAnnotationMarks();
        var annotations = list || [];
        for (var i = 0; i < annotations.length; i++) {
            applyAnnotation(annotations[i]);
        }
        return true;
    };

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

    document.addEventListener('contextmenu', function (event) {
        if (!window.markpadGetSelectionInfo) {
            return;
        }
        var info = window.markpadGetSelectionInfo();
        if (!info) {
            return;
        }
        event.preventDefault();
        postMessageToHost('annotation-context:' + info);
    });

    if (document.readyState === 'loading') {
        document.addEventListener('DOMContentLoaded', function () { report(true); });
    } else {
        report(true);
    }
    window.addEventListener('load', function () { report(true); });
})();
)js";

}  // namespace markpad
