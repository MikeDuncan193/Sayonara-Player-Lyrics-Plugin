// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <QWidget>

#include <memory>

namespace Sayonara::LiveLyrics
{
	class PlaybackBridge;

	/**
	 * The plugin's main widget: track header, live lyrics canvas and compact
	 * controls for match refresh, a local .lrc file and per-track timing offset.
	 */
	class LyricsWidget :
		public QWidget
	{
		Q_OBJECT

		public:
			explicit LyricsWidget(PlaybackBridge* bridge, QWidget* parent = nullptr);
			~LyricsWidget() override;

			[[nodiscard]] QSize sizeHint() const override;
			[[nodiscard]] QSize minimumSizeHint() const override;

		protected:
			void showEvent(QShowEvent* event) override;
			void hideEvent(QHideEvent* event) override;

		private:
			struct Private;
			std::unique_ptr<Private> d;
	};
}
