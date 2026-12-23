// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include "LrcDocument.h"

#include <QByteArray>
#include <QString>

namespace Sayonara::LiveLyrics
{
	/**
	 * Parser for LRC, enhanced LRC and plain-text lyrics.
	 *
	 * Supported timestamp forms:
	 *   [mm:ss], [mm:ss.x], [mm:ss.xx], [mm:ss.xxx], [mm:ss:xx],
	 *   [hh:mm:ss.xxx], and several timestamps at the start of one line.
	 *   Without a decimal point, [a:bb:cc] is read as minutes:seconds:centiseconds
	 *   (the common LRC form); [hh:mm:ss.xxx] needs the decimal point.
	 *
	 * [offset:] follows the original LRC convention: a positive value makes
	 * lyrics appear sooner (the parsed line time becomes timestamp - offset).
	 * Inline <mm:ss.xx> enhanced-LRC word tags are removed from the displayed
	 * text; synchronisation is line based.
	 */
	class LrcParser
	{
		public:
			/**
			 * @param text UTF-8 lyric text.
			 * @param trackDurationMs Optional duration used for the end of the
			 *        last line and for [length:] fallbacks.
			 */
			[[nodiscard]] static LyricsDocument parse(const QString& text,
			                                         qint64 trackDurationMs = 0);

			/** Convenience overload for raw file/network bytes. */
			[[nodiscard]] static LyricsDocument parse(const QByteArray& utf8,
			                                         qint64 trackDurationMs = 0);
	};
}
