// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include "LiveLyricsPluginInterface.h"

#include <QObject>

namespace Sayonara::LiveLyrics
{
	class LiveLyricsPlugin final :
		public QObject,
		public PluginInterface
	{
		Q_OBJECT
		Q_PLUGIN_METADATA(IID SAYONARA_LIVE_LYRICS_PLUGIN_IID)
		Q_INTERFACES(Sayonara::LiveLyrics::PluginInterface)

		public:
			[[nodiscard]] QString pluginId() const override;
			[[nodiscard]] QString displayName() const override;
			QWidget* createWidget(PlaybackBridge* bridge, QWidget* parent) override;
	};
}
