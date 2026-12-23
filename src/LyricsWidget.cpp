// SPDX-License-Identifier: GPL-3.0-or-later

#include "LyricsWidget.h"

#include "LiveLyricsHost.h"
#include "LrcParser.h"
#include "LyricsRepository.h"
#include "LyricsTypes.h"
#include "LyricsView.h"

#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QFileDialog>
#include <QFileInfo>
#include <QFontMetrics>
#include <QHBoxLayout>
#include <QLabel>
#include <QMessageBox>
#include <QPainter>
#include <QPalette>
#include <QPushButton>
#include <QSettings>
#include <QStandardPaths>
#include <QTimer>
#include <QToolButton>
#include <QToolTip>
#include <QVBoxLayout>

#include <algorithm>
#include <cmath>
#include <memory>

namespace Sayonara::LiveLyrics
{
	namespace
	{
		constexpr int OffsetStepMs = 500;
		constexpr int MaxOffsetMs = 60000;
		constexpr qint64 MaxLocalLyricsBytes = 2 * 1024 * 1024;

		QString shownArtist(const QString& raw)
		{
			const auto value = raw.trimmed();
			const auto folded = value.toCaseFolded();
			if(value.isEmpty() || folded == QLatin1String("unknown") ||
			   folded == QLatin1String("unknown artist") || value == QStringLiteral("未知艺术家") ||
			   value == QStringLiteral("未知歌手"))
			{
				return {};
			}

			return value;
		}

		class ElidedLabel final :
			public QLabel
		{
			public:
				explicit ElidedLabel(QWidget* parent = nullptr) :
					QLabel(parent)
				{
					setTextFormat(Qt::PlainText);
					setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
				}

				QSize minimumSizeHint() const override
				{
					return {0, QLabel::minimumSizeHint().height()};
				}

				QSize sizeHint() const override
				{
					auto hint = QLabel::sizeHint();
					hint.setWidth(std::min(hint.width(), 360));
					return hint;
				}

			protected:
				void paintEvent(QPaintEvent* /*event*/) override
				{
					QPainter painter(this);
					painter.setRenderHint(QPainter::TextAntialiasing, true);
					painter.setFont(font());
					painter.setPen(palette().color(foregroundRole()));
					const auto shown = fontMetrics().elidedText(text(), Qt::ElideRight, width());
					painter.drawText(rect(), Qt::AlignLeft | Qt::AlignVCenter, shown);
				}
		};

		class BadgeLabel final :
			public QWidget
		{
			public:
				explicit BadgeLabel(QWidget* parent = nullptr) :
					QWidget(parent)
				{
					auto badgeFont = font();
					badgeFont.setPixelSize(11);
					setFont(badgeFont);
					setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Fixed);
				}

				void setText(const QString& text)
				{
					if(m_text == text)
					{
						return;
					}

					m_text = text;
					setAccessibleName(text);
					updateGeometry();
					update();
				}

				[[nodiscard]] QSize sizeHint() const override
				{
					const auto metrics = fontMetrics();
					return {metrics.horizontalAdvance(m_text) + 20, metrics.height() + 7};
				}

				[[nodiscard]] QSize minimumSizeHint() const override
				{
					return sizeHint();
				}

			protected:
				void paintEvent(QPaintEvent* /*event*/) override
				{
					QPainter painter(this);
					painter.setRenderHint(QPainter::Antialiasing, true);
					const auto accent = palette().color(QPalette::Highlight);
					auto background = accent;
					background.setAlpha(27);
					auto border = accent;
					border.setAlpha(46);

					const QRectF box = QRectF(rect()).adjusted(0.5, 0.5, -0.5, -0.5);
					painter.setPen(QPen(border, 1.0));
					painter.setBrush(background);
					painter.drawRoundedRect(box, box.height() / 2, box.height() / 2);

					painter.setFont(font());
					painter.setPen(accent);
					painter.drawText(rect(), Qt::AlignCenter, m_text);
				}

			private:
				QString m_text;
		};

