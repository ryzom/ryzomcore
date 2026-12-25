// Ryzom - MMORPG Framework <http://dev.ryzom.com/projects/ryzom/>
// Copyright (C) 2010  Winch Gate Property Limited
//
// This source file has been modified by the following contributors:
// Copyright (C) 2020  Jan BOON (Kaetemi) <jan.boon@kaetemi.be>
//
// This program is free software: you can redistribute it and/or modify
// it under the terms of the GNU Affero General Public License as
// published by the Free Software Foundation, either version 3 of the
// License, or (at your option) any later version.
//
// This program is distributed in the hope that it will be useful,
// but WITHOUT ANY WARRANTY; without even the implied warranty of
// MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
// GNU Affero General Public License for more details.
//
// You should have received a copy of the GNU Affero General Public License
// along with this program.  If not, see <http://www.gnu.org/licenses/>.



#ifndef NL_GENERIC_XML_MSG_MNGR_H
#define NL_GENERIC_XML_MSG_MNGR_H

#include "nel/misc/types_nl.h"
#include "nel/misc/stream.h"
#include "nel/misc/i_xml.h"
#include "nel/misc/entity_id.h"
#include "nel/misc/bit_mem_stream.h"
#include "nel/misc/string_view.h"
#include "nel/misc/md5.h"

#include <string>
#include <vector>
#include <map>


/**
 * Class to manage headers for the generic messages (xml version).
 * \author Benjamin Legros
 * \author Nevrax France
 * \date 2002
 */
class CGenericXmlMsgHeaderManager
{
	friend class CNodeId;

protected:
	class CNode;

public:

	/// The type of callbacks called by execute
	typedef void (*TMsgHeaderCallback)(NLMISC::CBitMemStream &);

	enum TFieldType
	{
		Bool,
		Sint8,
		Sint16,
		Sint32,
		Sint64,
		Uint8,
		Uint16,
		Uint32,
		Uint64,
		BitSizedUint,
		Float,
		Double,
		EntityId,
		String,
		UCString,
	};

	/// A message field
	class CMessageField
	{
	public:
		CMessageField() : Type(Uint32), BitSize(0) {}
		CMessageField(TFieldType type, uint bitSize=0) : Type(type), BitSize(bitSize) {}
		TFieldType	Type;
		uint8		BitSize;
	};

	/**
	 * The message format.
	 * Each field might a bool, a sint32, an uint32, a bitsized uint, a float, a double, a string, or an entity id.
	 * See also TFieldType enum and CMessageField class for more information.
	 */
	typedef std::vector<CMessageField>	TMessageFormat;

	/// A node id, used to retrieve meta information on a message
	class CNodeId
	{
		friend class CGenericXmlMsgHeaderManager;
	protected:
		CNode					*_Node;
		NLMISC::CBitMemStream	*_BitMemStream;
		uint					_CurrentField;

		CNodeId(CNode *node, NLMISC::CBitMemStream *stream) : _Node(node), _BitMemStream(stream), _CurrentField(0)	{}

	public:
		/// Check if node id is valid
		bool	isValid() const		{ return _Node != nullptr; }
		/// Check if node has a stream and is ready for further decoding/encoding
		bool	hasStream() const	{ return _BitMemStream != nullptr; }
		/// Set stream (if not yet has), and return true if node id hadn't a stream yet
		bool	setStream(NLMISC::CBitMemStream &stream)
		{
			if (hasStream())
				return false;
			_BitMemStream = &stream;
			return true;
		}
		/// Reset internal field counter
		void	reset()				{ _CurrentField = 0; }


		/// \name Message serial
		//@{

		/// serial next field, returns false if failed.
		template<typename T>
		bool					serial(T &b)
		{
			bool	valid = true, stream = true, field = true, stc = true;
			if (!(valid = isValid()) || !(stream = hasStream()) || (field=(_CurrentField>=_Node->Format.size())) || (stc=!serialTypeCheck(b)))
			{
				if (!valid)
					nlwarning("Failed to serialize from CBitMemStream, node is not valid");
				if (!stream)
					nlwarning("Failed to serialize from CBitMemStream, node has no stream");
				if (!field)
					nlwarning("Failed to serialize from CBitMemStream, no more fields to serialize");
				if (!stc)
					nlwarning("Failed to serialize from CBitMemStream, bad type provided");
				return false;
			}
			++_CurrentField;
			return true;
		}

		//@}

