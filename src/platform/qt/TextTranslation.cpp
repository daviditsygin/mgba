/* Copyright (c) 2013-2026 Jeffrey Pfau
 *
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this
 * file, You can obtain one at http://mozilla.org/MPL/2.0/. */
#include "TextTranslation.h"

#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>

using namespace QGBA;

namespace {

// Parse a hex string ("0x1290", "1290", "67") into an unsigned value.
quint32 parseHex(const QString& s, bool* ok) {
	QString t = s.trimmed();
	if (t.startsWith("0x") || t.startsWith("0X")) {
		t = t.mid(2);
	}
	return t.toUInt(ok, 16);
}

}

bool TextTranslation::loadFromFile(const QString& path) {
	QFile file(path);
	if (!file.open(QIODevice::ReadOnly)) {
		return false;
	}
	return loadFromData(file.readAll());
}

bool TextTranslation::loadFromData(const QByteArray& json) {
	m_valid = false;
	m_charToByte.clear();
	m_byteToChar.clear();
	m_entries.clear();
	m_fill = 0x00;

	QJsonParseError err;
	QJsonDocument doc = QJsonDocument::fromJson(json, &err);
	if (err.error != QJsonParseError::NoError || !doc.isObject()) {
		return false;
	}
	QJsonObject root = doc.object();

	// fill byte (optional, default 0x00)
	if (root.contains("fill")) {
		bool ok = false;
		quint32 fill = parseHex(root.value("fill").toString(), &ok);
		if (ok) {
			m_fill = static_cast<quint8>(fill);
		}
	}
	// terminator byte (optional): ends a string, e.g. 0xFF for Pokemon Gen 3
	if (root.contains("terminator")) {
		bool ok = false;
		quint32 t = parseHex(root.value("terminator").toString(), &ok);
		if (ok) {
			m_terminator = static_cast<int>(t & 0xFF);
		}
	}
	// free-space offset (optional): where to write repointed (expanded) translations
	if (root.contains("freeSpace")) {
		bool ok = false;
		quint32 fs = parseHex(root.value("freeSpace").toString(), &ok);
		if (ok) {
			m_freeSpace = fs;
		}
	}

	// table: { "67": "g", ... } byte -> char
	QJsonObject table = root.value("table").toObject();
	for (auto it = table.begin(); it != table.end(); ++it) {
		bool ok = false;
		quint32 byte = parseHex(it.key(), &ok);
		QString value = it.value().toString();
		if (!ok || byte > 0xFF || value.isEmpty()) {
			continue;
		}
		QChar ch = value.at(0);
		m_byteToChar.insert(static_cast<quint8>(byte), ch);
		// First mapping for a char wins, so a canonical encoding is deterministic.
		if (!m_charToByte.contains(ch)) {
			m_charToByte.insert(ch, static_cast<quint8>(byte));
		}
	}
	if (m_charToByte.isEmpty()) {
		return false;
	}

	// entries: [ { offset, original, translated }, ... ]
	QJsonArray entries = root.value("entries").toArray();
	for (const QJsonValue& v : entries) {
		QJsonObject e = v.toObject();
		bool ok = false;
		quint32 offset = parseHex(e.value("offset").toString(), &ok);
		if (!ok) {
			continue;
		}
		Entry entry;
		entry.offset = offset;
		entry.original = e.value("original").toString();
		entry.translated = e.value("translated").toString();
		for (const QJsonValue& pv : e.value("ptrs").toArray()) {
			bool pok = false;
			quint32 p = parseHex(pv.toString(), &pok);
			if (pok) {
				entry.ptrs.append(p);
			}
		}
		m_entries.append(entry);
	}

	m_valid = true;
	return true;
}

QByteArray TextTranslation::encode(const QString& text, bool* ok) const {
	QByteArray out;
	out.reserve(text.size());
	int i = 0;
	while (i < text.size()) {
		QChar ch = text.at(i);
		// Raw control-code token: "{FD01}" -> bytes 0xFD 0x01 (e.g. player-name placeholder,
		// text-colour codes). Any even-length run of hex digits in braces is emitted verbatim.
		if (ch == '{') {
			int close = text.indexOf('}', i + 1);
			if (close > i) {
				QString hex = text.mid(i + 1, close - i - 1);
				if (hex.size() >= 2 && hex.size() % 2 == 0) {
					QByteArray raw = QByteArray::fromHex(hex.toLatin1());
					if (raw.size() == hex.size() / 2) {
						out.append(raw);
						i = close + 1;
						continue;
					}
				}
			}
		}
		auto it = m_charToByte.constFind(ch);
		if (it == m_charToByte.constEnd()) {
			if (ok) {
				*ok = false;
			}
			return QByteArray();
		}
		out.append(static_cast<char>(it.value()));
		++i;
	}
	if (ok) {
		*ok = true;
	}
	return out;
}

QString TextTranslation::decode(const quint8* bytes, int len) const {
	QString out;
	out.reserve(len);
	for (int i = 0; i < len; ++i) {
		auto it = m_byteToChar.constFind(bytes[i]);
		out.append(it == m_byteToChar.constEnd() ? QChar('?') : it.value());
	}
	return out;
}

