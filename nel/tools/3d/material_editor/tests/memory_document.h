/**
 * \file memory_document.h
 * \brief Documents held in memory: the implementation of the editing interfaces that the tests and
 * the --script mode use, and that the editor runs on while no loader is connected.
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

#ifndef NL_MATERIAL_EDITOR_MEMORY_DOCUMENT_H
#define NL_MATERIAL_EDITOR_MEMORY_DOCUMENT_H

#include "ui/edit_interfaces.h"
#include "viewport/preview_material.h"

#include <nel/pipeline/asset_paths.h>

#include <QHash>
#include <QMap>
#include <QPointer>
#include <QSet>

#include <functional>
#include <memory>

class CMemoryDocument;
class QUndoStack;

/// Whether a change of this key needs the shapes of the nodes using the material built again:
/// what changes the vertex format, the UVs or the shape class (texture slot enable, texgen, map
/// channel, placement and crop baked into the UVs, vertex colour and alpha, the shader type for
/// lightmap and water, the texture matrix export).
bool keyAffectsShapes(const NLMTL::CParamKey &key);

/// One request the panels made, recorded by CMemoryDocument for the tests.
struct SEditRequest
{
	enum TKind
	{
		KindEdit,
		KindPreset,
		KindTexture,
		KindSubMaterialEnabled
	};

	TKind Kind = KindEdit;
	TMaterialId Material = 0;
	NLMTL::CParamKey Key;
	NLMTL::CParamValue Value;
	SInteraction Interaction;
	TPresetKind Preset = PresetShaderType;
	sint32 PresetValue = 0;
	STextureChange Texture;
	int SubSlot = -1;
	bool SubEnabled = false;
};

/// The texture rules of a memory document: the project's (NLPIPELINE::CAssetPaths) when a graphics
/// folder is set, else an absolute authored path to a file that exists.
class CMemoryTextureResolver : public IPreviewTextureResolver
{
public:
	/// False with the reason when the folder is not a graphics folder.
	bool setGraphicsFolder(const QString &graphics, const QStringList &textureFolders, QString &error);
	bool hasGraphicsFolder() const { return m_Paths.valid(); }
	const NLPIPELINE::CAssetPaths &paths() const { return m_Paths; }

	bool resolvePreviewTexture(const std::string &authored, std::string &path, std::string &message) const NL_OVERRIDE;
	/// A miss reads the folders again once (a file made since they were listed) before it fails.
	STextureResolution resolve(const std::string &authored) const;
	/// The string a file is stored as: 'R:\graphics\...' inside the graphics folder, else the path.
	std::string authoredOf(const QString &absolutePath) const;

private:
	STextureResolution resolveOnce(const std::string &authored) const;

	/// The listings it caches are read again after a miss.
	mutable NLPIPELINE::CAssetPaths m_Paths;
};

class CMemoryEditTarget : public IMaterialEditTarget
{
	Q_OBJECT

public:
	CMemoryEditTarget(CMemoryDocument *document, TMaterialId id);

	TMaterialId materialId() const override { return m_Id; }
	QString title() const override;
	QString name() const override;
	bool canConvertToNel(QString &reason) const override;
	/// A top level material of another kind than a NeL Material (addMaterial) is the Standard material of this document
	bool isStandardMaterial() const override;
	const NLMTL::CMaterialParams &params() const override;
	QString readOnlyReason() const override;
	QString useText() const override;
	QStringList problems() const override;
	QVector<int> problemLevels() const override;
	STextureResolution resolveTexture(const std::string &authored) const override;
	bool canChangeTexture(uint slot, STextureChange::TKind kind, QString &reason) const override;
	void requestEdit(const NLMTL::CParamKey &key, const NLMTL::CParamValue &value, const SInteraction &interaction) override;
	void requestPreset(TPresetKind kind, sint32 value) override;
	void requestTextureChange(const STextureChange &change) override;

private:
	friend class CMemoryDocument;
	CMemoryDocument *m_Document;
	TMaterialId m_Id;
};

class CMemoryMaterialList : public IMaterialList
{
	Q_OBJECT

public:
	explicit CMemoryMaterialList(CMemoryDocument *document);

	QVector<TMaterialId> topLevel() const override;
	QVector<TMaterialId> allMaterials() const override;
	bool isOnNode(TMaterialId id) const override;
	QString useText(TMaterialId id) const override;
	bool entry(TMaterialId id, SMaterialEntry &out) const override;
	QVector<SSubMaterialSlot> subMaterials(TMaterialId multi) const override;
	bool canEditStructure(TMaterialId multi, QString &reason) const override;
	void requestSubMaterialEnabled(TMaterialId multi, int slot, bool enabled) override;
	IMaterialEditTarget *editTarget(TMaterialId id) override;
	bool previewMaterial(TMaterialId id, NL3D::CMaterial &material, QString &error) override;
	bool previewLightmapMaterial(TMaterialId id, NL3D::CMaterial &material, QString &error) override;

private:
	friend class CMemoryDocument;
	CMemoryDocument *m_Document;
};

/// The node tree of a memory document: a mesh node per node with a shape, the nodes added without one
/// (helpers, bones), the selection and the assignments (undo steps of the document).
class CMemoryScene : public IEditorScene
{
	Q_OBJECT

public:
	explicit CMemoryScene(CMemoryDocument *document);

	std::vector<quint32> topLevel() const override;
	std::vector<quint32> nodeIds() const override;
	const NLMTLDOC::SSceneNode *node(quint32 id) const override;
	std::vector<quint32> selectedNodes() const override { return m_Selection; }
	void selectNodes(const std::vector<quint32> &nodes, TMaterialId material = 0) override;
	TMaterialId currentMaterial() const override { return m_Current; }
	void setCurrentMaterial(TMaterialId id) override;
	bool canAssign(quint32 node, int primitive, TMaterialId material, QString &reason) const override;
	bool assign(const std::vector<quint32> &nodes, TMaterialId material, int primitive, QString &error) override;
	QVector<quint32> viewNodes(quint32 node, bool lods) const override;
	quint32 nodeOfViewNode(quint32 viewNode) const override;

	/// How many times canAssign was asked (the window keeps its answers per selection).
	int assignChecks() const { return m_AssignChecks; }

private:
	friend class CMemoryDocument;
	CMemoryDocument *m_Document;
	std::vector<quint32> m_Selection;
	TMaterialId m_Current = 0;
	mutable int m_AssignChecks = 0;
};

/**
 * A model in memory: materials (NeL, Standard, Multi/Sub-Object), nodes with shapes, an undo
 * stack whose commands merge per interaction, and a save that only marks the stack clean. Every
 * request of the panels is applied and recorded (requests()). The texture strings follow the
 * project's rules when a graphics folder is set.
 */