	protected:

#define DEFINE_SERIAL_TYPE_CHECK(stc__type, stc__typecheck)\
		bool	serialTypeCheck(stc__type &b)\
		{\
			if (_Node->Format[_CurrentField].Type != stc__typecheck) return false;\
			_BitMemStream->serial(b);\
			return true;\
		}

DEFINE_SERIAL_TYPE_CHECK(bool, Bool)
DEFINE_SERIAL_TYPE_CHECK(sint8, Sint8)
DEFINE_SERIAL_TYPE_CHECK(sint16, Sint16)
DEFINE_SERIAL_TYPE_CHECK(sint32, Sint32)
DEFINE_SERIAL_TYPE_CHECK(sint64, Sint64)
DEFINE_SERIAL_TYPE_CHECK(uint8, Uint8)
DEFINE_SERIAL_TYPE_CHECK(uint16, Uint16)
DEFINE_SERIAL_TYPE_CHECK(uint64, Uint64)

		bool	serialTypeCheck(uint32 &b)
		{
			if (_Node->Format[_CurrentField].Type != Uint32)
				_BitMemStream->serial(b);
			else if (_Node->Format[_CurrentField].Type != BitSizedUint)
				_BitMemStream->serial(b, _Node->Format[_CurrentField].BitSize);
			else
				return false;
			return true;
		}

DEFINE_SERIAL_TYPE_CHECK(float, Float)
DEFINE_SERIAL_TYPE_CHECK(double, Double)
DEFINE_SERIAL_TYPE_CHECK(std::string, String)
DEFINE_SERIAL_TYPE_CHECK(ucstring, UCString)
DEFINE_SERIAL_TYPE_CHECK(NLMISC::CEntityId, EntityId)


	};

public:

	/// Constructor
	CGenericXmlMsgHeaderManager();

	/// Destructor
	~CGenericXmlMsgHeaderManager();

	/**
	 * Initialize the class.
	 * \param string filename : file to describe all messages.
	 */
	void	init(const std::string &filename);

	/**
	 * display
	 */
	void	xmlDisplay()	{ if (_Root != nullptr) _Root->xmlDisplay(); }

	/**
	 * associate a callback to a message.
	 * \param string msgName : message that will take the callback.
	 * \param TMsgHeaderCallback callback : the callback to associate to the message 'msgName'.
	 * \return bool : 'false' if the message does not exist.
	 */
	bool	setCallback(const std::string &msgName, TMsgHeaderCallback callback);

	/**
	 * associate a user data to a message.
	 * \param string msgName : message that will take the callback.
	 * \param uint64 data : the user data to associate to the message 'msgName'.
	 * \return bool : 'false' if the message does not exist.
	 */
	bool	setUserData(const std::string &msgName, const uint64 &data, uint index=0);

	/**
	 * Decode the stream header and launch the callback associated.
	 * \param CBitMemStream strm : stream to decode.
	 */
	void	execute(NLMISC::CBitMemStream &strm);



	/// \name Old fashion message header decoding/encoding.
	//@{

	/**
	 * Convert and write a Message Name into a stream.
	 * \param string msgName : Message Name to convert and write into the stream.
	 * \param CBitMemStream strm : the stream to receive the Message Name.
	 * \return bool : 'false' if the method cannot write the message Name into the stream (probably because de message name is wrong).
	 */
	bool	pushNameToStream(const std::string &msgName, NLMISC::CBitMemStream &strm);

	/**
	* Convert and write a Message Name into a stream.
	* \param string msgName : Message Name to convert and write into the stream.
	* \param CBitMemStream strm : the stream to receive the Message Name.
	* \return bool : 'false' if the method cannot write the message Name into the stream (probably because de message name is wrong).
	*/
	bool	pushNameToStream(const char *msgName, NLMISC::CBitMemStream &strm);

	/**
	 * Convert and return the Message Name from a stream.
	 * \param string resultName: The result for the Message Name.
	 * \param CBitMemStream strm : the stream with the Message Name.
	 */
	void	popNameFromStream(std::string &resultName, NLMISC::CBitMemStream &strm);

	/**
	 * Convert and return the Message Name from a stream.
	 * \param resultName: The result for the Message Name.
	 * \param description: The description of the message
	 * \param strm : the stream with the Message Name.
	 */
	void	popNameAndDescriptionFromStream(std::string &resultName, std::string& description, NLMISC::CBitMemStream &strm);

	//@}



	/// \name New fashion message header decoding/encoding.
	//@{