QList<VramEdit> TextTranslation::buildVramEdits(const quint16* vram, int nEntries, bool reverse) const {
	QList<VramEdit> edits;
	for (const Entry& e : m_entries) {
		bool ok = false;
		// `from` is the text currently on screen to locate; `to` is what to draw instead.
		QByteArray from = encode(reverse ? e.translated : e.original, &ok);
		if (!ok || from.size() < 2) {
			continue; // need at least 2 chars to match a delta signature
		}
		QByteArray to = encode(reverse ? e.original : e.translated, &ok);
		if (!ok) {
			continue;
		}
		const QByteArray& orig = from;
		const QByteArray& trans = to;
		int len = orig.size();
		// Find runs whose low-10-bit consecutive deltas match orig's, and that are linear.
		int matchStart = -1;
		int matches = 0;
		for (int i = 0; i + len <= nEntries; ++i) {
			int base = (vram[i] & 0x3FF) - static_cast<quint8>(orig[0]);
			bool linear = true;
			for (int k = 0; k < len; ++k) {
				if ((vram[i + k] & 0x3FF) != ((base + static_cast<quint8>(orig[k])) & 0x3FF)) {
					linear = false;
					break;
				}
			}
			if (linear) {
				++matches;
				matchStart = i;
				if (matches > 1) {
					break; // ambiguous
				}
			}
		}
		if (matches != 1) {
			continue; // not found, or ambiguous -> don't risk corrupting the wrong text
		}
		int base = (vram[matchStart] & 0x3FF) - static_cast<quint8>(orig[0]);
		quint8 spaceByte = m_charToByte.value(QChar(' '), static_cast<quint8>(orig[0]));
		for (int k = 0; k < len; ++k) {
			quint16 attr = vram[matchStart + k] & 0xFC00;
			quint8 b = (k < trans.size()) ? static_cast<quint8>(trans[k]) : spaceByte;
			quint16 newEntry = attr | ((base + b) & 0x3FF);
			edits.append({ matchStart + k, vram[matchStart + k], newEntry });
		}
	}
	return edits;
}

QList<TranslationPatch> TextTranslation::buildPatches(const quint8* rom, quint32 romSize, QStringList* skipped) const {
	const quint32 BASE = 0x08000000;
	QList<TranslationPatch> patches;
	quint32 freeCursor = m_freeSpace; // advances as repointed strings are allocated

	for (const Entry& e : m_entries) {
		bool ok = false;
		QByteArray original = encode(e.original, &ok);
		if (!ok || original.isEmpty()) {
			if (skipped) {
				skipped->append(QString("0x%1 '%2': original not encodable").arg(e.offset, 0, 16).arg(e.original));
			}
			continue;
		}
		QByteArray translated = encode(e.translated, &ok);
		if (!ok) {
			if (skipped) {
				skipped->append(QString("0x%1 '%2': translation has chars not in table").arg(e.offset, 0, 16).arg(e.translated));
			}
			continue;
		}
		quint32 span = static_cast<quint32>(original.size());
		if (e.offset > romSize || span > romSize - e.offset) {
			if (skipped) {
				skipped->append(QString("0x%1 '%2': outside ROM").arg(e.offset, 0, 16).arg(e.original));
			}
			continue;
		}
		if (memcmp(rom + e.offset, original.constData(), span) != 0) {
			if (skipped) {
				skipped->append(QString("0x%1 '%2': bytes at offset do not match").arg(e.offset, 0, 16).arg(e.original));
			}
			continue;
		}

		if (static_cast<quint32>(translated.size()) <= span) {
			// Fits in place. Pad with the terminator (so the string ends cleanly) if one
			// is defined, else the fill byte. Never grow the span.
			QByteArray replacement = translated;
			char pad = static_cast<char>(m_terminator >= 0 ? m_terminator : m_fill);
			while (static_cast<quint32>(replacement.size()) < span) {
				replacement.append(pad);
			}
			patches.append({ e.offset, original, replacement });
			continue;
		}

		// Too long for in-place. Repoint: write the translation (terminated) into free
		// space and rewrite the pointer(s) that reference the original string.
		if (e.ptrs.isEmpty() || m_freeSpace == 0 || m_terminator < 0) {
			if (skipped) {
				skipped->append(QString("0x%1 '%2'->'%3': longer than original and not repointable").arg(e.offset, 0, 16).arg(e.original).arg(e.translated));
			}
			continue;
		}
		QByteArray newStr = translated;
		newStr.append(static_cast<char>(m_terminator));
		if (freeCursor + static_cast<quint32>(newStr.size()) > romSize) {
			if (skipped) {
				skipped->append(QString("0x%1 '%2': out of free space").arg(e.offset, 0, 16).arg(e.original));
			}
			continue;
		}
		// Free-space write (save the bytes there for revert).
		QByteArray freeOrig(reinterpret_cast<const char*>(rom + freeCursor), newStr.size());
		patches.append({ freeCursor, freeOrig, newStr });
		// Pointer patches: each ptr -> BASE + freeCursor (little-endian 32-bit).
		quint32 target = BASE + freeCursor;
		QByteArray ptrBytes(4, 0);
		ptrBytes[0] = static_cast<char>(target & 0xFF);
		ptrBytes[1] = static_cast<char>((target >> 8) & 0xFF);
		ptrBytes[2] = static_cast<char>((target >> 16) & 0xFF);
		ptrBytes[3] = static_cast<char>((target >> 24) & 0xFF);
		for (quint32 ptr : e.ptrs) {
			if (ptr + 4 <= romSize) {
				QByteArray ptrOrig(reinterpret_cast<const char*>(rom + ptr), 4);
				patches.append({ ptr, ptrOrig, ptrBytes });
			}
		}
		// Advance the cursor (4-byte aligned to keep subsequent pointers tidy).
		freeCursor += static_cast<quint32>((newStr.size() + 3) & ~3u);
	}
	return patches;
}
