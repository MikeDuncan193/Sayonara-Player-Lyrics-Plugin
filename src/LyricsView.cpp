// SPDX-License-Identifier: GPL-3.0-or-later

#include "LyricsView.h"

#include <QColor>
#include <QElapsedTimer>
#include <QFontMetricsF>
#include <QLinearGradient>
#include <QMouseEvent>
#include <QPainter>
#include <QPalette>
#include <QResizeEvent>
#include <QTextLayout>
#include <QTextLine>
#include <QTextOption>
#include <QWheelEvent>

#include <algorithm>
#include <cmath>
#include <limits>
#include <memory>
#include <vector>

namespace Sayonara::LiveLyrics
{
	namespace
	{
		constexpr qreal HorizontalPadding = 16.0;
		constexpr qreal LineGap = 17.0;
		constexpr qreal TopPadding = 8.0;
		constexpr qint64 ManualScrollHoldMs = 3500;

		QColor withAlpha(QColor color, const int alpha)
		{
			color.setAlpha(qBound(0, alpha, 255));
			return color;
		}

		QColor mixColor(const QColor& first, const QColor& second, const qreal amount)
		{
			const auto t = qBound<qreal>(0.0, amount, 1.0);
			return QColor::fromRgbF(
				first.redF() * (1.0 - t) + second.redF() * t,
				first.greenF() * (1.0 - t) + second.greenF() * t,
				first.blueF() * (1.0 - t) + second.blueF() * t,
				1.0);
		}

		QFont pixelFont(const QFont& base, const int pixels, const bool bold)
		{
			auto font = base;
			font.setPixelSize(pixels);
			font.setBold(bold);
			return font;
		}

		QPoint mousePosition(const QMouseEvent* event)
		{
#if QT_VERSION >= QT_VERSION_CHECK(6, 0, 0)
			return event->position().toPoint();
#else
			return event->pos();
#endif
		}
	}

	struct LyricsView::Private
	{
		State state {State::Idle};
		LyricsDocument document;
		QString stateTitle;
		QString stateDetail;

		std::vector<std::unique_ptr<QTextLayout>> layouts;
		std::vector<qreal> tops;
		std::vector<qreal> heights;
		qreal contentHeight {0};
		bool layoutDirty {true};

		qint64 positionMs {0};
		int currentIndex {-1};
		int hoveredIndex {-1};

		qreal scrollY {0};
		qreal manualScrollPosition {0};
		qint64 manualScrollUntilMs {0};
		bool hasScrollPosition {false};

		QElapsedTimer frameClock;
		qint64 lastFrameMs {0};

		void clearLayouts()
		{
			layouts.clear();
			tops.clear();
			heights.clear();
			contentHeight = 0;
			layoutDirty = true;
		}

		qreal maxPlainScroll(const LyricsView* view) const
		{
			return std::max<qreal>(0, contentHeight - view->height() + 10);
		}

		qreal clampTimedScroll(const LyricsView* view, const qreal value) const
		{
			const auto minimum = -view->height() * 0.28;
			const auto maximum = std::max(minimum, contentHeight - view->height() * 0.45);
			return std::clamp(value, minimum, maximum);
		}

		qreal autoScrollTarget(const LyricsView* view) const
		{
			if(!document.isTimed())
			{
				return std::clamp(manualScrollPosition, 0.0, maxPlainScroll(view));
			}

			if(currentIndex >= 0 && currentIndex < static_cast<int>(tops.size()))
			{
				const auto lineCenter = tops.at(static_cast<std::size_t>(currentIndex))
				                        + heights.at(static_cast<std::size_t>(currentIndex)) / 2;
				return lineCenter - view->height() * 0.40;
			}

			return -8.0;
		}

