/**
 * \file document_binding.h
 * \brief The editing interfaces of the panels and the view (edit_interfaces.h) on the document
 * model of doc/: CSession, CDocument and its material nodes.
 * \author Jan Boon (Kaetemi)
 * \author Claude Opus 5.5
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

#ifndef NL_MATERIAL_EDITOR_DOCUMENT_BINDING_H
#define NL_MATERIAL_EDITOR_DOCUMENT_BINDING_H

#include "ui/edit_interfaces.h"

#include "doc/doc_types.h"
#include "doc/document.h"

#include <QHash>
#include <QMap>
#include <QPointer>
#include <QSet>

#include <map>
#include <memory>
#include <set>

namespace NL3D {
class CMaterial;
}

namespace NLMTLDOC {
class CSession;
}

class CDocumentBindingDocument;

/**
 * Replaces the textures of a material that CDocument::buildMaterial made with TexturesForPreview
 * (absolute file names, an empty name for a texture that does not resolve) by the editor's preview
 * textures: exactly the named file, the placeholder for an empty name.
 */
void usePreviewTextures(NL3D::CMaterial &material);

/// One material node as the Material panel edits it.
class CDocumentEditTarget : public IMaterialEditTarget
{
	Q_OBJECT

public:
	CDocumentEditTarget(CDocumentBindingDocument *owner, NLMTLDOC::TNodeId node);

	TMaterialId materialId() const override { return m_Node; }
	QString title() const override;
	const NLMTL::CMaterialParams &params() const override;
	QString readOnlyReason() const override;
	bool isFileReadOnly() const override;
	QStringList problems() const override;
	QVector<int> problemLevels() const override;
	QStringList problemDetails() const override;
	QStringList problemLabels() const override;
	QString viewText(QString *label = nullptr) const override;
	STextureResolution resolveTexture(const std::string &authored) const override;
	bool canChangeTexture(uint slot, STextureChange::TKind kind, QString &reason) const override;
	bool canEditParam(const NLMTL::CParamKey &key, QString &reason) const override;
	QString placementNote(uint slot) const override;
	void requestEdit(const NLMTL::CParamKey &key, const NLMTL::CParamValue &value, const SInteraction &interaction) override;
	void requestPreset(TPresetKind kind, sint32 value) override;
	void requestTextureChange(const STextureChange &change) override;
	bool canConvertToNel(QString &reason) const override;
	void requestConvertToNel() override;
	bool isStandardMaterial() const override;
	QStringList convertConsequences() const override;
	bool isStandardInPlace(QString *exportText = nullptr, QString *exportLabel = nullptr) const override;
	bool paramRange(const NLMTL::CParamKey &key, float &minimum, float &maximum) const override;
	QString name() const override;
	bool canRename(QString &reason) const override;
	void requestRename(const QString &name) override;
	QString useText() const override;

private:
	friend class CDocumentBindingDocument;
	NLMTLDOC::CDocument *document() const;
	/// The lines of problems() with their TProblemLevel; details and labels: one entry per line, empty where there is none.
	void collectProblems(QStringList &lines, QVector<int> &levels, QStringList *details = nullptr, QStringList *labels = nullptr) const;
	/// The string a chosen file is stored as.
	bool authoredOf(const QString &absolutePath, std::string &authored, QString &error) const;
	void refused(const QString &error);

	/// A gesture of the panel: the document's interaction, and the key's stored value when it began
	/// (a cancelled gesture puts exactly that back).
	struct SGesture
	{
		int Interaction = 0;
		NLMTL::CParamKey Key;
		NLMTL::CParamValue Start;
		bool HasStart = false;
	};

	CDocumentBindingDocument *m_Owner;
	NLMTLDOC::TNodeId m_Node;
	QHash<quint64, SGesture> m_Interactions;
};

/// The material tree of a document for the Materials grid and the Multi/Sub-Object panel.
class CDocumentMaterialList : public IMaterialList
{
	Q_OBJECT

public:
	explicit CDocumentMaterialList(CDocumentBindingDocument *owner);