	/**
	 * Get the message node id from a stream.
	 * The stream is serialised to extract node route
	 */
	CNodeId		getNodeId(NLMISC::CBitMemStream &strm)
	{
		CNode	*node = _Root == nullptr ? nullptr : _Root->select(strm);
		return CNodeId(node, &strm);
	}

	/**
	 * Get the message node id from a stream and build message name.
	 * The stream is serialised to extract node route
	 */
	CNodeId		getNodeId(NLMISC::CBitMemStream &strm, std::string &name)
	{
		CNode	*node = _Root == nullptr ? nullptr : _Root->select(strm, name);
		return CNodeId(node, &strm);
	}

	/**
	 * Get the message node id from a string
	 */
	CNodeId		getNodeId(const std::string &name)
	{
		CNode	*node = _Root == nullptr ? nullptr : _Root->select(name.c_str());
		return CNodeId(node, nullptr);
	}

	/**
	 * Get the message node id from a string and stream message header to stream
	 */
	CNodeId		getNodeId(const std::string &name, NLMISC::CBitMemStream &strm)
	{
		CNode	*node = _Root == nullptr ? nullptr : _Root->select(name.c_str(), strm);
		return CNodeId(node, nullptr);
	}

	// clang-format off
	/**
	 * Get the message node name
	 */
	const std::string		&getNodeName(CNodeId &nodeId)				{ return nodeId._Node->Name; }

	/**
	 * Get the message node description
	 */
	const std::string		&getNodeDescription(CNodeId &nodeId)		{ return nodeId._Node->Description; }

	/**
	 * Get the message node format
	 */
	const TMessageFormat	&getNodeFormat(CNodeId &nodeId)				{ return nodeId._Node->Format; }

	/**
	 * Get the message node send to
	 */
	const std::string		&getNodeSendTo(CNodeId &nodeId)				{ return nodeId._Node->SendTo; }

	/**
	 * checks if message node uses cycle information
	 */
	bool					nodeUsesCycle(CNodeId &nodeId)				{ return nodeId._Node->UseCycle; }

	/**
	 * The signature of a msg.xml, which the frontend sends to its clients for them to compare with that of their own
	 * file: the MD5 of the file without what declares the stream classes (see removeStreamClasses), so that a
	 * frontend can declare a class, or move a message to one, without the files of its clients having to follow. A
	 * file that has nothing of the kind has the signature it always had, the MD5 of the whole file.
	 * removeCarriageReturns: of the file without its carriage returns as well (a client compares with both).
	 * The hash is all zero if the file cannot be read.
	 * A file can name the signature of what it says (see findDeployedSignature): that one is given then, for both
	 * forms, so that the layout of the file can change without its signature.
	 */
	static NLMISC::CHashKeyMD5	getSignature(const std::string &filename, bool removeCarriageReturns);

	/**
	 * The signature of a database.xml, compared at the same place as that of msg.xml: the MD5 of the file, or of
	 * the file without its carriage returns; or the one the file names for what it says, as for msg.xml. The hash
	 * is all zero if the file cannot be read.
	 */
	static NLMISC::CHashKeyMD5	getDatabaseSignature(const std::string &filename, bool removeCarriageReturns);

	/**
	 * The hash of what a msg.xml or database.xml says, whatever its layout: the MD5 of its elements in their order,
	 * each with its name, its attributes in their order with their values, and its text (CDATA too) with every run
	 * of white space as one space and none at its ends. The comments, the indentation, the line ends, the spaces
	 * that align attributes and the way a tag is closed do not count; nor do processing instructions, namespace
	 * prefixes and declarations, and references in a text to entities of a document type, none of which these
	 * files have. White space inside the value of an attribute does count. skipStreamClasses: the stream_class
	 * elements and the stream attributes of a msg.xml do not count either, as its signature leaves them out.
	 * The hash is all zero if the text is not well-formed XML.
	 */
	static NLMISC::CHashKeyMD5	getContentHash(const std::vector<uint8> &text, bool skipStreamClasses);