class CMemoryDocument : public IEditorDocument
{
	Q_OBJECT

public:
	explicit CMemoryDocument(const QString &path, QObject *parent = nullptr);
	~CMemoryDocument() override;

	// --- building the content
	/// A top level NeL Material (or another kind with params.Kind MaterialOther: Standard).
	TMaterialId addMaterial(const NLMTL::CMaterialParams &params);
	/// A top level Multi/Sub-Object holding the materials given, in slot order; stored ids from 1.
	TMaterialId addMultiSub(const QString &name, const QVector<NLMTL::CMaterialParams> &subMaterials);
	/// The sub-material ids of a Multi/Sub-Object.
	QVector<TMaterialId> subMaterialIds(TMaterialId multi) const;
	void setReadOnly(TMaterialId id, const QString &reason);
	void setProblem(TMaterialId id, const QString &problem);
	/// Problems of a material with their levels (TProblemLevel), shown before those its values give.
	void setLeveledProblems(TMaterialId id, const QStringList &problems, const QVector<int> &levels);
	/// The texture rules: a project's graphics folder (and its texture search paths).
	bool setGraphicsFolder(const QString &graphics, const QStringList &textureFolders, QString &error);
	const CMemoryTextureResolver &resolver() const { return m_Resolver; }
	/// A node showing a shape; materials maps each material index of the shape to a material. It is a mesh
	/// node of the scene too (at the top, or under parent), whose material is that one (or the
	/// Multi/Sub-Object its materials are the slots of).
	quint32 addNode(const QString &name, NL3D::IShape *shape, const NLMISC::CMatrix &matrix, const std::vector<TMaterialId> &materials, quint32 parent = 0);
	/// What the shape of a node is to the export (SPreviewNode::Role): the view's switch Exported / Everything shows it
	/// by this.
	void setNodeRole(quint32 node, NLMTLDOC::TShapeRole role) { m_Nodes[node].Node.Role = role; }
	/// A node of the scene that draws nothing (a helper, a bone, a light), under parent (0: the top).
	quint32 addSceneNode(const QString &name, NLMTLDOC::TSceneNodeKind kind, quint32 parent = 0);
	/// Why a node of the scene gives no shape (SSceneNode::Problem), as an import says it.
	void setSceneNodeProblem(quint32 node, const QString &problem) { m_SceneNodes[node].Problem = problem; }
	/// A node of the scene that is a PACS primitive the export does not write (SSceneNode::HelperProblem says why).
	void setSceneNodeHelperProblem(quint32 node, const QString &why)
	{
		m_SceneNodes[node].Export |= NLMTLDOC::ExportPacs;
		m_SceneNodes[node].HelperProblem = why;
	}
	/// A material no node uses, held by something else (the sample slots of the file).
	TMaterialId addHeldMaterial(const NLMTL::CMaterialParams &params, const QString &holder);
	/// The assignments refused with this reason (the backend cannot write them); empty takes them.
	void setAssignRefusal(const QString &reason) { m_AssignRefusal = reason; }
	CMemoryScene *memoryScene() const { return m_Scene; }
	/// Rebuilt shapes for a material whose edit affects them; by default the shapes stay.
	void setShapeRebuilder(const std::function<NL3D::IShape *(quint32 node)> &rebuilder) { m_Rebuilder = rebuilder; }