	QVector<TMaterialId> topLevel() const override;
	QVector<TMaterialId> allMaterials() const override;
	bool isOnNode(TMaterialId id) const override;
	bool isMultiSub(TMaterialId id) const override;
	QString useText(TMaterialId id) const override;
	SNote emptyNote() const override;
	bool entry(TMaterialId id, SMaterialEntry &out) const override;
	QVector<SSubMaterialSlot> subMaterials(TMaterialId multi) const override;
	bool canEditStructure(TMaterialId multi, QString &reason) const override;
	void requestSubMaterialEnabled(TMaterialId multi, int slot, bool enabled) override;
	IMaterialEditTarget *editTarget(TMaterialId id) override;
	bool previewMaterial(TMaterialId id, NL3D::CMaterial &material, QString &error) override;
	bool sampleMaterial(TMaterialId id, NL3D::CMaterial &material, QString &error) override;
	bool previewLightmapMaterial(TMaterialId id, NL3D::CMaterial &material, QString &error) override;

private:
	friend class CDocumentBindingDocument;
	/// previewMaterial, or sampleMaterial (CDocument::buildSampleMaterial in place of buildMaterial)
	bool viewMaterial(TMaterialId id, NL3D::CMaterial &material, QString &error, bool sample);
	/// The materials a node uses itself, read again after an assignment or a reload.
	void forgetUses() { m_OnNodeKnown = false; }

	CDocumentBindingDocument *m_Owner;
	mutable std::set<NLMTLDOC::TNodeId> m_OnNode;
	mutable bool m_OnNodeKnown = false;
};

/// The scene of a CDocument: its node tree, selection and assignments.
class CDocumentBindingScene : public IEditorScene
{
	Q_OBJECT

public:
	explicit CDocumentBindingScene(CDocumentBindingDocument *owner);

	std::vector<quint32> topLevel() const override;
	std::vector<quint32> nodeIds() const override;
	const NLMTLDOC::SSceneNode *node(quint32 id) const override;
	std::vector<quint32> selectedNodes() const override;
	void selectNodes(const std::vector<quint32> &nodes, TMaterialId material = 0) override;
	TMaterialId currentMaterial() const override;
	void setCurrentMaterial(TMaterialId id) override;
	bool canAssign(quint32 node, int primitive, TMaterialId material, QString &reason) const override;
	bool assign(const std::vector<quint32> &nodes, TMaterialId material, int primitive, QString &error) override;
	QVector<quint32> viewNodes(quint32 node, bool lods) const override;
	quint32 nodeOfViewNode(quint32 viewNode) const override;
	uint32 nodeShowCategories(quint32 node) const override;
	QVector<QPair<quint32, uint>> nodeLodSlots(quint32 node) const override;
	uint32 nodeStartsHiddenCategories(quint32 node) const override;
	uint32 nodeUnresolvedCategories(quint32 node) const override;
	QString showCategoryNotShown(TShowCategory category) const override;
	const NLMTLDOC::CNodePropValues *nodeProps(quint32 node) const override;
	bool nodePropsEdited(quint32 node) const override;
	bool canEditNodeProp(quint32 node, NLSCENEPROPS::TNodeProp prop, QString &reason) const override;
	bool isFileReadOnly() const override;
	bool setNodeProp(const std::vector<quint32> &nodes, NLSCENEPROPS::TNodeProp prop, const NLSCENEPROPS::CPropValue &value, const SInteraction &interaction,
	    QString &error) override;
	bool resetNodeProp(const std::vector<quint32> &nodes, NLSCENEPROPS::TNodeProp prop, QString &error) override;
	bool resetNodeProps(const std::vector<quint32> &nodes, const std::vector<NLSCENEPROPS::TNodeProp> &props, QString &error) override;
	/// CDocument::checkNodePropEdit: the checks of the edit itself
	bool nodePropEditChanges(const std::vector<quint32> &nodes, NLSCENEPROPS::TNodeProp prop, const NLSCENEPROPS::CPropValue *value, QString &reason,
	    bool *keepsStored = nullptr) const override;
	std::vector<NLMTLDOC::SNodePropProblem> nodePropProblems(quint32 node) const override;
	QString nodePropNote(quint32 node, NLSCENEPROPS::TNodeProp prop) const override;
	QString nodePropConsequence(quint32 node, NLSCENEPROPS::TNodeProp prop) const override;
	/// CDocument::canRenameSceneNode, checkSceneNodeRename, renameSceneNode, sceneNodeNameEdited, sceneNodeNameNotes
	bool canRenameNode(quint32 node, QString &reason) const override;
	bool checkRenameNode(quint32 node, const QString &name, QString &reason, int *references = nullptr, QStringList *consequences = nullptr,
	    int *general = nullptr) const override;
	bool renameNode(quint32 node, const QString &name, QString &error, QStringList *consequences = nullptr) override;
	bool nodeNameEdited(quint32 node) const override;
	QStringList nodeNameNotes(quint32 node) const override;

private:
	CDocumentBindingDocument *m_Owner;
	/// The gestures of node property edits that run, each with the interaction of the document its edits merge into
	QHash<quint64, int> m_Gestures;
};