		void rebuildLayouts(const LyricsView* view)
		{
			clearLayouts();
			if(state != State::Lyrics || !document.isValid() || view->width() <= 0)
			{
				layoutDirty = false;
				return;
			}

			const auto availableWidth = std::max<qreal>(40.0, view->width() - 2 * HorizontalPadding);
			qreal y = TopPadding;

			for(int i = 0; i < document.lines().size(); ++i)
			{
				const auto& line = document.lines().at(i);
				const bool active = document.isTimed() && (i == currentIndex);
				const auto font = pixelFont(view->font(), active ? 16 : 14, active);

				if(line.text.isEmpty() && !document.isTimed())
				{
					const auto emptyHeight = std::max<qreal>(4.0, QFontMetricsF(view->font()).height() * 0.45);
					layouts.emplace_back(nullptr);
					tops.push_back(y);
					heights.push_back(emptyHeight);
					y += emptyHeight + LineGap;
					continue;
				}

				const auto displayText = line.text.isEmpty() ? QStringLiteral("♪") : line.text;
				auto layout = std::make_unique<QTextLayout>(displayText, font);

				QTextOption option;
				option.setWrapMode(QTextOption::WrapAtWordBoundaryOrAnywhere);
				option.setAlignment(Qt::AlignHCenter);
				layout->setTextOption(option);
				layout->beginLayout();

				qreal lineOffset = 0;
				while(true)
				{
					auto textLine = layout->createLine();
					if(!textLine.isValid())
					{
						break;
					}

					textLine.setLineWidth(availableWidth);
					textLine.setPosition(QPointF(0, lineOffset));
					lineOffset += textLine.height();
				}

				layout->endLayout();

				auto height = lineOffset;
				if(layout->lineCount() <= 0 || height <= 0)
				{
					height = QFontMetricsF(font).height();
				}

				tops.push_back(y);
				heights.push_back(height);
				layouts.push_back(std::move(layout));
				y += height + LineGap;
			}

			contentHeight = std::max<qreal>(0.0, y - LineGap + TopPadding);
			layoutDirty = false;
		}

		[[nodiscard]] int lineAtViewportY(const qreal viewportY) const
		{
			const auto documentY = viewportY + scrollY;
			for(int i = 0; i < static_cast<int>(tops.size()); ++i)
			{
				const auto index = static_cast<std::size_t>(i);
				if(documentY >= tops[index] - 5 && documentY <= tops[index] + heights[index] + 5)
				{
					return i;
				}
			}

			return -1;
		}

		[[nodiscard]] int textAlphaForLine(const int index) const
		{
			if(!document.isTimed())
			{
				return 224;
			}

			if(currentIndex < 0)
			{
				return (index <= 1) ? 220 : ((index <= 3) ? 160 : 95);
			}

			const auto distance = std::abs(index - currentIndex);
			if(distance == 0)
			{
				return 255;
			}

			if(distance == 1)
			{
				return 195;
			}

			if(distance == 2)
			{
				return 145;
			}

			if(distance == 3)
			{
				return 105;
			}

			return 75;
		}

		void drawMessage(const LyricsView* view, QPainter& painter, const QColor& background) const
		{
			const auto palette = view->palette();
			const auto textColor = palette.color(QPalette::WindowText);
			const auto accent = palette.color(QPalette::Highlight);
			const auto muted = mixColor(textColor, background, 0.58);

			auto title = stateTitle;
			auto detail = stateDetail;
			if(title.isEmpty())
			{
				switch(state)
				{
					case State::Loading:
						title = QStringLiteral("正在寻找歌词…");
						break;
					case State::Empty:
						title = QStringLiteral("暂无歌词");
						break;
					case State::Error:
						title = QStringLiteral("歌词加载失败");
						break;
					case State::Idle:
					default:
						title = QStringLiteral("等待播放音乐");
						break;
				}
			}

			const auto area = QRectF(view->rect()).adjusted(22, 14, -22, -16);
			const auto titleFont = pixelFont(view->font(), 15, true);
			const auto detailFont = pixelFont(view->font(), 12, false);
			const auto titleMetrics = QFontMetricsF(titleFont);
			const auto detailMetrics = QFontMetricsF(detailFont);
			constexpr qreal IconSize = 44.0;
			constexpr qreal IconToTitle = 13.0;
			constexpr qreal TitleToDetail = 7.0;

			const auto titleHeight = titleMetrics.height();
			qreal detailHeight = 0;
			if(!detail.isEmpty())
			{
				const auto needed = detailMetrics.boundingRect(
					QRectF(0, 0, std::max<qreal>(20, area.width()), 1000),
					Qt::TextWordWrap | Qt::AlignHCenter, detail);
				detailHeight = needed.height();
			}

			const auto totalHeight = IconSize + IconToTitle + titleHeight
			                         + ((detailHeight > 0) ? TitleToDetail + detailHeight : 0);
			const auto startY = std::max(area.top(), area.top() + (area.height() - totalHeight) / 2 - 3);

			const auto iconRect = QRectF((view->width() - IconSize) / 2, startY, IconSize, IconSize);
			painter.save();
			painter.setRenderHint(QPainter::Antialiasing, true);
			painter.setPen(Qt::NoPen);
			painter.setBrush(withAlpha(accent, 22));
			painter.drawEllipse(iconRect);

			if(state == State::Loading)
			{
				painter.setBrush(Qt::NoBrush);
				painter.setPen(QPen(withAlpha(accent, 55), 3.0, Qt::SolidLine, Qt::RoundCap));
				painter.drawEllipse(iconRect.adjusted(10, 10, -10, -10));
				const auto angle = -static_cast<int>((frameClock.elapsed() % 1100) * 360 / 1100);
				painter.setPen(QPen(accent, 3.0, Qt::SolidLine, Qt::RoundCap));
				painter.drawArc(iconRect.adjusted(10, 10, -10, -10), angle * 16, 250 * 16);
			}

			else
			{
				auto glyphFont = pixelFont(view->font(), 21, true);
				painter.setFont(glyphFont);
				painter.setPen(state == State::Error ? textColor : accent);
				painter.drawText(iconRect, Qt::AlignCenter,
				                 state == State::Error ? QStringLiteral("!") : QStringLiteral("♪"));
			}

			painter.setFont(titleFont);
			painter.setPen(textColor);
			const auto titleRect = QRectF(area.left(), startY + IconSize + IconToTitle,
			                             area.width(), titleHeight + 2);
			painter.drawText(titleRect, Qt::AlignHCenter | Qt::AlignVCenter,
			                 titleMetrics.elidedText(title, Qt::ElideRight, area.width()));

			if(!detail.isEmpty())
			{
				painter.setFont(detailFont);
				painter.setPen(muted);
				const auto detailRect = QRectF(area.left(), titleRect.bottom() + TitleToDetail,
				                              area.width(), detailHeight + 3);
				painter.drawText(detailRect, Qt::TextWordWrap | Qt::AlignHCenter | Qt::AlignTop, detail);
			}

			painter.restore();
		}

