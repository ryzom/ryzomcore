/**
 * \file panoply_view.h
 * \brief The panoply colors of the view: the textures of the scene in a color variant as the build's panoply
 * makes it (doc/panoply.h), calculated in a thread of their own and kept in memory within a bound.
 * \author Jan Boon (Kaetemi)
 * \author Claude Opus 5.5
 *
 * A view matter only: nothing of the document changes, nothing is saved. The scene binding passes every
 * material it shows through apply(), after the texture set: a texture of a file a panoply takes, with masks,
 * shows its variant once it is calculated (until then its source), the placeholder when the panoply makes no
 * such file. The material samples and the Select Texture dialog show the files as they are.
 */

/*
 * Copyright (C) 2026 by authors
 *
 * This file is part of RYZOM CORE PIPELINE.
 * RYZOM CORE PIPELINE is free software: you can redistribute it
 * and/or modify it under the terms of the GNU Affero General Public
 * License as published by the Free Software Foundation, either
 * version 3 of the License, or (at your option) any later version.
 *
 * RYZOM CORE PIPELINE is distributed in the hope that it will be
 * useful, but WITHOUT ANY WARRANTY; without even the implied warranty
 * of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE. See the
 * GNU Affero General Public License for more details.
 *
 * You should have received a copy of the GNU Affero General Public
 * License along with RYZOM CORE PIPELINE. If not, see
 * <http://www.gnu.org/licenses/>.
 */

#ifndef NL_MATERIAL_EDITOR_PANOPLY_VIEW_H
#define NL_MATERIAL_EDITOR_PANOPLY_VIEW_H

#include <nel/misc/types_nl.h>

#include <nel/3d/texture.h>

#include <QObject>
#include <QString>
#include <QStringList>
#include <QTimer>

#include <condition_variable>
#include <deque>
#include <map>
#include <memory>
#include <mutex>
#include <set>
#include <string>
#include <thread>
#include <vector>

#include "doc/panoply.h"

namespace NL3D {
class CMaterial;
}

/// The texture of a variant: the picture calculated for it, shared by every material that shows it.
class CPanoplyTexture : public NL3D::ITexture
{
public:
	CPanoplyTexture();
	CPanoplyTexture(const std::shared_ptr<const NLMISC::CBitmap> &picture, const std::string &shareName);

	void doGenerate(bool async = false) NL_OVERRIDE;
	bool supportSharing() const NL_OVERRIDE { return true; }
	std::string getShareName() const NL_OVERRIDE { return m_ShareName; }
	void serial(NLMISC::IStream &f) NL_OVERRIDE;
	NLMISC_DECLARE_CLASS(CPanoplyTexture);

private:
	std::shared_ptr<const NLMISC::CBitmap> m_Picture;
	std::string m_ShareName;
};

class CPanoplyView : public QObject
{
	Q_OBJECT

public:
	/// The variants kept in memory: the least recently wanted go past this bound (those of the scene shown stay).
	static const qint64 CacheBytes = 256 * 1024 * 1024;

	/// A color slot the textures of the scene have: a mask of the panoply configurations.
	struct SSlot
	{
		/// As the configurations name it ("user").
		std::string Mask;
		/// What the window calls it ("User color").
		QString Title;
		/// Its color ids, in the order of the configurations (of the first one that has each).
		std::vector<std::string> Colors;
		/// The color shown.
		std::string Chosen;
	};

	/// A texture of the scene that a panoply takes.
	struct STexture
	{
		QString File;
		/// The panoply that takes it ("common/characters_maps_hr/directories.py:55").
		QString Panoply;
		/// Its masks, in the order of mask_extensions.
		QStringList Masks;
		/// The file the panoply writes for the colors chosen.
		QString Variant;
		enum TState
		{
			/// Shown as it is: the panoply colors off, or the editor does not show its colors (Reason).
			Source,
			/// Its variant is being calculated.
			Calculating,
			Shown,
			/// The panoply makes no such file (Reason): the placeholder is shown.
			Failed
		};
		TState State = Source;
		QString Reason;
		QString Note;
		/// A texture of a panoply folder that the editor cannot show in colors (Reason says why).
		bool Unusable = false;
	};

	explicit CPanoplyView(QObject *parent = nullptr);
	~CPanoplyView() override;

	/// The textures of the scene (absolute files), the panoply of its project (null: no project) and whether a
	/// scene is shown.
	void setScene(const QStringList &files, const std::shared_ptr<const NLMTLDOC::SPanoplySettings> &settings, bool sceneShown);
	/// On or off, and the colors: per mask the color id. A mask of the scene the colors do not name, or name with a
	/// color the scene does not offer, shows its first color, as the game gives a color slot it is not told.
	void setChoice(bool enabled, const NLMTLDOC::TPanoplyChoice &colors);
	bool enabled() const { return m_Enabled; }
	/// The colors as set (masks the scene does not have included).
	const NLMTLDOC::TPanoplyChoice &colors() const { return m_Colors; }

