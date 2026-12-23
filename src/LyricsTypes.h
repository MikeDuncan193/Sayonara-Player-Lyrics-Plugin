// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include "LrcDocument.h"

#include <QMetaType>
#include <QString>

namespace Sayonara::LiveLyrics
{
	struct TrackMetadata
	{
		QString title;
		QString artist;
		QString album;
		QString filePath;
		qint64 durationMs {0};

		[[nodiscard]] bool isValid() const
		{
			return !title.trimmed().isEmpty() || !filePath.trimmed().isEmpty();
		}
	};

	enum class LyricsError
	{
		None,
		NoTrack,
		NotFound,
		Instrumental,
		Network,
		RateLimited,
		InvalidResponse,
		FileError
	};

	struct LyricsResult
	{
		bool ok {false};
		LyricsDocument document;
		QString source;
		LyricsError error {LyricsError::None};
		QString message;
		int retryAfterSeconds {0};
		bool fromCache {false};
	};

	/** Stable key for per-track settings (title/artist/album/duration). */
	[[nodiscard]] QString trackIdentityKey(const TrackMetadata& track);

	/** Stable key for cached/derived lyrics for this track. */
	[[nodiscard]] QString trackCacheKey(const TrackMetadata& track);

	/** Complete signature used to notice every metadata/file change. */
	[[nodiscard]] QString trackSignature(const TrackMetadata& track);

	/** Title, falling back to the local file name when metadata has none. */
	[[nodiscard]] QString effectiveTitle(const TrackMetadata& track);
}

Q_DECLARE_METATYPE(Sayonara::LiveLyrics::TrackMetadata)
Q_DECLARE_METATYPE(Sayonara::LiveLyrics::LyricsResult)
