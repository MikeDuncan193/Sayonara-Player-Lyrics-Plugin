// SPDX-License-Identifier: GPL-3.0-or-later

#include "LyricsWidget.h"

#include "LiveLyricsHost.h"
#include "LyricsRepository.h"
#include "LyricsTypes.h"
#include "LyricsView.h"

#include <QElapsedTimer>
#include <QFontMetrics>
#include <QPainter>
#include <QPalette>
#include <QTimer>
#include <QVBoxLayout>

#include <algorithm>
#include <memory>

namespace Sayonara::LiveLyrics
{
	namespace
	{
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
					setObjectName(QStringLiteral("lyricsStatusBadge"));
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
	}

	struct LyricsWidget::Private
	{
		PlaybackBridge* bridge {nullptr};
		LyricsRepository* repository {nullptr};
		LyricsView* view {nullptr};
		BadgeLabel* badge {nullptr};
		QTimer* timer {nullptr};

		TrackMetadata track;
		LyricsDocument document;
		QString source;
		QString signature;

		qint64 anchorPositionMs {0};
		QElapsedTimer anchorClock;
		bool playing {false};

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

			view->setDocument(document);
			view->setPositionMs(positionNow());
			view->advanceFrame();
			updateSourceBadge();
			owner->update();
		}

		void refreshTrack(const bool force)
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
			anchorPositionMs = std::max<qint64>(0, bridge->positionMs());
			anchorClock.restart();
			playing = (bridge->playbackState() == Playing);

			view->clearDocument();

			if(!track.isValid())
			{
				repository->cancel();
				view->setState(LyricsView::State::Idle, QStringLiteral("等待播放音乐"),
				               QStringLiteral("在 Sayonara 中播放一首歌，歌词会自动同步显示在这里。"));
				setBadge(QStringLiteral("等待播放"), QStringLiteral("播放歌曲后会自动搜索歌词"));
				return;
			}

			view->setState(LyricsView::State::Loading, QStringLiteral("正在寻找歌词…"),
			               QStringLiteral("先检查歌曲旁的 .lrc 文件，再查询 LRCLIB 在线歌词库。"));
			setBadge(QStringLiteral("正在搜索…"), QStringLiteral("正在检查本地 LRC 并查询 LRCLIB"));

			repository->requestLyrics(track, false);
		}

		void handleResult(LyricsWidget* owner, const LyricsResult& result)
		{
			if(result.ok)
			{
				applyDocument(owner, result.document, result.source);
				return;
			}

			if(document.isValid())
			{
				setBadge(QStringLiteral("刷新失败"), result.message);
				return;
			}

			if(result.error == LyricsError::NotFound || result.error == LyricsError::Instrumental ||
			   result.error == LyricsError::NoTrack)
			{
				setBadge(result.error == LyricsError::NotFound ? QStringLiteral("未找到歌词")
				                                               : QStringLiteral("暂无歌词"),
				         result.message);
				view->setState(LyricsView::State::Empty, QStringLiteral("暂无歌词"),
				               result.message + QStringLiteral("\n\n可以把 .lrc 文件放在歌曲旁边，并命名为“歌手 - 歌曲名.lrc”或“歌曲名.lrc”。"));
				return;
			}

			if(result.error == LyricsError::RateLimited)
			{
				setBadge(QStringLiteral("请求过于频繁"), result.message);
				view->setState(LyricsView::State::Error, QStringLiteral("请稍等片刻"),
				               result.message + QStringLiteral("\n\nLRCLIB 的请求冷却结束后，重新播放这首歌或切换歌曲后再试。"));
				return;
			}

			setBadge(QStringLiteral("加载失败"), result.message);
			view->setState(LyricsView::State::Error, QStringLiteral("歌词加载失败"),
			               result.message + QStringLiteral("\n\n重新播放这首歌或切换歌曲后可再次尝试。"));
		}

		void activateLine(LyricsWidget* owner, const int lineIndex)
		{
			if(!hasTimedDocument() || lineIndex < 0 || lineIndex >= document.lines().size())
			{
				return;
			}

			auto target = document.lines().at(lineIndex).startMs;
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

		d->badge = new BadgeLabel(this);
		root->addWidget(d->badge, 0, Qt::AlignRight);

		d->view = new LyricsView(this);
		d->view->setMinimumHeight(180);
		root->addWidget(d->view, 1);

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
				d->view->setPositionMs(d->positionNow());
			}
			d->view->advanceFrame();
		});

		if(bridge)
		{
			connect(bridge, &PlaybackBridge::trackChanged, this, [this]() {
				d->refreshTrack(false);
			});
			connect(bridge, &PlaybackBridge::positionChanged, this, [this](const qint64 positionMs) {
				d->anchorPositionMs = std::max<qint64>(0, positionMs);
				d->anchorClock.restart();
				if(d->document.isValid())
				{
					d->view->setPositionMs(d->anchorPositionMs);
				}
			});
			connect(bridge, &PlaybackBridge::playbackStateChanged, this, [this](const int state) {
				d->anchorPositionMs = std::max<qint64>(0, d->bridge->positionMs());
				d->anchorClock.restart();
				d->playing = (state == Playing);
				if(d->document.isValid())
				{
					d->view->setPositionMs(d->anchorPositionMs);
				}
			});
			d->refreshTrack(true);
		}

		else
		{
			d->view->setState(LyricsView::State::Error, QStringLiteral("插件初始化失败"),
			                  QStringLiteral("宿主没有提供播放状态接口。"));
			d->setBadge(QStringLiteral("不可用"), QStringLiteral("播放状态接口缺失"));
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
