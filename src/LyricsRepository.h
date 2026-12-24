// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include "LyricsTypes.h"

#include <QJsonArray>
#include <QJsonObject>
#include <QObject>
#include <QUrl>

#include <memory>

namespace Sayonara::LiveLyrics
{
	/**
	 * Resolves lyrics in this order:
	 *   1. a sidecar .lrc next to the audio file — exact-name first, then
	 *      metadata-based "Artist - Title" / "Title - Artist" / bare "Title"
	 *      (unless forceOnline),
	 *   2. a recent LRCLIB cache entry (unless forceOnline),
	 *   3. LRCLIB's exact-match endpoint, then its search endpoint.
	 *
	 * Results always describe the most recently requested track; stale
	 * network replies are aborted and ignored.  Network requests are
	 * sequential, timed, throttle LRCLIB politely, and honour Retry-After.
	 */
	class LyricsRepository :
		public QObject
	{
		Q_OBJECT

		public:
			explicit LyricsRepository(QObject* parent = nullptr);
			~LyricsRepository() override;

			void requestLyrics(const TrackMetadata& track, bool forceOnline = false);
			void cancel();

			[[nodiscard]] static QUrl exactLookupUrl(const TrackMetadata& track);
			[[nodiscard]] static QUrl searchLookupUrl(const TrackMetadata& track);

			/**
			 * Find a .lrc beside the audio file, preferring an exact audio-name
			 * match and then normalised "Artist - Title" / "Title - Artist" /
			 * bare "Title" forms.
			 */
			[[nodiscard]] static QString findLocalLyricsFile(const TrackMetadata& track);
			[[nodiscard]] static QString userAgent();

			/**
			 * Pick the record that best fits a track.  Exposed for tests; the
			 * score rewards synced lyrics, matching title/artist and duration.
			 */
			[[nodiscard]] static QJsonObject chooseBestSearchResult(const QJsonArray& results,
			                                                        const TrackMetadata& track);

		signals:
			void lyricsReady(const Sayonara::LiveLyrics::LyricsResult& result);

		private:
			struct Private;
			std::unique_ptr<Private> d;
	};
}
