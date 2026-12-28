# MarkPad

English | [简体中文](README.zh-CN.md)

MarkPad is a native, local-first Markdown desktop app for macOS, built with C++17 and wxWidgets. It combines a clean reader/editor with a workspace file tree, an interactive outline, and Git-backed document version history—without leaving your local file system.

## Features

- **Three-pane workspace + history dock**
  - Left: workspace file tree
  - Center: Markdown reader / lightweight editor
  - Right: document outline
  - Bottom: Git version history panel (can be hidden)
- **Markdown rendering** — ATX headings, paragraphs, fenced code blocks, blockquotes, nested lists, task lists, GFM pipe tables with alignment, horizontal rules, emphasis, inline code, links, images, and backslash escapes.
- **Safe previews** — Raw HTML is escaped rather than executed; preview pages run under a strict Content Security Policy; dangerous URL schemes (`javascript:`, `vbscript:`, etc.) are neutralized.
- **Three reader modes** — Preview, Source, and Split (side-by-side source + live preview), switchable from the menu or with shortcuts.
- **Lightweight editing** — Scintilla-based source editor with Markdown syntax highlighting, unsaved-change tracking, save prompts, UTF-8 validation, BOM removal, and LF/CRLF preservation.
- **Outline navigation** — Nested heading tree; click a heading to jump to it in preview or to the matching source line, and watch the active heading highlight follow as you scroll.
- **Workspace management** — Recursively lists Markdown files (`.md` / `.markdown`), keeps empty folders visible, supports creating new Markdown files and folders from the tree toolbar, and refreshes automatically when files change on disk.
- **Git version history** — Uses the system `git` CLI to detect or initialize repositories, auto-snapshot files on save (toggleable), create manual commits for the current file, browse per-file history, inspect diffs, and restore an older version as a new commit. History is append-only and never rewritten.
- **Local image support** — Relative local images are inlined as `data:` URIs in the preview so they render reliably in the WebView.
- **Session persistence** — Restores window geometry, splitter sizes, last workspace, auto-snapshot preference, and history panel visibility.
- **External change handling** — Watches the workspace for external file changes; reloads the open document when it has no unsaved edits, and offers to refresh the tree and history.

## Requirements

- macOS (primary and only packaged target; the code is built on wxWidgets but other platforms are not yet verified)
- C++17 compiler
- CMake 3.20+
- wxWidgets 3.x with `core`, `base`, `stc`, and `webview` components (tested with Homebrew `wxwidgets` 3.4)
- `git` command-line tool (only needed for the version-history panel)
- Optional: `dylibbundler` for bundling Homebrew dynamic libraries when distributing builds

## Build From Source

```bash
brew install cmake wxwidgets

cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --parallel
```

Run the app:

```bash
open build/MarkPad.app
```

For a debug build, use `-DCMAKE_BUILD_TYPE=Debug` instead.

### Run Tests

```bash
ctest --test-dir build --output-on-failure
```

The test suite covers Markdown parsing, outline tree construction, preview document generation, workspace scanning, config persistence, and Git service integration. UI behavior is manually verified on macOS.

### Packaging (macOS)

```bash
scripts/package.sh
```

This builds a Release bundle and writes `dist/MarkPad.app`, a ZIP archive, and a DMG into `dist/`.

Useful options:

- `--zip-only` / `--dmg-only` — produce only one artifact
- `--bundle-deps` — bundle Homebrew dynamic libraries inside the app bundle (requires `dylibbundler`)
- `--no-build` — package the existing `build-release/MarkPad.app`
- `--sign IDENTITY` — codesign with a specific identity instead of ad-hoc signing

Run `scripts/package.sh --help` for details.

## Usage

