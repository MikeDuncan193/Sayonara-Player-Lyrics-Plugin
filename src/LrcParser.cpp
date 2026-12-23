// SPDX-License-Identifier: GPL-3.0-or-later

#include "LrcParser.h"

#include <QRegularExpression>
#include <QSet>
#include <QStringList>
#include <algorithm>

namespace Sayonara::LiveLyrics
{
	namespace
	{
		struct TimedLine
		{
			qint64 startMs {0};
			int order {0};
			QString text;
		};

		bool isMetadataKey(const QString& key)
		{
			static const QSet<QString> keys {
				QStringLiteral("ti"), QStringLiteral("ar"), QStringLiteral("al"),
				QStringLiteral("au"), QStringLiteral("by"), QStringLiteral("offset"),
				QStringLiteral("length"), QStringLiteral("re"), QStringLiteral("ve"),
				QStringLiteral("la"), QStringLiteral("tool")
			};

			return keys.contains(key);
		}

		qint64 fractionToMs(QString fraction)
		{
			if(fraction.isEmpty())
			{
				return 0;
			}

			while(fraction.size() < 3)
			{
				fraction.append(QLatin1Char('0'));
			}

			return fraction.left(3).toLongLong();
		}

		/** Parse a "mm:ss.xx" or "hh:mm:ss.xx" value (without brackets). */
		qint64 parseClock(const QString& value)
		{
			static const QRegularExpression regex(
				QStringLiteral("^\\s*(?:(\\d{1,3}):)?(\\d{1,3}):(\\d{1,2})(?:[.:](\\d{1,3}))?\\s*$"));

			const auto match = regex.match(value);
			if(!match.hasMatch())
			{
				return -1;
			}

			const auto seconds = match.captured(3).toLongLong();
			if(seconds >= 60)
			{
				return -1;
			}

			const auto hours = match.captured(1).isEmpty() ? 0 : match.captured(1).toLongLong();
			const auto minutes = match.captured(2).toLongLong();
			if(!match.captured(1).isEmpty() && minutes >= 60)
			{
				return -1;
			}

			return (((hours * 60) + minutes) * 60 + seconds) * 1000
			       + fractionToMs(match.captured(4));
		}

		QString cleanText(QString text)
		{
			static const QRegularExpression wordTag(
				QStringLiteral("<(?:\\d{1,3}:)?\\d{1,3}:\\d{1,2}(?:[.:]\\d{1,3})?>"));

			text.remove(wordTag);
			return text.trimmed();
		}
	}

	LyricsDocument LrcParser::parse(const QByteArray& utf8, const qint64 trackDurationMs)
	{
		return parse(QString::fromUtf8(utf8), trackDurationMs);
	}

