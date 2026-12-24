// SPDX-License-Identifier: GPL-3.0-or-later

#include "LrcParser.h"
#include "LiveLyricsHost.h"
#include "LyricsWidget.h"
#include "LyricsView.h"

#include <QApplication>
#include <QDir>
#include <QFile>
#include <QImage>
#include <QPalette>
#include <QTemporaryDir>
#include <QTest>
#include <QToolButton>

using namespace Sayonara::LiveLyrics;

namespace
{
	class DummyPlaybackBridge final :
		public PlaybackBridge
	{
		public:
			QString titleText;
			QString artistText;
			QString albumText;
			QString filePathText;

			QString title() const override { return titleText; }
			QString artist() const override { return artistText; }
			QString album() const override { return albumText; }
			QString filePath() const override { return filePathText; }
			qint64 durationMs() const override { return 0; }
			qint64 positionMs() const override { return 0; }
			PlaybackState playbackState() const override { return Stopped; }
			void seek(qint64 /*positionMs*/) override {}
	};
}

class TestLyricsView :
	public QObject
{
	Q_OBJECT

	private slots:
		void longActiveLineWrapsWithoutOverlapping();
		void statusBadgeReturnsToTopRightWithSourceSuffix();
};

void TestLyricsView::longActiveLineWrapsWithoutOverlapping()
{
	LyricsView view;
	QPalette palette = view.palette();
	palette.setColor(QPalette::Window, QColor(255, 255, 255));
	palette.setColor(QPalette::WindowText, QColor(0, 0, 0));
	palette.setColor(QPalette::Highlight, QColor(40, 140, 220));
	view.setPalette(palette);
	view.resize(300, 230);

	const auto document = LrcParser::parse(QStringLiteral(
		"[00:01.00]This is a deliberately long lyric line that wraps across several visual rows when the lyrics view is narrow enough to need wrapping.\n"
		"[00:20.00]Next line\n"), 30000);

	view.setDocument(document);
	view.setPositionMs(2000);
	view.show();
	QTest::qWait(30);
	view.advanceFrame();
	QCoreApplication::processEvents();

	const auto image = view.grab().toImage().convertToFormat(QImage::Format_RGB32);
	QVERIFY(!image.isNull());

	// The active line is drawn at full opacity (black).  Other lines and
	// decorations use partially transparent text or the blue highlight, so
	// only near-black pixels belong to the active wrapped lyric.  With the
	// original layout bug every wrapped visual line was drawn at y = 0, which
	// produced one dense band instead of several vertically separated bands.
	int darkBands = 0;
	int darkRows = 0;
	bool insideBand = false;

	for(int y = 0; y < image.height(); ++y)
	{
		int darkPixelsInRow = 0;
		for(int x = 0; x < image.width(); ++x)
		{
			const auto color = image.pixelColor(x, y);
			if(color.red() < 32 && color.green() < 32 && color.blue() < 32)
			{
				++darkPixelsInRow;
			}
		}

		if(darkPixelsInRow > 0)
		{
			++darkRows;
			if(!insideBand)
			{
				++darkBands;
				insideBand = true;
			}
		}

		else
		{
			insideBand = false;
		}
	}

	QVERIFY2(darkBands >= 2,
	         qPrintable(QStringLiteral("Expected at least two separated visual lyric bands, got %1 (dark rows: %2)")
	                    .arg(darkBands).arg(darkRows)));
	QVERIFY2(darkRows >= 30,
	         qPrintable(QStringLiteral("Expected the wrapped lyric to occupy at least 30 rows, got %1")
	                    .arg(darkRows)));
}

void TestLyricsView::statusBadgeReturnsToTopRightWithSourceSuffix()
{
	QTemporaryDir directory;
	QVERIFY(directory.isValid());

	const auto audioPath = directory.filePath(QStringLiteral("Song.flac"));
	QFile lyrics(directory.filePath(QStringLiteral("Song.lrc")));
	QVERIFY(lyrics.open(QIODevice::WriteOnly));
	lyrics.write("[00:01.00]First line\n[00:02.00]Second line\n");
	lyrics.close();

	DummyPlaybackBridge bridge;
	bridge.titleText = QStringLiteral("Song");
	bridge.artistText = QStringLiteral("Artist");
	bridge.filePathText = audioPath;

	LyricsWidget widget(&bridge);
	widget.setFixedSize(340, 350);
	widget.show();
	QTest::qWait(30);
	QCoreApplication::processEvents();

	QVERIFY2(widget.findChildren<QToolButton*>().isEmpty(),
	         "The five lyric action buttons should be removed");

	const auto* badge = widget.findChild<QWidget*>(QStringLiteral("lyricsStatusBadge"));
	QVERIFY2(badge != nullptr, "Missing lyrics status badge");
	QCOMPARE(badge->accessibleName(), QStringLiteral("同步歌词 · 本地"));

	const QRect badgeRect(badge->mapTo(&widget, QPoint(0, 0)), badge->size());
	QVERIFY2(widget.rect().contains(badgeRect), "The status badge is clipped");
	QVERIFY2(badgeRect.left() > widget.width() / 2, "The status badge should be at the top right");
	QVERIFY2(badgeRect.top() < 24, "The status badge should be at the top");
}

QTEST_MAIN(TestLyricsView)

#include "TestLyricsView.moc"
