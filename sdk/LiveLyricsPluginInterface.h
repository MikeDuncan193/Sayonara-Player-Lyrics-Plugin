/*
 * Sayonara Live Lyrics — Qt plugin interface.
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * Sayonara 1.12 has no public loader for third-party PlayerPlugin widgets.
 * The minimal loader in patches/ discovers shared libraries implementing this
 * interface and wraps the returned widget in a regular Sayonara plugin pane.
 */

#pragma once

#include <QWidget>
#include <QtPlugin>

namespace Sayonara::LiveLyrics
{
	class PlaybackBridge;

	class PluginInterface
	{
		public:
			virtual ~PluginInterface() = default;

			/** Stable identifier used by Sayonara for its "last shown plugin" setting. */
			[[nodiscard]] virtual QString pluginId() const = 0;

			/** Name shown in Sayonara's Plugins menu and pane header. */
			[[nodiscard]] virtual QString displayName() const = 0;

			/**
			 * Create the plugin's widget.  The returned widget must use
			 * @p parent as its QWidget parent but the bridge is owned by the
			 * host and outlives the widget.
			 */
			virtual QWidget* createWidget(PlaybackBridge* bridge, QWidget* parent) = 0;
	};
}

#define SAYONARA_LIVE_LYRICS_PLUGIN_IID "com.sayonara-player.plugins.LiveLyrics/1.0"

Q_DECLARE_INTERFACE(Sayonara::LiveLyrics::PluginInterface, SAYONARA_LIVE_LYRICS_PLUGIN_IID)
