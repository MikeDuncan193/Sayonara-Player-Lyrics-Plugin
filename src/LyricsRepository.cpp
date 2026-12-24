// SPDX-License-Identifier: GPL-3.0-or-later

#include "LyricsRepository.h"

#include "LrcParser.h"

#include <QDateTime>
#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QFileInfo>
#include <QHash>
#include <QJsonDocument>
#include <QJsonParseError>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QPointer>
#include <QSaveFile>
#include <QStandardPaths>
#include <QTimer>
#include <QUrlQuery>
#include <QVariant>
#include <QVector>

#include <cmath>
#include <limits>

#ifndef SAYONARA_LIVE_LYRICS_VERSION
#define SAYONARA_LIVE_LYRICS_VERSION "1.2.0"
#endif

static void initLiveLyricsResource()
{
	Q_INIT_RESOURCE(live_lyrics_resources);
}

namespace Sayonara::LiveLyrics
{
	namespace
	{
		constexpr auto ServiceBaseUrl = "https://lrclib.net";
		constexpr auto CacheTtlSeconds = qint64(30 * 24 * 60 * 60);
		constexpr qint64 MaxLocalLyricsBytes = 2 * 1024 * 1024;
		constexpr int RequestTimeoutMs = 15000;
		constexpr qint64 MinimumRequestGapMs = 250;
		constexpr int DefaultRetryAfterSeconds = 5;

		QString fold(const QString& value)
		{
			return value.trimmed().simplified().toCaseFolded();
		}

		QString usableArtist(const TrackMetadata& track)
		{
			const auto value = track.artist.trimmed();
			const auto folded = fold(value);
			if(folded.isEmpty() || folded == QLatin1String("unknown") ||
			   folded == QLatin1String("unknown artist") || folded == QLatin1String("未知艺术家") ||
			   folded == QLatin1String("未知歌手"))
			{
				return {};
			}

			return value;
		}

		QString normalizedLyricsName(QString value)
		{
			value = value.normalized(QString::NormalizationForm_KC);

			QString compact;
			compact.reserve(value.size());
			for(const auto character: value)
			{
				const auto code = character.unicode();
				if((code >= 0x2010 && code <= 0x2015) || code == 0x2212 || code == 0xFF0D)
				{
					compact.append(QLatin1Char('-'));
				}

				else if(!character.isSpace())
				{
					compact.append(character);
				}
			}

			return compact.toCaseFolded();
		}

		const QHash<uint, QVector<uint>>& traditionalToSimplifiedCharacters()
		{
			static const auto variants = []() {
				QHash<uint, QVector<uint>> table;
				initLiveLyricsResource();

				QFile file(QStringLiteral(":/live-lyrics/opencc/TSCharacters.txt"));
				if(!file.open(QIODevice::ReadOnly))
				{
					return table;
				}

				while(!file.atEnd())
				{
					const auto line = QString::fromUtf8(file.readLine()).trimmed();
					if(line.isEmpty() || line.startsWith(QLatin1Char('#')))
					{
						continue;
					}

					const auto separator = line.indexOf(QLatin1Char('\t'));
					if(separator <= 0)
					{
						continue;
					}

					const auto source = line.left(separator).toUcs4();
					if(source.size() != 1)
					{
						continue;
					}

					QVector<uint> simplified;
					const auto values = line.mid(separator + 1).split(QLatin1Char(' '), Qt::SkipEmptyParts);
					for(const auto& value: values)
					{
						const auto characters = value.toUcs4();
						if(characters.size() == 1)
						{
							simplified.append(characters.first());
						}
					}

					if(!simplified.isEmpty())
					{
						table.insert(source.first(), simplified);
					}
				}

				return table;
			}();

			return variants;
		}

		bool charactersMatch(const uint lhs, const uint rhs)
		{
			if(lhs == rhs)
			{
				return true;
			}

			const auto& table = traditionalToSimplifiedCharacters();
			const auto lhsVariants = table.constFind(lhs);
			const auto rhsVariants = table.constFind(rhs);

			if(lhsVariants != table.cend() && lhsVariants->contains(rhs))
			{
				return true;
			}

			if(rhsVariants != table.cend() && rhsVariants->contains(lhs))
			{
				return true;
			}

			if(lhsVariants != table.cend() && rhsVariants != table.cend())
			{
				for(const auto candidate: *lhsVariants)
				{
					if(rhsVariants->contains(candidate))
					{
						return true;
					}
				}
			}

			return false;
		}

