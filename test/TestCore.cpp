// SPDX-License-Identifier: GPL-3.0-or-later

#include "LrcParser.h"
#include "LyricsRepository.h"
#include "LyricsTypes.h"

#include <QDir>
#include <QFile>
#include <QJsonArray>
#include <QJsonObject>
#include <QTemporaryDir>
#include <QTest>
#include <QUrlQuery>

using namespace Sayonara::LiveLyrics;

namespace
{
	TrackMetadata makeTrack(const QString& title = QStringLiteral("Dreams"),
	                        const QString& artist = QStringLiteral("The Testers"),
	                        const qint64 durationMs = 215000)
	{
		TrackMetadata track;
		track.title = title;
		track.artist = artist;
		track.album = QStringLiteral("Night Drive");
		track.durationMs = durationMs;
		return track;
	}
}

class TestCore :
	public QObject
{
	Q_OBJECT

	private slots:
		void initTestCase()
		{
			qRegisterMetaType<LyricsResult>("Sayonara::LiveLyrics::LyricsResult");
			qRegisterMetaType<TrackMetadata>("Sayonara::LiveLyrics::TrackMetadata");
		}

		void parsesTimedLyricsAndMetadata()
		{
			const auto parsed = LrcParser::parse(QStringLiteral(
				"[ti:Test Song]\n"
				"[ar:Test Artist]\n"
				"[al:Test Album]\n"
				"[00:01.00]First line\n"
				"[00:03.50]Second line\n"
				"[00:07.25]Third line\n"), 12000);

			QVERIFY(parsed.isValid());
			QVERIFY(parsed.isTimed());
			QCOMPARE(parsed.title(), QStringLiteral("Test Song"));
			QCOMPARE(parsed.artist(), QStringLiteral("Test Artist"));
			QCOMPARE(parsed.album(), QStringLiteral("Test Album"));
			QCOMPARE(parsed.lines().size(), 3);
			QCOMPARE(parsed.lines().at(0).startMs, qint64(1000));
			QCOMPARE(parsed.lines().at(1).startMs, qint64(3500));
			QCOMPARE(parsed.lines().at(2).startMs, qint64(7250));
			QCOMPARE(parsed.lines().at(0).text, QStringLiteral("First line"));
			QCOMPARE(parsed.lines().at(0).endMs, qint64(3500));
			QCOMPARE(parsed.lines().at(2).endMs, qint64(12000));
			QCOMPARE(parsed.lineEndMs(1), qint64(7250));
		}

		void appliesMultipleTimestampsAndSorts()
		{
			const auto parsed = LrcParser::parse(QStringLiteral(
				"[00:05.00][00:01.00]Chorus\n"
				"[00:03.00]Middle\n"));

			QVERIFY(parsed.isTimed());
			QCOMPARE(parsed.lines().size(), 3);
			QCOMPARE(parsed.lines().at(0).startMs, qint64(1000));
			QCOMPARE(parsed.lines().at(1).startMs, qint64(3000));
			QCOMPARE(parsed.lines().at(2).startMs, qint64(5000));
			QCOMPARE(parsed.lines().at(0).text, QStringLiteral("Chorus"));
			QCOMPARE(parsed.lines().at(2).text, QStringLiteral("Chorus"));
		}

		void positiveLrcOffsetMakesLyricsAppearEarlier()
		{
			const auto parsed = LrcParser::parse(QStringLiteral(
				"[offset:+500]\n"
				"[00:01.00]One\n"
				"[00:02.00]Two\n"));

			QCOMPARE(parsed.sourceOffsetMs(), qint64(500));
			QCOMPARE(parsed.lines().at(0).startMs, qint64(500));
			QCOMPARE(parsed.lines().at(1).startMs, qint64(1500));

			const auto delayed = LrcParser::parse(QStringLiteral(
				"[offset:-500]\n"
				"[00:01.00]One\n"
				"[00:02.00]Two\n"));
			QCOMPARE(delayed.sourceOffsetMs(), qint64(-500));
			QCOMPARE(delayed.lines().at(0).startMs, qint64(1500));
			QCOMPARE(delayed.lines().at(1).startMs, qint64(2500));
		}

		void doesNotCreateNegativeTimestamps()
		{
			const auto parsed = LrcParser::parse(QStringLiteral(
				"[offset:5000]\n"
				"[00:01.00]First\n"
				"[00:08.00]Second\n"));
			QCOMPARE(parsed.lines().at(0).startMs, qint64(0));
			QCOMPARE(parsed.lines().at(1).startMs, qint64(3000));
		}

		void supportsTimestampVariants()
		{
			const auto parsed = LrcParser::parse(QStringLiteral(
				"[00:05]Whole seconds\n"
				"[00:05.5]One fractional digit\n"
				"[00:05.05]Centiseconds\n"
				"[00:05.005]Milliseconds\n"
				"[00:05:25]Colon centiseconds\n"
				"[1:02:03.500]Hours\n"));

			QVERIFY(parsed.isTimed());
			QCOMPARE(parsed.lines().size(), 6);
			QCOMPARE(parsed.lines().at(0).startMs, qint64(5000));
			QCOMPARE(parsed.lines().at(1).startMs, qint64(5005));
			QCOMPARE(parsed.lines().at(2).startMs, qint64(5050));
			QCOMPARE(parsed.lines().at(3).startMs, qint64(5250));
			QCOMPARE(parsed.lines().at(4).startMs, qint64(5500));
			QCOMPARE(parsed.lines().at(5).startMs, qint64(3723500));
		}

		void stripsEnhancedWordTimestamps()
		{
			const auto parsed = LrcParser::parse(QStringLiteral(
				"[00:01.00] <00:01.00>Hello <00:01.50>world <00:02.00>again\n"
				"[00:03.00] A < b and c > d\n"));
			QVERIFY(parsed.isTimed());
			QCOMPARE(parsed.lines().at(0).text, QStringLiteral("Hello world again"));
			QCOMPARE(parsed.lines().at(1).text, QStringLiteral("A < b and c > d"));
		}

		void keepsTimedEmptyLines()
		{
			const auto parsed = LrcParser::parse(QStringLiteral(
				"[00:01.00]Hello\n"
				"[00:02.00]\n"
				"[00:03.00]Bye\n"), 5000);
			QCOMPARE(parsed.lines().size(), 3);
			QVERIFY(parsed.lines().at(1).text.isEmpty());
			QCOMPARE(parsed.lineIndexAt(2500), 1);
			QCOMPARE(parsed.lines().at(1).endMs, qint64(3000));
			QCOMPARE(parsed.toPlainText(), QStringLiteral("Hello\n\nBye"));
		}

		void parsesPlainLyricsAndBomCrLf()
		{
			const auto parsed = LrcParser::parse(QByteArray(
				"\xEF\xBB\xBF[ti:Plain Song]\r\n"
				"\r\n"
				"First line\r\n"
				"[Chorus]\r\n"
				"Second line\r\n"));
			QVERIFY(parsed.isValid());
			QVERIFY(!parsed.isTimed());
			QCOMPARE(parsed.title(), QStringLiteral("Plain Song"));
			QCOMPARE(parsed.lines().size(), 3);
			QCOMPARE(parsed.lines().at(1).text, QStringLiteral("[Chorus]"));
			QCOMPARE(parsed.lineIndexAt(5000), -1);
			QCOMPARE(LrcParser::parse(QString()).isValid(), false);
		}

		void layoutLinesUseDurationFallback()
		{
			const auto parsed = LrcParser::parse(QStringLiteral(
				"[length:00:15]\n"
				"[00:01.00]One\n"
				"[00:10.00]Two\n"));
			QCOMPARE(parsed.durationMs(), qint64(15000));
			QCOMPARE(parsed.lineEndMs(1), qint64(15000));

			const auto noDuration = LrcParser::parse(QStringLiteral("[00:01.00]One\n"));
			QCOMPARE(noDuration.lineEndMs(0), qint64(11000));
		}

		void looksUpLinesByTime()
		{
			const auto parsed = LrcParser::parse(QStringLiteral(
				"[00:01.00]One\n"
				"[00:03.00]Two\n"
				"[00:03.00]Two again\n"
				"[00:05.00]Three\n"));
			QCOMPARE(parsed.lineIndexAt(-1), -1);
			QCOMPARE(parsed.lineIndexAt(0), -1);
			QCOMPARE(parsed.lineIndexAt(999), -1);
			QCOMPARE(parsed.lineIndexAt(1000), 0);
			QCOMPARE(parsed.lineIndexAt(2999), 0);
			QCOMPARE(parsed.lineIndexAt(3000), 2);
			QCOMPARE(parsed.lineIndexAt(4999), 2);
			QCOMPARE(parsed.lineIndexAt(5000), 3);
			QCOMPARE(parsed.lineIndexAt(999999), 3);
		}

		void usesLocalFileNameAsTitleFallback()
		{
			TrackMetadata track;
			track.filePath = QStringLiteral("/music/Some Artist/Some Title.flac");
			QCOMPARE(effectiveTitle(track), QStringLiteral("Some Title"));

			track.title = QStringLiteral("  Real Title  ");
			QCOMPARE(effectiveTitle(track), QStringLiteral("Real Title"));
		}

		void buildsLookupUrls()
		{
			auto track = makeTrack(QStringLiteral("Hello & World"), QStringLiteral("A/B"),
			                       123456);
			track.album = QStringLiteral("C++ & More");

			const auto exact = LyricsRepository::exactLookupUrl(track);
			QCOMPARE(exact.host(), QStringLiteral("lrclib.net"));
			QCOMPARE(exact.path(), QStringLiteral("/api/get"));
			const QUrlQuery exactQuery(exact);
			QCOMPARE(exactQuery.queryItemValue(QStringLiteral("track_name")), QStringLiteral("Hello & World"));
			QCOMPARE(exactQuery.queryItemValue(QStringLiteral("artist_name")), QStringLiteral("A/B"));
			QCOMPARE(exactQuery.queryItemValue(QStringLiteral("album_name")), QStringLiteral("C++ & More"));
			QCOMPARE(exactQuery.queryItemValue(QStringLiteral("duration")), QStringLiteral("123"));

			const auto search = LyricsRepository::searchLookupUrl(track);
			QCOMPARE(search.path(), QStringLiteral("/api/search"));
			const QUrlQuery searchQuery(search);
			QCOMPARE(searchQuery.queryItemValue(QStringLiteral("track_name")), QStringLiteral("Hello & World"));
			QCOMPARE(searchQuery.queryItemValue(QStringLiteral("artist_name")), QStringLiteral("A/B"));
			QVERIFY(!searchQuery.hasQueryItem(QStringLiteral("duration")));
		}

		void omitsInvalidDurationAndUnknownArtist()
		{
			auto track = makeTrack(QStringLiteral("A Song"), QStringLiteral("Unknown Artist"), 0);
			const auto exact = LyricsRepository::exactLookupUrl(track);
			const QUrlQuery query(exact);
			QVERIFY(!query.hasQueryItem(QStringLiteral("duration")));
			QVERIFY(!query.hasQueryItem(QStringLiteral("artist_name")));
		}

		void choosesBestSearchResult()
		{
			QJsonArray results;
			results.append(QJsonObject {
				{QStringLiteral("trackName"), QStringLiteral("Dreams")},
				{QStringLiteral("artistName"), QStringLiteral("Other Artist")},
				{QStringLiteral("duration"), 215},
				{QStringLiteral("syncedLyrics"), QStringLiteral("[00:01.00]Wrong")},
				{QStringLiteral("plainLyrics"), QString()}
			});
			results.append(QJsonObject {
				{QStringLiteral("trackName"), QStringLiteral("Dreams")},
				{QStringLiteral("artistName"), QStringLiteral("The Testers")},
				{QStringLiteral("duration"), 216},
				{QStringLiteral("syncedLyrics"), QString()},
				{QStringLiteral("plainLyrics"), QStringLiteral("plain only")}
			});
			results.append(QJsonObject {
				{QStringLiteral("trackName"), QStringLiteral("Dreams")},
				{QStringLiteral("artistName"), QStringLiteral("The Testers")},
				{QStringLiteral("duration"), 215},
				{QStringLiteral("syncedLyrics"), QStringLiteral("[00:01.00]Right")},
				{QStringLiteral("plainLyrics"), QString()}
			});

			const auto chosen = LyricsRepository::chooseBestSearchResult(results, makeTrack());
			QCOMPARE(chosen.value(QStringLiteral("syncedLyrics")).toString(),
			         QStringLiteral("[00:01.00]Right"));

			QJsonArray noLyrics;
			noLyrics.append(QJsonObject {
				{QStringLiteral("trackName"), QStringLiteral("Dreams")},
				{QStringLiteral("plainLyrics"), QString()},
				{QStringLiteral("syncedLyrics"), QString()}
			});
			QVERIFY(LyricsRepository::chooseBestSearchResult(noLyrics, makeTrack()).isEmpty());
		}

		void findsSidecarLrcCaseInsensitively()
		{
			QTemporaryDir directory;
			QVERIFY(directory.isValid());
			const auto audioPath = directory.filePath(QStringLiteral("01. My.Song.flac"));
			QFile audio(audioPath);
			QVERIFY(audio.open(QIODevice::WriteOnly));
			audio.write("not really audio");
			audio.close();

			const auto sidecar = directory.filePath(QStringLiteral("01. My.Song.LRC"));
			QFile lyrics(sidecar);
			QVERIFY(lyrics.open(QIODevice::WriteOnly));
			lyrics.write("[00:01.00]Found it");
			lyrics.close();

			auto track = makeTrack(QStringLiteral("My Song"), QStringLiteral("Artist"));
			track.filePath = audioPath;
			QCOMPARE(LyricsRepository::findLocalLyricsFile(track), sidecar);

			track.filePath = directory.filePath(QStringLiteral("missing.mp3"));
			QVERIFY(LyricsRepository::findLocalLyricsFile(track).isEmpty());
		}

		void findsSidecarsNamedByArtistAndTitle()
		{
			const auto writeLrc = [](const QString& path) {
				QFile file(path);
				if(!file.open(QIODevice::WriteOnly))
				{
					return false;
				}

				file.write("[00:01.00]Found it");
				file.close();
				return true;
			};

			QTemporaryDir directory;
			QVERIFY(directory.isValid());

			auto track = makeTrack(QStringLiteral("夜曲"), QStringLiteral("周杰伦"), 0);
			track.filePath = directory.filePath(QStringLiteral("track.flac"));

			// A bare title sidecar is the least specific candidate.
			const auto titleOnly = directory.filePath(QStringLiteral("夜曲.lrc"));
			QVERIFY(writeLrc(titleOnly));
			QCOMPARE(LyricsRepository::findLocalLyricsFile(track), titleOnly);

			const auto artistFirst = directory.filePath(QStringLiteral("周杰伦 - 夜曲.LRC"));
			QVERIFY(writeLrc(artistFirst));
			QCOMPARE(LyricsRepository::findLocalLyricsFile(track), artistFirst);

			// Both metadata-based orders exist: prefer "artist-title".
			const auto titleFirst = directory.filePath(QStringLiteral("夜曲 – 周杰伦.lrc"));
			QVERIFY(writeLrc(titleFirst));
			QCOMPARE(LyricsRepository::findLocalLyricsFile(track), artistFirst);

			// An audio-name sidecar still has the highest priority.
			const auto exactSidecar = directory.filePath(QStringLiteral("track.lrc"));
			QVERIFY(writeLrc(exactSidecar));
			QCOMPARE(LyricsRepository::findLocalLyricsFile(track), exactSidecar);

			QTemporaryDir reversedDirectory;
			QVERIFY(reversedDirectory.isValid());
			auto reversedTrack = makeTrack(QStringLiteral("夜曲"), QStringLiteral("周杰伦"), 0);
			reversedTrack.filePath = reversedDirectory.filePath(QStringLiteral("track.flac"));
			const auto reversed = reversedDirectory.filePath(QStringLiteral("夜曲 – 周杰伦.lrc"));
			QVERIFY(writeLrc(reversed));
			QCOMPARE(LyricsRepository::findLocalLyricsFile(reversedTrack), reversed);

			// NFKC/case folding and whitespace-insensitive matching also cover
			// Latin metadata names and an en-dash separator.
			QTemporaryDir latinDirectory;
			QVERIFY(latinDirectory.isValid());
			auto latinTrack = makeTrack(QStringLiteral("Blinding Lights"), QStringLiteral("The Weeknd"), 0);
			latinTrack.filePath = latinDirectory.filePath(QStringLiteral("track.flac"));
			const auto compact = latinDirectory.filePath(
				QStringLiteral("theweeknd-blindinglights.LRC"));
			QVERIFY(writeLrc(compact));
			QCOMPARE(LyricsRepository::findLocalLyricsFile(latinTrack), compact);

			// Simplified metadata must also match a traditional sidecar
			// filename, and the reverse direction.
			QTemporaryDir traditionalDirectory;
			QVERIFY(traditionalDirectory.isValid());
			auto simplifiedTrack = makeTrack(QStringLiteral("后来"), QStringLiteral("刘若英"), 0);
			simplifiedTrack.filePath = traditionalDirectory.filePath(QStringLiteral("track.flac"));
			const auto traditionalFilename = traditionalDirectory.filePath(
				QStringLiteral("劉若英 - 後來.lrc"));
			QVERIFY(writeLrc(traditionalFilename));
			QCOMPARE(LyricsRepository::findLocalLyricsFile(simplifiedTrack), traditionalFilename);

			QTemporaryDir simplifiedDirectory;
			QVERIFY(simplifiedDirectory.isValid());
			auto traditionalTrack = makeTrack(QStringLiteral("後來"), QStringLiteral("劉若英"), 0);
			traditionalTrack.filePath = simplifiedDirectory.filePath(QStringLiteral("track.flac"));
			const auto simplifiedFilename = simplifiedDirectory.filePath(
				QStringLiteral("刘若英 - 后来.lrc"));
			QVERIFY(writeLrc(simplifiedFilename));
			QCOMPARE(LyricsRepository::findLocalLyricsFile(traditionalTrack), simplifiedFilename);

			// If embedded tags do not match the "Artist - Title" audio
			// filename, its title part still resolves a bare title sidecar.
			QTemporaryDir fallbackDirectory;
			QVERIFY(fallbackDirectory.isValid());
			auto fallbackTrack = makeTrack(QStringLiteral("夜曲 (Album Version)"),
			                               QStringLiteral("周杰伦"), 0);
			fallbackTrack.filePath = fallbackDirectory.filePath(
				QStringLiteral("周杰伦 - 夜曲.flac"));
			const auto fallbackTitle = fallbackDirectory.filePath(QStringLiteral("夜曲.lrc"));
			QVERIFY(writeLrc(fallbackTitle));
			QCOMPARE(LyricsRepository::findLocalLyricsFile(fallbackTrack), fallbackTitle);
		}

		void repositoryReturnsLocalLyricsSynchronously()
		{
			QTemporaryDir directory;
			QVERIFY(directory.isValid());
			const auto audioPath = directory.filePath(QStringLiteral("song.mp3"));
			QFile audio(audioPath);
			QVERIFY(audio.open(QIODevice::WriteOnly));
			audio.write("audio");
			audio.close();

			QFile lyrics(directory.filePath(QStringLiteral("Artist - Song.lrc")));
			QVERIFY(lyrics.open(QIODevice::WriteOnly));
			lyrics.write("[ar:Local Artist]\n[00:01.00]Local line one\n[00:02.50]Local line two\n");
			lyrics.close();

			LyricsRepository repository;
			LyricsResult received;
			bool gotResult = false;
			connect(&repository, &LyricsRepository::lyricsReady, this,
			        [&](const LyricsResult& result) {
				        received = result;
				        gotResult = true;
			        });

			auto track = makeTrack(QStringLiteral("Song"), QStringLiteral("Artist"), 5000);
			track.filePath = audioPath;
			repository.requestLyrics(track);

			QVERIFY(gotResult);
			QVERIFY(received.ok);
			QVERIFY(received.document.isTimed());
			QCOMPARE(received.document.lines().size(), 2);
			QVERIFY(received.source.startsWith(QStringLiteral("本地 LRC")));
			QCOMPARE(received.source, QStringLiteral("本地 LRC · Artist - Song.lrc"));
		}
};

QTEST_GUILESS_MAIN(TestCore)

#include "TestCore.moc"
