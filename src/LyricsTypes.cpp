// SPDX-License-Identifier: GPL-3.0-or-later

#include "LyricsTypes.h"

#include <QCryptographicHash>
#include <QFileInfo>

namespace Sayonara::LiveLyrics
{
	namespace
	{
		QString normalized(const QString& value)
		{
			return value.trimmed().simplified().toCaseFolded();
		}

		QString sha1Hex(const QString& value)
		{
			return QString::fromLatin1(QCryptographicHash::hash(value.toUtf8(), QCryptographicHash::Sha1).toHex());
		}
	}

	QString effectiveTitle(const TrackMetadata& track)
	{
		if(!track.title.trimmed().isEmpty())
		{
			return track.title.trimmed();
		}

		const QFileInfo info(track.filePath);
		return info.isFile() || !info.fileName().isEmpty() ? info.completeBaseName() : QString();
	}

	QString trackIdentityKey(const TrackMetadata& track)
	{
		const auto durationSeconds = track.durationMs > 0 ? (track.durationMs + 500) / 1000 : 0;
		return sha1Hex(normalized(effectiveTitle(track)) + QLatin1Char('\n')
		               + normalized(track.artist) + QLatin1Char('\n')
		               + normalized(track.album) + QLatin1Char('\n')
		               + QString::number(durationSeconds));
	}

	QString trackCacheKey(const TrackMetadata& track)
	{
		return trackIdentityKey(track);
	}

	QString trackSignature(const TrackMetadata& track)
	{
		return effectiveTitle(track) + QChar(0x1F) + track.artist + QChar(0x1F) + track.album
		       + QChar(0x1F) + track.filePath + QChar(0x1F) + QString::number(track.durationMs);
	}
}