		bool lyricsNamesMatch(const QString& left, const QString& right)
		{
			const auto lhs = normalizedLyricsName(left).toUcs4();
			const auto rhs = normalizedLyricsName(right).toUcs4();
			if(lhs.size() != rhs.size())
			{
				return false;
			}

			for(int i = 0; i < lhs.size(); ++i)
			{
				if(!charactersMatch(lhs.at(i), rhs.at(i)))
				{
					return false;
				}
			}

			return true;
		}

		QUrl lookupUrl(const QString& path, const QList<QPair<QString, QString>>& parameters)
		{
			QUrl url(QString::fromLatin1(ServiceBaseUrl) + path);
			QUrlQuery query;
			for(const auto& parameter: parameters)
			{
				if(!parameter.second.trimmed().isEmpty())
				{
					query.addQueryItem(parameter.first, parameter.second.trimmed());
				}
			}

			url.setQuery(query);
			return url;
		}

		QString cacheDirectory()
		{
			auto base = QStandardPaths::writableLocation(QStandardPaths::CacheLocation);
			if(base.isEmpty())
			{
				base = QDir::tempPath();
			}

			return base + QStringLiteral("/sayonara-live-lyrics");
		}

		QString cachePath(const TrackMetadata& track)
		{
			return cacheDirectory() + QLatin1Char('/') + trackCacheKey(track) + QStringLiteral(".json");
		}

		bool loadCachedRecord(const TrackMetadata& track, QJsonObject* record)
		{
			const QFileInfo info(cachePath(track));
			if(!info.exists() || !info.isFile())
			{
				return false;
			}

			const auto ageSeconds = info.lastModified().secsTo(QDateTime::currentDateTime());
			if(ageSeconds > CacheTtlSeconds)
			{
				return false;
			}

			QFile file(info.absoluteFilePath());
			if(!file.open(QIODevice::ReadOnly) || file.size() > MaxLocalLyricsBytes)
			{
				return false;
			}

			QJsonParseError error {};
			const auto parsed = QJsonDocument::fromJson(file.readAll(), &error);
			if(error.error != QJsonParseError::NoError || !parsed.isObject())
			{
				return false;
			}

			*record = parsed.object();
			return true;
		}

		void saveCachedRecord(const TrackMetadata& track, const QJsonObject& record)
		{
			const auto directory = cacheDirectory();
			if(!QDir().mkpath(directory))
			{
				return;
			}

			QSaveFile file(cachePath(track));
			if(!file.open(QIODevice::WriteOnly))
			{
				return;
			}

			file.write(QJsonDocument(record).toJson(QJsonDocument::Compact));
			file.commit();
		}

		LyricsResult resultFromRecord(const QJsonObject& record, const TrackMetadata& track,
		                              const bool fromCache)
		{
			LyricsResult result;
			if(record.value(QStringLiteral("instrumental")).toBool())
			{
				result.error = LyricsError::Instrumental;
				result.message = QStringLiteral("LRCLIB 将这首歌标记为纯音乐，暂无歌词。");
				return result;
			}

			const auto synced = record.value(QStringLiteral("syncedLyrics")).toString();
			const auto plain = record.value(QStringLiteral("plainLyrics")).toString();

			auto durationMs = track.durationMs;
			if(durationMs <= 0)
			{
				durationMs = static_cast<qint64>(record.value(QStringLiteral("duration")).toDouble() * 1000.0);
			}

			LyricsDocument document;
			if(!synced.trimmed().isEmpty())
			{
				document = LrcParser::parse(synced, durationMs);
			}

			if(!document.isValid() && !plain.trimmed().isEmpty())
			{
				document = LrcParser::parse(plain, durationMs);
			}

			if(!document.isValid())
			{
				result.error = LyricsError::InvalidResponse;
				result.message = QStringLiteral("LRCLIB 返回的歌词内容为空。");
				return result;
			}

			result.ok = true;
			result.document = document;
			result.source = fromCache ? QStringLiteral("LRCLIB · 缓存") : QStringLiteral("LRCLIB");
			result.fromCache = fromCache;
			return result;
		}

		qint64 retryAfterSeconds(const QByteArray& header)
		{
			bool ok = false;
			const auto seconds = header.trimmed().toLongLong(&ok);
			if(ok && seconds > 0)
			{
				return seconds;
			}

			const auto date = QDateTime::fromString(QString::fromLatin1(header), Qt::RFC2822Date);
			if(date.isValid())
			{
				return std::max<qint64>(1, date.toSecsSinceEpoch() - QDateTime::currentSecsSinceEpoch());
			}

			return DefaultRetryAfterSeconds;
		}
	}