	/**
	 * The signature a file names for its content as it is deployed. The clients and frontends that are out compare
	 * the MD5 of the bytes of msg.xml and database.xml, so the same messages in another layout would not match
	 * them: those of a release once the file is laid out again, or those of a game that keeps the files in a
	 * layout of its own. A file names the MD5 that what it says has there, in a comment,
	 *     <!-- deployed_signature content="<content hash>" md5="<MD5 of the deployed file>" ... -->
	 * both as 32 hexadecimal digits (getContentHash; for a msg.xml without its stream classes, and the MD5 of the
	 * file without them). deployed is set, and true returned, when such a comment names `content` (the text is
	 * searched for it as bytes). A file whose content changed since has another content hash, and no signature
	 * but that of its bytes. The comment has no use any more then: remove it from both files as soon as the
	 * protocol is changed in one of them, and never write a new hash into it, which would only keep this mapping
	 * alive. Once no game has such a comment left, this can go as well.
	 */
	static bool					findDeployedSignature(const std::vector<uint8> &text, const NLMISC::CHashKeyMD5 &content, NLMISC::CHashKeyMD5 &deployed);

	/**
	 * Remove from the text of a msg.xml what declares the stream classes: the lines of the `stream_class` elements,
	 * the comment in front of them (from a line that starts with `<!-- stream_class` to the line that ends it), and
	 * the `stream` attributes of the nodes, each with the one space in front of it. What is left is the file as it
	 * was before, byte for byte, provided they were written that way: each element on a line of its own, each
	 * attribute after one space.
	 */
	static void					removeStreamClasses(std::vector<uint8> &text);

	/**
	 * Check that a msg.xml declares its stream classes the way removeStreamClasses takes them out. Returns what is
	 * not written that way, one line of text per fault (none if the file cannot be read): a `stream_class` element,
	 * a `stream` attribute, or a comment that speaks of `stream_class`, that would stay in the signature, which
	 * clients without it would then not match; a line that would be left out of the signature with something else
	 * on it. A file that names the signature of what it says (findDeployedSignature) has nothing to report: its
	 * bytes do not make its signature.
	 */
	static std::vector<std::string>	checkStreamClassesText(const std::string &filename);

	/**
	 * Get the class of the message node, which says on which stream of protocol level ryzomcore/4.2 the frontend
	 * sends the message: an index in getStreamClasses(), or CLFECOMMON::NoStreamClass for a message that goes by
	 * impulse. See game_share/stream_record.h.
	 */
	uint8					getNodeStreamClass(CNodeId &nodeId)			{ return nodeId._Node->StreamClass; }

	/**
	 * The classes the file declares (its `stream_class` elements), by name, in the order of their streams
	 */
	const std::vector<std::string>	&getStreamClasses() const			{ return _StreamClasses; }

	/**
	 * For each of those classes, the bytes above which a message of the class is left out instead of sent (its
	 * `drop_above` attribute), or 0 for a class of which no message can be left out. The messages of such a class do
	 * not depend on each other (chat lines); in the others a message that is missing leaves the client without
	 * something for good.
	 */
	const std::vector<uint32>	&getStreamClassDropAbove() const			{ return _StreamClassDropAbove; }

	/**
	 * The file declares a class twice, without a name or with a `drop_above` that is no number, declares more classes
	 * than a client allows streams, or has a `stream` attribute that names no class (each fault was logged). The
	 * frontend stops on that.
	 */
	bool					hasStreamClassError() const					{ return _StreamClassError; }

	/**
	 * Set node user data
	 */
	void					setNodeUserData(CNodeId &nodeId, const uint64 &data, uint index=0)	{ nodeId._Node->UserData[index] = data; }

	/**
	 * Set node user data
	 */
	const uint64			&getNodeUserData(CNodeId &nodeId, uint index=0)			{ return nodeId._Node->UserData[index]; }
	// clang-format on

protected:
	/**
	 * A generic message node
	 * \author Benjamin Legros
	 * \author Nevrax France
	 * \date 2001
	 */
	class CNode
	{
	public:
		// clang-format off
		typedef std::vector<CNode*>					TNodes;
		typedef std::map<std::string, CNode*, NL_SV_LESS> TNodesByName;

		TNodes				Nodes;
		TNodesByName		NodesByName;
		uint32				Value;
		std::string			Name;
		std::string			Description;
		std::string			SendTo;
		bool				UseCycle;
		uint64				UserData[4];
		TMessageFormat		Format;
		uint				NbBits;
		TMsgHeaderCallback	Callback;
		/// The class of the `stream` attribute of the node, or else that of the branch it is in (an index in
		/// streamClasses, or CLFECOMMON::NoStreamClass)
		uint8				StreamClass;
		// clang-format on

