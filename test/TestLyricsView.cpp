// SPDX-License-Identifier: GPL-3.0-or-later

#include "LrcParser.h"
#include "LyricsView.h"

#include <QApplication>
#include <QImage>
#include <QPalette>
#include <QTest>

using namespace Sayonara::LiveLyrics;

class TestLyricsView :
	public QObject
{
	Q_OBJECT

	private slots:
		void longActiveLineWrapsWithoutOverlapping();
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

QTEST_MAIN(TestLyricsView)

#include "TestLyricsView.moc"