	struct LyricsRepository::Private
	{
		enum class Stage
		{
			Exact,
			Search
		};

		QNetworkAccessManager* network {nullptr};
		QPointer<QNetworkReply> reply;
		QTimer* timeout {nullptr};
		QElapsedTimer clock;

		TrackMetadata track;
		int generation {0};
		qint64 minimumNextRequestAt {0};
		qint64 rateLimitedUntil {0};

		void deliverFailure(LyricsRepository* repository, const LyricsError error,
		                    const QString& message, const int retryAfter = 0)
		{
			LyricsResult result;
			result.error = error;
			result.message = message;
			result.retryAfterSeconds = retryAfter;
			emit repository->lyricsReady(result);
		}

		void beginLookup(LyricsRepository* repository, const int lookupGeneration)
		{
			if(lookupGeneration != generation)
			{
				return;
			}

			const bool canUseExact = !effectiveTitle(track).isEmpty() && !usableArtist(track).isEmpty();
			sendRequest(repository, lookupGeneration, canUseExact ? Stage::Exact : Stage::Search, 0);
		}

		void sendRequest(LyricsRepository* repository, const int lookupGeneration,
		                 const Stage stage, const qint64 delayMs)
		{
			if(lookupGeneration != generation)
			{
				return;
			}

			const auto now = clock.elapsed();
			if(now < rateLimitedUntil)
			{
				const auto seconds = static_cast<int>((rateLimitedUntil - now + 999) / 1000);
				deliverFailure(repository, LyricsError::RateLimited,
				               QStringLiteral("LRCLIB 请求过于频繁，请等待 %1 秒后再试。").arg(seconds), seconds);
				return;
			}

			const auto earliest = std::max(minimumNextRequestAt, now + std::max<qint64>(0, delayMs));
			if(earliest > now)
			{
				QTimer::singleShot(static_cast<int>(std::min<qint64>(earliest - now,
				                                                     std::numeric_limits<int>::max())),
				                   repository, [repository, lookupGeneration, stage]() {
						if(auto* d = repository->d.get(); d && d->generation == lookupGeneration)
						{
							d->sendRequest(repository, lookupGeneration, stage, 0);
						}
					});
				return;
			}

			const QUrl url = (stage == Stage::Exact)
			                 ? LyricsRepository::exactLookupUrl(track)
			                 : LyricsRepository::searchLookupUrl(track);

			if(!url.isValid() || !url.hasQuery())
			{
				deliverFailure(repository, LyricsError::NotFound,
				               QStringLiteral("曲目信息不足，无法在 LRCLIB 中搜索歌词。"));
				return;
			}

			QNetworkRequest request(url);
			request.setRawHeader("User-Agent", LyricsRepository::userAgent().toUtf8());
			request.setRawHeader("Accept", "application/json");
			request.setAttribute(QNetworkRequest::CacheLoadControlAttribute, QNetworkRequest::AlwaysNetwork);

			auto* networkReply = network->get(request);
			reply = networkReply;
			timeout->start(RequestTimeoutMs);

			QObject::connect(networkReply, &QNetworkReply::finished, repository,
			                 [repository, lookupGeneration, stage]() {
				                 auto* d = repository->d.get();
				                 if(d && d->generation == lookupGeneration)
				                 {
					                 d->handleReply(repository, lookupGeneration, stage);
				                 }
			                 });
		}

