# Development

[Back to README](../README.md) | [简体中文](zh-CN/development.md)

## Build

Requirements: CMake 3.16+ and a C++20 compiler. FTXUI and
nlohmann/json are bundled under `third_party/`, so no network access is needed.
CMake embeds `resources/default-config.json` into
`build/generated/default_config.hpp` and `resources/default-theme.json` into
`build/generated/default_theme.hpp` at configure time.

```bash
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --config Release -j
```

Windows with MinGW:

```powershell
cmake -S . -B build -G "MinGW Makefiles" `
  -DCMAKE_MAKE_PROGRAM=E:/path/to/mingw32-make.exe `
  -DCMAKE_CXX_COMPILER=E:/path/to/g++.exe `
  -DCMAKE_BUILD_TYPE=Release
cmake --build build -j 8
```

On MinGW, the executable is linked statically and can be copied along with a
`bin/` folder, `claudex-config.json`, `claudex-theme.json`, and `data/` as a
self-contained launcher.

## Application icon assets

The default Windows `.ico`, macOS `.icns`, and Linux PNG are committed under
`resources/`. To rebuild all of them from one square PNG:

```bash
node tools/generate-icon.js path/to/icon.png --out resources
```

`--out` may point at another directory. A build can also select the source
directly:

```bash
cmake -S . -B build -DCLAUDEX_ICON_FILE=path/to/icon.png
```

CMake runs the generator (Node.js required) and uses the generated assets for
the Windows PE resource, the macOS `.app` bundle, and the Linux package.
Per-platform overrides are `CLAUDEX_WINDOWS_ICON`, `CLAUDEX_MACOS_ICON`, and
`CLAUDEX_LINUX_ICON`. Without these options the committed assets are used and
Node is not required.

Releases also build `ClaudeX.app` on macOS and an AppImage on Linux. The
macOS bundle uses `resources/macos-app-run.sh` as `Contents/MacOS/ClaudeX`; it
opens Terminal and runs the real binary at `Contents/MacOS/ClaudeX-bin`, and
`LSUIElement` keeps the wrapper out of the Dock. The `--brand` command produces
the same artifacts from an installed binary:

```bash
ClaudeX --brand --icon path/to/icon.png --output MyLauncher
```

## Project layout

```text
src/                    launcher code, built as two static libraries
  text_util.*           trimming, wildcard matching, shell quoting
  text_edit.*           multi-line caret helpers for the input fields
  platform.*            UTF-8 path/env helpers, executable location
  path_resolver.*       {root}/{drive}/~ expansion, wildcards, launchCommand paths
  config_types.hpp      Settings, Project, MenuTheme, ScreenTheme, ...
  config_json.*         theme/config parsing, merging, default repair
  config_manager.*      loading, startup repair, theme writing, logging
  icon_container.*      PNG/ICO/ICNS containers, desktop entries, plist helpers
  app_icon.*            runtime icon application and --brand per platform
  exe_icon_patch_windows.cpp
                        Windows PE icon-resource rewriting for --brand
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

`claudex_core` holds everything that does not need a terminal; `claudex_ui`
adds the FTXUI rendering. Only `main.cpp` links against the UI and the process
entry point, which keeps the unit tests headless.

## Tests

The tests are plain executables with a small built-in harness; there is no
external test dependency.

```bash
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --target claudex_tests -j
ctest --test-dir build --output-on-failure
```

`build/claudex_tests` can also be run directly. Pass a substring to run a
subset (`claudex_tests path`) or `--list` to print the test names. Tests use a
temporary folder per case and never start the UI. Set `-DCLAUDEX_BUILD_TESTS=OFF`
to skip building them.

## Continuous integration

`.github/workflows/ci.yml` builds and runs the tests on Linux, macOS, and
Windows for every push to `main` and every pull request. Linux and macOS build
with `-DCLAUDEX_WERROR=ON`, which turns warnings in project sources into
errors; Windows keeps them visible without failing the build.
