// SPDX-License-Identifier: GPL-3.0-or-later

#include "LiveLyricsHost.h"
#include "LyricsWidget.h"

#include <QApplication>
#include <QCommandLineOption>
#include <QCommandLineParser>
#include <QDir>
#include <QElapsedTimer>
#include <QEventLoop>
#include <QFileInfo>
#include <QFontDatabase>
#include <QPalette>
#include <QStyleFactory>
#include <QTimer>

#include <algorithm>
#include <memory>

using namespace Sayonara::LiveLyrics;

namespace
{
	class DemoPlaybackBridge final :
		public PlaybackBridge
	{
		Q_OBJECT

		public:
			DemoPlaybackBridge(QString filePath, const qint64 durationMs, const qint64 initialPositionMs) :
				PlaybackBridge(nullptr),
				m_filePath(std::move(filePath)),
				m_durationMs(durationMs),
				m_anchorPositionMs(std::clamp<qint64>(initialPositionMs, 0, durationMs)),
				m_playing(true)
			{
				m_clock.start();
			}

			QString title() const override { return QStringLiteral("晚风与霓虹"); }
			QString artist() const override { return QStringLiteral("林间电台"); }
			QString album() const override { return QStringLiteral("城市夜行"); }
			QString filePath() const override { return m_filePath; }
			qint64 durationMs() const override { return m_durationMs; }
			PlaybackState playbackState() const override { return m_playing ? Playing : Paused; }

			qint64 positionMs() const override
			{
				if(!m_playing)
				{
					return m_anchorPositionMs;
				}

				return std::clamp<qint64>(m_anchorPositionMs + m_clock.elapsed(), 0, m_durationMs);
			}

			void seek(const qint64 positionMs) override
			{
				m_anchorPositionMs = std::clamp<qint64>(positionMs, 0, m_durationMs);
				m_clock.restart();
				emit positionChanged(m_anchorPositionMs);
			}

			void heartbeat()
			{
				emit positionChanged(positionMs());
			}

			void restartAt(const qint64 positionMs)
			{
				seek(positionMs);
			}

		private:
			QString m_filePath;
			qint64 m_durationMs {0};
			qint64 m_anchorPositionMs {0};
			bool m_playing {false};
			QElapsedTimer m_clock;
	};

	QPalette darkPalette()
	{
		const QColor window(22, 25, 32);
		const QColor surface(30, 34, 43);
		const QColor text(234, 238, 245);
		const QColor muted(151, 160, 177);
		const QColor accent(72, 196, 175);

		QPalette palette;
		palette.setColor(QPalette::Window, window);
		palette.setColor(QPalette::WindowText, text);
		palette.setColor(QPalette::Base, surface);
		palette.setColor(QPalette::AlternateBase, window);
		palette.setColor(QPalette::ToolTipBase, surface);
		palette.setColor(QPalette::ToolTipText, text);
		palette.setColor(QPalette::Text, text);
		palette.setColor(QPalette::Button, surface);
		palette.setColor(QPalette::ButtonText, text);
		palette.setColor(QPalette::BrightText, Qt::white);
		palette.setColor(QPalette::Highlight, accent);
		palette.setColor(QPalette::HighlightedText, QColor(12, 24, 23));
		palette.setColor(QPalette::PlaceholderText, muted);
		palette.setColor(QPalette::Disabled, QPalette::WindowText, muted.darker(140));
		palette.setColor(QPalette::Disabled, QPalette::ButtonText, muted.darker(140));
		return palette;
	}

	QPalette lightPalette()
	{
		const QColor window(247, 248, 251);
		const QColor text(28, 33, 43);
		const QColor muted(105, 113, 128);
		const QColor accent(13, 132, 117);

		QPalette palette;
		palette.setColor(QPalette::Window, window);
		palette.setColor(QPalette::WindowText, text);
		palette.setColor(QPalette::Base, Qt::white);
		palette.setColor(QPalette::AlternateBase, window);
		palette.setColor(QPalette::ToolTipBase, Qt::white);
		palette.setColor(QPalette::ToolTipText, text);
		palette.setColor(QPalette::Text, text);
		palette.setColor(QPalette::Button, Qt::white);
		palette.setColor(QPalette::ButtonText, text);
		palette.setColor(QPalette::BrightText, Qt::white);
		palette.setColor(QPalette::Highlight, accent);
		palette.setColor(QPalette::HighlightedText, Qt::white);
		palette.setColor(QPalette::PlaceholderText, muted);
		return palette;
	}

