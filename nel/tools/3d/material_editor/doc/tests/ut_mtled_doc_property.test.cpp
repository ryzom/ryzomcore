/**
 * \file ut_mtled_doc_property.test.cpp
 * \brief The undo stack as a property: seeded random sequences of edits (parameters, texmap fields,
 * presets, shader types, texmap kinds, tracks, names, the structure; merged gestures and undos in
 * between); undoing all of them gives the loaded model field by field, redoing all of them the edited
 * one, and a save after undoing all of them writes the bytes of a save without edits. On the backend
 * in memory and on an assimp model with its sidecar.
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

#include <QUndoStack>

#include <gtest/gtest.h>

#include <map>
#include <random>

#include "doc/backend.h"
#include "doc/commands.h"
#include "doc/document.h"
#include "doc/session.h"
#include "doc/sidecar.h"

#include "../../../nel_material/material_logic.h"

#include "doc_test_util.h"
#include "fake_backend.h"

using namespace NLMTL;
using namespace NLMTLDOC;
using namespace MTLEDTEST;

namespace {

/// The model as compared: the top-level order and every node by id.
struct SModel
{
	std::vector<TNodeId> TopLevel;
	std::map<TNodeId, CMaterialNode> Nodes;

	static SModel of(const CDocument &doc)
	{
		SModel m;
		m.TopLevel = doc.topLevel();
		const std::vector<TNodeId> ids = doc.nodeIds();
		for (size_t i = 0; i < ids.size(); ++i)
			m.Nodes[ids[i]] = *doc.node(ids[i]);
		return m;
	}

	bool sameAs(const CDocument &doc, std::string &difference) const
	{
		if (TopLevel != doc.topLevel())
		{
			difference = "top-level order";
			return false;
		}
		if (Nodes.size() != doc.nodeIds().size())
		{
			difference = NLMISC::toString("%u nodes, the document has %u", (uint)Nodes.size(), (uint)doc.nodeIds().size());
			return false;
		}
		for (std::map<TNodeId, CMaterialNode>::const_iterator it = Nodes.begin(); it != Nodes.end(); ++it)
		{
			const CMaterialNode *n = doc.node(it->first);
			if (!n)
			{
				difference = NLMISC::toString("node %u missing", it->first);
				return false;
			}
			QString d;
			if (!it->second.sameContent(*n, &d))
			{
				difference = toUtf8(d);
				return false;
			}
		}
		return true;
	}
};

/// Random edits of a document
class CRandomEditor
{
public:
	CRandomEditor(CDocument *doc, uint32 seed, bool structural)
	    : m_Doc(doc)
	    , m_Random(seed)
	    , m_Structural(structural)
	    , m_LastNode(NoNode)
	    , m_LastInteraction(0)
	    , m_Names(0)
	    , Pushed(0)
	    , Refused(0)
	{
	}

	int pick(int n) { return n <= 1 ? 0 : std::uniform_int_distribution<int>(0, n - 1)(m_Random); }
	bool chance(int percent) { return pick(100) < percent; }

	TNodeId editableNode()
	{
		std::vector<TNodeId> ids = m_Doc->nodeIds();
		std::vector<TNodeId> editable;
		for (size_t i = 0; i < ids.size(); ++i)
			if (m_Doc->canEdit(ids[i]))
				editable.push_back(ids[i]);
		return editable.empty() ? NoNode : editable[pick((int)editable.size())];
	}

	float randomFloat(bool hasRange, float rmin, float rmax)
	{
		if (hasRange)
			return rmin + (rmax - rmin) * (float)pick(65) / 64.f;
		return (float)(pick(129) - 64) / 16.f;
	}

	CParamValue randomScalar(const CMaterialParams &params, const CParamInfo &info)
	{
		switch (info.Type)
		{
		case ParamBool:
			return CParamValue::fromBool(!getParam(params, info.Id).asBool());
		case ParamInt:
			if (info.isDropDown())
				return CParamValue::fromInt(1 + pick((int)info.Items.size()));
			if (info.HasRange)
				return CParamValue::fromInt((sint32)info.RangeMin + pick(std::min(16, (int)(info.RangeMax - info.RangeMin) + 1)));
			return CParamValue::fromInt(pick(10));
		case ParamFloat:
		case ParamPercent:
			return CParamValue::fromFloat(randomFloat(info.HasRange, info.RangeMin, info.RangeMax));
		case ParamColor:
			return CParamValue::fromColor(CColorF((float)pick(256) / 255.f, (float)pick(256) / 255.f, (float)pick(256) / 255.f));
		default:
			return CParamValue();
		}
	}

	int interactionFor(TNodeId id)
	{
		// A gesture on the same material continues now and then, else a committed value or a new gesture
		if (id == m_LastNode && m_LastInteraction != 0 && chance(40))
			return m_LastInteraction;
		m_LastNode = id;
		m_LastInteraction = chance(50) ? m_Doc->newInteraction() : 0;
		return m_LastInteraction;
	}

	void record(bool ok)
	{
		if (ok)
			++Pushed;
		else
			++Refused;
	}

	void step()
	{
		QUndoStack *stack = m_Doc->undoStack();
		if (stack->canUndo() && chance(8))
		{
			stack->undo();
			return;
		}
		if (stack->canRedo() && chance(4))
		{
			stack->redo();
			return;
		}
		const TNodeId id = editableNode();
		if (id == NoNode)
			return;
		const CMaterialParams &params = m_Doc->node(id)->params();
		const int what = pick(m_Structural ? 12 : 9);
		switch (what)
		{
		case 0:
		case 1:
		case 2: {
			// A script parameter
			const std::vector<CParamInfo> &rows = paramCatalogue();
			const CParamInfo &info = rows[pick((int)rows.size())];
			if (info.Type == ParamTexMap || !m_Doc->canEditParam(id, CParamKey(info.Id)) || info.Id == P_iShaderType || info.Id == P_iShader)
				return;
			record(m_Doc->setParam(id, CParamKey(info.Id), randomScalar(params, info), interactionFor(id)));
			break;
		}
		case 3: {
			// A texmap field
			const uint slot = (uint)pick(NumTextureSlots);
			static const TTexField fields[] = { TexFieldFile, TexFieldName, TexFieldMultiFile1, (TTexField)(TexFieldMultiFile1 + 3),
				TexFieldCubeFile1, TexFieldUOffset, TexFieldVOffset, TexFieldUTiling, TexFieldVTiling, TexFieldUAngle, TexFieldVAngle,
				TexFieldWAngle, TexFieldWrapU, TexFieldWrapV, TexFieldMapChannel, TexFieldCropApply, TexFieldCropU, TexFieldCropV,
				TexFieldCropW, TexFieldCropH };
			const TTexField field = fields[pick((int)(sizeof(fields) / sizeof(fields[0])))];
			const CTexFieldInfo &info = texFieldInfo(field);
			const CParamKey key(textureParam(slot), field);
			CParamValue value;
			if (info.Type == CParamValue::TypeString)
				value = CParamValue::fromString(NLMISC::toString("tex_%d.png", pick(5)));
			else if (info.Type == CParamValue::TypeBool)
				value = CParamValue::fromBool(!getValue(params, key).asBool());
			else if (info.Type == CParamValue::TypeInt)
				value = CParamValue::fromInt(1 + pick(4));
			else
				value = CParamValue::fromFloat(randomFloat(info.HasRange, info.RangeMin, info.RangeMax));
			record(m_Doc->setParam(id, key, value, interactionFor(id)));
			break;
		}
		case 4:
			record(m_Doc->setShaderType(id, 1 + pick(8)));
			break;
		case 5:
			record(m_Doc->applyAlphaPreset(id, (TAlphaPreset)pick(3)));
			break;
		case 6:
			record(m_Doc->applyStagePreset(id, 1 + pick(6)));
			break;
		case 7:
			record(m_Doc->setTexMapKind(id, (uint)pick(NumTextureSlots), (TTexMapKind)pick(4)));
			break;
		case 8: {
			CParamTrack track;
			const int keys = pick(4);
			sint32 time = 0;
			for (int k = 0; k < keys; ++k)
			{
				time += 160 * (1 + pick(30));
				track.Keys.push_back(CTrackKey(time, (float)(pick(33) - 16) / 8.f));
			}
			record(m_Doc->setTrack(id, (uint)pick(NumTextureSlots), (TTexMatCoord)pick(NumTexMatCoords), track, interactionFor(id)));
			break;
		}
		case 9:
			record(m_Doc->rename(id, QString("Name%1").arg(++m_Names)));
			break;
		case 10: {
			// The sub-materials of the Multi/Sub-Object
			const CMaterialNode *multi = m_Doc->node(CFakeBackend::NodeMulti);
			const int count = (int)multi->subSlots().size();
			const int op = pick(3);
			if (op == 0)
				record(m_Doc->addSubMaterial(CFakeBackend::NodeMulti, pick(count + 1), QString("Sub%1").arg(++m_Names)) != NoNode);
			else if (op == 1 && count > 1)
				record(m_Doc->removeSubMaterial(CFakeBackend::NodeMulti, pick(count)));
			else if (count > 1)
				record(m_Doc->moveSubMaterial(CFakeBackend::NodeMulti, pick(count), pick(count)));
			break;
		}
		case 11:
			if (chance(50))
				record(m_Doc->newMaterial(QString("New%1").arg(++m_Names)) != NoNode);
			else if (m_Doc->node(CFakeBackend::NodeStandard) && m_Doc->node(CFakeBackend::NodeStandard)->kind() == NodeStandard)
				record(m_Doc->convertStandard(CFakeBackend::NodeStandard));
			break;
		}
	}

private:
	CDocument *m_Doc;
	std::mt19937 m_Random;
	bool m_Structural;
	TNodeId m_LastNode;
	int m_LastInteraction;
	int m_Names;

public:
	uint Pushed;
	uint Refused;
};

/// The commands of the stack, for a failure message
std::string stackDump(QUndoStack *stack)
{
	std::string dump;
	for (int i = 0; i < stack->count(); ++i)
	{
		const QUndoCommand *c = stack->command(i);
		dump += NLMISC::toString("%s%d %s", i == stack->index() ? "> " : "  ", i, toUtf8(c->text()).c_str());
		if (const CParamsCommand *p = dynamic_cast<const CParamsCommand *>(c))
		{
			dump += NLMISC::toString(" [node %u]", p->node());
			for (size_t e = 0; e < p->diff().Edits.size(); ++e)
			{
				const SParamEdit &edit = p->diff().Edits[e];
				std::string name = paramInfo(edit.Key.Param).Name;
				if (edit.Key.isTexField())
					name += "." + texFieldInfo(edit.Key.Field).Name;
				dump += " " + name + ":" + edit.Old.toString() + ">" + edit.New.toString();
			}
		}
		dump += "\n";
	}
	return dump;
}

/// Runs sequences on one document; text gives the bytes a save writes.
template <class TText>
void runSequences(CDocument *doc, uint32 firstSeed, uint sequences, uint steps, bool structural, TText text)
{
	const SModel loaded = SModel::of(*doc);
	std::string nullEdit;
	ASSERT_TRUE(text(nullEdit));
	uint pushed = 0;
	for (uint s = 0; s < sequences; ++s)
	{
		const uint32 seed = firstSeed + s;
		SCOPED_TRACE(NLMISC::toString("seed %u", seed));
		CRandomEditor editor(doc, seed, structural);
		for (uint i = 0; i < steps; ++i)
			editor.step();
		pushed += editor.Pushed;
		// The edited model: every command of the sequence done (it may end on undos)
		QUndoStack *stack = doc->undoStack();
		while (stack->canRedo())
			stack->redo();
		const SModel edited = SModel::of(*doc);
		while (stack->canUndo())
			stack->undo();
		std::string difference;
		ASSERT_TRUE(loaded.sameAs(*doc, difference)) << "after undoing all: " << difference << "\n"
		                                             << stackDump(stack);
		EXPECT_FALSE(doc->isDirty());
		while (stack->canRedo())
			stack->redo();
		ASSERT_TRUE(edited.sameAs(*doc, difference)) << "after redoing all: " << difference << "\n"
		                                             << stackDump(stack);
		while (stack->canUndo())
			stack->undo();
		ASSERT_TRUE(loaded.sameAs(*doc, difference)) << "after undoing all again: " << difference << "\n"
		                                             << stackDump(stack);
		std::string saved;
		ASSERT_TRUE(text(saved));
		if (saved != nullEdit)
		{
			size_t at = 0;
			while (at < saved.size() && at < nullEdit.size() && saved[at] == nullEdit[at])
				++at;
			const size_t from = at > 200 ? at - 200 : 0;
			FAIL() << "the save after undoing all differs from a save without edits at byte " << at << ":\n"
			       << nullEdit.substr(from, 400) << "\n----\n"
			       << saved.substr(from, 400);
		}
	}
	// The sequences did edit
	EXPECT_GT(pushed, sequences * steps / 4);
}

} // namespace

TEST(CUTMtledDocProperty, RandomSequencesOnTheMemoryBackend)
{
	CScratchProject project("doc_property");
	CSession session;
	ASSERT_TRUE(project.initSession(session));
	// 400 sequences of 40 steps, 25 on each document
	for (uint d = 0; d < 16; ++d)
	{
		CDocument *doc = session.openWithBackend(QString::fromStdString(project.graphics() + NLMISC::toString("/fake%u.model", d)),
		    std::unique_ptr<IBackend>(new CFakeBackend()));
		ASSERT_TRUE(doc && doc->isLoaded());
		runSequences(doc, 1000 + d * 25, 25, 40, true, [doc](std::string &text) {
			QString error;
			bool ok = CFakeBackend::text(*doc, text, error);
			EXPECT_TRUE(ok) << error.toStdString();
			return ok;
		});
		session.close(doc);
		if (testing::Test::HasFatalFailure())
			return;
	}
}

#ifdef NL_MTLED_WITH_ASSIMP
TEST(CUTMtledDocProperty, RandomSequencesOnAnAssimpModel)
{
	CScratchProject project("doc_property_assimp");
	std::vector<int> meshMaterials;
	meshMaterials.push_back(0);
	meshMaterials.push_back(1);
	meshMaterials.push_back(2);
	const std::string model = project.write("props/model.gltf",
	    gltfText("{\"name\":\"A\",\"mesh\":0},{\"name\":\"B\",\"mesh\":1},{\"name\":\"C\",\"mesh\":2}",
	        "{\"name\":\"Bark\",\"pbrMetallicRoughness\":{\"baseColorFactor\":[0.4,0.3,0.2,1.0]}},{\"name\":\"Leaf\"},{\"name\":\"Moss\"}",
	        meshMaterials, "0,1,2"));
	CSession session;
	ASSERT_TRUE(project.initSession(session));
	CDocument *doc = session.open(QString::fromStdString(model), OpenBlocking);
	ASSERT_TRUE(doc && doc->isLoaded()) << (doc ? doc->lastMessage().toStdString() : std::string());
	const std::string sidecar = sidecarPathOf(model);
	// The bytes the backend writes, as the sidecar on disk; without an edit of a material that has no
	// entry, nothing is written (the model has no sidecar before)
	runSequences(doc, 5000, 40, 30, false, [doc, sidecar](std::string &text) {
		QString error;
		bool ok = doc->backend()->save(*doc, error);
		EXPECT_TRUE(ok) << error.toStdString();
		if (!NLMISC::CFile::fileExists(sidecar))
		{
			text = "(no sidecar)";
			return ok;
		}
		return ok && readFileBytes(sidecar, text);
	});
}
#endif