		void drawLyrics(const LyricsView* view, QPainter& painter, const QColor& background) const
		{
			const auto palette = view->palette();
			const auto textColor = palette.color(QPalette::WindowText);
			const auto accent = palette.color(QPalette::Highlight);

			painter.save();
			painter.setClipRect(view->rect());
			painter.setRenderHint(QPainter::Antialiasing, true);
			painter.setRenderHint(QPainter::TextAntialiasing, true);

			const auto activeLine = [&]() -> const LrcLine* {
				if(document.isTimed() && currentIndex >= 0 && currentIndex < document.lines().size())
				{
					return &document.lines().at(currentIndex);
				}
				return nullptr;
			}();

			for(int i = 0; i < static_cast<int>(layouts.size()); ++i)
			{
				const auto index = static_cast<std::size_t>(i);
				const auto* layout = layouts[index].get();
				if(!layout)
				{
					continue;
				}

				const auto lineTop = tops[index] - scrollY;
				const auto lineHeight = heights[index];
				const bool active = document.isTimed() && (i == currentIndex);
				const bool hovered = (i == hoveredIndex) && (hoveredIndex >= 0);
				const auto boxTop = lineTop - 6;
				const auto boxHeight = lineHeight + 12;

				if(active || hovered)
				{
					const QRectF box(6, boxTop, std::max<qreal>(10, view->width() - 12), boxHeight);
					painter.setPen(active ? QPen(withAlpha(accent, 48), 1.0) : Qt::NoPen);
					painter.setBrush(withAlpha(accent, active ? 27 : 15));
					painter.drawRoundedRect(box, 10, 10);
				}

				if(active)
				{
					painter.setPen(Qt::NoPen);
					painter.setBrush(accent);
					painter.drawRoundedRect(QRectF(11, lineTop + lineHeight / 2 - 8, 3, 16), 1.5, 1.5);
				}

				auto lineColor = textColor;
				lineColor.setAlpha(textAlphaForLine(i));
				if(hovered && !active)
				{
					lineColor = mixColor(lineColor, textColor, 0.35);
				}

				painter.setPen(lineColor);
				layout->draw(&painter, QPointF(HorizontalPadding, lineTop));
			}

			if(activeLine)
			{
				const auto lineTop = tops.at(static_cast<std::size_t>(currentIndex)) - scrollY;
				const auto lineHeight = heights.at(static_cast<std::size_t>(currentIndex));
				const auto boxBottom = lineTop + lineHeight + 6;
				const auto trackLeft = 22.0;
				const auto trackWidth = std::max<qreal>(8.0, view->width() - trackLeft * 2);
				const auto fraction = (activeLine->endMs > activeLine->startMs)
				                      ? std::clamp(
					                      static_cast<qreal>(positionMs - activeLine->startMs)
					                      / static_cast<qreal>(activeLine->endMs - activeLine->startMs),
					                      0.0, 1.0)
				                      : 0.0;

				const QRectF trackRect(trackLeft, boxBottom - 4.0, trackWidth, 2.2);
				painter.setPen(Qt::NoPen);
				painter.setBrush(withAlpha(accent, 38));
				painter.drawRoundedRect(trackRect, 1.1, 1.1);

				if(fraction > 0)
				{
					painter.setBrush(withAlpha(accent, 190));
					painter.drawRoundedRect(QRectF(trackLeft, boxBottom - 4.0, trackWidth * fraction, 2.2), 1.1, 1.1);
				}
			}

			constexpr qreal FadeHeight = 26.0;
			QLinearGradient topFade(0, 0, 0, FadeHeight);
			topFade.setColorAt(0.0, background);
			topFade.setColorAt(1.0, withAlpha(background, 0));
			painter.fillRect(QRectF(0, 0, view->width(), FadeHeight), topFade);

			QLinearGradient bottomFade(0, view->height() - FadeHeight, 0, view->height());
			bottomFade.setColorAt(0.0, withAlpha(background, 0));
			bottomFade.setColorAt(1.0, background);
			painter.fillRect(QRectF(0, view->height() - FadeHeight, view->width(), FadeHeight), bottomFade);

			painter.restore();
		}
	};

