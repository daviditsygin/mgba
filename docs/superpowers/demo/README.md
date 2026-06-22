# Text Translation — POC demo & verification

This folder demonstrates and verifies the toggleable in-memory text translation
feature (see `../specs/2026-06-21-mgba-text-translation-design.md`).

## What the feature does

At ROM load (and on toggling the **Emulation ▸ Text Translation** menu item), mGBA
reads a per-game JSON from `<configDir>/translations/<GAMECODE>.json` and patches the
in-memory ROM **in place, length-bounded** (never longer, never repointed). The on-disk
ROM and save states are untouched. See the design doc for the full contract.

## Demo ROM

`txt_se1.gba` from Tonc's freely-distributable precompiled examples
(https://www.coranac.com/files/tonc-bin.zip). It stores its on-screen labels as plain
ASCII and renders them with an ASCII-mapped font, so the embedded `table` is just ASCII.
Its 4-char game code is blank, so the loader uses the `_default.json` fallback name.

## Sample translation

`translations/_default.json` translates three English labels to Spanish, each the same
length or shorter (so the patch fits in place):

| offset   | original      | translated    |
|----------|---------------|---------------|
| `0x128e` | `green`       | `verde`       |
| `0x129e` | `blue`        | `azul`        |
| `0x12df` | `basic text,` | `texto base,` |

To use it in the GUI: copy it to `~/.config/mgba/translations/_default.json`, launch
mGBA with `txt_se1.gba`, and enable **Emulation ▸ Text Translation**.

## Result

`compare.png` — left is unpatched, right is translated. `green→verde`, `blue→azul`,
`basic text,→texto base,`; colours preserved, untouched lines identical.

## Headless verification (no GUI / no screen-recording permission needed)

`headless_render.cpp` loads the ROM, runs the **real** `TextTranslation` parse +
`buildPatches` against the real ROM in the mGBA core, renders frames, and dumps the
RGBA framebuffer. Build & run (macOS, Homebrew Qt):

```bash
QT=$(brew --prefix qt)
cmake -S . -B build -DCMAKE_PREFIX_PATH="$QT" -DBUILD_QT=ON -DBUILD_SDL=OFF
cmake --build build -j

clang++ -std=c++17 -DENABLE_VFS -DENABLE_DIRECTORIES \
  -I src/platform/qt -I include -I build/include \
  -I "$QT/lib/QtCore.framework/Headers" -F "$QT/lib" \
  docs/superpowers/demo/headless_render.cpp src/platform/qt/TextTranslation.cpp \
  build/libmgba.dylib -framework QtCore \
  -Wl,-rpath,"$PWD/build" -Wl,-rpath,"$QT/lib" -o /tmp/headless_render

DYLD_FRAMEWORK_PATH="$QT/lib" /tmp/headless_render txt_se1.gba none /tmp/orig.rgba
DYLD_FRAMEWORK_PATH="$QT/lib" /tmp/headless_render txt_se1.gba \
  docs/superpowers/demo/translations/_default.json /tmp/tr.rgba
```

`headless_render.cpp` is a verification harness, not part of the build.

## Unit test

`../../../src/platform/qt/test/TextTranslation.t.cpp` and `VramEdits.t.cpp` are standalone
tests of the pure parse/encode/length-fit/verify and tilemap logic. Build commands are in
each file's header comment.
