// Standalone unit test for TextTranslation (pure logic). Not wired into CMake.
// Run from the repo root:
//   QT=$(brew --prefix qt)
//   clang++ -std=c++17 -I src/platform/qt -I "$QT/lib/QtCore.framework/Headers" -F "$QT/lib" \
//     src/platform/qt/test/TextTranslation.t.cpp src/platform/qt/TextTranslation.cpp \
//     -framework QtCore -o /tmp/tt_test && DYLD_FRAMEWORK_PATH="$QT/lib" /tmp/tt_test
//
#include "TextTranslation.h"
#include <QByteArray>
#include <cstdio>
#include <cstring>

using namespace QGBA;

static int failures = 0;
#define CHECK(cond) do { if (!(cond)) { printf("FAIL: %s (line %d)\n", #cond, __LINE__); ++failures; } else { printf("ok: %s\n", #cond); } } while (0)

int main() {
	const char* json = R"JSON({
		"fill": "0x20",
		"table": {
			"64":"d","65":"e","67":"g","68":"h","69":"i","6e":"n","72":"r","76":"v","20":" "
		},
		"entries": [
			{ "offset": "0x0",  "original": "green", "translated": "verde" },
			{ "offset": "0xA",  "original": "red",   "translated": "v" },
			{ "offset": "0x0",  "original": "green", "translated": "verde here" },
			{ "offset": "0x0",  "original": "green", "translated": "vXde" },
			{ "offset": "0x14", "original": "red",   "translated": "verde" }
		]
	})JSON";

	TextTranslation tt;
	CHECK(tt.loadFromData(QByteArray(json)));
	CHECK(tt.isValid());
	CHECK(tt.fillByte() == 0x20);

	bool ok = false;
	QByteArray enc = tt.encode("green", &ok);
	CHECK(ok);
	CHECK(enc == QByteArray("\x67\x72\x65\x65\x6e", 5));

	tt.encode("vXde", &ok);
	CHECK(!ok); // 'X' missing from table

	// ROM: "green" at 0, "red" at 10, zeros at 20.
	quint8 rom[64];
	memset(rom, 0, sizeof(rom));
	memcpy(rom + 0, "green", 5);
	memcpy(rom + 10, "red", 3);

	QStringList skipped;
	QList<TranslationPatch> patches = tt.buildPatches(rom, sizeof(rom), &skipped);

	printf("patches=%d skipped=%d\n", (int)patches.size(), (int)skipped.size());
	for (const QString& s : skipped) printf("  skip: %s\n", s.toUtf8().constData());

	CHECK(patches.size() == 2);
	CHECK(skipped.size() == 3); // too long, missing char, mismatch

	// entry 1: green -> verde, exact fit
	CHECK(patches[0].offset == 0);
	CHECK(patches[0].replacement == QByteArray("verde", 5));
	CHECK(patches[0].replacement.size() == patches[0].original.size());

	// entry 2: red(3) -> v, padded with fill (0x20) to span 3
	CHECK(patches[1].offset == 10);
	CHECK(patches[1].replacement == QByteArray("v\x20\x20", 3));
	CHECK(patches[1].replacement.size() == 3);

	printf(failures ? "\n%d FAILURES\n" : "\nALL PASS\n", failures);
	return failures ? 1 : 0;
}