		QToolButton* makeTextButton(QWidget* parent, const QString& text, const QString& tooltip,
		                            const QString& accessibleName)
		{
			auto* button = new QToolButton(parent);
			button->setText(text);
			button->setToolTip(tooltip);
			button->setAccessibleName(accessibleName);
			button->setToolButtonStyle(Qt::ToolButtonTextOnly);
			button->setAutoRaise(true);
			button->setFocusPolicy(Qt::TabFocus);
			button->setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Fixed);
			return button;
		}
	}

	struct LyricsWidget::Private
	{
		PlaybackBridge* bridge {nullptr};
		LyricsRepository* repository {nullptr};
		LyricsView* view {nullptr};
		ElidedLabel* titleLabel {nullptr};
		ElidedLabel* artistLabel {nullptr};
		BadgeLabel* badge {nullptr};
		QToolButton* earlierButton {nullptr};
		QToolButton* laterButton {nullptr};
		QToolButton* offsetResetButton {nullptr};
		QToolButton* refreshButton {nullptr};
		QToolButton* localFileButton {nullptr};
		QTimer* timer {nullptr};
		std::unique_ptr<QSettings> settings;

		TrackMetadata track;
		LyricsDocument document;
		QString source;
		QString signature;
		QString offsetKey;

		qint64 offsetMs {0};
		qint64 anchorPositionMs {0};
		QElapsedTimer anchorClock;
		bool playing {false};
		bool loading {false};

		[[nodiscard]] TrackMetadata readTrack() const
		{
			TrackMetadata value;
			if(!bridge)
			{
				return value;
			}

			value.title = bridge->title().trimmed();
			value.artist = bridge->artist().trimmed();
			value.album = bridge->album().trimmed();
			value.filePath = bridge->filePath().trimmed();
			value.durationMs = std::max<qint64>(0, bridge->durationMs());
			value.title = effectiveTitle(value);
			return value;
		}

		[[nodiscard]] qint64 positionNow() const
		{
			if(!playing)
			{
				return std::max<qint64>(0, anchorPositionMs);
			}

			auto position = anchorPositionMs + anchorClock.elapsed();
			if(track.durationMs > 0)
			{
				position = std::min(position, track.durationMs);
			}

			return std::max<qint64>(0, position);
		}

		[[nodiscard]] bool hasTimedDocument() const
		{
			return document.isValid() && document.isTimed();
		}

		void setBadge(const QString& text, const QString& tooltip = {})
		{
			badge->setText(text);
			badge->setToolTip(tooltip.isEmpty() ? text : tooltip);
		}

		void updateTrackHeader()
		{
			if(!track.isValid())
			{
				titleLabel->setText(QStringLiteral("未在播放"));
				titleLabel->setToolTip(QString());
				titleLabel->setAccessibleName(QStringLiteral("当前没有正在播放的歌曲"));
				artistLabel->setText(QStringLiteral("在 Sayonara 中播放一首歌"));
				artistLabel->setToolTip(QString());
				return;
			}

			const auto title = effectiveTitle(track);
			auto subtitle = shownArtist(track.artist);
			if(subtitle.isEmpty())
			{
				subtitle = QStringLiteral("未知艺术家");
			}
			if(!track.album.isEmpty())
			{
				subtitle += QStringLiteral(" · ") + track.album;
			}

			titleLabel->setText(title);
			titleLabel->setToolTip(title);
			titleLabel->setAccessibleName(QStringLiteral("正在播放：%1").arg(title));
			artistLabel->setText(subtitle);
			artistLabel->setToolTip(subtitle);
			artistLabel->setAccessibleName(QStringLiteral("艺人及专辑：%1").arg(subtitle));
		}

		[[nodiscard]] qint64 loadOffset() const
		{
			if(offsetKey.isEmpty() || !settings)
			{
				return 0;
			}

			const auto stored = settings->value(QStringLiteral("offsets/") + offsetKey, 0).toLongLong();
			return std::clamp<qint64>(stored, -MaxOffsetMs, MaxOffsetMs);
		}

		void saveOffset() const
		{
			if(offsetKey.isEmpty() || !settings)
			{
				return;
			}

			settings->setValue(QStringLiteral("offsets/") + offsetKey, offsetMs);
			settings->sync();
		}

		void updateOffsetUi()
		{
			const auto seconds = static_cast<double>(std::abs(offsetMs)) / 1000.0;
			const auto sign = (offsetMs > 0)
			                  ? QStringLiteral("+")
			                  : ((offsetMs < 0) ? QStringLiteral("−") : QString());
			const auto text = QStringLiteral("偏移 %1%2s").arg(sign).arg(seconds, 0, 'f', 1);
			const auto timed = hasTimedDocument();

			offsetResetButton->setText(text);
			offsetResetButton->setToolTip(timed
			                              ? QStringLiteral("歌词偏移 %1；点击可归零").arg(text.mid(3))
			                              : QStringLiteral("同步歌词加载后可以微调时间偏移"));
			offsetResetButton->setAccessibleName(QStringLiteral("%1，点击归零").arg(text));
			offsetResetButton->setEnabled(timed);

			earlierButton->setEnabled(timed);
			laterButton->setEnabled(timed);
			earlierButton->setToolTip(timed
			                          ? QStringLiteral("让歌词提前 0.5 秒（当前%1）").arg(text)
			                          : QStringLiteral("同步歌词加载后可用"));
			laterButton->setToolTip(timed
			                        ? QStringLiteral("让歌词延后 0.5 秒（当前%1）").arg(text)
			                        : QStringLiteral("同步歌词加载后可用"));
		}

		void updateControls()
		{
			const auto hasTrack = track.isValid();
			refreshButton->setEnabled(hasTrack && !loading);
			localFileButton->setEnabled(hasTrack);
			updateOffsetUi();
		}

		void updateSourceBadge()
		{
			auto text = document.isTimed() ? QStringLiteral("同步歌词") : QStringLiteral("纯文本歌词");
			if(source.startsWith(QStringLiteral("LRCLIB")))
			{
				text += QStringLiteral(" · LRCLIB");
			}
			else if(source.startsWith(QStringLiteral("本地")))
			{
				text += QStringLiteral(" · 本地");
			}

			auto tooltip = QStringLiteral("歌词来源：%1").arg(source);
			if(!document.isTimed())
			{
				tooltip += QStringLiteral("（没有时间轴，无法自动跟随）");
			}
			setBadge(text, tooltip);
		}

		void applyDocument(LyricsWidget* owner, const LyricsDocument& newDocument, const QString& newSource)
		{
			document = newDocument;
			source = newSource;
			loading = false;

			view->setDocument(document);
			view->setPositionMs(positionNow() - offsetMs);
			view->advanceFrame();
			updateSourceBadge();
			updateControls();
			owner->update();
		}

		void refreshTrack(LyricsWidget* /*owner*/, const bool force)
		{
			if(!bridge)
			{
				return;
			}

			const auto newTrack = readTrack();
			const auto newSignature = trackSignature(newTrack) + QLatin1Char('|')
			                          + (newTrack.isValid() ? QLatin1Char('1') : QLatin1Char('0'));
			if(!force && newSignature == signature)
			{
				return;
			}

			signature = newSignature;
			track = newTrack;
			document = LyricsDocument();
			source.clear();
			loading = false;
			offsetMs = 0;
			offsetKey = track.isValid() ? trackIdentityKey(track) : QString();
			anchorPositionMs = std::max<qint64>(0, bridge->positionMs());
			anchorClock.restart();
			playing = (bridge->playbackState() == Playing);

			view->clearDocument();
			updateTrackHeader();

			if(!track.isValid())
			{
				repository->cancel();
				view->setState(LyricsView::State::Idle, QStringLiteral("等待播放音乐"),
				               QStringLiteral("在 Sayonara 中播放一首歌，歌词会自动同步显示在这里。"));
				setBadge(QStringLiteral("等待播放"), QStringLiteral("播放歌曲后会自动搜索歌词"));
				updateControls();
				return;
			}

			offsetMs = loadOffset();
			updateOffsetUi();

			loading = true;
			view->setState(LyricsView::State::Loading, QStringLiteral("正在寻找歌词…"),
			               QStringLiteral("先检查歌曲旁的同名 .lrc 文件，再查询 LRCLIB 在线歌词库。"));
			setBadge(QStringLiteral("正在搜索…"), QStringLiteral("正在检查本地 LRC 并查询 LRCLIB"));
			updateControls();

			repository->requestLyrics(track, false);
		}

		void handleResult(LyricsWidget* owner, const LyricsResult& result)
		{
			loading = false;

			if(result.ok)
			{
				applyDocument(owner, result.document, result.source);
				return;
			}

			if(document.isValid())
			{
				// A manual refresh failed: keep the lyrics already on screen.
				setBadge(QStringLiteral("刷新失败"), result.message);
				updateControls();
				if(owner->isVisible())
				{
					QToolTip::showText(
						refreshButton->mapToGlobal(QPoint(refreshButton->width() / 2, refreshButton->height())),
						result.message, refreshButton);
				}
				return;
			}

			updateControls();

			if(result.error == LyricsError::NotFound || result.error == LyricsError::Instrumental ||
			   result.error == LyricsError::NoTrack)
			{
				setBadge(result.error == LyricsError::NotFound ? QStringLiteral("未找到歌词")
				                                               : QStringLiteral("暂无歌词"),
				         result.message);
				view->setState(LyricsView::State::Empty, QStringLiteral("暂无歌词"),
				               result.message + QStringLiteral("\n\n可以把同名 .lrc 文件放在歌曲旁边，或点击“本地文件”手动选择。"));
				return;
			}

			if(result.error == LyricsError::RateLimited)
			{
				setBadge(QStringLiteral("请求过于频繁"), result.message);
				view->setState(LyricsView::State::Error, QStringLiteral("请稍等片刻"),
				               result.message + QStringLiteral("\n\nLRCLIB 的请求冷却结束后，再点击“重新匹配”。"));
				return;
			}

			setBadge(QStringLiteral("加载失败"), result.message);
			view->setState(LyricsView::State::Error, QStringLiteral("歌词加载失败"),
			               result.message + QStringLiteral("\n\n点击“重新匹配”再试一次。"));
		}

		void refreshClicked(LyricsWidget* /*owner*/)
		{
			if(!track.isValid() || loading)
			{
				return;
			}

			loading = true;
			setBadge(QStringLiteral("正在重新匹配…"), QStringLiteral("正在绕过本地缓存，重新查询 LRCLIB"));
			updateControls();

			if(!document.isValid())
			{
				view->setState(LyricsView::State::Loading, QStringLiteral("正在重新匹配歌词…"),
				               QStringLiteral("正在查询 LRCLIB 在线歌词库。"));
			}

			repository->requestLyrics(track, true);
		}

		void chooseLocalFile(LyricsWidget* owner)
		{
			if(!track.isValid())
			{
				return;
			}

			auto startDirectory = QFileInfo(track.filePath).absolutePath();
			if(startDirectory.isEmpty() || !QDir(startDirectory).exists())
			{
				startDirectory = QStandardPaths::writableLocation(QStandardPaths::MusicLocation);
			}

			const auto path = QFileDialog::getOpenFileName(
				owner, QStringLiteral("选择 LRC 歌词文件"), startDirectory,
				QStringLiteral("歌词文件 (*.lrc *.LRC *.txt);;所有文件 (*)"));
			if(path.isEmpty())
			{
				return;
			}

			QFile file(path);
			if(!file.open(QIODevice::ReadOnly))
			{
				QMessageBox::warning(owner, QStringLiteral("实时歌词"),
				                     QStringLiteral("无法读取这个歌词文件：\n%1").arg(path));
				return;
			}

			if(file.size() > MaxLocalLyricsBytes)
			{
				file.close();
				QMessageBox::warning(owner, QStringLiteral("实时歌词"),
				                     QStringLiteral("这个歌词文件超过 2 MB，无法加载。"));
				return;
			}

			const auto parsed = LrcParser::parse(file.readAll(), track.durationMs);
			file.close();
			if(!parsed.isValid())
			{
				QMessageBox::warning(owner, QStringLiteral("实时歌词"),
				                     QStringLiteral("没有在这个文件里找到可显示的歌词：\n%1").arg(path));
				return;
			}

			repository->cancel();
			applyDocument(owner, parsed, QStringLiteral("本地文件 · %1").arg(QFileInfo(path).fileName()));
		}

		void changeOffset(LyricsWidget* owner, const int deltaMs)
		{
			if(!hasTimedDocument())
			{
				return;
			}

			const auto changed = std::clamp<qint64>(offsetMs + deltaMs, -MaxOffsetMs, MaxOffsetMs);
			if(changed == offsetMs)
			{
				return;
			}

			offsetMs = changed;
			saveOffset();
			updateOffsetUi();
			view->setPositionMs(positionNow() - offsetMs);
			view->advanceFrame();
			owner->update();
		}

		void activateLine(LyricsWidget* owner, const int lineIndex)
		{
			if(!hasTimedDocument() || lineIndex < 0 || lineIndex >= document.lines().size())
			{
				return;
			}

			auto target = document.lines().at(lineIndex).startMs + offsetMs;
			target = std::max<qint64>(0, target);
			if(track.durationMs > 0)
			{
				target = std::min(target, track.durationMs);
			}

			bridge->seek(target);
			anchorPositionMs = target;
			anchorClock.restart();
			playing = (bridge->playbackState() == Playing);
			view->setPositionMs(document.lines().at(lineIndex).startMs);
			view->advanceFrame();
			owner->update();
		}
	};

	LyricsWidget::LyricsWidget(PlaybackBridge* bridge, QWidget* parent) :
		QWidget(parent),
		d(std::make_unique<Private>())
	{
		d->bridge = bridge;

		setObjectName(QStringLiteral("sayonaraLiveLyricsWidget"));
		setAccessibleName(QStringLiteral("实时歌词"));
		setAccessibleDescription(QStringLiteral("显示 Sayonara Player 正在播放歌曲的实时歌词。"));
		setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
		setMinimumHeight(300);

		auto* root = new QVBoxLayout(this);
		root->setContentsMargins(12, 10, 12, 8);
		root->setSpacing(8);

		auto* headerLayout = new QHBoxLayout();
		headerLayout->setContentsMargins(0, 0, 0, 0);
		headerLayout->setSpacing(8);

		auto* textLayout = new QVBoxLayout();
		textLayout->setContentsMargins(0, 0, 0, 0);
		textLayout->setSpacing(1);

		d->titleLabel = new ElidedLabel(this);
		auto titleFont = d->titleLabel->font();
		titleFont.setPixelSize(16);
		titleFont.setBold(true);
		d->titleLabel->setFont(titleFont);
		d->titleLabel->setMinimumHeight(titleFont.pixelSize() + 8);

		d->artistLabel = new ElidedLabel(this);
		auto artistFont = d->artistLabel->font();
		artistFont.setPixelSize(12);
		d->artistLabel->setFont(artistFont);
		d->artistLabel->setForegroundRole(QPalette::PlaceholderText);
		d->artistLabel->setMinimumHeight(artistFont.pixelSize() + 6);

		textLayout->addWidget(d->titleLabel);
		textLayout->addWidget(d->artistLabel);
		headerLayout->addLayout(textLayout, 1);

		d->badge = new BadgeLabel(this);
		headerLayout->addWidget(d->badge, 0, Qt::AlignTop);
		root->addLayout(headerLayout);

		d->view = new LyricsView(this);
		d->view->setMinimumHeight(180);
		root->addWidget(d->view, 1);

		auto* footerLayout = new QHBoxLayout();
		footerLayout->setContentsMargins(0, 0, 0, 0);
		footerLayout->setSpacing(2);

		d->earlierButton = makeTextButton(this, QStringLiteral("−0.5s"),
		                                  QStringLiteral("让歌词提前 0.5 秒"),
		                                  QStringLiteral("歌词提前半秒"));
		d->offsetResetButton = makeTextButton(this, QStringLiteral("偏移 0.0 s"),
		                                      QStringLiteral("点击将歌词偏移归零"),
		                                      QStringLiteral("歌词时间偏移，点击归零"));
		d->laterButton = makeTextButton(this, QStringLiteral("+0.5s"),
		                                QStringLiteral("让歌词延后 0.5 秒"),
		                                QStringLiteral("歌词延后半秒"));

		footerLayout->addWidget(d->earlierButton);
		footerLayout->addWidget(d->offsetResetButton);
		footerLayout->addWidget(d->laterButton);
		footerLayout->addStretch(1);

		d->refreshButton = makeTextButton(this, QStringLiteral("重新匹配"),
		                                  QStringLiteral("忽略缓存，重新搜索这首歌的歌词"),
		                                  QStringLiteral("重新匹配歌词"));
		d->localFileButton = makeTextButton(this, QStringLiteral("本地文件"),
		                                    QStringLiteral("手动选择一首 .lrc 或纯文本歌词"),
		                                    QStringLiteral("选择本地歌词文件"));
		footerLayout->addWidget(d->refreshButton);
		footerLayout->addWidget(d->localFileButton);
		root->addLayout(footerLayout);

		auto footerFont = font();
		footerFont.setPixelSize(12);
		for(auto* button: {d->earlierButton, d->offsetResetButton, d->laterButton,
		                  d->refreshButton, d->localFileButton})
		{
			button->setFont(footerFont);
		}

		auto settingsDirectory = QStandardPaths::writableLocation(QStandardPaths::AppConfigLocation);
		if(settingsDirectory.isEmpty())
		{
			settingsDirectory = QDir::homePath() + QStringLiteral("/.config/sayonara-live-lyrics");
		}
		QDir().mkpath(settingsDirectory);
		d->settings = std::make_unique<QSettings>(
			settingsDirectory + QStringLiteral("/live-lyrics.ini"), QSettings::IniFormat);

		d->repository = new LyricsRepository(this);
		d->timer = new QTimer(this);
		d->timer->setInterval(40);

		connect(d->view, &LyricsView::lineActivated, this, [this](const int lineIndex) {
			d->activateLine(this, lineIndex);
		});
		connect(d->repository, &LyricsRepository::lyricsReady, this, [this](const LyricsResult& result) {
			d->handleResult(this, result);
		});
		connect(d->timer, &QTimer::timeout, this, [this]() {
			if(d->playing && d->track.isValid())
			{
				d->view->setPositionMs(d->positionNow() - d->offsetMs);
			}
			d->view->advanceFrame();
		});

		connect(d->earlierButton, &QToolButton::clicked, this, [this]() {
			d->changeOffset(this, -OffsetStepMs);
		});
		connect(d->laterButton, &QToolButton::clicked, this, [this]() {
			d->changeOffset(this, OffsetStepMs);
		});
		connect(d->offsetResetButton, &QToolButton::clicked, this, [this]() {
			if(d->offsetMs != 0)
			{
				d->changeOffset(this, static_cast<int>(-d->offsetMs));
			}
		});
		connect(d->refreshButton, &QToolButton::clicked, this, [this]() {
			d->refreshClicked(this);
		});
		connect(d->localFileButton, &QToolButton::clicked, this, [this]() {
			d->chooseLocalFile(this);
		});

		if(bridge)
		{
			connect(bridge, &PlaybackBridge::trackChanged, this, [this]() {
				d->refreshTrack(this, false);
			});
			connect(bridge, &PlaybackBridge::positionChanged, this, [this](const qint64 positionMs) {
				d->anchorPositionMs = std::max<qint64>(0, positionMs);
				d->anchorClock.restart();
				if(d->document.isValid())
				{
					d->view->setPositionMs(d->anchorPositionMs - d->offsetMs);
				}
			});
			connect(bridge, &PlaybackBridge::playbackStateChanged, this, [this](const int state) {
				d->anchorPositionMs = std::max<qint64>(0, d->bridge->positionMs());
				d->anchorClock.restart();
				d->playing = (state == Playing);
				if(d->document.isValid())
				{
					d->view->setPositionMs(d->anchorPositionMs - d->offsetMs);
				}
			});
			d->refreshTrack(this, true);
		}

		else
		{
			d->updateTrackHeader();
			d->view->setState(LyricsView::State::Error, QStringLiteral("插件初始化失败"),
			                  QStringLiteral("宿主没有提供播放状态接口。"));
			d->setBadge(QStringLiteral("不可用"), QStringLiteral("播放状态接口缺失"));
			d->updateControls();
		}
	}

	LyricsWidget::~LyricsWidget() = default;

	QSize LyricsWidget::sizeHint() const
	{
		return {380, 330};
	}

	QSize LyricsWidget::minimumSizeHint() const
	{
		return {300, 295};
	}

	void LyricsWidget::showEvent(QShowEvent* event)
	{
		QWidget::showEvent(event);
		d->anchorPositionMs = std::max<qint64>(0, d->bridge ? d->bridge->positionMs() : d->anchorPositionMs);
		d->anchorClock.restart();
		d->timer->start();
		d->view->advanceFrame();
	}

	void LyricsWidget::hideEvent(QHideEvent* event)
	{
		d->timer->stop();
		QWidget::hideEvent(event);
	}
}