/// One CDocument as the window shows it.
class CDocumentBindingDocument : public IEditorDocument
{
	Q_OBJECT

public:
	CDocumentBindingDocument(NLMTLDOC::CSession *session, NLMTLDOC::CDocument *document, QObject *parent = nullptr);
	~CDocumentBindingDocument() override;

	NLMTLDOC::CDocument *document() const { return m_Document; }
	NLMTLDOC::CSession *docSession() const { return m_Session; }
	CDocumentEditTarget *target(NLMTLDOC::TNodeId node);

	QString path() const override;
	IMaterialList *materials() override { return m_List; }
	IEditorScene *scene() override { return m_Scene; }
	QUndoStack *undoStack() override;
	bool canSave(QString &reason) const override;
	bool save(QString &error) override;
	bool overwrite(QString &error) override;
	bool revert(QString &error) override;
	bool isChangedOnDisk() const override;
	QString overwriteConsequence() const override;
	bool overwriteWithoutCopy() const override;
	bool isWritableAgain() const override;
	QString readOnlyFile() const override { return m_ReadOnlyFile; }
	STextureFolderNotice textureFolderNotice() const override;
	QString structureError() const override;
	void checkDisk() override;
	std::vector<SPreviewNode> previewNodes() const override;
	std::vector<SViewHelper> previewHelpers() const override;
	std::vector<quint32> previewHiddenHelpers() const override;
	std::vector<SPreviewZone> previewZones() const override;
	bool hasPreviewZones() const override;
	const NL3D::CTileBank *landscapeBank() const override;
	QString landscapeProblem() const override;
	QString landscapeBankFile() const override;
	std::vector<SPreviewCaster> zoneCasters() const override;
	std::map<std::string, std::string> zoneCasterTextureFiles(QStringList &missing) const override;
	std::vector<SPreviewParticleSystem> previewParticles() const override;
	SDependencies viewDependencies() const override;
	std::vector<NLMTLDOC::SParticleFileNote> dependenciesChanged(const QStringList &changed, const QStringList &vanished) override;
	/// dependenciesChanged after the session listed its folders again; folders: the texture folders were read again, so that any
	/// texture may be found otherwise (every one is looked up again and what reads one found otherwise is told as changed).
	std::vector<NLMTLDOC::SParticleFileNote> texturesLookedUpAgain(const QStringList &changed, const QStringList &vanished, bool folders);
	NL3D::CAnimation *buildNodeAnimation(quint32 node) const override;
	QString loadSummary() const override;
	QString shownAtText() const override;
	bool canShowFrame0(QString *why = nullptr) const override;
	bool showsFrame0() const override;
	bool setShowFrame0(bool on, QString &error) override;
	QVector<SLoadMessage> loadMessages() const override;
	QStringList saveNotes() const override;
	QStringList saveWarnings() const override;
	QStringList saveFileNotes() const override;
	void setThumbnailSource(const std::function<bool(uint width, uint height, std::vector<uint8> &rgb, QString &why)> &source) override;
	QString thumbnailNote() const override;
	quint64 contentRevision() const override { return m_ContentRevision; }
	SStorageState storageState() const override;
	bool setStorageInFile(bool inFile, QString &error) override;
	void setViewLightmaps(bool on, const QString &unavailable) override;

private:
	void onMaterialChanged(const NLMTLDOC::SMaterialChange &change);
	void onStructureChanged();
	void onShapesRebuilt(const QList<int> &shapes);
	void onReverted();
	/// The shape the view shows for a water shape: made again from the material's parameters, with
	/// the editor's preview textures; NULL with the reason when the parameters give none.
	NLMISC::CSmartPtr<NL3D::IShape> waterShape(int shape) const;

	friend class CDocumentEditTarget;
	friend class CDocumentBindingScene;
	friend class CDocumentMaterialList;

	NLMTLDOC::CSession *m_Session;
	QPointer<NLMTLDOC::CDocument> m_Document;
	CDocumentMaterialList *m_List;
	CDocumentBindingScene *m_Scene;
	/// What the view shows of the LightMap materials (setViewLightmaps).
	bool m_ViewLightmaps = false;
	QString m_ViewLightmapsUnavailable;
	std::map<NLMTLDOC::TNodeId, std::unique_ptr<CDocumentEditTarget>> m_Targets;
	bool m_ChangedOnDisk = false;
	bool m_WritableAgain = false;
	QString m_ReadOnlyFile;
	/// NLMTLDOC::CDocument::structureError as the window was last told of it (diskStateChanged)
	QString m_StructureError;
	quint64 m_ContentRevision = 1;