	// --- what the backends decide
	void setSaveRefusal(const QString &reason) { m_SaveRefusal = reason; }
	void setStructureEditable(bool editable) { m_StructureEditable = editable; }
	void setTextureKindChangeable(bool changeable) { m_KindChangeable = changeable; }
	/// What its load said (loadMessages), as a backend would give it.
	void setLoadMessages(const QVector<SLoadMessage> &messages) { m_LoadMessages = messages; }
	/// The file changed on disk (as a stat would find it at the next checkDisk).
	void simulateDiskChange(bool changed);

	// --- inspection
	const QVector<SEditRequest> &requests() const { return m_Requests; }
	void clearRequests() { m_Requests.clear(); }
	const NLMTL::CMaterialParams *params(TMaterialId id) const;
	/// The material of a name (the first of it), 0 when none.
	TMaterialId findMaterial(const QString &name) const;
	int saveCount() const { return m_SaveCount; }
	int revertCount() const { return m_RevertCount; }

	// --- IEditorDocument
	QString path() const override { return m_Path; }
	IMaterialList *materials() override { return m_List; }
	IEditorScene *scene() override { return m_Scene; }
	QUndoStack *undoStack() override { return m_UndoStack; }
	bool canSave(QString &reason) const override;
	bool save(QString &error) override;
	bool overwrite(QString &error) override;
	bool revert(QString &error) override;
	bool isChangedOnDisk() const override { return m_ChangedOnDisk; }
	void checkDisk() override;
	std::vector<SPreviewNode> previewNodes() const override;
	QVector<SLoadMessage> loadMessages() const override { return m_LoadMessages; }
	/// How many times previewNodes() was asked for (it copies every node).
	int previewNodesCalls() const { return m_PreviewNodesCalls; }

	// --- used by the commands and the targets
	struct SChange
	{
		NLMTL::CParamKey Key;
		NLMTL::CParamValue Old;
		NLMTL::CParamValue New;
	};
	/// Sets values on a material (no undo); announces them.
	void applyChanges(TMaterialId id, const QVector<SChange> &changes, bool forward);
	void record(const SEditRequest &request) { m_Requests.append(request); }
	/// Pushes the changes as one undo step (merging into the open step of the interaction).
	void pushChanges(TMaterialId id, const QString &text, const QVector<SChange> &changes, quint64 interaction);
	CMemoryTextureResolver &resolverRef() { return m_Resolver; }
	/// Sets the material of nodes (no undo); announces it.
	void applyAssignment(const QMap<quint32, TMaterialId> &materials);

private:
	friend class CMemoryEditTarget;
	friend class CMemoryMaterialList;
	friend class CMemoryScene;

	struct SMaterial
	{
		SMaterialEntry Entry;
		NLMTL::CMaterialParams Params;
		QVector<SSubMaterialSlot> Slots;
		QString ReadOnlyReason;
		QString Problem;
		QStringList LeveledProblems;
		QVector<int> Levels;
		std::unique_ptr<CMemoryEditTarget> Target;
	};

	struct SNode
	{
		SPreviewNode Node;
	};