	void loadPreviewFont(QApplication& app, const QString& requestedPath)
	{
		QStringList candidates;
		if(!requestedPath.isEmpty())
		{
			candidates << requestedPath;
		}
		const auto environmentFont = qEnvironmentVariable("SAYONARA_PREVIEW_FONT");
		if(!environmentFont.isEmpty())
		{
			candidates << environmentFont;
		}
		candidates << QStringLiteral("/mnt/c/Windows/Fonts/msyh.ttc")
		           << QStringLiteral("/usr/share/fonts/opentype/noto/NotoSansCJK-Regular.ttc")
		           << QStringLiteral("/usr/share/fonts/truetype/wqy/wqy-microhei.ttc");

		for(const auto& candidate: candidates)
		{
			if(QFileInfo::exists(candidate))
			{
				const auto id = QFontDatabase::addApplicationFont(candidate);
				const auto families = QFontDatabase::applicationFontFamilies(id);
				if(!families.isEmpty())
				{
					auto font = app.font();
					font.setFamily(families.first());
					font.setPixelSize(13);
					app.setFont(font);
					return;
				}
			}
		}
	}
}

int main(int argc, char** argv)
{
	QApplication app(argc, argv);
	app.setApplicationName(QStringLiteral("sayonara-live-lyrics-preview"));
	app.setApplicationVersion(QStringLiteral("1.0.1"));
	app.setOrganizationName(QStringLiteral("SayonaraLiveLyrics"));

	if(auto* fusion = QStyleFactory::create(QStringLiteral("Fusion")))
	{
		app.setStyle(fusion);
	}

	QCommandLineParser parser;
	parser.setApplicationDescription(
		QStringLiteral("Standalone preview/demo for the Sayonara Live Lyrics plugin widget."));
	parser.addHelpOption();
	parser.addVersionOption();

	QCommandLineOption screenshotOption(QStringLiteral("screenshot"),
	                                    QStringLiteral("Render one frame and save it as a PNG."),
	                                    QStringLiteral("path"));
	QCommandLineOption lrcOption(QStringLiteral("lrc"),
	                             QStringLiteral("Use another .lrc file for the demo."),
	                             QStringLiteral("path"));
	QCommandLineOption widthOption(QStringLiteral("width"), QStringLiteral("Preview width in pixels."),
	                               QStringLiteral("pixels"), QStringLiteral("420"));
	QCommandLineOption heightOption(QStringLiteral("height"), QStringLiteral("Preview height in pixels."),
	                                QStringLiteral("pixels"), QStringLiteral("350"));
	QCommandLineOption lightOption(QStringLiteral("light"), QStringLiteral("Use the light preview palette."));
	QCommandLineOption fontOption(QStringLiteral("font"), QStringLiteral("Font file for CJK preview text."),
	                              QStringLiteral("path"));

	parser.addOption(screenshotOption);
	parser.addOption(lrcOption);
	parser.addOption(widthOption);
	parser.addOption(heightOption);
	parser.addOption(lightOption);
	parser.addOption(fontOption);
	parser.process(app);

	app.setPalette(parser.isSet(lightOption) ? lightPalette() : darkPalette());
	loadPreviewFont(app, parser.value(fontOption));

	const auto sourceDirectory = QStringLiteral(SAYONARA_LYRICS_SOURCE_DIR);
	auto lrcPath = parser.value(lrcOption);
	if(lrcPath.isEmpty())
	{
		lrcPath = sourceDirectory + QStringLiteral("/assets/demo-song.lrc");
	}
	lrcPath = QFileInfo(lrcPath).absoluteFilePath();

	const QFileInfo lrcInfo(lrcPath);
	auto filePath = sourceDirectory + QStringLiteral("/assets/demo-song.mp3");
	if(parser.isSet(lrcOption))
	{
		filePath = lrcInfo.absolutePath() + QLatin1Char('/') + lrcInfo.completeBaseName()
		           + QStringLiteral(".mp3");
	}

	auto bridge = std::make_unique<DemoPlaybackBridge>(filePath, 118000, 33200);
	LyricsWidget widget(bridge.get());
	widget.setWindowTitle(QStringLiteral("Sayonara Player · 实时歌词（预览）"));

	const auto width = std::clamp(parser.value(widthOption).toInt(), 300, 1600);
	const auto height = std::clamp(parser.value(heightOption).toInt(), 295, 1600);
	widget.resize(width, height);

	if(parser.isSet(screenshotOption))
	{
		const auto screenshotPath = QFileInfo(parser.value(screenshotOption)).absoluteFilePath();
		QDir().mkpath(QFileInfo(screenshotPath).absolutePath());
		widget.show();

		QEventLoop loop;
		QTimer::singleShot(250, &loop, &QEventLoop::quit);
		loop.exec();

		const auto pixmap = widget.grab();
		if(!pixmap.save(screenshotPath, "PNG"))
		{
			qCritical("Could not save screenshot to %s", qPrintable(screenshotPath));
			return 1;
		}

		qInfo("Saved preview to %s", qPrintable(screenshotPath));
		return 0;
	}

	widget.show();

	auto* heartbeat = new QTimer(&app);
	heartbeat->setInterval(1000);
	QObject::connect(heartbeat, &QTimer::timeout, &app, [&bridge]() {
		if(bridge->positionMs() >= bridge->durationMs() - 200)
		{
			bridge->restartAt(0);
		}
		else
		{
			bridge->heartbeat();
		}
	});
	heartbeat->start();

	return app.exec();
}

#include "Main.moc"