	LyricsDocument LrcParser::parse(const QString& text, const qint64 trackDurationMs)
	{
		LyricsDocument document;

		QString content = text;
		if(!content.isEmpty() && content.at(0) == QChar(0xFEFF))
		{
			content.remove(0, 1);
		}

		static const QRegularExpression timestampRegex(
			QStringLiteral("^\\s*\\[(?:(\\d{1,3}):)?(\\d{1,3}):(\\d{1,2})(?:([.:])(\\d{1,3}))?\\]"));
		static const QRegularExpression metadataRegex(
			QStringLiteral("^\\[([A-Za-z][A-Za-z0-9_-]*):(.*)\\]\\s*$"));

		QVector<TimedLine> timedLines;
		QStringList plainLines;
		qint64 metadataLengthMs = -1;
		int order = 0;

		const auto rawLines = content.split(QLatin1Char('\n'));
		for(QString rawLine: rawLines)
		{
			if(rawLine.endsWith(QLatin1Char('\r')))
			{
				rawLine.chop(1);
			}

			QString remaining = rawLine.trimmed();
			if(remaining.isEmpty())
			{
				if(plainLines.isEmpty() || !plainLines.last().isEmpty())
				{
					plainLines << QString();
				}

				continue;
			}

			QVector<qint64> times;
			while(!remaining.isEmpty())
			{
				const auto match = timestampRegex.match(remaining);
				if(!match.hasMatch() || match.capturedStart() != 0)
				{
					break;
				}

				const bool hasHours = !match.captured(1).isEmpty();
				const auto separator = match.captured(4);

				qint64 hours = 0;
				qint64 minutes = 0;
				qint64 seconds = 0;
				QString fraction;

				// A three-part timestamp without a dot is ambiguous.  The
				// widely used LRC "[mm:ss:xx]" (hundredths) form wins for
				// "[00:05:25]"; "hh:mm:ss.xxx" is recognised when a dot
				// introduces the fractional part.  With four colon-separated
				// parts, the last one is treated as the fraction.
				if(hasHours && separator.isEmpty())
				{
					minutes = match.captured(1).toLongLong();
					seconds = match.captured(2).toLongLong();
					fraction = match.captured(3);
				}

				else
				{
					hours = hasHours ? match.captured(1).toLongLong() : 0;
					minutes = match.captured(2).toLongLong();
					seconds = match.captured(3).toLongLong();
					fraction = match.captured(5);
				}

				if(seconds < 60 && (hours <= 0 ? minutes <= 999 : minutes < 60))
				{
					times << (((hours * 60 + minutes) * 60 + seconds) * 1000
					          + fractionToMs(fraction));
				}

				remaining.remove(0, match.capturedLength());
			}

			if(!times.isEmpty())
			{
				const auto lineText = cleanText(remaining);
				for(const auto time: times)
				{
					timedLines.push_back({time, order++, lineText});
				}

				continue;
			}

			const auto metadataMatch = metadataRegex.match(remaining);
			if(metadataMatch.hasMatch())
			{
				const auto key = metadataMatch.captured(1).toLower();
				if(isMetadataKey(key))
				{
					const auto value = metadataMatch.captured(2).trimmed();
					if(key == QLatin1String("ti"))
					{
						document.m_title = value;
					}

					else if(key == QLatin1String("ar"))
					{
						document.m_artist = value;
					}

					else if(key == QLatin1String("al"))
					{
						document.m_album = value;
					}

					else if(key == QLatin1String("au") || key == QLatin1String("by"))
					{
						if(!value.isEmpty())
						{
							document.m_creator = value;
						}
					}

					else if(key == QLatin1String("offset"))
					{
						bool ok = false;
						const auto offset = value.toLongLong(&ok);
						document.m_sourceOffsetMs = ok ? offset : 0;
					}

					else if(key == QLatin1String("length"))
					{
						metadataLengthMs = parseClock(value);
					}

					continue;
				}
			}

			plainLines << cleanText(remaining);
		}

		document.m_durationMs = (trackDurationMs > 0) ? trackDurationMs : std::max<qint64>(0, metadataLengthMs);

		if(!timedLines.isEmpty())
		{
			std::stable_sort(
				timedLines.begin(), timedLines.end(),
				[](const TimedLine& lhs, const TimedLine& rhs) {
					return (lhs.startMs != rhs.startMs) ? lhs.startMs < rhs.startMs : lhs.order < rhs.order;
				});

			document.m_timed = true;
			document.m_lines.reserve(timedLines.size());
			for(const auto& raw: timedLines)
			{
				const auto adjusted = std::max<qint64>(0, raw.startMs - document.m_sourceOffsetMs);
				document.m_lines.push_back({adjusted, adjusted, raw.text});
			}

			for(int i = 0; i < document.m_lines.size(); ++i)
			{
				if(i + 1 < document.m_lines.size())
				{
					document.m_lines[i].endMs = document.m_lines.at(i + 1).startMs;
				}
				else if(document.m_durationMs > document.m_lines.at(i).startMs)
				{
					document.m_lines[i].endMs = document.m_durationMs;
				}
				else
				{
					document.m_lines[i].endMs = document.m_lines.at(i).startMs + 10000;
				}
			}

			document.m_valid = true;
			return document;
		}

		while(!plainLines.isEmpty() && plainLines.first().isEmpty())
		{
			plainLines.removeFirst();
		}

		while(!plainLines.isEmpty() && plainLines.last().isEmpty())
		{
			plainLines.removeLast();
		}

		for(const auto& line: plainLines)
		{
			document.m_lines.push_back({-1, -1, line});
		}

		document.m_timed = false;
		document.m_valid = !document.m_lines.isEmpty();
		return document;
	}
}
