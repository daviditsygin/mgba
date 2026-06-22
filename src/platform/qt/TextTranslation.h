/* Copyright (c) 2013-2026 Jeffrey Pfau
 *
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this
 * file, You can obtain one at http://mozilla.org/MPL/2.0/. */
#pragma once

#include <QByteArray>
#include <QHash>
#include <QList>
#include <QString>
#include <QStringList>

namespace QGBA {

// One in-place, length-bounded ROM patch.
struct TranslationPatch {
	quint32 offset;
	QByteArray original;    // bytes expected at offset (encoded from "original")
	QByteArray replacement; // bytes to write; replacement.size() == original.size()
};

// One BG-tilemap screen-entry edit, for live updates of already-drawn tile-indexed text.
struct VramEdit {
	int index;          // screen-entry index into VRAM (16-bit units)
	quint16 original;   // entry currently present (for revert)
	quint16 replacement;
};

// Parses a per-game translation file (embedded byte<->char table + entries) and
// turns it into safe, in-place ROM patches. Pure: it never touches mGBA internals,
// so it can be unit-tested against a raw byte buffer.
class TextTranslation {
public:
	bool loadFromFile(const QString& path);
	bool loadFromData(const QByteArray& json);

	bool isValid() const { return m_valid; }
	quint8 fillByte() const { return m_fill; }

	// Encode text to game-font bytes. *ok is false if any char is absent from the table.
	QByteArray encode(const QString& text, bool* ok) const;
	// Decode bytes for logging/debugging; unknown bytes become '?'.
	QString decode(const quint8* bytes, int len) const;

	// Build patches against the ROM buffer. Entries that can't be encoded, don't match
	// the bytes currently at their offset, fall outside the ROM, or would grow the span
	// are dropped and a human-readable reason is appended to *skipped (if non-null).
	QList<TranslationPatch> buildPatches(const quint8* rom, quint32 romSize, QStringList* skipped) const;

	// Build live BG-tilemap edits for text currently drawn on screen, for tile-indexed
	// fonts (tile index = a linear function of the character byte). Scans `vram`
	// (nEntries 16-bit screen entries) for each entry's original text via consecutive-delta
	// matching, verifies linearity, and produces attribute-preserving replacements.
	// No-ops (per entry) on non-linear fonts or ambiguous matches.
	// reverse=false: find the original text on screen, replace with the translation.
	// reverse=true:  find the translation on screen, restore the original (toggle off).
	QList<VramEdit> buildVramEdits(const quint16* vram, int nEntries, bool reverse = false) const;

private:
	struct Entry {
		quint32 offset;
		QString original;
		QString translated;
		QList<quint32> ptrs; // pointer locations to repoint when the translation can't fit in place
	};

	QHash<QChar, quint8> m_charToByte;
	QHash<quint8, QChar> m_byteToChar;
	QList<Entry> m_entries;
	quint8 m_fill = 0x00;
	int m_terminator = -1;    // byte that ends a string (e.g. 0xFF for Gen 3); -1 if none
	quint32 m_freeSpace = 0;  // ROM offset of free space for repointed (expanded) text; 0 if none
	bool m_valid = false;
};

}
