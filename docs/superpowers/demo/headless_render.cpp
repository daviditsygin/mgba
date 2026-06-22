// Headless render harness: loads a ROM, optionally applies the real TextTranslation
// patches from a JSON, runs frames, and dumps the RGBA framebuffer.
// Usage: headless_tt <rom> <json|none> <out.rgba>
#include <mgba/core/core.h>
#include <mgba/internal/gba/gba.h>
#include <mgba/internal/gba/memory.h>
#include <mgba/internal/gba/cart/gpio.h>
#include <mgba-util/memory.h>
#include <mgba-util/image.h>
#include <mgba-util/vfs.h>

#include "TextTranslation.h"

#include <cstdio>
#include <cstdlib>
#include <cstring>

using namespace QGBA;

int main(int argc, char** argv) {
	if (argc < 4) {
		fprintf(stderr, "usage: %s <rom> <json|none> <out.rgba>\n", argv[0]);
		return 2;
	}
	const char* romPath = argv[1];
	const char* jsonPath = argv[2];
	const char* outPath = argv[3];
	int framesBeforePatch = (argc >= 5) ? atoi(argv[4]) : 0; // patch mid-run to prove live redraw

	struct mCore* core = mCoreFind(romPath);
	if (!core) { fprintf(stderr, "no core for %s\n", romPath); return 1; }
	core->init(core);

	unsigned width, height;
	core->baseVideoSize(core, &width, &height);
	mColor* buffer = (mColor*) malloc(width * height * sizeof(mColor));
	core->setVideoBuffer(core, buffer, width);

	if (!mCoreLoadFile(core, romPath)) { fprintf(stderr, "load failed\n"); return 1; }
	fprintf(stderr, "loaded\n");

	mCoreConfigInit(&core->config, "headless");
	mCoreConfigSetDefaultValue(&core->config, "idleOptimization", "detect");
	mCoreLoadConfig(core);
	fprintf(stderr, "config ok\n");

	core->reset(core);
	fprintf(stderr, "reset ok\n");

	// Run some frames BEFORE patching, so the demo has already drawn its text once.
	// This proves the toggle is live: a redrawing demo will pick up the change with no reset.
	for (int i = 0; i < framesBeforePatch; ++i) {
		core->runFrame(core);
	}
	if (framesBeforePatch) {
		fprintf(stderr, "ran %d frames before patch\n", framesBeforePatch);
	}

	if (strcmp(jsonPath, "none") != 0) {
		struct GBA* gba = (struct GBA*) core->board;
		// Make the ROM writable if it is a read-only memory map (same as the Qt feature).
		if (gba->isPristine) {
			void* newRom = anonymousMemoryMap(GBA_SIZE_ROM0);
			memcpy(newRom, gba->memory.rom, gba->memory.romSize);
			if (gba->romVf) {
				gba->romVf->unmap(gba->romVf, gba->memory.rom, gba->pristineRomSize);
			}
			gba->isPristine = false;
			gba->memory.rom = (uint32_t*) newRom;
			gba->memory.hw.gpioBase = &((uint16_t*) gba->memory.rom)[GPIO_REG_DATA >> 1];
			gba->cpu->memory.setActiveRegion(gba->cpu, gba->cpu->gprs[ARM_PC]);
		}
		TextTranslation tt;
		if (!tt.loadFromFile(QString::fromUtf8(jsonPath))) {
			fprintf(stderr, "json load failed: %s\n", jsonPath);
			return 1;
		}
		uint8_t* rom = (uint8_t*) gba->memory.rom;
		QStringList skipped;
		QList<TranslationPatch> patches = tt.buildPatches(rom, gba->memory.romSize, &skipped);
		for (const TranslationPatch& p : patches) {
			memcpy(rom + p.offset, p.replacement.constData(), p.replacement.size());
		}
		fprintf(stderr, "applied %d patch(es), skipped %d\n", (int) patches.size(), (int) skipped.size());
		for (const QString& s : skipped) fprintf(stderr, "  skip: %s\n", s.toUtf8().constData());
	}

	// Run a few seconds of frames so the demo finishes drawing.
	for (int i = 0; i < 180; ++i) {
		core->runFrame(core);
	}
	fprintf(stderr, "ran frames\n");

	FILE* f = fopen(outPath, "wb");
	fprintf(f, "%u %u\n", width, height); // tiny header line, then raw RGBA
	fwrite(buffer, sizeof(mColor), width * height, f);
	fclose(f);
	fprintf(stderr, "wrote %ux%u to %s\n", width, height, outPath);

	core->deinit(core);
	free(buffer);
	return 0;
}