	struct SWaterView
	{
		uint32 MaterialRevision = 0;
		uint32 ShapeRevision = 0;
		NLMISC::CSmartPtr<NL3D::IShape> Shape;
		QString Error;
	};
	/// The view's water shapes by shape index, made again when the material or the shape changes.
	mutable std::map<int, SWaterView> m_Water;
	/// The view's copy of a flare, its textures as the path rules find them
	struct SFlareView
	{
		NLMISC::CSmartPtr<NL3D::IShape> Shape;
		uint32 ShapeRevision = 0;
	};
	mutable std::map<int, SFlareView> m_Flares;
	NLMISC::CSmartPtr<NL3D::IShape> flareShape(int shape) const;
	/// The view's particle system of each file the particle systems of the document read (viewport/particle_preview.h), by the
	/// file, made again when the document reads the file again; what the view does not show of it as the game does, and the
	/// messages of the Messages tab about it.
	struct SParticleView
	{
		bool Made = false;
		uint32 Revision = 0;
		NLMISC::CSmartPtr<NL3D::IShape> Shape;
		QStringList Notes;
		QVector<SLoadMessage> Messages;
		QStringList TextureFiles;
	};
	mutable std::map<QString, SParticleView> m_ParticleViews;
	const SParticleView &particleView(const NLMTLDOC::SDocParticleSystem &system) const;
	/// The texture files a material reads, as the path rules find them now (every texture set of a multi bitmap, the faces of
	/// a cube), and for a texture they find no file of the files that would be it if they appeared (missingTextureFiles); and
	/// the files each read when viewDependencies was last asked, so that the materials of a file that is gone are known.
	QStringList materialTextureFiles(NLMTLDOC::TNodeId id) const;
	/// The files a texture the path rules find no file of would be if one appeared: its name, and its stem with each extension
	/// the rules try (png, tga, dds, jpg), in each texture folder of the project (CAssetPaths::findTexture searches them so). The
	/// folder of its authored path is not among them.
	QStringList missingTextureFiles(const std::string &authored) const;
	struct SMaterialFiles
	{
		uint32 Revision = 0;
		QStringList Files;
	};
	/// (found again for a material whose revision changed: an edit, not each time the view builds materials)
	mutable QHash<NLMTLDOC::TNodeId, SMaterialFiles> m_MaterialFiles;
	/// The texture files of a flare of the document, as the path rules find them.
	QStringList flareTextureFiles(int shape) const;
	/// Per material, how many times a texture file it reads changed on disk: its sample is drawn again (SMaterialEntry::Revision).
	QHash<NLMTLDOC::TNodeId, quint64> m_DiskRevisions;
};

/**
 * The models of a CSession for the window. Opening goes through the session (the probe child, then
 * the load); a document is handed to the window once it is loaded. A revert (CDocument::startRevert)
 * tells its progress and its failure as an open does (loadProgress, loadFailed); a model whose revert
 * failed is no open document any more, and opening it again opens it as a model that failed to open.
 */
class CDocumentSessionBinding : public IDocumentSession
{
	Q_OBJECT

public:
	/// The session is not owned; it is initialised by the caller (CSession::init).
	explicit CDocumentSessionBinding(NLMTLDOC::CSession *session, QObject *parent = nullptr);
	~CDocumentSessionBinding() override;

	NLMTLDOC::CSession *docSession() const { return m_Session; }

	void open(const QString &path) override;
	bool isLoading(const QString &path) const override;
	IEditorDocument *document(const QString &path) const override;
	QList<IEditorDocument *> documents() const override;
	void close(const QString &path) override;
	QList<NLMTLUI::STextureFolder> textureFolders(const QString &modelPath) const override;
	STextureFolderNotes textureFolderNotes() const override;
	void refreshTextureFolders() override;
	int textureLookupFolderCount() const override;
	QString textureBrowseBase() const override;
	void setPreferredStorage(bool inFile) override;

private:
	CDocumentBindingDocument *wrap(NLMTLDOC::CDocument *document);
	/// The wrapper of an open model; NULL for one whose revert failed.
	CDocumentBindingDocument *shown(const QString &path) const;
	static QString key(const QString &path);

	NLMTLDOC::CSession *m_Session;
	QMap<QString, CDocumentBindingDocument *> m_Documents;
	/// The documents whose running load is watched (connected once).
	QSet<NLMTLDOC::CDocument *> m_Watched;
};

#endif // NL_MATERIAL_EDITOR_DOCUMENT_BINDING_H