1. Launch MarkPad and choose **File → Open Folder…** (`Cmd+O`) to open a workspace.
2. Click a Markdown file in the left tree to open it in the center pane.
3. Switch between **Preview**, **Source**, and **Split** using the View menu or `Cmd+1` / `Cmd+2` / `Cmd+3`.
4. Edit in Source or Split mode and press `Cmd+S` to save. Unsaved changes are marked in the title and status bar.
5. Click headings in the right outline to jump to them. In Source mode this moves the editor cursor to the heading line.
6. Use the workspace row buttons to create a new Markdown file, create a folder, or refresh the tree. Clicking a folder changes the target directory for new items.
7. In the bottom history panel, enable or disable auto-snapshots on save, write a manual commit message and commit the current file, select a past revision to view its diff against the working file, or restore the file to that revision.
8. If the workspace is not a Git repository, MarkPad offers to initialize one when you open it. Git integration uses only the system `git` executable and only commits the current file.

### Keyboard Shortcuts

`Cmd` is the primary modifier on macOS (represented as `Ctrl` in the wx menu definitions).

| Shortcut | Action |
| --- | --- |
| `Cmd+O` | Open folder |
| `Cmd+S` | Save current document |
| `Cmd+Shift+W` | Close current document |
| `Cmd+1` | Source mode |
| `Cmd+2` | Preview mode |
| `Cmd+3` | Split mode |
| `Cmd+Q` | Quit |

### Configuration

Settings are stored as a plain UTF-8 `key=value` file at:

```text
~/Library/Application Support/MarkPad/config.ini
```

It stores window and splitter geometry, the last opened workspace, auto-snapshot state, and history panel visibility. Invalid or missing values fall back to safe defaults.

## Project Structure

```text
CMakeLists.txt
resources/                 App icon and packaging assets
scripts/package.sh         macOS packaging script
spec/                      Module specifications
design/                    UI design reference
tasks/                     Implementation plan and task list
src/
  main.cpp                 wxWidgets application entry point
  core/                    Markdown parser, renderer, inline/block helpers
  reader/                  Reader/editor panel and preview document builder
  outline/                 Outline tree model and outline panel
  workspace/               Workspace scanner and file tree panel
  git/                     Git CLI wrapper/service and history panel
  app/                     Main window, layout, menus, wiring, config store
  ui/                      Theme, icons, custom controls and painted panels
tests/                     CTest unit and integration tests
```

### Architecture

- **`markpad_core`** — pure C++ library (no wxWidgets dependency) containing Markdown parsing, outline tree construction, preview document construction, workspace scanning, and config persistence.
- **`markpad_git`** — pure C++ Git layer wrapping the system `git` executable via argv-based process calls (no shell concatenation).
- **`MarkPad`** — wxWidgets application target containing all UI panels and the main frame, which acts as the single composition root and wires modules through callbacks.
- **Preview pipeline** — Markdown is rendered to an HTML fragment, wrapped in a self-contained HTML document with embedded CSS/JavaScript and a CSP, and displayed in a `wxWebView`; relative local images are converted to `data:` URIs.

## Markdown Support & Non-Goals

Supported: ATX headings, paragraphs and hard line breaks, fenced code blocks with language classes, blockquotes, nested ordered/unordered lists, task lists, GFM pipe tables with alignment, horizontal rules, emphasis/strong/strikethrough, inline code, links, images, and backslash escapes.

Not included in V1: Setext headings, footnotes, definition lists, front matter, math formulas, Mermaid diagrams, code syntax highlighting, raw HTML rendering, and automatic bare-URL linking.

## Status & Known Limitations

MarkPad is at V1 (0.1.0):

- The application interface text is Simplified Chinese only.
- Only macOS is built, packaged, and verified. The code aims to stay portable but Windows/Linux support is untested.
- Single window and single open document; no tabs, search/replace, export, themes, or preferences window yet.
- Git operations are synchronous and limited to the current file; branch management, staging UI, and remote push/pull are out of scope.
- Markdown rendering intentionally prioritizes safety and correctness over full CommonMark/GFM conformance.

## License

MarkPad is licensed under the [MIT License](LICENSE).