	LyricsView::LyricsView(QWidget* parent) :
		QWidget(parent),
		d(std::make_unique<Private>())
	{
		setObjectName(QStringLiteral("sayonaraLiveLyricsView"));
		setAttribute(Qt::WA_OpaquePaintEvent, true);
		setMouseTracking(true);
		setFocusPolicy(Qt::NoFocus);
		setAccessibleName(QStringLiteral("实时歌词"));
		setAccessibleDescription(QStringLiteral("同步显示正在播放歌曲的歌词，点击已同步的歌词可跳转播放位置。"));
		setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
		d->frameClock.start();
		d->lastFrameMs = d->frameClock.elapsed();
	}

	LyricsView::~LyricsView() = default;

	QSize LyricsView::sizeHint() const
	{
		return {360, 210};
	}

	void LyricsView::setDocument(const LyricsDocument& document)
	{
		d->document = document;
		d->state = document.isValid() ? State::Lyrics : State::Empty;
		d->stateTitle.clear();
		d->stateDetail.clear();
		d->currentIndex = document.isTimed() ? document.lineIndexAt(d->positionMs) : -1;
		d->hoveredIndex = -1;
		d->manualScrollPosition = 0;
		d->manualScrollUntilMs = 0;
		d->scrollY = 0;
		d->hasScrollPosition = false;
		d->clearLayouts();
		unsetCursor();
		update();
	}

	void LyricsView::clearDocument()
	{
		d->document = LyricsDocument();
		d->currentIndex = -1;
		d->hoveredIndex = -1;
		d->manualScrollPosition = 0;
		d->manualScrollUntilMs = 0;
		d->scrollY = 0;
		d->hasScrollPosition = false;
		d->clearLayouts();
		unsetCursor();
		update();
	}

	void LyricsView::setState(const State state, const QString& title, const QString& detail)
	{
		d->state = state;
		d->stateTitle = title;
		d->stateDetail = detail;
		d->hoveredIndex = -1;
		unsetCursor();

		if(state != State::Lyrics)
		{
			d->document = LyricsDocument();
			d->currentIndex = -1;
			d->manualScrollPosition = 0;
			d->manualScrollUntilMs = 0;
			d->scrollY = 0;
			d->hasScrollPosition = false;
			d->clearLayouts();
		}

		update();
	}

	void LyricsView::setPositionMs(const qint64 positionMs)
	{
		d->positionMs = std::max<qint64>(0, positionMs);
		if(d->state != State::Lyrics || !d->document.isTimed())
		{
			return;
		}

		const auto newIndex = d->document.lineIndexAt(d->positionMs);
		if(newIndex != d->currentIndex)
		{
			d->currentIndex = newIndex;
			d->layoutDirty = true;
			update();
		}
	}