		void handleReply(LyricsRepository* repository, const int lookupGeneration, const Stage stage)
		{
			auto* networkReply = reply.data();
			if(!networkReply)
			{
				return;
			}

			reply = nullptr;
			timeout->stop();

			const auto status = networkReply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
			const auto networkError = networkReply->error();
			const QString networkErrorText = networkReply->errorString();
			const bool timedOut = networkReply->property("sayonaraLiveLyricsTimedOut").toBool();
			const auto body = networkReply->readAll();
			const auto retryHeader = networkReply->rawHeader("Retry-After");
			networkReply->deleteLater();

			if(lookupGeneration != generation)
			{
				return;
			}

			minimumNextRequestAt = clock.elapsed() + MinimumRequestGapMs;

			if(timedOut)
			{
				deliverFailure(repository, LyricsError::Network,
				               QStringLiteral("请求 LRCLIB 超时，请检查网络后重试。"));
				return;
			}

			if(status == 429)
			{
				const auto seconds = retryAfterSeconds(retryHeader);
				rateLimitedUntil = clock.elapsed() + seconds * 1000;
				deliverFailure(repository, LyricsError::RateLimited,
				               QStringLiteral("LRCLIB 请求过于频繁，请等待 %1 秒后再试。").arg(seconds),
				               static_cast<int>(std::min<qint64>(seconds, std::numeric_limits<int>::max())));
				return;
			}

			if(status == 404)
			{
				if(stage == Stage::Exact)
				{
					sendRequest(repository, lookupGeneration, Stage::Search, 0);
				}
				else
				{
					deliverFailure(repository, LyricsError::NotFound,
					               QStringLiteral("LRCLIB 中暂时没有找到这首歌的歌词。"));
				}
				return;
			}

			if(status < 200 || status >= 300)
			{
				if(networkError == QNetworkReply::NoError && status == 0)
				{
					deliverFailure(repository, LyricsError::Network,
					               QStringLiteral("无法连接 LRCLIB：%1").arg(networkErrorText));
				}
				else if(status >= 500)
				{
					deliverFailure(repository, LyricsError::Network,
					               QStringLiteral("LRCLIB 暂时不可用（HTTP %1），请稍后再试。").arg(status));
				}
				else if(status > 0)
				{
					deliverFailure(repository, LyricsError::Network,
					               QStringLiteral("歌词服务返回错误（HTTP %1）。").arg(status));
				}
				else
				{
					deliverFailure(repository, LyricsError::Network,
					               QStringLiteral("无法连接 LRCLIB：%1").arg(networkErrorText));
				}

				return;
			}

			QJsonParseError parseError {};
			const auto json = QJsonDocument::fromJson(body, &parseError);
			if(parseError.error != QJsonParseError::NoError)
			{
				deliverFailure(repository, LyricsError::InvalidResponse,
				               QStringLiteral("LRCLIB 返回了无法解析的数据。"));
				return;
			}

			if(stage == Stage::Exact)
			{
				if(!json.isObject())
				{
					deliverFailure(repository, LyricsError::InvalidResponse,
					               QStringLiteral("LRCLIB 返回了无法识别的数据。"));
					return;
				}

				handleRecord(repository, json.object());
				return;
			}

			if(!json.isArray())
			{
				deliverFailure(repository, LyricsError::InvalidResponse,
				               QStringLiteral("LRCLIB 返回了无法识别的数据。"));
				return;
			}

			const auto results = json.array();
			const auto chosen = LyricsRepository::chooseBestSearchResult(results, track);
			if(!chosen.isEmpty())
			{
				handleRecord(repository, chosen);
				return;
			}

			bool hasInstrumental = false;
			for(const auto& entry: results)
			{
				hasInstrumental = hasInstrumental || entry.toObject().value(QStringLiteral("instrumental")).toBool();
			}

			if(hasInstrumental)
			{
				deliverFailure(repository, LyricsError::Instrumental,
				               QStringLiteral("LRCLIB 将这首歌标记为纯音乐，暂无歌词。"));
			}
			else
			{
				deliverFailure(repository, LyricsError::NotFound,
				               QStringLiteral("LRCLIB 中暂时没有找到这首歌的歌词。"));
			}
		}

		void handleRecord(LyricsRepository* repository, const QJsonObject& record)
		{
			const auto result = resultFromRecord(record, track, false);
			if(!result.ok)
			{
				deliverFailure(repository, result.error, result.message);
				return;
			}

			saveCachedRecord(track, record);
			emit repository->lyricsReady(result);
		}
	};

	LyricsRepository::LyricsRepository(QObject* parent) :
		QObject(parent),
		d(std::make_unique<Private>())
	{
		d->clock.start();
		d->network = new QNetworkAccessManager(this);
		d->timeout = new QTimer(this);
		d->timeout->setSingleShot(true);

		connect(d->timeout, &QTimer::timeout, this, [this]() {
			if(d->reply)
			{
				d->reply->setProperty("sayonaraLiveLyricsTimedOut", true);
				d->reply->abort();
			}
		});
	}

	LyricsRepository::~LyricsRepository()
	{
		cancel();
	}

