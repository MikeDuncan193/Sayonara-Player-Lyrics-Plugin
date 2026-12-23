// SPDX-License-Identifier: GPL-3.0-or-later

#include "LiveLyricsPlugin.h"

#include "LyricsWidget.h"

namespace Sayonara::LiveLyrics
{
	QString LiveLyricsPlugin::pluginId() const
	{
		return QStringLiteral("LiveLyrics");
	}

	QString LiveLyricsPlugin::displayName() const
	{
		return tr("实时歌词");
	}

	QWidget* LiveLyricsPlugin::createWidget(PlaybackBridge* bridge, QWidget* parent)
	{
		return bridge ? new LyricsWidget(bridge, parent) : nullptr;
	}
}