	/// The color slots the scene offers; none with the reason.
	const std::vector<SSlot> &colorSlots() const { return m_Slots; }
	bool available() const { return !m_Slots.empty(); }
	const QString &unavailableReason() const { return m_Reason; }
	/// The panoply settings of the workspace whose folders cannot be told (SPanoplySettings::Unknown).
	QStringList unknownSettings() const { return m_Settings ? m_Settings->Unknown : QStringList(); }
	/// The variant shown: the color ids in the order of the masks ("FY U3"), "Off" when off.
	QString variantText() const;
	std::vector<STexture> textures() const;
	/// The variants of the scene still being calculated, and those the panoply does not make.
	int calculating() const { return (int)m_Queued.size(); }
	int failed() const;
	qint64 cacheBytes() const { return m_CacheBytes; }
	/// What the selector says of the state (the variant, what is calculated, what fails), for its tooltip.
	QString stateText() const;
	/// What the view shows of a texture file (absolute) in the colors chosen, for its tooltip in the Material panel;
	/// empty for a texture no panoply takes or with the colors off.
	QString textureNote(const QString &file) const;

	/// The textures of a material as the view shows them in the colors chosen.
	void apply(NL3D::CMaterial &material) const;

	/// Waits until the thread has nothing left to calculate (tests).
	bool waitIdle(int msecs);

signals:
	/// The slots, the choice or the progress changed.
	void stateChanged();
	/// Variants were calculated or the choice changed: the view takes them (apply again).
	void variantsReady();
	/// Every variant the scene needs for the choice is calculated or failed.
	void finished();

private:
	struct SWanted
	{
		QString VariantKey;
		NLMTLDOC::SPanoplyVariantJob Job;
		/// The panoply makes no such file.
		QString Error;
		/// What the build makes of it besides (whether it gets to it cannot be told, it writes the file again later).
		QString Note;
	};
	/// A file the build of a project writes after a texture of the scene, whose variants may have its names.
	struct SLater
	{
		QString File;
		bool DividedBy2 = false;
		std::shared_ptr<const NLMTLDOC::SPanoplyEntry> Entry;
		/// In the build order of the texture's own panoply; -1 for a later panoply of the project.
		int Index = -1;
	};
	/// What the build of a panoply makes of the textures of its folders: their order, where it stops, what it writes
	/// again later under the same names.
	struct SScan
	{
		std::vector<QString> Files;
		/// The index of each texture (by key) in the order.
		std::map<QString, int> Index;
		bool More = false;
		/// The textures before this index were read.
		int Until = 0;
		NLMTLDOC::SPanoplyStop Stop;
		/// Per texture of the scene (key), the files written after it with the same name.
		std::map<QString, std::vector<SLater>> Later;
	};
	struct SCached
	{
		std::shared_ptr<const NLMISC::CBitmap> Picture;
		qint64 Bytes = 0;
		quint64 Use = 0;
	};
	struct SJob
	{
		QString Key;
		NLMTLDOC::SPanoplyVariantJob Job;
		/// A scan of a panoply (where its build stops) instead of a variant: the panoply, its settings and the textures of
		/// the scene it takes (keys).
		std::shared_ptr<const NLMTLDOC::SPanoplyEntry> Entry;
		std::shared_ptr<const NLMTLDOC::SPanoplySettings> Settings;
		QStringList SceneKeys;
	};

	static QString keyOf(const QString &file);
	static QString variantKey(const NLMTLDOC::STexturePanoply &texture, const NLMTLDOC::SPanoplyVariantJob &job);
	/// The effective color of each slot.
	NLMTLDOC::TPanoplyChoice effectiveChoice() const;
	void updateSlots();
	void rebuildWanted();
	/// What the scan of its panoply says of a texture of the scene: the build stops before it (Error), cannot be told to
	/// get to it, writes its variant again later (Note).
	void applyScan(const QString &key, const NLMTLDOC::STexturePanoply &texture, const NLMTLDOC::TPanoplyChoice &choice, SWanted &wanted);
	void run();
	static SScan scanPanoply(const SJob &job);
	void onResult(const QString &key, const std::shared_ptr<const NLMISC::CBitmap> &picture, const QString &error);
	void onScan(const QString &key, const NLMTLDOC::SPanoplyEntry *entry, const SScan &scan);
	void trimCache();
	void signalReady();

	std::shared_ptr<const NLMTLDOC::SPanoplySettings> m_Settings;
	bool m_SceneShown = false;
	/// The textures of the scene, by key, and their order.
	std::map<QString, NLMTLDOC::STexturePanoply> m_Textures;
	QStringList m_Order;
	NLMTLDOC::CPanoplyListings m_Listings;
	std::vector<SSlot> m_Slots;
	QString m_Reason;
	bool m_Enabled = false;
	NLMTLDOC::TPanoplyChoice m_Colors;

	/// Per texture key, its variant for the choice.
	std::map<QString, SWanted> m_Wanted;
	std::map<QString, SCached> m_Cache;
	qint64 m_CacheBytes = 0;
	quint64 m_UseClock = 0;
	std::map<QString, QString> m_Failed;
	/// The scans of the panoplies of the scene's textures, for the settings shown.
	std::map<const NLMTLDOC::SPanoplyEntry *, SScan> m_Scans;
	std::set<QString> m_Queued;
	QTimer m_ReadyTimer;

	std::mutex m_Mutex;
	std::condition_variable m_Wake;
	std::deque<SJob> m_Queue;
	/// The variant the thread calculates now.
	QString m_RunningKey;
	bool m_Stop = false;
	std::thread m_Thread;
};

#endif // NL_MATERIAL_EDITOR_PANOPLY_VIEW_H
