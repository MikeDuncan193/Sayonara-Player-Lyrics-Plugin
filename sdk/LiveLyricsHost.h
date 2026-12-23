/*
 * Sayonara Live Lyrics — host/plugin boundary.
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * This header is compiled into both Sayonara Player (the host side) and the
 * plugin.  It deliberately uses only QtCore types so that the boundary does
 * not depend on Sayonara's internal C++ classes.
 */

#pragma once

#include <QObject>
#include <QString>
#include <QtGlobal>

namespace Sayonara::LiveLyrics
{
	enum PlaybackState
	{
		Stopped = 0,
		Playing = 1,
		Paused = 2
	};

	/**
	 * Read-only view of Sayonara's current playback plus the one action a
	 * lyrics view needs: seeking to the start of a clicked line.
	 *
	 * All methods are called from the GUI thread.  The host emits the signals
	 * below whenever the corresponding player state changes.
	 */
	class PlaybackBridge :
		public QObject
	{
		Q_OBJECT

		public:
			explicit PlaybackBridge(QObject* parent = nullptr) :
				QObject(parent) {}

			~PlaybackBridge() override = default;

			[[nodiscard]] virtual QString title() const = 0;
			[[nodiscard]] virtual QString artist() const = 0;
			[[nodiscard]] virtual QString album() const = 0;

			/** Absolute path of the current local file, or an empty string. */
			[[nodiscard]] virtual QString filePath() const = 0;

			[[nodiscard]] virtual qint64 durationMs() const = 0;
			[[nodiscard]] virtual qint64 positionMs() const = 0;
			[[nodiscard]] virtual PlaybackState playbackState() const = 0;

			/** Seek to an absolute position in the current track. */
			virtual void seek(qint64 positionMs) = 0;

		signals:
			void trackChanged();
			void positionChanged(qint64 positionMs);

			/**
			 * One of the values in PlaybackState.  An int keeps the signal ABI
			 * free of custom metatype registrations.
			 */
			void playbackStateChanged(int state);
	};
}