		/// Constructor (streamClassError is set if a `stream` attribute in the node or below names no class)
		CNode(xmlNodePtr xmlNode, uint32 value, uint8 parentStreamClass, const std::vector<std::string> &streamClasses, bool &streamClassError);

		/// Destructor
		~CNode();

		/// select node using name, no other action performed
		CNode	*select(const char *name)
		{
			CNode					*node = this;
			ptrdiff_t				nameIdx = 0;
			ptrdiff_t				subIdx;
			TNodesByName::iterator	it;

			for(;;)
			{
				subIdx = nameIdx;
				while (name[nameIdx] != '\0' && name[nameIdx] != ':')
					++nameIdx;
				
				it = node->NodesByName.find(nlsvf(NLMISC::CStringView(&name[subIdx], nameIdx - subIdx)));
				if (it == node->NodesByName.end())
				{
					nlwarning("Couldn't select node '%s', not found in parent '%s'", nlsvc(NLMISC::CStringView(&name[subIdx], nameIdx - subIdx)), node->Name.c_str());
					return nullptr;
				}
				node = (*it).second;
				if (name[nameIdx] == '\0')
					return node;
				++nameIdx;
			}
			return nullptr;
		}

		/// select node using name, and write bits in stream
		CNode	*select(const char *name, NLMISC::CBitMemStream &strm)
		{
			CNode					*node = this;
			ptrdiff_t				nameIdx = 0;
			ptrdiff_t				subIdx;
			TNodesByName::iterator	it;

			for(;;)
			{
				subIdx = nameIdx;
				while (name[nameIdx] != '\0' && name[nameIdx] != ':')
					++nameIdx;

				if (node->NbBits == 0)
				{
					nlwarning("Couldn't select node '%s', parent '%s' has no bit per child", nlsvc(NLMISC::CStringView(&name[subIdx], nameIdx - subIdx)), node->Name.c_str());
					return nullptr;
				}

				it = node->NodesByName.find(nlsvf(NLMISC::CStringView(&name[subIdx], nameIdx - subIdx)));
				if (it == node->NodesByName.end())
				{
					nlwarning("Couldn't select node '%s', not found in parent '%s'", nlsvc(NLMISC::CStringView(&name[subIdx], nameIdx - subIdx)), node->Name.c_str());
					return nullptr;
				}

				strm.serialAndLog2((*it).second->Value, node->NbBits);

				node = (*it).second;
				if (name[nameIdx] == '\0')
					return node;
				++nameIdx;
			}
			return nullptr;
		}

		/// select node using bits stream
		CNode	*select(NLMISC::CBitMemStream &strm)
		{
			CNode	*node = this;

			while (node != nullptr && node->NbBits != 0)
			{
				uint32	index = 0;
				strm.serialAndLog2(index, node->NbBits);
				if (index >= node->Nodes.size())
				{
					nlwarning("Couldn't select node from stream, invalid index %d in parent '%s'", index, node->Name.c_str());
					return nullptr;
				}
				node = node->Nodes[index];
			}

			return node;
		}

		/// select node using bits stream, and build string
		CNode	*select(NLMISC::CBitMemStream &strm, std::string &str)
		{
			CNode	*node = this;

			str.resize(0);
			bool	first = true;

			while (node != nullptr && node->NbBits != 0)
			{
				uint32	index = 0;
				strm.serialAndLog2(index, node->NbBits);
				if (index >= node->Nodes.size())
				{
					nlwarning("Couldn't select node from stream, invalid index %d in parent '%s'", index, node->Name.c_str());
					return nullptr;
				}
				node = node->Nodes[index];

				if (!first)
					str += ':';
				first = false;
				str += node->Name;
			}

			return node;
		}

		/// display nodes
		void	xmlDisplay()
		{
			std::string	ntype = (Name.empty() ? "client_messages_description" : NbBits == 0 ? "leaf" : "branch");

			nlinfo("<%s name=\"%s\" description=\"%s\">", ntype.c_str(), Name.c_str(), Description.c_str());

			uint	i;
			for (i=0; i<Nodes.size(); ++i)
				Nodes[i]->xmlDisplay();

			nlinfo("</%s>", ntype.c_str());
		}
	};

protected:
	// clang-format off
	CNode	*_Root;

	std::vector<std::string>	_StreamClasses;
	std::vector<uint32>	_StreamClassDropAbove;
	bool	_StreamClassError;
	// clang-format on
};


#endif // NL_GENERIC_XML_MSG_MNGR_H

/* End of generic_xml_msg_mngr.h */
