# mgba Text Translation Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** Add a toggleable mgba feature that replaces in-game text by patching the in-memory GBA ROM at load time from a single per-game JSON file.

**Architecture:** All logic lives in the Qt frontend (C++). A `TextTranslation` helper parses the JSON with `QJsonDocument`, inverts the embedded byte→char table, and applies length-bounded in-place patches to `gba->memory.rom` (made writable first). `CoreController` runs apply/revert under an `Interrupter`. `Window` registers a persistent checkable "Text Translation" menu item and triggers apply on game start and on toggle.

**Tech Stack:** C/C++, CMake, Qt 6 (QtCore/QJsonDocument, QtWidgets), mgba core internals.

## Global Constraints
- Patches are **in-place and length-bounded**: encoded bytes ≤ original byte span. Never longer, never repoint, never shift offsets.
- The on-disk ROM file is never modified; only the in-memory `gba->memory.rom`.
- Save states must remain valid (guaranteed: mgba states don't store the ROM image).
- Bad/oversized/mismatched entries are skipped + logged, never fatal.
- One JSON file per game at `<configDir>/translations/<GAMECODE>.json`, table embedded.
- macOS arm64, Qt 6.11 (Homebrew), CMake ≥ 3.12.

---

### Task 1: Build the unmodified emulator (toolchain de-risk)

**Files:** none (build only)

- [ ] **Step 1: Configure**

```bash
cd /Users/david/src/mgba && cmake -S . -B build \
  -DCMAKE_BUILD_TYPE=RelWithDebInfo \
  -DCMAKE_PREFIX_PATH="$(brew --prefix qt)" \
  -DBUILD_QT=ON -DBUILD_SDL=OFF
```
Expected: configures without fatal error; "Qt" found.

- [ ] **Step 2: Build**

```bash
cmake --build /Users/david/src/mgba/build -j$(sysctl -n hw.ncpu)
```
Expected: produces `build/qt/mgba.app` (or `build/qt/mGBA.app`).

- [ ] **Step 3: Verify the app bundle exists**

```bash
ls -d /Users/david/src/mgba/build/qt/*.app
```
Expected: an `.app` path prints.

---

### Task 2: Obtain a demo ROM with known text + author the JSON

**Files:**
- Create: `/Users/david/src/mgba/build/demo/<rom>.gba` (working dir for the demo)
- Create: translations JSON under the resolved config dir (path determined at runtime)

- [ ] **Step 1: Acquire a freely-distributable homebrew GBA ROM that stores text as ASCII** (e.g. a Tonc text demo). Verify readable strings and their offsets:

```bash
strings -t x /path/to/demo.gba | head -40
```
Expected: ASCII strings with hex offsets. Pick one string + offset to translate.

- [ ] **Step 2: Read the 4-char game code** (header offset 0xAC):

```bash
xxd -s 0xAC -l 16 /path/to/demo.gba
```
Record the 4-char code (may be blank for homebrew — if blank/garbage, see Task 5 note on fallback file naming).

- [ ] **Step 3: Resolve mgba's config dir** (where `translations/` goes). On macOS this is `~/Library/Application Support/mGBA` or `~/.config/mGBA`; confirm by launching once and checking, or read it from the running app's log. Create `translations/`.

- [ ] **Step 4: Author `<GAMECODE>.json`** with an ASCII `table`, the chosen `offset`, `original`, and an equal-or-shorter `translated`:

```json
{
  "gameCode": "XXXX",
  "title": "Demo",
  "fill": "0x20",
  "table": { "20": " ", "41": "A", "...": "..." },
  "entries": [
    { "offset": "0x0000XXXX", "original": "ORIGINAL", "translated": "CHANGED " }
  ]
}
```
Note: pad `translated` to ≤ original length; use a `fill` byte that renders as blank (space `0x20` for ASCII fonts).

> Fallback if no suitable ROM is found: build a tiny GBA ROM that prints a known ASCII string using an `arm-none-eabi` toolchain (`brew install --cask gcc-arm-embedded`), then proceed identically.

---

### Task 3: TextTranslation helper — pure encode/decode/fit logic (TDD)

**Files:**
- Create: `src/platform/qt/TextTranslation.h`
- Create: `src/platform/qt/TextTranslation.cpp`
- Test: `src/platform/qt/test/TextTranslation.t.cpp` (standalone QtTest)

**Interfaces:**
- Produces:
  - `struct TranslationPatch { uint32_t offset; QByteArray original; QByteArray replacement; }`
  - `class TextTranslation { bool loadFromFile(const QString& path); QList<TranslationPatch> buildPatches(const uchar* rom, size_t romSize, QStringList* skipped) const; }`
  - Internals exposed for test: `QByteArray encode(const QString& text, bool* ok) const;` `QString decode(const uchar* bytes, int len) const;` `char fillByte() const;`

- [ ] **Step 1: Write the failing test** (`TextTranslation.t.cpp`): parse an inline JSON string with a 3-entry ASCII table, assert `encode("AB")` yields the mapped bytes, `encode("Z")` (missing char) sets `ok=false`, and that an over-length `translated` is reported in `skipped` by `buildPatches` while a fitting one produces a `TranslationPatch` with `replacement.size() == original span` (padded with `fill`).

- [ ] **Step 2: Run the test, verify it fails to compile/link** (class not implemented).

- [ ] **Step 3: Implement `TextTranslation.{h,cpp}`**: parse with `QJsonDocument`/`QJsonObject`; build `charToByte` from inverted `table` (hex string keys → byte; values → unicode char); `fill` parsed from hex (default `0x00`); `encode` maps each char or fails; `buildPatches` iterates entries, parses `offset` (hex), reads original span length = `original` decoded length in bytes (== `encode(original).size()` when round-trippable; for the table we treat `original` length in bytes as `encode(original).size()`), verifies bytes at offset decode to `original`, checks `encoded.size() <= span`, pads with `fill`, else appends a reason to `skipped`.

- [ ] **Step 4: Add a CMake target for the test** (QtTest) and run it. Expected: PASS.

- [ ] **Step 5: Commit** `git add` the helper + test, `commit -m "feat(qt): text translation parse/encode logic"`.

---

### Task 4: Apply/revert against a live GBA via CoreController

**Files:**
- Modify: `src/platform/qt/CoreController.h` (declare `applyTextTranslation(bool enable)`)
- Modify: `src/platform/qt/CoreController.cpp` (implement; include GBA internals + TextTranslation)

**Interfaces:**
- Consumes: `TextTranslation`, `TranslationPatch` from Task 3.
- Produces: `void CoreController::applyTextTranslation(bool enable);` and a private `QList<TranslationPatch> m_appliedTranslation;` (saved spans for revert).

- [ ] **Step 1: Implement writable-ROM helper.** Under `CoreController::Interrupter interrupter(this);` get `GBA* gba = static_cast<GBA*>(thread()->core->board);`. If `gba->isPristine`, make a writable copy of `gba->memory.rom` (size `gba->memory.romSize`) and repoint, setting `isPristine=false` — mirror `GBAApplyPatch`'s writable-copy step (confirm exact field updates by reading `src/gba/gba.c` `GBAApplyPatch`).

- [ ] **Step 2: Implement apply.** Resolve game code from `(struct GBACartridge*)gba->memory.rom`. Build JSON path under config dir + `translations/<CODE>.json`. `TextTranslation tt; if (!tt.loadFromFile(path)) return;` Build patches; for each, save current bytes into `m_appliedTranslation` then `memcpy` replacement into `gba->memory.rom`. Log skipped entries via `mLOG`/`qWarning`.

- [ ] **Step 3: Implement revert.** `enable==false`: for each saved patch, `memcpy` original bytes back; clear `m_appliedTranslation`.

- [ ] **Step 4: Build** (`cmake --build build -j`). Expected: compiles. (No unit test — exercised in Task 6.)

- [ ] **Step 5: Commit** `commit -m "feat(qt): apply/revert text translation on the live ROM"`.

---

### Task 5: Config option + checkable menu item + triggers

**Files:**
- Modify: `src/platform/qt/Window.cpp` (register option, menu item, call apply on start/toggle)

**Interfaces:**
- Consumes: `CoreController::applyTextTranslation(bool)` from Task 4.

- [ ] **Step 1: Register the persistent option + menu item.** In the menu-setup area (near the "Mute"/"Lock aspect ratio" block), add:

```cpp
ConfigOption* textTranslation = m_config->addOption("translationEnabled");
textTranslation->addBoolean(tr("Text Translation"), &m_actions, "emu");
textTranslation->connect([this](const QVariant& value) {
    if (m_controller) {
        m_controller->applyTextTranslation(value.toBool());
    }
}, this);
m_config->updateOption("translationEnabled");
```

- [ ] **Step 2: Apply on game start** in `Window::gameStarted()`: if `m_config->getOption("translationEnabled").toInt()` is set, call `m_controller->applyTextTranslation(true);`.

- [ ] **Step 3: Build.** Expected: compiles; menu item appears under the Emulation menu.

- [ ] **Step 4: Commit** `commit -m "feat(qt): Text Translation toggle menu item"`.

> Note on game code: if the demo ROM's header code is blank/garbage, the file-naming scheme in Task 4 won't resolve. For the POC, also accept a fixed fallback filename (e.g. `translations/_default.json`) when the code is non-alphanumeric, and document it.

---

### Task 6: End-to-end verification (the deliverable)

**Files:** none (manual verification)

- [ ] **Step 1: Place the JSON** from Task 2 at the resolved `translations/<CODE>.json` (or `_default.json` fallback).

- [ ] **Step 2: Launch with the ROM loaded:**

```bash
open -a /Users/david/src/mgba/build/qt/*.app --args /path/to/demo.gba
# or run the binary inside the bundle directly with the ROM path as arg
```
Expected: emulator opens, ROM runs, **Emulation ▸ Text Translation** menu item is present.

- [ ] **Step 3: Verify the toggle.** With the option on, the targeted text renders as `translated` (after the game redraws that text). Toggle off → original text returns on redraw. Capture a screenshot of each state.

- [ ] **Step 4: Verify persistence.** Quit and relaunch; the menu item's checked state is restored from config.

- [ ] **Step 5: Final commit** of any tweaks; the demo JSON lives in the user config dir (document its contents in the spec/README, not necessarily committed to the repo).

---

## Self-Review

- **Spec coverage:** artifact/JSON (Task 2,3), load+match+apply (Task 3,4), in-place length-bounded + skip/log (Task 3,4), toggle live + persistent (Task 5), writability (Task 4), save-state safety (inherent), demo deliverable (Task 2,6), Qt-only deviation (architecture). ✓
- **Placeholders:** none — fallbacks are explicit, not TBDs.
- **Type consistency:** `applyTextTranslation(bool)`, `TranslationPatch{offset,original,replacement}`, `m_appliedTranslation` used consistently across Tasks 3–5.