	void LyricsView::advanceFrame()
	{
		if(d->layoutDirty)
		{
			d->rebuildLayouts(this);
		}

		const auto now = d->frameClock.elapsed();
		const auto elapsed = std::clamp<qint64>(now - d->lastFrameMs, 1, 80);
		d->lastFrameMs = now;

		if(d->state == State::Lyrics && d->document.isTimed())
		{
			// While the mouse wheel is in use, keep an absolute scroll
			// position so the text does not drift when the active line
			// changes.  After the hold period, ease back to the auto-follow
			// target computed below.
			const auto target = (now < d->manualScrollUntilMs)
			                    ? d->clampTimedScroll(this, d->manualScrollPosition)
			                    : d->autoScrollTarget(this);

			if(!d->hasScrollPosition)
			{
				d->scrollY = target;
				d->hasScrollPosition = true;
			}
			else
			{
				const auto factor = 1.0 - std::exp(-static_cast<qreal>(elapsed) / 80.0);
				d->scrollY += (target - d->scrollY) * factor;
				if(std::abs(target - d->scrollY) < 0.2)
				{
					d->scrollY = target;
				}
			}
		}

		else if(d->state == State::Lyrics)
		{
			d->scrollY = std::clamp(d->manualScrollPosition, 0.0, d->maxPlainScroll(this));
			d->hasScrollPosition = true;
		}

		update();
	}

	void LyricsView::paintEvent(QPaintEvent* /*event*/)
	{
		QPainter painter(this);
		painter.setRenderHint(QPainter::Antialiasing, true);
		painter.setRenderHint(QPainter::TextAntialiasing, true);

		const auto background = palette().color(QPalette::Window);
		painter.fillRect(rect(), background);

		if(d->state == State::Lyrics && d->document.isValid())
		{
			if(d->layoutDirty)
			{
				d->rebuildLayouts(this);
			}

			d->drawLyrics(this, painter, background);
		}

		else
		{
			d->drawMessage(this, painter, background);
		}
	}

	void LyricsView::resizeEvent(QResizeEvent* event)
	{
		QWidget::resizeEvent(event);
		d->layoutDirty = true;
		d->hasScrollPosition = false;
		update();
	}

	void LyricsView::mousePressEvent(QMouseEvent* event)
	{
		if(event->button() == Qt::LeftButton && d->state == State::Lyrics && d->document.isTimed())
		{
			if(d->layoutDirty)
			{
				d->rebuildLayouts(this);
			}

			const auto index = d->lineAtViewportY(mousePosition(event).y());
			if(index >= 0)
			{
				emit lineActivated(index);
				event->accept();
				return;
			}
		}

		QWidget::mousePressEvent(event);
	}

	void LyricsView::mouseMoveEvent(QMouseEvent* event)
	{
		if(d->state == State::Lyrics && d->document.isTimed())
		{
			if(d->layoutDirty)
			{
				d->rebuildLayouts(this);
			}

			const auto index = d->lineAtViewportY(mousePosition(event).y());
			if(index != d->hoveredIndex)
			{
				d->hoveredIndex = index;
				if(index >= 0)
				{
					setCursor(Qt::PointingHandCursor);
					setToolTip(QStringLiteral("点击这一句，跳转到对应的播放位置"));
				}
				else
				{
					unsetCursor();
					setToolTip(QString());
				}
				update();
			}
		}

		QWidget::mouseMoveEvent(event);
	}

	void LyricsView::leaveEvent(QEvent* event)
	{
		if(d->hoveredIndex != -1)
		{
			d->hoveredIndex = -1;
			unsetCursor();
			update();
		}

		QWidget::leaveEvent(event);
	}

	void LyricsView::wheelEvent(QWheelEvent* event)
	{
		if(d->state != State::Lyrics)
		{
			QWidget::wheelEvent(event);
			return;
		}

		if(d->layoutDirty)
		{
			d->rebuildLayouts(this);
		}

		auto delta = static_cast<qreal>(event->angleDelta().y()) / 120.0 * 48.0;
		if(!event->pixelDelta().isNull())
		{
			delta = static_cast<qreal>(event->pixelDelta().y());
		}

		if(delta == 0)
		{
			event->ignore();
			return;
		}

		if(d->document.isTimed())
		{
			const auto now = d->frameClock.elapsed();
			const auto base = (now < d->manualScrollUntilMs)
			                  ? d->manualScrollPosition
			                  : d->scrollY;
			d->manualScrollPosition = d->clampTimedScroll(this, base - delta);
			d->manualScrollUntilMs = now + ManualScrollHoldMs;
		}

		else
		{
			d->manualScrollPosition = std::clamp(
				d->manualScrollPosition - delta, 0.0, d->maxPlainScroll(this));
			d->scrollY = d->manualScrollPosition;
			d->hasScrollPosition = true;
			update();
		}

		event->accept();
	}
}
