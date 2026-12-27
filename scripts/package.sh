#!/usr/bin/env bash
set -euo pipefail

ROOT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
APP_NAME="MarkPad"
BUILD_DIR="${BUILD_DIR:-$ROOT_DIR/build-release}"
DIST_DIR="${DIST_DIR:-$ROOT_DIR/dist}"

MAKE_ZIP=1
MAKE_DMG=1
BUNDLE_DEPS=0
SKIP_BUILD=0
SIGN_IDENTITY="${CODESIGN_IDENTITY:--}"

usage() {
  cat <<'EOF'
用法: scripts/package.sh [选项]

构建 Release 版本并生成 macOS 安装包（dist/MarkPad.app、zip、dmg）。

选项:
  --zip-only       仅生成 zip
  --dmg-only       仅生成 dmg
  --bundle-deps    使用 dylibbundler 将 Homebrew 动态库打入 app（需 brew install dylibbundler）
  --no-build       跳过构建，直接打包 build-release/MarkPad.app
  --sign IDENTITY  使用指定签名证书；默认使用临时签名 "-"
  -h, --help       显示本帮助

环境变量:
  BUILD_DIR        构建目录（默认 <repo>/build-release）
  DIST_DIR         输出目录（默认 <repo>/dist）
  CODESIGN_IDENTITY 签名证书（可被 --sign 覆盖）
EOF
}

while [[ $# -gt 0 ]]; do
  case "$1" in
    --zip-only)
      MAKE_DMG=0
      ;;
    --dmg-only)
      MAKE_ZIP=0
      ;;
    --bundle-deps)
      BUNDLE_DEPS=1
      ;;
    --no-build)
      SKIP_BUILD=1
      ;;
    --sign)
      shift
      if [[ $# -eq 0 ]]; then
        echo "错误：--sign 需要证书名称" >&2
        exit 1
      fi
      SIGN_IDENTITY="$1"
      ;;
    -h|--help)
      usage
      exit 0
      ;;
    *)
      echo "错误：未知参数 $1" >&2
      usage >&2
      exit 1
      ;;
  esac
  shift
done

if [[ "$MAKE_ZIP" -eq 0 && "$MAKE_DMG" -eq 0 ]]; then
  echo "错误：--zip-only 与 --dmg-only 不能同时使用" >&2
  exit 1
fi

for tool in cmake codesign ditto otool plutil; do
  if ! command -v "$tool" >/dev/null 2>&1; then
    echo "错误：缺少命令 $tool" >&2
    exit 1
  fi
done

if [[ "$SKIP_BUILD" -eq 0 ]]; then
  echo "==> 配置并构建 Release: $BUILD_DIR"
  cmake -S "$ROOT_DIR" -B "$BUILD_DIR" -DCMAKE_BUILD_TYPE=Release
  cmake --build "$BUILD_DIR" --parallel
fi

APP_SRC="$BUILD_DIR/$APP_NAME.app"
if [[ ! -d "$APP_SRC" ]]; then
  echo "错误：未找到 $APP_SRC，请先构建（或去掉 --no-build）" >&2
  exit 1
fi

mkdir -p "$DIST_DIR"
APP_OUT="$DIST_DIR/$APP_NAME.app"
rm -rf "$APP_OUT"
ditto "$APP_SRC" "$APP_OUT"

if [[ "$BUNDLE_DEPS" -eq 1 ]]; then
  if ! command -v dylibbundler >/dev/null 2>&1; then
    echo "错误：--bundle-deps 需要 dylibbundler，请先执行: brew install dylibbundler" >&2
    exit 1
  fi
  echo "==> 捆绑动态库"
  mkdir -p "$APP_OUT/Contents/Frameworks"
  dylibbundler -od -b \
    -x "$APP_OUT/Contents/MacOS/$APP_NAME" \
    -d "$APP_OUT/Contents/Frameworks" \
    -p @executable_path/../Frameworks
fi

echo "==> 签名 ($SIGN_IDENTITY)"
if [[ "$SIGN_IDENTITY" == "-" ]]; then
  codesign --force --deep --sign - "$APP_OUT"
else
  codesign --force --deep --options runtime --timestamp --sign "$SIGN_IDENTITY" "$APP_OUT"
fi
codesign --verify --deep --strict "$APP_OUT"

EXTERNAL_LIBS="$(otool -L "$APP_OUT/Contents/MacOS/$APP_NAME" \
  | awk 'NR > 1 {print $1}' \
  | grep -Ev '^(/System/|/usr/lib/|@executable_path/|@rpath/|@loader_path/)' || true)"
if [[ -n "$EXTERNAL_LIBS" ]]; then
  echo "警告：应用仍依赖外部动态库，当前包仅适合本机或已安装相同依赖的 Mac：" >&2
  while IFS= read -r lib; do
    echo "  $lib" >&2
  done <<< "$EXTERNAL_LIBS"
  echo "如需分发到其他 Mac，请安装 dylibbundler 后加 --bundle-deps。" >&2
fi

VERSION="$(plutil -extract CFBundleShortVersionString raw "$APP_OUT/Contents/Info.plist" 2>/dev/null || true)"
if [[ -z "$VERSION" ]]; then
  VERSION="0.0.0"
fi

if [[ "$MAKE_ZIP" -eq 1 ]]; then
  ZIP_PATH="$DIST_DIR/${APP_NAME}-${VERSION}-macos.zip"
  rm -f "$ZIP_PATH"
  echo "==> 生成 $ZIP_PATH"
  ditto -c -k --norsrc --noextattr --keepParent "$APP_OUT" "$ZIP_PATH"
fi

DMG_STAGE=""
cleanup() {
  if [[ -n "$DMG_STAGE" ]]; then
    rm -rf "$DMG_STAGE"
  fi
}
trap cleanup EXIT

if [[ "$MAKE_DMG" -eq 1 ]]; then
  if ! command -v hdiutil >/dev/null 2>&1; then
    echo "错误：缺少命令 hdiutil" >&2
    exit 1
  fi
  DMG_PATH="$DIST_DIR/${APP_NAME}-${VERSION}-macos.dmg"
  rm -f "$DMG_PATH"
  DMG_STAGE="$(mktemp -d "${TMPDIR:-/tmp}/markpad-dmg.XXXXXX")"
  cp -R "$APP_OUT" "$DMG_STAGE/$APP_NAME.app"
  ln -s /Applications "$DMG_STAGE/Applications"
  echo "==> 生成 $DMG_PATH"
  hdiutil create -volname "$APP_NAME" -srcfolder "$DMG_STAGE" -ov -format UDZO "$DMG_PATH"
fi

echo "==> 完成"
echo "App: $APP_OUT"
if [[ "$MAKE_ZIP" -eq 1 ]]; then
  echo "ZIP: $ZIP_PATH"
fi
if [[ "$MAKE_DMG" -eq 1 ]]; then
  echo "DMG: $DMG_PATH"
fi
