/**
 * \file i_node.h
 * \brief INode
 * \date 2012-08-22 19:45GMT
 * \author Jan Boon (Kaetemi)
 * INode
 */

/*
 * Copyright (C) 2012  by authors
 *
 * This file is part of RYZOM CORE PIPELINE.
 * RYZOM CORE PIPELINE is free software: you can redistribute it
 * and/or modify it under the terms of the GNU Affero General Public
 * License as published by the Free Software Foundation, either
 * version 3 of the License, or (at your option) any later version.
 *
 * RYZOM CORE PIPELINE is distributed in the hope that it will be
 * useful, but WITHOUT ANY WARRANTY; without even the implied warranty
 * of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU Affero General Public License for more details.
 *
 * You should have received a copy of the GNU Affero General Public
 * License along with RYZOM CORE PIPELINE.  If not, see
 * <http://www.gnu.org/licenses/>.
 */

#ifndef PIPELINE_I_NODE_H
#define PIPELINE_I_NODE_H
#include <nel/misc/types_nl.h>

// STL includes

// NeL includes

// Project includes
#include "reference_target.h"

namespace PIPELINE {
namespace MAX {
namespace BUILTIN {

/**
 * \brief INode
 * \date 2012-08-22 19:45GMT
 * \author Jan Boon (Kaetemi)
 * INode
 */
class INode : public CReferenceTarget
{
public:
	INode(CScene *scene);
	virtual ~INode() NL_OVERRIDE;

	// class desc
	static const ucstring DisplayName;
	static const char *InternalName;
	static const char *InternalNameUnknown;
	static const NLMISC::CClassId ClassId;
	static const TSClassId SuperClassId;

	// inherited
	virtual void parse(uint16 version, uint filter = 0) NL_OVERRIDE;
	virtual void clean() NL_OVERRIDE;
	virtual void build(uint16 version, uint filter = 0) NL_OVERRIDE;
	virtual void disown() NL_OVERRIDE;
	virtual void init() NL_OVERRIDE;
	virtual bool inherits(const NLMISC::CClassId classId) const NL_OVERRIDE;
	virtual const ISceneClassDesc *classDesc() const NL_OVERRIDE;
	virtual void toStringLocal(std::ostream &ostream, const std::string &pad = "", uint filter = 0) const NL_OVERRIDE;

	// node interface
	virtual INode *parent();
	virtual void setParent(INode *node);
	virtual void addChild(INode *node);
	virtual void removeChild(INode *node); // does not delete
	virtual const ucstring &userName() const;
	/// The first child named userName, the case of the letters aside, in the order of children(); NULL when none is
	INode *find(const ucstring &userName) const;
	/// The children named userName, the case of the letters aside (the modelling program's lookup by name ignores it),
	/// in the order of children(). Several of them is a mistake of the file for whoever looks a node up by its name:
	/// which one the modelling program finds is in nothing the file stores, so the caller reports it and takes none.
	void findChildren(const ucstring &userName, std::vector<INode *> &found) const;

	// dump
	void dumpNodes(std::ostream &ostream, const std::string &pad = "") const;

	// read access
	/// The children that are linked to this node by the parent tag, in the order they were linked: a load links them in
	/// the order the file stores the nodes, which is the order the modelling program has them in after it loads the file
	inline const std::vector<NLMISC::CRefPtr<INode> > &children() const { return m_Children; }

protected:
	// inherited
	virtual IStorageObject *createChunkById(uint16 id, bool container) NL_OVERRIDE;

protected:
	std::vector<NLMISC::CRefPtr<INode> > m_Children;

}; /* class INode */

typedef CSceneClassDesc<INode> CNodeClassDesc;
extern const CNodeClassDesc NodeClassDesc;
typedef CSuperClassDesc<INode> CNodeSuperClassDesc;
extern const CNodeSuperClassDesc NodeSuperClassDesc;

} /* namespace BUILTIN */
} /* namespace MAX */
} /* namespace PIPELINE */

#endif /* #ifndef PIPELINE_I_NODE_H */

/* end of file */
