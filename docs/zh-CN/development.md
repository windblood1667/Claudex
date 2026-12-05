# 开发

[返回 README](../../README.zh-CN.md) | [English](../development.md)

## 构建

要求：CMake 3.16+ 和 C++20 编译器。FTXUI 和 nlohmann/json 已捆绑在
`third_party/` 下，因此不需要网络访问。CMake 在配置阶段把
`resources/default-config.json` 嵌入
`build/generated/default_config.hpp`，把 `resources/default-theme.json` 嵌入
`build/generated/default_theme.hpp`。

```bash
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --config Release -j
```

Windows 上使用 MinGW：

```powershell
cmake -S . -B build -G "MinGW Makefiles" `
  -DCMAKE_MAKE_PROGRAM=E:/path/to/mingw32-make.exe `
  -DCMAKE_CXX_COMPILER=E:/path/to/g++.exe `
  -DCMAKE_BUILD_TYPE=Release
cmake --build build -j 8
```

在 MinGW 上，可执行文件会静态链接，可以与 `bin/` 文件夹、
`claudex-config.json`、`claudex-theme.json` 和 `data/` 一起复制，作为自包含
启动器使用。

## 应用图标资源

默认的 Windows `.ico`、macOS `.icns` 和 Linux PNG 已提交在 `resources/` 下。
要从一个方形 PNG 重新生成全部资源：

```bash
node tools/generate-icon.js path/to/icon.png --out resources
```

`--out` 可以指向其他目录。构建时也可以直接指定源文件：

```bash
cmake -S . -B build -DCLAUDEX_ICON_FILE=path/to/icon.png
```

CMake 会运行生成器（需要 Node.js），并把生成结果用于 Windows PE 资源、
macOS `.app` 和 Linux 发布包。分平台覆盖变量为 `CLAUDEX_WINDOWS_ICON`、
`CLAUDEX_MACOS_ICON` 和 `CLAUDEX_LINUX_ICON`。不设置这些选项时使用已提交的
资源，构建不需要 Node.js。

发布流水线还会在 macOS 构建 `ClaudeX.app`，在 Linux 构建 AppImage。
macOS bundle 用 `resources/macos-app-run.sh` 作为 `Contents/MacOS/ClaudeX`，
负责打开终端并运行 `Contents/MacOS/ClaudeX-bin`；`LSUIElement` 让 wrapper
不出现在 Dock。`--brand` 可以从已安装的二进制生成同样的成品：

```bash
ClaudeX --brand --icon path/to/icon.png --output MyLauncher
```

## 项目结构

```text
src/                    launcher code, built as two static libraries
  text_util.*           trimming, wildcard matching, shell quoting
  text_edit.*           multi-line caret helpers for the input fields
  platform.*            UTF-8 path/env helpers, executable location
  path_resolver.*       {root}/{drive}/~ expansion, wildcards, launchCommand paths
  config_types.hpp      Settings, Project, MenuTheme, ScreenTheme, ...
  config_json.*         theme/config parsing, merging, default repair
  config_manager.*      loading, startup repair, theme writing, logging
  icon_container.*      PNG/ICO/ICNS 容器、桌面条目、plist 辅助
  app_icon.*            各平台运行时图标应用与 --brand
  exe_icon_patch_windows.cpp
                        Windows PE 图标资源改写（--brand）
  claude_finder.*       Claude executable detection and claudeExclude
  default_focus.*       configured startup focus and section item matching
  focus_order.*         authored focus order and section navigation
  recent_list.*         recent-project ordering and selection
  launcher.*            portable folders, child processes, launch commands
  menu_markup.*         inline <tag> markup, borders, text templates
  screens.*             block-based screen rendering from the theme JSON
  key_events.*          theme key specs to FTXUI events
  dialog_buttons.*      clickable dialog button bar
main.cpp                terminal UI and the event loop
tests/                  unit tests (no external framework)
```

`claudex_core` 包含所有不需要终端的内容；`claudex_ui` 增加 FTXUI 渲染。只有
`main.cpp` 链接 UI 和进程入口点，这使得单元测试保持无头运行。

## 测试

测试是带有小型内置框架的普通可执行文件；没有外部测试依赖。

```bash
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --target claudex_tests -j
ctest --test-dir build --output-on-failure
```

也可以直接运行 `build/claudex_tests`。传入子字符串可运行子集
（`claudex_tests path`），或使用 `--list` 打印测试名称。测试为每个用例使用
临时文件夹，并且从不启动界面。设置 `-DCLAUDEX_BUILD_TESTS=OFF` 可跳过构建
测试。

## 持续集成

`.github/workflows/ci.yml` 会在每次推送到 `main` 和每个 Pull Request 时于
Linux、macOS 和 Windows 上构建并运行测试。Linux 与 macOS 使用
`-DCLAUDEX_WERROR=ON`，把项目源码中的警告视为错误；Windows 保留警告但不
使构建失败。
