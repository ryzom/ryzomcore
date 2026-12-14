/**
 * \file ut_mtled_doc_commands.test.cpp
 * \brief The document model on a backend in memory: the tree, every command's do, undo and redo,
 * the merging rules, the contents of the macro commands, the refusals, the structural commands, the
 * clean state across saves and undo, what is rebuilt, revert.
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

#include <nel/3d/material.h>
#include <nel/3d/texture_file.h>

#include <algorithm>

#include "doc/commands.h"
#include "doc/document.h"
#include "doc/param_diff.h"
#include "doc/session.h"

#include "../../../nel_material/material_build.h"
#include "../../../nel_material/material_logic.h"

#include "doc_test_util.h"
#include "fake_backend.h"

using namespace NLMTL;
using namespace NLMTLDOC;
using namespace MTLEDTEST;

namespace {

class CUTMtledDocCommands : public testing::Test
{
protected:
	CUTMtledDocCommands()
	    : m_Project("doc_commands")
	    , m_Fake(nullptr)
	    , m_Doc(nullptr)
	{
	}

	void SetUp() override
	{
		ASSERT_TRUE(m_Project.initSession(m_Session));
		m_Fake = new CFakeBackend();
		m_Doc = m_Session.openWithBackend(QString::fromStdString(m_Project.graphics() + "/fake.model"), std::unique_ptr<IBackend>(m_Fake));
		ASSERT_TRUE(m_Doc);
		ASSERT_TRUE(m_Doc->isLoaded()) << m_Doc->lastMessage().toStdString();
		QObject::connect(m_Doc, &CDocument::materialChanged, [this](const SMaterialChange &c) { m_Changes.push_back(c); });
		for (TNodeId id = 1; id <= CFakeBackend::NodeCount; ++id)
			m_Loaded[id] = *m_Doc->node(id);
	}

	QUndoStack *stack() const { return m_Doc->undoStack(); }
	const CMaterialParams &params(TNodeId id) const { return m_Doc->node(id)->params(); }

	/// The tree equals the loaded one
	void expectLoaded()
	{
		for (TNodeId id = 1; id <= CFakeBackend::NodeCount; ++id)
		{
			const CMaterialNode *n = m_Doc->node(id);
			ASSERT_TRUE(n) << id;
			QString difference;
			EXPECT_TRUE(m_Loaded[id].sameContent(*n, &difference)) << difference.toStdString();
		}
		EXPECT_EQ((size_t)CFakeBackend::NodeCount, m_Doc->nodeIds().size());
	}

	CScratchProject m_Project;
	CSession m_Session;
	CFakeBackend *m_Fake;
	CDocument *m_Doc;
	std::vector<SMaterialChange> m_Changes;
	std::map<TNodeId, CMaterialNode> m_Loaded;
};

std::vector<CParamKey> keysOf(const std::vector<CParamChange> &changes)
{
	std::vector<CParamKey> keys;
	for (size_t i = 0; i < changes.size(); ++i)
		keys.push_back(changes[i].Key);
	std::sort(keys.begin(), keys.end());
	keys.erase(std::unique(keys.begin(), keys.end()), keys.end());
	return keys;
}

std::vector<CParamKey> keysOf(const SParamsDiff &diff)
{
	std::vector<CParamKey> keys;
	for (size_t i = 0; i < diff.Edits.size(); ++i)
		keys.push_back(diff.Edits[i].Key);
	std::sort(keys.begin(), keys.end());
	return keys;
}

const CParamsCommand *lastParams(QUndoStack *stack)
{
	return dynamic_cast<const CParamsCommand *>(stack->command(stack->index() - 1));
}

} // namespace

TEST_F(CUTMtledDocCommands, TheTree)
{
	EXPECT_EQ(6u, m_Doc->topLevel().size());
	const CMaterialNode *multi = m_Doc->node(CFakeBackend::NodeMulti);
	ASSERT_TRUE(multi);
	EXPECT_EQ(NodeMultiSub, multi->kind());
	ASSERT_EQ(2u, multi->subSlots().size());
	EXPECT_EQ((TNodeId)CFakeBackend::NodeSubA, multi->subSlots()[0].Child);
	std::vector<TNodeId> parents = m_Doc->parents(CFakeBackend::NodeSubB);
	ASSERT_EQ(1u, parents.size());
	EXPECT_EQ((TNodeId)CFakeBackend::NodeMulti, parents[0]);
	QString reason;
	EXPECT_TRUE(m_Doc->canEdit(CFakeBackend::NodeWood));
	EXPECT_FALSE(m_Doc->canEdit(CFakeBackend::NodeMulti, &reason));
	EXPECT_FALSE(reason.isEmpty());
	EXPECT_FALSE(m_Doc->canEdit(CFakeBackend::NodeStandard, &reason));
	EXPECT_FALSE(m_Doc->canEdit(99, &reason));
	// Places and the shapes that use a node
	std::vector<SMaterialPlace> places = m_Doc->places(CFakeBackend::NodeSubB);
	ASSERT_EQ(1u, places.size());
	EXPECT_EQ(SMaterialPlace(4, 1), places[0]);
	std::vector<int> using4 = m_Doc->shapesUsing(CFakeBackend::NodeMulti);
	ASSERT_EQ(1u, using4.size());
	EXPECT_EQ(4, using4[0]);
	EXPECT_TRUE(m_Doc->places(CFakeBackend::NodeMulti).empty());
	EXPECT_FALSE(m_Doc->isDirty());
	EXPECT_EQ(0, stack()->count());
}

TEST_F(CUTMtledDocCommands, SetParam)
{
	const uint32 revision = m_Doc->node(CFakeBackend::NodeWood)->revision();
	ASSERT_TRUE(m_Doc->setParam(CFakeBackend::NodeWood, CParamKey(P_bTwoSided), CParamValue::fromBool(true)));
	EXPECT_TRUE(params(CFakeBackend::NodeWood).bTwoSided);
	EXPECT_EQ(1, stack()->count());
	EXPECT_TRUE(m_Doc->isDirty());
	ASSERT_EQ(1u, m_Changes.size());
	EXPECT_EQ((TNodeId)CFakeBackend::NodeWood, m_Changes[0].Node);
	ASSERT_EQ(1u, m_Changes[0].Keys.size());
	EXPECT_EQ(CParamKey(P_bTwoSided), m_Changes[0].Keys[0]);
	EXPECT_EQ((uint32)RebuildMaterial, m_Changes[0].Rebuild);
	EXPECT_GT(m_Doc->node(CFakeBackend::NodeWood)->revision(), revision);
	stack()->undo();
	EXPECT_FALSE(params(CFakeBackend::NodeWood).bTwoSided);
	EXPECT_EQ(2u, m_Changes.size());
	EXPECT_FALSE(m_Doc->isDirty());
	stack()->redo();
	EXPECT_TRUE(params(CFakeBackend::NodeWood).bTwoSided);
	// The same value again: no command
	ASSERT_TRUE(m_Doc->setParam(CFakeBackend::NodeWood, CParamKey(P_bTwoSided), CParamValue::fromBool(true)));
	EXPECT_EQ(1, stack()->count());
	stack()->undo();
	expectLoaded();
}

TEST_F(CUTMtledDocCommands, SetTexmapFieldsAndSeveralParameters)
{
	const CParamKey file(textureParam(0), TexFieldFile);
	ASSERT_TRUE(m_Doc->setParam(CFakeBackend::NodeWood, file, CParamValue::fromString("oak.png")));
	EXPECT_EQ("oak.png", params(CFakeBackend::NodeWood).Slots[0].File);
	std::vector<CParamChange> changes;
	changes.push_back(CParamChange(CParamKey(textureParam(0), TexFieldUOffset), CParamValue::fromFloat(0.25f)));
	changes.push_back(CParamChange(CParamKey(textureParam(0), TexFieldWrapU), CParamValue::fromBool(false)));
	changes.push_back(CParamChange(CParamKey(P_fZBias), CParamValue::fromFloat(-0.5f)));
	ASSERT_TRUE(m_Doc->setParams(CFakeBackend::NodeWood, changes));
	EXPECT_EQ(2, stack()->count());
	const CParamsCommand *last = lastParams(stack());
	ASSERT_TRUE(last);
	EXPECT_EQ(3u, last->diff().Edits.size());
	EXPECT_EQ(0.25f, params(CFakeBackend::NodeWood).Slots[0].UOffset);
	EXPECT_FALSE(params(CFakeBackend::NodeWood).Slots[0].WrapU);
	stack()->undo();
	EXPECT_EQ(0.f, params(CFakeBackend::NodeWood).Slots[0].UOffset);
	EXPECT_TRUE(params(CFakeBackend::NodeWood).Slots[0].WrapU);
	EXPECT_EQ("oak.png", params(CFakeBackend::NodeWood).Slots[0].File);
	stack()->undo();
	expectLoaded();
	stack()->redo();
	stack()->redo();
	EXPECT_EQ(-0.5f, params(CFakeBackend::NodeWood).fZBias);
}

TEST_F(CUTMtledDocCommands, MergingRules)
{
	const CParamKey key(P_pOpacity);
	const float start = params(CFakeBackend::NodeWood).pOpacity;
	// One gesture: one command with the first old and the last new value
	const int drag = m_Doc->newInteraction();
	ASSERT_TRUE(m_Doc->setParam(CFakeBackend::NodeWood, key, CParamValue::fromFloat(0.9f), drag));
	ASSERT_TRUE(m_Doc->setParam(CFakeBackend::NodeWood, key, CParamValue::fromFloat(0.8f), drag));
	ASSERT_TRUE(m_Doc->setParam(CFakeBackend::NodeWood, CParamKey(P_bTwoSided), CParamValue::fromBool(true), drag));
	ASSERT_TRUE(m_Doc->setParam(CFakeBackend::NodeWood, key, CParamValue::fromFloat(0.7f), drag));
	EXPECT_EQ(1, stack()->count());
	const CParamsCommand *merged = lastParams(stack());
	ASSERT_TRUE(merged);
	ASSERT_EQ(2u, merged->diff().Edits.size());
	stack()->undo();
	EXPECT_EQ(start, params(CFakeBackend::NodeWood).pOpacity);
	EXPECT_FALSE(params(CFakeBackend::NodeWood).bTwoSided);
	stack()->redo();
	EXPECT_EQ(0.7f, params(CFakeBackend::NodeWood).pOpacity);

	// Another gesture, no interaction, another node: separate commands
	const int other = m_Doc->newInteraction();
	ASSERT_TRUE(m_Doc->setParam(CFakeBackend::NodeWood, key, CParamValue::fromFloat(0.6f), other));
	EXPECT_EQ(2, stack()->count());
	ASSERT_TRUE(m_Doc->setParam(CFakeBackend::NodeWood, key, CParamValue::fromFloat(0.5f), 0));
	ASSERT_TRUE(m_Doc->setParam(CFakeBackend::NodeWood, key, CParamValue::fromFloat(0.4f), 0));
	EXPECT_EQ(4, stack()->count());
	ASSERT_TRUE(m_Doc->setParam(CFakeBackend::NodeStone, key, CParamValue::fromFloat(0.4f), other));
	EXPECT_EQ(5, stack()->count());

	// A gesture that comes back to its start (a cancelled drag) leaves no command
	const int cancelled = m_Doc->newInteraction();
	ASSERT_TRUE(m_Doc->setParam(CFakeBackend::NodeGlass, key, CParamValue::fromFloat(0.1f), cancelled));
	EXPECT_EQ(6, stack()->count());
	ASSERT_TRUE(m_Doc->setParam(CFakeBackend::NodeGlass, key, CParamValue::fromFloat(0.5f), cancelled));
	EXPECT_EQ(5, stack()->count());
	EXPECT_EQ(0.5f, params(CFakeBackend::NodeGlass).pOpacity);

	// No merge into the command a save made clean
	ASSERT_EQ(SaveOk, m_Doc->save());
	const int afterSave = m_Doc->newInteraction();
	ASSERT_TRUE(m_Doc->setParam(CFakeBackend::NodeStone, key, CParamValue::fromFloat(0.3f), afterSave));
	ASSERT_TRUE(m_Doc->setParam(CFakeBackend::NodeStone, key, CParamValue::fromFloat(0.2f), afterSave));
	EXPECT_EQ(6, stack()->count());
	stack()->undo();
	EXPECT_FALSE(m_Doc->isDirty());

	// A track edit merges with its gesture too
	const int keys = m_Doc->newInteraction();
	CParamTrack track;
	track.Keys.push_back(CTrackKey(0, 0.f));
	track.Keys.push_back(CTrackKey(4800, 1.f));
	ASSERT_TRUE(m_Doc->setTrack(CFakeBackend::NodeWood, 0, TexMatUOffset, track, keys));
	track.Keys[1].Value = 2.f;
	ASSERT_TRUE(m_Doc->setTrack(CFakeBackend::NodeWood, 0, TexMatUOffset, track, keys));
	EXPECT_EQ(6, stack()->count());
	EXPECT_EQ(2.f, params(CFakeBackend::NodeWood).Slots[0].Tracks[TexMatUOffset].Keys[1].Value);
}

TEST_F(CUTMtledDocCommands, ShaderTypeIsOneCommandWithTheDerivedFlags)
{
	const CMaterialParams before = params(CFakeBackend::NodeWood);
	ASSERT_TRUE(m_Doc->setShaderType(CFakeBackend::NodeWood, ShaderLightMap));
	EXPECT_EQ(1, stack()->count());
	const CParamsCommand *command = lastParams(stack());
	ASSERT_TRUE(dynamic_cast<const CParamMacroCommand *>(command));
	EXPECT_EQ(keysOf(shaderTypeChanges(before, ShaderLightMap)), keysOf(command->diff()));
	EXPECT_TRUE(params(CFakeBackend::NodeWood).bLightMap);
	EXPECT_FALSE(params(CFakeBackend::NodeWood).bNormalShader);
	ASSERT_FALSE(m_Changes.empty());
	EXPECT_TRUE((m_Changes.back().Rebuild & RebuildShape) != 0);
	// Setting iShaderType as a parameter is the same command
	ASSERT_TRUE(m_Doc->setParam(CFakeBackend::NodeWood, CParamKey(P_iShaderType), CParamValue::fromInt(ShaderSpecular)));
	EXPECT_TRUE(dynamic_cast<const CParamMacroCommand *>(lastParams(stack())));
	EXPECT_TRUE(params(CFakeBackend::NodeWood).bSpecular);
	EXPECT_FALSE(params(CFakeBackend::NodeWood).bLightMap);
	stack()->undo();
	stack()->undo();
	expectLoaded();
	// The derived flags are never set alone
	QString error;
	EXPECT_FALSE(m_Doc->setParam(CFakeBackend::NodeWood, CParamKey(P_bWater), CParamValue::fromBool(true), 0, &error));
	EXPECT_FALSE(error.isEmpty());
	EXPECT_FALSE(m_Doc->setShaderType(CFakeBackend::NodeWood, 9, &error));
	EXPECT_EQ(0, stack()->index());
}

TEST_F(CUTMtledDocCommands, TheWaterShaderClearsTheFlagsItDisablesInTheSameStep)
{
	ASSERT_TRUE(m_Doc->setParam(CFakeBackend::NodeWood, CParamKey(P_bAlphaTest), CParamValue::fromBool(true)));
	ASSERT_TRUE(m_Doc->setParam(CFakeBackend::NodeWood, CParamKey(P_bUnlighted), CParamValue::fromBool(true)));
	ASSERT_TRUE(m_Doc->setParam(CFakeBackend::NodeWood, CParamKey(P_bStainedGlassWindow), CParamValue::fromBool(true)));
	const int before = stack()->count();
	ASSERT_TRUE(m_Doc->setShaderType(CFakeBackend::NodeWood, ShaderWater));
	EXPECT_EQ(before + 1, stack()->count()) << "one undo step";
	EXPECT_TRUE(params(CFakeBackend::NodeWood).bWater);
	EXPECT_FALSE(params(CFakeBackend::NodeWood).bAlphaTest);
	EXPECT_FALSE(params(CFakeBackend::NodeWood).bUnlighted);
	EXPECT_FALSE(params(CFakeBackend::NodeWood).bStainedGlassWindow);
	// and their controls are disabled
	const CEnableState enable = enableState(params(CFakeBackend::NodeWood));
	EXPECT_FALSE(enable.Enabled[P_bAlphaTest]);
	EXPECT_FALSE(enable.Enabled[P_bUnlighted]);
	EXPECT_FALSE(enable.Enabled[P_bStainedGlassWindow]);
	EXPECT_FALSE(enable.Enabled[P_bForceZWrite]);
	EXPECT_FALSE(enable.Enabled[P_bForceNoZWrite]);
	stack()->undo();
	EXPECT_FALSE(params(CFakeBackend::NodeWood).bWater);
	EXPECT_TRUE(params(CFakeBackend::NodeWood).bAlphaTest);
	EXPECT_TRUE(params(CFakeBackend::NodeWood).bUnlighted);
	EXPECT_TRUE(params(CFakeBackend::NodeWood).bStainedGlassWindow);
}

TEST_F(CUTMtledDocCommands, PresetsAreOneCommand)
{
	// A new material blends One, One: "Setup Blend" changes both factors, "Setup Additive" then too
	CMaterialParams before = params(CFakeBackend::NodeWood);
	ASSERT_TRUE(m_Doc->applyAlphaPreset(CFakeBackend::NodeWood, AlphaPresetBlend));
	ASSERT_EQ(1, stack()->count());
	EXPECT_EQ(keysOf(alphaPresetChanges(before, AlphaPresetBlend)), keysOf(lastParams(stack())->diff()));
	EXPECT_EQ(2u, lastParams(stack())->diff().Edits.size());
	before = params(CFakeBackend::NodeWood);
	ASSERT_TRUE(m_Doc->applyAlphaPreset(CFakeBackend::NodeWood, AlphaPresetAdditive));
	ASSERT_EQ(2, stack()->count());
	EXPECT_EQ(keysOf(alphaPresetChanges(before, AlphaPresetAdditive)), keysOf(lastParams(stack())->diff()));
	EXPECT_TRUE(dynamic_cast<const CParamMacroCommand *>(lastParams(stack())));

	before = params(CFakeBackend::NodeWood);
	ASSERT_TRUE(m_Doc->applyStagePreset(CFakeBackend::NodeWood, StagePresetBlendTwoTextures));
	std::vector<CParamChange> expected = stagePresetChanges(before, StagePresetBlendTwoTextures);
	expected.push_back(CParamChange(CParamKey(P_iShader), CParamValue::fromInt(StagePresetBlendTwoTextures)));
	EXPECT_EQ(keysOf(expected), keysOf(lastParams(stack())->diff()));
	EXPECT_EQ((sint32)StagePresetBlendTwoTextures, params(CFakeBackend::NodeWood).iShader);
	// Choosing the drop-down item is the preset
	ASSERT_TRUE(m_Doc->setParam(CFakeBackend::NodeWood, CParamKey(P_iShader), CParamValue::fromInt(StagePresetSingleTexture)));
	EXPECT_EQ(4, stack()->count());
	stack()->undo();
	stack()->undo();
	stack()->undo();
	stack()->undo();
	expectLoaded();
}

TEST_F(CUTMtledDocCommands, TexmapKind)
{
	CParamTrack track;
	track.Keys.push_back(CTrackKey(0, 1.f));
	ASSERT_TRUE(m_Doc->setTrack(CFakeBackend::NodeWood, 0, TexMatVOffset, track));
	ASSERT_TRUE(m_Doc->setParam(CFakeBackend::NodeWood, CParamKey(textureParam(0), TexFieldUTiling), CParamValue::fromFloat(2.f)));
	// A multi bitmap made from a bitmap takes its file first
	ASSERT_TRUE(m_Doc->setTexMapKind(CFakeBackend::NodeWood, 0, TexMapMultiBitmap));
	EXPECT_EQ(TexMapMultiBitmap, params(CFakeBackend::NodeWood).Slots[0].Kind);
	EXPECT_EQ("wood.png", params(CFakeBackend::NodeWood).Slots[0].MultiFiles[0]);
	EXPECT_EQ(2.f, params(CFakeBackend::NodeWood).Slots[0].UTiling);
	// Clearing resets every texmap field and removes the tracks; the slot flags stay
	const bool enabled = params(CFakeBackend::NodeWood).Slots[0].Enabled;
	ASSERT_TRUE(m_Doc->setParam(CFakeBackend::NodeWood, CParamKey(textureParam(0), TexFieldKind), CParamValue::fromInt(TexMapNone)));
	const CTextureSlot &slot = params(CFakeBackend::NodeWood).Slots[0];
	EXPECT_EQ(TexMapNone, slot.Kind);
	EXPECT_TRUE(slot.File.empty());
	EXPECT_EQ(1.f, slot.UTiling);
	EXPECT_TRUE(slot.Tracks[TexMatVOffset].empty());
	EXPECT_EQ(enabled, slot.Enabled);
	EXPECT_TRUE(dynamic_cast<const CParamMacroCommand *>(lastParams(stack())));
	stack()->undo();
	EXPECT_EQ(TexMapMultiBitmap, params(CFakeBackend::NodeWood).Slots[0].Kind);
	EXPECT_EQ(1u, params(CFakeBackend::NodeWood).Slots[0].Tracks[TexMatVOffset].Keys.size());
	stack()->undo();
	stack()->undo();
	stack()->undo();
	expectLoaded();
	QString error;
	EXPECT_FALSE(m_Doc->setTexMapKind(CFakeBackend::NodeWood, 0, TexMapUnsupported, &error));
	EXPECT_FALSE(m_Doc->setTexMapKind(CFakeBackend::NodeWood, 8, TexMapBitmap, &error));
}

TEST_F(CUTMtledDocCommands, Tracks)
{
	CParamTrack track;
	track.Keys.push_back(CTrackKey(0, 0.f));
	track.Keys.push_back(CTrackKey(16000, 1.f));
	ASSERT_TRUE(m_Doc->setTrack(CFakeBackend::NodeStone, 2, TexMatWAngle, track));
	EXPECT_EQ(track, params(CFakeBackend::NodeStone).Slots[2].Tracks[TexMatWAngle]);
	ASSERT_FALSE(m_Changes.empty());
	EXPECT_EQ(1u, m_Changes.back().Tracks.size());
	EXPECT_TRUE((m_Changes.back().Rebuild & RebuildAnimation) != 0);
	stack()->undo();
	EXPECT_TRUE(params(CFakeBackend::NodeStone).Slots[2].Tracks[TexMatWAngle].empty());
	stack()->redo();
	EXPECT_EQ(track, params(CFakeBackend::NodeStone).Slots[2].Tracks[TexMatWAngle]);
	// Keys out of time order and other interpolations are refused
	QString error;
	CParamTrack bad = track;
	std::swap(bad.Keys[0], bad.Keys[1]);
	EXPECT_FALSE(m_Doc->setTrack(CFakeBackend::NodeStone, 2, TexMatWAngle, bad, 0, &error));
	bad = track;
	bad.Interpolation = CParamTrack::Bezier;
	EXPECT_FALSE(m_Doc->setTrack(CFakeBackend::NodeStone, 2, TexMatWAngle, bad, 0, &error));
	EXPECT_EQ(1, stack()->count());
}

TEST_F(CUTMtledDocCommands, Rename)
{
	ASSERT_TRUE(m_Doc->rename(CFakeBackend::NodeWood, "Oak"));
	EXPECT_EQ(QString("Oak"), m_Doc->node(CFakeBackend::NodeWood)->name());
	EXPECT_EQ("Oak", params(CFakeBackend::NodeWood).Name);
	ASSERT_FALSE(m_Changes.empty());
	EXPECT_TRUE(m_Changes.back().NameChanged);
	ASSERT_TRUE(m_Doc->rename(CFakeBackend::NodeMulti, "Parts"));
	EXPECT_EQ(QString("Parts"), m_Doc->node(CFakeBackend::NodeMulti)->name());
	stack()->undo();
	stack()->undo();
	expectLoaded();
	QString error;
	EXPECT_FALSE(m_Doc->rename(CFakeBackend::NodeWood, QString(), &error));
	// the backend's rule decides the name: this one binds its materials by reference (as a .max file does), so a name
	// another material has, or one in another letter case, will do
	ASSERT_TRUE(m_Doc->rename(CFakeBackend::NodeWood, "Stone", &error)) << error.toStdString();
	ASSERT_TRUE(m_Doc->rename(CFakeBackend::NodeWood, "stone", &error)) << error.toStdString();
	EXPECT_EQ(QString("stone"), m_Doc->node(CFakeBackend::NodeWood)->name());
}

TEST_F(CUTMtledDocCommands, Refusals)
{
	QString error;
	// Wrong value type, outside the item list, outside the range
	EXPECT_FALSE(m_Doc->setParam(CFakeBackend::NodeWood, CParamKey(P_bTwoSided), CParamValue::fromString("yes"), 0, &error));
	EXPECT_FALSE(m_Doc->setParam(CFakeBackend::NodeWood, CParamKey(P_iBlendSrcFunc), CParamValue::fromInt(99), 0, &error));
	EXPECT_FALSE(error.isEmpty());
	EXPECT_FALSE(m_Doc->setParam(CFakeBackend::NodeWood, CParamKey(P_pOpacity), CParamValue::fromFloat(2.f), 0, &error));
	// A value NeL stops on: an RGB operand on an alpha argument
	EXPECT_FALSE(m_Doc->setParam(CFakeBackend::NodeWood, CParamKey(stageParam(0, StageAlphaArg0Operand)), CParamValue::fromInt(1), 0, &error));
	EXPECT_NE(-1, error.indexOf("alpha"));
	// A texmap parameter has no scalar value; a read-only field
	EXPECT_FALSE(m_Doc->setParam(CFakeBackend::NodeWood, CParamKey(textureParam(0)), CParamValue::fromInt(1), 0, &error));
	EXPECT_FALSE(m_Doc->setParam(CFakeBackend::NodeWood, CParamKey(textureParam(0), TexFieldClassName), CParamValue::fromString("x"), 0, &error));
	// Materials that are not edited
	EXPECT_FALSE(m_Doc->setParam(CFakeBackend::NodeStandard, CParamKey(P_bTwoSided), CParamValue::fromBool(true), 0, &error));
	EXPECT_FALSE(m_Doc->setParam(CFakeBackend::NodeMulti, CParamKey(P_bTwoSided), CParamValue::fromBool(true), 0, &error));
	EXPECT_EQ(0, stack()->count());
	expectLoaded();
}

TEST_F(CUTMtledDocCommands, StructuralCommands)
{
	int structure = 0;
	QObject::connect(m_Doc, &CDocument::structureChanged, [&structure]() { ++structure; });
	// Insert
	TNodeId added = m_Doc->addSubMaterial(CFakeBackend::NodeMulti, 1, "SubC");
	ASSERT_NE(NoNode, added);
	EXPECT_GT(added, (TNodeId)CFakeBackend::NodeCount);
	ASSERT_EQ(3u, m_Doc->node(CFakeBackend::NodeMulti)->subSlots().size());
	EXPECT_EQ(added, m_Doc->node(CFakeBackend::NodeMulti)->subSlots()[1].Child);
	EXPECT_EQ(2, m_Doc->node(CFakeBackend::NodeMulti)->subSlots()[1].Slot);
	EXPECT_EQ(QString("SubC"), m_Doc->node(added)->name());
	stack()->undo();
	EXPECT_FALSE(m_Doc->node(added));
	stack()->redo();
	ASSERT_TRUE(m_Doc->node(added));
	stack()->undo();
	// Remove: the node leaves the document, the command keeps it
	ASSERT_TRUE(m_Doc->removeSubMaterial(CFakeBackend::NodeMulti, 0));
	EXPECT_FALSE(m_Doc->node(CFakeBackend::NodeSubA));
	EXPECT_EQ(1u, m_Doc->node(CFakeBackend::NodeMulti)->subSlots().size());
	stack()->undo();
	expectLoaded();
	// Move: the slots keep their numbers, the materials move
	ASSERT_TRUE(m_Doc->moveSubMaterial(CFakeBackend::NodeMulti, 0, 1));
	EXPECT_EQ((TNodeId)CFakeBackend::NodeSubB, m_Doc->node(CFakeBackend::NodeMulti)->subSlots()[0].Child);
	EXPECT_EQ(0, m_Doc->node(CFakeBackend::NodeMulti)->subSlots()[0].Slot);
	stack()->undo();
	// New top-level material
	TNodeId fresh = m_Doc->newMaterial("Fresh");
	ASSERT_NE(NoNode, fresh);
	EXPECT_EQ(fresh, m_Doc->topLevel().back());
	EXPECT_EQ(newMaterialParams("Fresh"), params(fresh));
	stack()->undo();
	EXPECT_FALSE(m_Doc->node(fresh));
	// Convert a Standard material
	ASSERT_TRUE(m_Doc->convertStandard(CFakeBackend::NodeStandard));
	EXPECT_EQ(NodeNel, m_Doc->node(CFakeBackend::NodeStandard)->kind());
	EXPECT_TRUE(m_Doc->canEdit(CFakeBackend::NodeStandard));
	stack()->undo();
	expectLoaded();
	EXPECT_GE(structure, 10);
	// Ids are never given twice
	TNodeId again = m_Doc->newMaterial("Again");
	EXPECT_GT(again, fresh);
	QString error;
	EXPECT_EQ(NoNode, m_Doc->addSubMaterial(CFakeBackend::NodeWood, 0, "X", &error));
	EXPECT_FALSE(m_Doc->removeSubMaterial(CFakeBackend::NodeMulti, 5, &error));
}

TEST_F(CUTMtledDocCommands, CleanStateFollowsTheStack)
{
	std::vector<bool> dirty;
	QObject::connect(m_Doc, &CDocument::dirtyChanged, [&dirty](bool d) { dirty.push_back(d); });
	EXPECT_EQ(SaveNothingToDo, m_Doc->save());
	ASSERT_TRUE(m_Doc->setParam(CFakeBackend::NodeWood, CParamKey(P_bTwoSided), CParamValue::fromBool(true)));
	EXPECT_TRUE(m_Doc->isDirty());
	ASSERT_EQ(SaveOk, m_Doc->save());
	EXPECT_EQ(1u, m_Fake->Saves);
	EXPECT_FALSE(m_Doc->isDirty());
	EXPECT_TRUE(m_Doc->changesSinceLoad().empty());
	// Undoing past the save makes it dirty again, redoing clean
	stack()->undo();
	EXPECT_TRUE(m_Doc->isDirty());
	EXPECT_EQ(1u, m_Doc->changesSinceLoad().size());
	stack()->redo();
	EXPECT_FALSE(m_Doc->isDirty());
	// Another branch after an undo: the saved state cannot be reached again by undo or redo
	stack()->undo();
	ASSERT_TRUE(m_Doc->setParam(CFakeBackend::NodeWood, CParamKey(P_bUnlighted), CParamValue::fromBool(true)));
	EXPECT_TRUE(m_Doc->isDirty());
	stack()->undo();
	EXPECT_TRUE(m_Doc->isDirty());
	stack()->redo();
	// A failed save leaves it dirty
	m_Fake->FailNextSave = "disk full";
	QString error;
	EXPECT_EQ(SaveFailed, m_Doc->save(SaveIfUnchangedOnDisk, &error));
	EXPECT_EQ(QString("disk full"), error);
	EXPECT_TRUE(m_Doc->isDirty());
	ASSERT_EQ(SaveOk, m_Doc->save());
	EXPECT_FALSE(m_Doc->isDirty());
	ASSERT_GE(dirty.size(), 6u);
	EXPECT_TRUE(dirty.front());
	EXPECT_FALSE(dirty.back());
}

TEST_F(CUTMtledDocCommands, ChangesSinceLoad)
{
	ASSERT_TRUE(m_Doc->setParam(CFakeBackend::NodeWood, CParamKey(P_cAmbient), CParamValue::fromColor(CColorF(1.f, 0.f, 0.f))));
	CParamTrack track;
	track.Keys.push_back(CTrackKey(0, 1.f));
	ASSERT_TRUE(m_Doc->setTrack(CFakeBackend::NodeWood, 1, TexMatUTiling, track));
	ASSERT_TRUE(m_Doc->rename(CFakeBackend::NodeStone, "Rock"));
	TNodeId fresh = m_Doc->newMaterial("Fresh");
	std::vector<SNodeChanges> changes = m_Doc->changesSinceLoad();
	ASSERT_EQ(3u, changes.size());
	EXPECT_EQ((TNodeId)CFakeBackend::NodeWood, changes[0].Node);
	ASSERT_EQ(1u, changes[0].Keys.size());
	EXPECT_EQ(CParamKey(P_cAmbient), changes[0].Keys[0]);
	ASSERT_EQ(1u, changes[0].Tracks.size());
	EXPECT_EQ(STrackRef(1, TexMatUTiling), changes[0].Tracks[0]);
	EXPECT_FALSE(changes[0].NameChanged);
	EXPECT_TRUE(changes[1].NameChanged);
	EXPECT_TRUE(changes[1].Keys.empty());
	EXPECT_EQ(fresh, changes[2].Node);
	EXPECT_TRUE(changes[2].StructureChanged);
	EXPECT_TRUE(changes[2].Keys.empty());
	// A removed node is listed as a change of structure
	stack()->undo();
	ASSERT_TRUE(m_Doc->removeSubMaterial(CFakeBackend::NodeMulti, 1));
	changes = m_Doc->changesSinceLoad();
	bool removed = false, multi = false;
	for (size_t i = 0; i < changes.size(); ++i)
	{
		removed = removed || (changes[i].Node == (TNodeId)CFakeBackend::NodeSubB && changes[i].StructureChanged);
		multi = multi || (changes[i].Node == (TNodeId)CFakeBackend::NodeMulti && changes[i].StructureChanged);
	}
	EXPECT_TRUE(removed);
	EXPECT_TRUE(multi);
	EXPECT_EQ(QString("Wood"), m_Doc->node(CFakeBackend::NodeWood)->name());
	ASSERT_TRUE(m_Doc->loadedParams(CFakeBackend::NodeWood));
	EXPECT_EQ(m_Loaded[CFakeBackend::NodeWood].params(), *m_Doc->loadedParams(CFakeBackend::NodeWood));
}

TEST_F(CUTMtledDocCommands, WhatIsRebuilt)
{
	QList<int> rebuilt;
	QObject::connect(m_Doc, &CDocument::shapesRebuilt, [&rebuilt](const QList<int> &shapes) { rebuilt = shapes; });
	// A colour: the material only
	ASSERT_TRUE(m_Doc->setParam(CFakeBackend::NodeSubA, CParamKey(P_cDiffuse), CParamValue::fromColor(CColorF(0.f, 1.f, 0.f))));
	EXPECT_EQ((uint32)RebuildMaterial, m_Changes.back().Rebuild);
	EXPECT_FALSE(m_Doc->rebuildPending());
	// The vertex colour flag: the shapes of the node, from the event loop or at once
	const uint32 revision = m_Doc->shapes()[4].Revision;
	ASSERT_TRUE(m_Doc->setParam(CFakeBackend::NodeSubA, CParamKey(P_bColorVertex), CParamValue::fromBool(true)));
	EXPECT_TRUE((m_Changes.back().Rebuild & RebuildShape) != 0);
	EXPECT_TRUE(m_Doc->rebuildPending());
	ASSERT_TRUE(m_Doc->flushRebuild());
	EXPECT_FALSE(m_Doc->rebuildPending());
	EXPECT_EQ(1u, m_Fake->Rebuilds);
	ASSERT_EQ(1u, m_Fake->LastRebuildNodes.size());
	EXPECT_EQ((TNodeId)CFakeBackend::NodeSubA, m_Fake->LastRebuildNodes[0]);
	ASSERT_EQ(1, rebuilt.size());
	EXPECT_EQ(4, rebuilt[0]);
	EXPECT_EQ(revision + 1, m_Doc->shapes()[4].Revision);
	// The undo rebuilds too, from the event loop
	stack()->undo();
	EXPECT_TRUE(m_Doc->rebuildPending());
	EXPECT_TRUE(waitFor([this]() { return !m_Doc->rebuildPending(); }, 60000));
	EXPECT_EQ(2u, m_Fake->Rebuilds);
	// Every change of a water material rebuilds its shape; a map channel, a crop
	ASSERT_TRUE(m_Doc->setParam(CFakeBackend::NodeWater, CParamKey(P_fWaterFresnelBias), CParamValue::fromFloat(0.5f)));
	EXPECT_TRUE((m_Changes.back().Rebuild & RebuildShape) != 0);
	ASSERT_TRUE(m_Doc->setParam(CFakeBackend::NodeWood, CParamKey(textureParam(0), TexFieldMapChannel), CParamValue::fromInt(2)));
	EXPECT_TRUE((m_Changes.back().Rebuild & RebuildShape) != 0);
	ASSERT_TRUE(m_Doc->setParam(CFakeBackend::NodeWood, CParamKey(textureParam(0), TexFieldCropU), CParamValue::fromFloat(0.5f)));
	EXPECT_TRUE((m_Changes.back().Rebuild & RebuildShape) != 0);
	ASSERT_TRUE(m_Doc->flushRebuild());
	EXPECT_EQ(3u, m_Fake->Rebuilds);
	EXPECT_EQ(2u, m_Fake->LastRebuildNodes.size());
}

TEST_F(CUTMtledDocCommands, ARebuildThatWouldWaitIsQueued)
{
	// The shared build is held by a load in another thread (the fake's BuildBusy): the edit, its undo step
	// and the material change are there at once, the shapes stay as they are, and the rebuild runs when a
	// load ends
	QList<int> rebuilt;
	QObject::connect(m_Doc, &CDocument::shapesRebuilt, [&rebuilt](const QList<int> &shapes) { rebuilt = shapes; });
	int failures = 0;
	QObject::connect(m_Doc, &CDocument::rebuildFailed, [&failures]() { ++failures; });
	const uint32 revision = m_Doc->shapes()[4].Revision;
	const NLMISC::CSmartPtr<NL3D::IShape> before = m_Doc->shapes()[4].Shape;
	m_Fake->BuildBusy = true;
	const int steps = stack()->count();
	ASSERT_TRUE(m_Doc->setParam(CFakeBackend::NodeSubA, CParamKey(P_bColorVertex), CParamValue::fromBool(true)));
	EXPECT_EQ(steps + 1, stack()->count());
	EXPECT_TRUE(params(CFakeBackend::NodeSubA).bColorVertex);
	QString error;
	EXPECT_FALSE(m_Doc->flushRebuild(&error));
	EXPECT_TRUE(error.contains("held")) << error.toStdString();
	EXPECT_TRUE(m_Doc->rebuildQueued());
	EXPECT_TRUE(m_Doc->rebuildPending());
	EXPECT_EQ(0u, m_Fake->Rebuilds);
	EXPECT_EQ(0, failures);
	EXPECT_TRUE(rebuilt.isEmpty());
	EXPECT_EQ(revision, m_Doc->shapes()[4].Revision);
	EXPECT_TRUE(before == m_Doc->shapes()[4].Shape);
	// another edit while it waits joins the queue; the event loop turns and builds nothing
	ASSERT_TRUE(m_Doc->setParam(CFakeBackend::NodeWood, CParamKey(textureParam(0), TexFieldMapChannel), CParamValue::fromInt(2)));
	EXPECT_FALSE(waitFor([this]() { return m_Fake->Rebuilds > 0; }, 200));
	EXPECT_TRUE(m_Doc->rebuildQueued());
	// a load ends: the queued rebuild runs from the event loop, every waiting node at once
	m_Fake->BuildBusy = false;
	m_Session.sharedBuildReleased();
	EXPECT_TRUE(waitFor([this]() { return !m_Doc->rebuildPending(); }, 60000));
	EXPECT_FALSE(m_Doc->rebuildQueued());
	EXPECT_EQ(1u, m_Fake->Rebuilds);
	EXPECT_EQ(2u, m_Fake->LastRebuildNodes.size());
	EXPECT_EQ(revision + 1, m_Doc->shapes()[4].Revision);
	EXPECT_EQ(0, failures);
}

TEST_F(CUTMtledDocCommands, ClosingWithAQueuedRebuild)
{
	m_Fake->BuildBusy = true;
	ASSERT_TRUE(m_Doc->setParam(CFakeBackend::NodeSubA, CParamKey(P_bColorVertex), CParamValue::fromBool(true)));
	m_Doc->flushRebuild();
	ASSERT_TRUE(m_Doc->rebuildQueued());
	m_Session.close(m_Doc);
	m_Doc = nullptr;
	// a load that ends then finds nothing to run
	m_Session.sharedBuildReleased();
	EXPECT_TRUE(m_Session.documents().empty());
	EXPECT_FALSE(waitFor([]() { return false; }, 50));
}

TEST_F(CUTMtledDocCommands, BuildMaterial)
{
	NL3D::CMaterial material;
	QString error;
	// The texture does not resolve: an empty name for the view, a problem on the node
	ASSERT_TRUE(m_Doc->buildMaterial(CFakeBackend::NodeWood, TexturesForPreview, material, &error)) << error.toStdString();
	NL3D::CTextureFile *tex = dynamic_cast<NL3D::CTextureFile *>(material.getTexture(0));
	ASSERT_TRUE(tex);
	EXPECT_TRUE(tex->getFileName().empty());
	bool textureProblem = false;
	const std::vector<SProblem> &problems = m_Doc->node(CFakeBackend::NodeWood)->problems();
	for (size_t i = 0; i < problems.size(); ++i)
		textureProblem = textureProblem || (problems[i].Source == ProblemTexture && problems[i].Severity == SeverityError && problems[i].HasKey);
	EXPECT_TRUE(textureProblem);
	// The exporters' bare names
	ASSERT_TRUE(m_Doc->buildMaterial(CFakeBackend::NodeWood, TexturesAsExported, material, &error));
	tex = dynamic_cast<NL3D::CTextureFile *>(material.getTexture(0));
	ASSERT_TRUE(tex);
	EXPECT_EQ("wood.png", tex->getFileName());
	// The texture appears: the next change of the node finds it
	m_Project.write("textures/wood.png", "png");
	m_Session.forgetListings();
	ASSERT_TRUE(m_Doc->setParam(CFakeBackend::NodeWood, CParamKey(textureParam(0), TexFieldFile), CParamValue::fromString("textures/wood.png")));
	ASSERT_TRUE(m_Doc->buildMaterial(CFakeBackend::NodeWood, TexturesForPreview, material, &error));
	tex = dynamic_cast<NL3D::CTextureFile *>(material.getTexture(0));
	ASSERT_TRUE(tex);
	EXPECT_NE(std::string::npos, tex->getFileName().find("textures/wood.png")) << tex->getFileName();
	for (size_t i = 0; i < m_Doc->node(CFakeBackend::NodeWood)->problems().size(); ++i)
		EXPECT_NE(ProblemTexture, m_Doc->node(CFakeBackend::NodeWood)->problems()[i].Source);
	// A Multi/Sub-Object builds none, a Standard material its fixed one
	EXPECT_FALSE(m_Doc->buildMaterial(CFakeBackend::NodeMulti, TexturesAsExported, material, &error));
	ASSERT_TRUE(m_Doc->buildMaterial(CFakeBackend::NodeStandard, TexturesAsExported, material, &error));
	EXPECT_EQ(NLMISC::CRGBA(200, 100, 50), material.getDiffuse());
}

TEST_F(CUTMtledDocCommands, Revert)
{
	ASSERT_TRUE(m_Doc->setParam(CFakeBackend::NodeWood, CParamKey(P_bTwoSided), CParamValue::fromBool(true)));
	ASSERT_NE(NoNode, m_Doc->newMaterial("Fresh"));
	int reverted = 0;
	QObject::connect(m_Doc, &CDocument::reverted, [&reverted]() { ++reverted; });
	ASSERT_TRUE(m_Doc->revert());
	EXPECT_EQ(1, reverted);
	EXPECT_EQ(2u, m_Fake->Loads);
	EXPECT_EQ(0, stack()->count());
	EXPECT_FALSE(m_Doc->isDirty());
	expectLoaded();
}

// A track that starts at another value moves the placement of the export, which is the one at frame 0: the material
// is built again, and the shapes too where the placement is in their UVs
TEST(CUTMtledDocRebuild, ATrackThatStartsElsewhereMovesThePlacement)
{
	CMaterialParams before;
	before.Slots[0].Enabled = true;
	before.Slots[0].Kind = TexMapBitmap;
	before.Slots[0].File = "a.png";
	before.bExportTextureMatrix = true;
	before.Slots[0].Tracks[TexMatVOffset].Keys.push_back(CTrackKey(0, 0.f));
	before.Slots[0].Tracks[TexMatVOffset].Keys.push_back(CTrackKey(1600, 1.f));
	// a later key: the animation alone
	CMaterialParams later = before;
	later.Slots[0].Tracks[TexMatVOffset].Keys[1].Value = 2.f;
	EXPECT_EQ((uint32)RebuildAnimation, genericRebuild(before, later, diffParams(before, later)));
	// the key at frame 0: the texture matrix of the material starts there
	CMaterialParams start = before;
	start.Slots[0].Tracks[TexMatVOffset].Keys[0].Value = 0.5f;
	EXPECT_EQ((uint32)(RebuildAnimation | RebuildMaterial), genericRebuild(before, start, diffParams(before, start)));
	// without Export texture matrix the start is in the UVs of the mesh
	before.bExportTextureMatrix = false;
	later.bExportTextureMatrix = false;
	start.bExportTextureMatrix = false;
	EXPECT_EQ((uint32)RebuildAnimation, genericRebuild(before, later, diffParams(before, later)));
	EXPECT_EQ((uint32)(RebuildAnimation | RebuildMaterial | RebuildShape), genericRebuild(before, start, diffParams(before, start)));
	// a track that gets its first keys, or loses them: the coordinate goes from the value the slot stores to that
	// of the keys, or back
	CMaterialParams none = before;
	none.Slots[0].Tracks[TexMatVOffset] = CParamTrack();
	EXPECT_EQ((uint32)(RebuildAnimation | RebuildMaterial | RebuildShape), genericRebuild(none, before, diffParams(none, before)));
	EXPECT_EQ((uint32)(RebuildAnimation | RebuildMaterial | RebuildShape), genericRebuild(before, none, diffParams(before, none)));
}

namespace {

/// A material with a bitmap in each of its first two texture slots
CMaterialParams twoBitmaps()
{
	CMaterialParams params;
	for (uint s = 0; s < 2; ++s)
	{
		params.Slots[s].Enabled = true;
		params.Slots[s].Kind = TexMapBitmap;
		params.Slots[s].File = s ? "b.png" : "a.png";
		params.Slots[s].MapChannel = (sint)s + 1;
		params.Slots[s].Facts.MapHolder = MapHolderStandardToo;
	}
	return params;
}

bool has(const std::string &text, const char *part)
{
	return text.find(part) != std::string::npos;
}

} // namespace

// What the rows of a placement say beside their values: nothing where the export gives the texture the placement the
// rows show and nothing of it is animated, one remark for each case where it does not, and what becomes of an animation
TEST(CUTMtledDocPlacementNote, SaysWhereTheExportDoesNotFollowTheRows)
{
	// the rows that say it: the placement and the map channel, not the crop or the kind of the map
	EXPECT_TRUE(isPlacementRow(TexFieldUOffset));
	EXPECT_TRUE(isPlacementRow(TexFieldVTiling));
	EXPECT_TRUE(isPlacementRow(TexFieldWAngle));
	EXPECT_TRUE(isPlacementRow(TexFieldMapChannel));
	EXPECT_FALSE(isPlacementRow(TexFieldCropU));
	EXPECT_FALSE(isPlacementRow(TexFieldKind));

	// a placed map the Standard material holds too, on a map channel of its own: nothing to say
	CMaterialParams plain = twoBitmaps();
	plain.Slots[0].UTiling = 2.f;
	plain.Slots[1].WAngle = 1.f;
	EXPECT_EQ("", placementNote(plain, 0));
	EXPECT_EQ("", placementNote(plain, 1));
	EXPECT_EQ("", placementNote(plain, NumTextureSlots));

	// a map the texture slot alone holds, placed: exported as the rows show it, like any other, so nothing to say
	CMaterialParams own = twoBitmaps();
	own.Slots[0].Facts.MapHolder = MapHolderSlotAlone;
	own.Slots[0].WAngle = 3.14159f;
	EXPECT_EQ("", placementNote(own, 0));
	EXPECT_EQ("", placementNote(own, 1));

	// the second texture on the map channel of the first, placed otherwise: the object stores the coordinates once,
	// with the placement of the first. Not with a channel of its own, the same placement or the texture matrix exported
	CMaterialParams shared = twoBitmaps();
	shared.Slots[1].MapChannel = 1;
	shared.Slots[1].UTiling = 4.f;
	const std::string second = placementNote(shared, 1);
	EXPECT_TRUE(has(second, "it uses map channel 1, as Texture 1 before it does")) << second;
	EXPECT_TRUE(has(second, "placed as Texture 1")) << second;
	EXPECT_EQ("", placementNote(shared, 0));
	CMaterialParams sameAsFirst = shared;
	sameAsFirst.Slots[0].UTiling = 4.f;
	EXPECT_EQ("", placementNote(sameAsFirst, 1));
	CMaterialParams matrix = shared;
	matrix.bExportTextureMatrix = true;
	EXPECT_EQ("", placementNote(matrix, 1));
	CMaterialParams cropped = sameAsFirst;
	cropped.Slots[1].CropApply = true;
	cropped.Slots[1].CropW = 0.5f;
	EXPECT_TRUE(has(placementNote(cropped, 1), "The placement and crop of this texture are not exported")) << placementNote(cropped, 1);

	// a setting of the placement the export does not read: said with the setting; a slot that gives no texture with
	// coordinates of the mesh says nothing
	CMaterialParams unread = twoBitmaps();
	unread.Slots[0].Facts.UnreadPlacement = "U mirror";
	EXPECT_EQ(placementNote(unread, 0), "The file sets U mirror for this map, which is not exported: the texture is exported on its map channel with its offset, "
	                                    "tiling and angles alone, as the 3ds Max plugin exports it.");
	unread.Slots[0].Facts.UnreadPlacement.clear();
	unread.Slots[0].Facts.UnreadUnlikeReference = "real-world scale";
	EXPECT_TRUE(has(placementNote(unread, 0), "The file sets real-world scale for this map, which this export does not do")) << placementNote(unread, 0);
	EXPECT_TRUE(has(placementNote(unread, 0), "The 3ds Max plugin exports that setting, so its shapes differ.")) << placementNote(unread, 0);
	unread.Slots[0].Facts.UnreadUnlikeReference.clear();
	unread.Slots[0].Facts.UnreadNotKnown = "noise";
	EXPECT_TRUE(has(placementNote(unread, 0), "The file sets noise for this map, which is not exported:")) << placementNote(unread, 0);
	unread.Slots[0].TexGen = true;
	EXPECT_EQ("", placementNote(unread, 0));
	unread.Slots[0].TexGen = false;
	unread.Slots[0].Enabled = false;
	EXPECT_EQ("", placementNote(unread, 0));

	// an animated coordinate with a track (named from it, with the value its keys give at frame 0): frame 0 is in the
	// texture coordinates unless the texture matrix is exported, and the animation plays only with the texture matrix
	// and the switches of the nodes, which both cases name; a controller that is not read is said in both cases
	CMaterialParams animated = twoBitmaps();
	animated.Slots[0].Tracks[TexMatUOffset].Keys.push_back(CTrackKey(0, 0.5f));
	animated.Slots[0].Tracks[TexMatUOffset].Keys.push_back(CTrackKey(1600, 1.5f));
	const std::string still = placementNote(animated, 0);
	EXPECT_TRUE(has(still, "Animated in the file: U offset (Linear Float, 0.5 at frame 0).")) << still;
	EXPECT_TRUE(has(still, "the value at frame 0 into the texture coordinates")) << still;
	EXPECT_TRUE(has(still, "turn on Export texture matrix, and Export animated materials on the nodes that show the material")) << still;
	EXPECT_TRUE(has(still, "Allow automatic animation")) << still;
	animated.bExportTextureMatrix = true;
	const std::string moving = placementNote(animated, 0);
	EXPECT_TRUE(has(moving, "Animated in the file: U offset (Linear Float, 0.5 at frame 0).")) << moving;
	EXPECT_TRUE(has(moving, "The texture matrix of the material starts at the value at frame 0")) << moving;
	EXPECT_TRUE(has(moving, "on a node with Export animated materials")) << moving;
	EXPECT_FALSE(has(moving, "turn on Export texture matrix")) << moving;
	// (the Diffuse map of a Standard material, which has no texture matrix: no switch of its own to name)
	CMaterialParams standard = animated;
	standard.Kind = MaterialOther;
	standard.bExportTextureMatrix = false;
	const std::string standardNote = placementNote(standard, 0);
	EXPECT_TRUE(has(standardNote, "A Standard material has no texture matrix")) << standardNote;
	EXPECT_FALSE(has(standardNote, "turn on Export texture matrix")) << standardNote;
	// a turn about U or V with keys, which no track animates: in the texture coordinates or the texture matrix at
	// frame 0, with no switch to turn on
	CMaterialParams turned = twoBitmaps();
	turned.Slots[0].Facts.AnimatedRead = "U angle (Bezier Float, 0.25 at frame 0)";
	const std::string turn = placementNote(turned, 0);
	EXPECT_TRUE(has(turn, "Animated in the file: U angle (Bezier Float, 0.25 at frame 0). No export animates a turn about U or V")) << turn;
	EXPECT_TRUE(has(turn, "goes into the texture coordinates")) << turn;
	EXPECT_FALSE(has(turn, "Export texture matrix")) << turn;
	turned.bExportTextureMatrix = true;
	EXPECT_TRUE(has(placementNote(turned, 0), "goes into the texture matrix of the material")) << placementNote(turned, 0);
	animated.Slots[0].Facts.AnimatedNotRead = "U angle (TCB Float)";
	const std::string notRead = placementNote(animated, 0);
	EXPECT_TRUE(has(notRead, "Driven by a controller the export does not read: U angle (TCB Float).")) << notRead;

	// several remarks: one after the other
	CMaterialParams both = own;
	both.Slots[0].Facts.UnreadPlacement = "Environ mapping (screen)";
	both.Slots[0].Facts.AnimatedNotRead = "U angle (TCB Float)";
	const std::string two = placementNote(both, 0);
	EXPECT_TRUE(has(two, "The file sets Environ mapping (screen) for this map")) << two;
	EXPECT_TRUE(has(two, "Driven by a controller the export does not read: U angle (TCB Float).")) << two;
	EXPECT_NE(' ', two[two.size() - 1]);
}