	QString LyricsRepository::userAgent()
	{
		const auto overrideValue = qgetenv("SAYONARA_LYRICS_USER_AGENT").trimmed();
		if(!overrideValue.isEmpty())
		{
			return QString::fromUtf8(overrideValue);
		}

		return QStringLiteral("SayonaraLiveLyrics/" SAYONARA_LIVE_LYRICS_VERSION
		                      " (Sayonara Player plugin)");
	}

	QUrl LyricsRepository::exactLookupUrl(const TrackMetadata& track)
	{
		QList<QPair<QString, QString>> parameters {
			{QStringLiteral("artist_name"), usableArtist(track)},
			{QStringLiteral("track_name"), effectiveTitle(track)},
			{QStringLiteral("album_name"), track.album}
		};

		if(track.durationMs > 0)
		{
			const auto seconds = (track.durationMs + 500) / 1000;
			if(seconds >= 1 && seconds <= 3600)
			{
				parameters.append({QStringLiteral("duration"), QString::number(seconds)});
			}
		}

		return lookupUrl(QStringLiteral("/api/get"), parameters);
	}

	QUrl LyricsRepository::searchLookupUrl(const TrackMetadata& track)
	{
		return lookupUrl(
			QStringLiteral("/api/search"),
			{
				{QStringLiteral("track_name"), effectiveTitle(track)},
				{QStringLiteral("artist_name"), usableArtist(track)},
				{QStringLiteral("album_name"), track.album}
			});
	}

	QString LyricsRepository::findLocalLyricsFile(const TrackMetadata& track)
	{
		const auto audioFilePath = track.filePath;
		if(audioFilePath.trimmed().isEmpty())
		{
			return {};
		}

		const QFileInfo audioInfo(audioFilePath);
		const QDir directory(audioInfo.absolutePath());
		if(!directory.exists())
		{
			return {};
		}

		const auto fileName = audioInfo.fileName();
		const auto dotIndex = fileName.lastIndexOf(QLatin1Char('.'));
		const auto baseName = (dotIndex > 0) ? fileName.left(dotIndex) : fileName;

		QStringList wanted {
			baseName + QStringLiteral(".lrc"),
			fileName + QStringLiteral(".lrc")
		};
		wanted.removeDuplicates();

		const auto entries = directory.entryInfoList(QDir::Files | QDir::Readable, QDir::Name);
		for(const auto& candidate: wanted)
		{
			for(const auto& entry: entries)
			{
				if(entry.fileName().compare(candidate, Qt::CaseInsensitive) == 0)
				{
					return entry.absoluteFilePath();
				}
			}
		}

		// Metadata-based sidecars: "Artist - Title.lrc", "Title - Artist.lrc",
		// and a bare "Title.lrc".  NFKC, dash normalisation, whitespace
		// removal, case folding and simplified/traditional character
		// equivalence make the comparison tolerant of common naming
		// variations.  A title-only candidate is used last, after the more
		// specific artist-title forms.
		const auto title = effectiveTitle(track);
		const auto artist = usableArtist(track);
		QStringList metadataNames;
		if(!title.isEmpty())
		{
			if(!artist.isEmpty())
			{
				metadataNames << artist + QStringLiteral(" - ") + title
				              << title + QStringLiteral(" - ") + artist;
			}

			metadataNames << title;

			// If embedded tags differ from a clean "Artist - Title" audio
			// filename, still try its title part for a title-only sidecar.
			const auto normalizedStem = normalizedLyricsName(baseName);
			const auto separator = normalizedStem.indexOf(QLatin1Char('-'));
			if(separator > 0 && separator + 1 < normalizedStem.size())
			{
				metadataNames << normalizedStem.mid(separator + 1);
			}

			metadataNames.removeDuplicates();
		}

		for(const auto& name: metadataNames)
		{
			for(const auto& entry: entries)
			{
				if(entry.suffix().compare(QStringLiteral("lrc"), Qt::CaseInsensitive) != 0)
				{
					continue;
				}

				auto stem = entry.fileName();
				stem.chop(4);
				if(lyricsNamesMatch(stem, name))
				{
					return entry.absoluteFilePath();
				}
			}
		}

		return {};
	}

