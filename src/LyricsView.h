// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include "LrcDocument.h"

#include <QWidget>

#include <memory>

namespace Sayonara::LiveLyrics
{
	/**
	 * Custom-painted lyrics canvas.
	 *
	 * Timed lyrics follow positionMs, keep the active line centred with a
	 * short eased scroll, and emit lineActivated() when a line is clicked.
	 * Plain lyrics scroll with the mouse wheel.  Message/spinner states are
	 * drawn by the same widget, so the plugin stays visually coherent with
	 * Sayonara's palette and in both light and dark skins.
	 */
	class LyricsView :
		public QWidget
	{
		Q_OBJECT

		public:
			enum class State
			{
				Idle,
				Loading,
				Empty,
				Error,
				Lyrics
			};

			explicit LyricsView(QWidget* parent = nullptr);
			~LyricsView() override;

			void setDocument(const LyricsDocument& document);
			void clearDocument();
			void setState(State state, const QString& title = {}, const QString& detail = {});
			void setPositionMs(qint64 positionMs);

			/** Drive smooth scrolling, progress and the loading spinner. */
			void advanceFrame();

			[[nodiscard]] QSize sizeHint() const override;

		signals:
			void lineActivated(int lineIndex);

		protected:
			void paintEvent(QPaintEvent* event) override;
			void resizeEvent(QResizeEvent* event) override;
			void mousePressEvent(QMouseEvent* event) override;
			void mouseMoveEvent(QMouseEvent* event) override;
			void leaveEvent(QEvent* event) override;
			void wheelEvent(QWheelEvent* event) override;

		private:
			struct Private;
			std::unique_ptr<Private> d;
	};
}
