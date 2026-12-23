// SPDX-License-Identifier: GPL-3.0-or-later

#include "LrcDocument.h"

#include <QStringList>

#include <algorithm>

namespace Sayonara::LiveLyrics
{
	int LyricsDocument::lineIndexAt(const qint64 positionMs) const
	{
		if(!m_timed || m_lines.isEmpty())
		{
			return -1;
		}

		const auto it = std::upper_bound(
			m_lines.cbegin(), m_lines.cend(), positionMs,
			[](const qint64 position, const LrcLine& line) {
				return position < line.startMs;
			});

		if(it == m_lines.cbegin())
		{
			return -1;
		}

		return static_cast<int>((it - m_lines.cbegin()) - 1);
	}

	qint64 LyricsDocument::lineEndMs(const int index) const
	{
		if(!m_timed || index < 0 || index >= m_lines.size())
		{
			return -1;
		}

		return m_lines.at(index).endMs;
	}

	QString LyricsDocument::toPlainText() const
	{
		QStringList text;
		text.reserve(m_lines.size());

		for(const auto& line: m_lines)
		{
			text << line.text;
		}

		return text.join(QLatin1Char('\n'));
	}
}