	QJsonObject LyricsRepository::chooseBestSearchResult(const QJsonArray& results,
	                                                     const TrackMetadata& track)
	{
		QJsonObject best;
		int bestScore = std::numeric_limits<int>::min();
		const auto wantedTitle = fold(effectiveTitle(track));
		const auto wantedArtist = fold(usableArtist(track));
		const auto wantedAlbum = fold(track.album);

		for(const auto& entry: results)
		{
			const auto object = entry.toObject();
			const auto synced = object.value(QStringLiteral("syncedLyrics")).toString();
			const auto plain = object.value(QStringLiteral("plainLyrics")).toString();
			if(synced.trimmed().isEmpty() && plain.trimmed().isEmpty())
			{
				continue;
			}

			int score = synced.trimmed().isEmpty() ? 0 : 100;
			const auto candidateTitle = fold(object.value(QStringLiteral("trackName")).toString());
			const auto candidateArtist = fold(object.value(QStringLiteral("artistName")).toString());
			const auto candidateAlbum = fold(object.value(QStringLiteral("albumName")).toString());

			if(!wantedTitle.isEmpty())
			{
				if(candidateTitle == wantedTitle)
				{
					score += 40;
				}
				else if(candidateTitle.contains(wantedTitle) || wantedTitle.contains(candidateTitle))
				{
					score += 15;
				}
			}

			if(!wantedArtist.isEmpty())
			{
				if(candidateArtist == wantedArtist)
				{
					score += 30;
				}
				else if(candidateArtist.contains(wantedArtist) || wantedArtist.contains(candidateArtist))
				{
					score += 10;
				}
			}

			if(!wantedAlbum.isEmpty() && candidateAlbum == wantedAlbum)
			{
				score += 5;
			}

			const auto candidateDurationMs = static_cast<qint64>(
				std::llround(object.value(QStringLiteral("duration")).toDouble() * 1000.0));
			if(track.durationMs > 0 && candidateDurationMs > 0)
			{
				const auto differenceSeconds = std::abs(track.durationMs - candidateDurationMs) / 1000;
				if(differenceSeconds <= 2)
				{
					score += 55;
				}
				else if(differenceSeconds <= 5)
				{
					score += 20;
				}
				else if(differenceSeconds <= 15)
				{
					score += 5;
				}
				else
				{
					score -= 15;
				}
			}

			if(score > bestScore)
			{
				bestScore = score;
				best = object;
			}
		}

		return best;
	}

	void LyricsRepository::cancel()
	{
		d->generation++;
		d->timeout->stop();

		if(d->reply)
		{
			auto* networkReply = d->reply.data();
			d->reply = nullptr;
			QObject::disconnect(networkReply, nullptr, this, nullptr);
			networkReply->abort();
			networkReply->deleteLater();
		}
	}

	void LyricsRepository::requestLyrics(const TrackMetadata& track, const bool forceOnline)
	{
		cancel();
		const auto generation = d->generation;
		d->track = track;

		if(!track.isValid())
		{
			d->deliverFailure(this, LyricsError::NoTrack,
			                  QStringLiteral("当前没有正在播放的歌曲。"));
			return;
		}

		if(!forceOnline)
		{
			const auto localFile = findLocalLyricsFile(track);
			if(!localFile.isEmpty())
			{
				QFile file(localFile);
				if(file.open(QIODevice::ReadOnly) && file.size() > 0 && file.size() <= MaxLocalLyricsBytes)
				{
					const auto document = LrcParser::parse(file.readAll(), track.durationMs);
					if(document.isValid())
					{
						LyricsResult result;
						result.ok = true;
						result.document = document;
						result.source = QStringLiteral("本地 LRC · %1")
						                .arg(QFileInfo(localFile).fileName());
						emit lyricsReady(result);
						return;
					}
				}
			}

			QJsonObject cachedRecord;
			if(loadCachedRecord(track, &cachedRecord))
			{
				const auto result = resultFromRecord(cachedRecord, track, true);
				if(result.ok)
				{
					emit lyricsReady(result);
					return;
				}
			}
		}

		const auto now = d->clock.elapsed();
		if(now < d->rateLimitedUntil)
		{
			const auto seconds = static_cast<int>((d->rateLimitedUntil - now + 999) / 1000);
			d->deliverFailure(this, LyricsError::RateLimited,
			                  QStringLiteral("LRCLIB 请求过于频繁，请等待 %1 秒后再试。").arg(seconds),
			                  seconds);
			return;
		}

		if(effectiveTitle(track).isEmpty())
		{
			d->deliverFailure(this, LyricsError::NotFound,
			                  QStringLiteral("曲目信息不足，无法在 LRCLIB 中搜索歌词。"));
			return;
		}

		d->beginLookup(this, generation);
	}
}
