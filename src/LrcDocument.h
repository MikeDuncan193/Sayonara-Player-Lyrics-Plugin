// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <QMetaType>
#include <QString>
#include <QVector>

namespace Sayonara::LiveLyrics
{
	struct LrcLine
	{
		qint64 startMs {-1};
		qint64 endMs {-1};
		QString text;
	};

	/**
	 * A parsed lyrics document.  For timed documents, lines are sorted by
	 * startMs and startMs already has the LRC [offset:] compensation applied.
	 * For unsynchronised documents timed() is false and startMs/endMs are -1.
	 */
	class LyricsDocument
	{
		public:
			[[nodiscard]] bool isValid() const { return m_valid; }
			[[nodiscard]] bool isTimed() const { return m_timed; }

			[[nodiscard]] const QVector<LrcLine>& lines() const { return m_lines; }
			[[nodiscard]] const QString& title() const { return m_title; }
			[[nodiscard]] const QString& artist() const { return m_artist; }
			[[nodiscard]] const QString& album() const { return m_album; }
			[[nodiscard]] const QString& creator() const { return m_creator; }
			[[nodiscard]] qint64 durationMs() const { return m_durationMs; }

			/** The value of an [offset:] tag, before it was applied. */
			[[nodiscard]] qint64 sourceOffsetMs() const { return m_sourceOffsetMs; }

			/**
			 * Index of the last line whose start time is <= positionMs, or -1
			 * before the first line / for unsynchronised documents.
			 */
			[[nodiscard]] int lineIndexAt(qint64 positionMs) const;

			/** End of a line, using the next line, [length:], or a fallback. */
			[[nodiscard]] qint64 lineEndMs(int index) const;

			/**
			 * A plain-text rendering, with enhanced word tags already removed.
			 * Useful for copying lyrics to the clipboard or for debugging.
			 */
			[[nodiscard]] QString toPlainText() const;

		private:
			friend class LrcParser;

			bool m_valid {false};
			bool m_timed {false};
			QVector<LrcLine> m_lines;
			QString m_title;
			QString m_artist;
			QString m_album;
			QString m_creator;
			qint64 m_durationMs {0};
			qint64 m_sourceOffsetMs {0};
	};
}

Q_DECLARE_METATYPE(Sayonara::LiveLyrics::LyricsDocument)