	SMaterial *material(TMaterialId id);
	const SMaterial *material(TMaterialId id) const;
	TMaterialId newMaterial(const NLMTL::CMaterialParams &params, TMaterialId parent, int parentSlot);
	void bumpRevision(TMaterialId id);
	QVector<quint32> nodesUsing(TMaterialId id) const;
	QStringList materialProblems(TMaterialId id) const;

	QString m_Path;
	QVector<SLoadMessage> m_LoadMessages;
	CMemoryMaterialList *m_List;
	CMemoryScene *m_Scene;
	QUndoStack *m_UndoStack;
	QMap<quint32, NLMTLDOC::SSceneNode> m_SceneNodes;
	/// The materials the nodes had when they were added: one no node has any more left them (isOnNode).
	QSet<TMaterialId> m_FirstNodeMaterials;
	std::vector<quint32> m_SceneTop;
	QVector<TMaterialId> m_Held;
	QMap<TMaterialId, QString> m_Holders;
	QString m_AssignRefusal;
	CMemoryTextureResolver m_Resolver;
	QMap<TMaterialId, SMaterial *> m_Materials;
	QVector<TMaterialId> m_TopLevel;
	TMaterialId m_NextId = 1;
	QMap<quint32, SNode> m_Nodes;
	mutable int m_PreviewNodesCalls = 0;
	quint32 m_NextNode = 1;
	std::function<NL3D::IShape *(quint32)> m_Rebuilder;
	QVector<SEditRequest> m_Requests;
	QString m_SaveRefusal;
	bool m_StructureEditable = false;
	bool m_KindChangeable = true;
	bool m_ChangedOnDisk = false;
	bool m_DiskChangePending = false;
	int m_SaveCount = 0;
	int m_RevertCount = 0;
	int m_MapCounter = 0;
	/// The parameters as loaded, for revert.
	QMap<TMaterialId, NLMTL::CMaterialParams> m_Loaded;
};

/**
 * The session of the memory documents. A document is opened when one was prepared for its path
 * (addDocument); anything else goes to the fallback session (the loaders), or fails with the reason
 * that this build has no loader when there is none.
 */
class CMemorySession : public IDocumentSession
{
	Q_OBJECT

public:
	explicit CMemorySession(QObject *parent = nullptr);
	~CMemorySession() override;

	/// The document of its path; the session takes it. It is not open until open() is called.
	void addDocument(CMemoryDocument *document);
	/// Opening this path fails with this reason.
	void setLoadFailure(const QString &path, const QString &reason);
	void setTextureFolders(const QList<NLMTLUI::STextureFolder> &folders) { m_TextureFolders = folders; }
	void setTextureBrowseBase(const QString &base) { m_BrowseBase = base; }
	/// The message of a model without a prepared document and without a fallback.
	void setNoLoaderReason(const QString &reason) { m_NoLoader = reason; }
	/// The session of the models that were not prepared (not owned); its signals pass through.
	void setFallback(IDocumentSession *fallback);
	IDocumentSession *fallback() const { return m_Fallback; }

	void open(const QString &path) override;
	bool isLoading(const QString &path) const override;
	IEditorDocument *document(const QString &path) const override;
	QList<IEditorDocument *> documents() const override;
	void close(const QString &path) override;
	QList<NLMTLUI::STextureFolder> textureFolders(const QString &modelPath) const override;
	QString textureBrowseBase() const override { return m_BrowseBase; }

	/// A prepared document, open or not.
	CMemoryDocument *prepared(const QString &path) const;

private:
	static QString key(const QString &path);
	void finishOpen(const QString &path);

	QHash<QString, CMemoryDocument *> m_Prepared;
	QHash<QString, QString> m_Failures;
	QStringList m_Open;
	QStringList m_Loading;
	QList<NLMTLUI::STextureFolder> m_TextureFolders;
	QString m_BrowseBase;
	QString m_NoLoader;
	QPointer<IDocumentSession> m_Fallback;
};

/**
 * A document with a little of everything, for --script, the review pictures and the tests: a
 * textured stone, a blended glass, a water material, a Multi/Sub-Object of three, a Standard
 * material and a read-only one, on two spheres (the second split into two materials).
 */
CMemoryDocument *createDemoDocument(const QString &path, QObject *parent = nullptr);

#endif // NL_MATERIAL_EDITOR_MEMORY_DOCUMENT_H
