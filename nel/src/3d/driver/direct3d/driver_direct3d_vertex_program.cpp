// NeL - MMORPG Framework <http://dev.ryzom.com/projects/nel/>
// Copyright (C) 2010  Winch Gate Property Limited
//
// This source file has been modified by the following contributors:
// Copyright (C) 2013  Jan BOON (Kaetemi) <jan.boon@kaetemi.be>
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

#include "stddirect3d.h"

#include "driver_direct3d.h"

#ifdef DEBUG_NEW
#define new DEBUG_NEW
#endif

using namespace std;
using namespace NLMISC;

namespace NL3D
{

// ***************************************************************************

CVertexProgamDrvInfosD3D::CVertexProgamDrvInfosD3D(IDriver *drv, ItGPUPrgDrvInfoPtrList it) : IProgramDrvInfos (drv, it)
{
	H_AUTO_D3D(CVertexProgamDrvInfosD3D_CVertexProgamDrvInfosD3D)
	Shader = NULL;
}

// ***************************************************************************

CVertexProgamDrvInfosD3D::~CVertexProgamDrvInfosD3D()
{
	H_AUTO_D3D(CVertexProgamDrvInfosD3D_CVertexProgamDrvInfosD3DDtor)
	if (Shader)
		Shader->Release();
}

// ***************************************************************************

bool CDriverD3D::supportVertexProgram (CVertexProgram::TProfile profile) const
{
	H_AUTO_D3D(CDriverD3D_supportVertexProgram )
	// the profiles compileVertexProgram builds: a vs_2_0 source, and a nelvp source, which it makes a vs.1.1 text of (a
	// source of vs_1_1 itself is not built)
	if (profile == CVertexProgram::nelvp)
		return _VertexProgram;
	if (profile == CVertexProgram::vs_2_0)
		return _VertexProgramVersion >= 0x0200;
	return false;
}

// ***************************************************************************

bool CDriverD3D::isVertexProgramEmulated () const
{
	H_AUTO_D3D(CDriverD3D_isVertexProgramEmulated )
	// Pure HAL driver, no emulation available
	return false;
}

// ***************************************************************************

static const char *instrToName[] =
{
	"mov  ",
	"mov  ",
	"mul  ",
	"add  ",
	"mad  ",
	"rsq  ",
	"dp3  ",
	"dp4  ",
	"dst  ",
	"lit  ",
	"min  ",
	"max  ",
	"slt  ",
	"sge  ",
	"expp ",
	"log  ",
	"rcp  "
};

// ***************************************************************************

static const char *outputRegisterToName[] =
{
	"Pos",
	"D0",
	"D1",
	"BFC0",
	"BFC1",
	"Fog",
	"Pts",
	"T0",
	"T1",
	"T2",
	"T3",
	"T4",
	"T5",
	"T6",
	"T7"
};

// ***************************************************************************

void dumpWriteMask(uint mask, std::string &out)
{
	H_AUTO_D3D(dumpWriteMask)
	if (mask == 0xf)
	{
		out.clear();
		return;
	}
	out = ".";
	if (mask & 1) out +="x";
	if (mask & 2) out +="y";
	if (mask & 4) out +="z";
	if (mask & 8) out +="w";
}

// ***************************************************************************

void dumpSwizzle(const CVPSwizzle &swz, std::string &out)
{
	H_AUTO_D3D(dumpSwizzle)
	if (swz.isIdentity())
	{
		out.clear();
		return;
	}
	out = ".";
	for(uint k = 0; k < 4; ++k)
	{
		switch(swz.Comp[k])
		{
			case CVPSwizzle::X: out += "x"; break;
			case CVPSwizzle::Y: out += "y"; break;
			case CVPSwizzle::Z: out += "z"; break;
			case CVPSwizzle::W: out += "w"; break;
			default:
				nlassert(0);
			break;
		}
		if (swz.isScalar() && k == 0) break;
	}

}

// ***************************************************************************

void dumpOperand(const CVPOperand &op, bool destOperand, std::string &out, set<uint> &inputs)
{
	H_AUTO_D3D(dumpOperand)
	out = op.Negate ? " -" : " ";
	switch(op.Type)
	{
		case CVPOperand::Variable: out += "r" + NLMISC::toString(op.Value.VariableValue); break;
		case CVPOperand::Constant:
			out += "c[";
			if (op.Indexed)
			{
				out += "a0.x + ";
			}
			out += NLMISC::toString(op.Value.ConstantValue) + "]";
		break;
		case CVPOperand::InputRegister:
			out += "v" + NLMISC::toString((uint) op.Value.InputRegisterValue);
			inputs.insert (op.Value.InputRegisterValue);
		break;
		case CVPOperand::OutputRegister:
			nlassert(op.Value.OutputRegisterValue < CVPOperand::OutputRegisterCount);
			out += "o" + std::string(outputRegisterToName[op.Value.OutputRegisterValue]);
		break;
		case CVPOperand::AddressRegister:
			out += "a0.x";
		break;
	}
	std::string suffix;
	if (destOperand)
	{
		// No mask for the fog value
		if (op.Value.OutputRegisterValue != CVPOperand::OFogCoord)
			dumpWriteMask(op.WriteMask, suffix);
	}
	else
	{
		dumpSwizzle(op.Swizzle, suffix);
	}
	out += suffix;
}

// ***************************************************************************

void dumpInstr(const CVPInstruction &instr, std::string &out, set<uint> &inputs)
{
	H_AUTO_D3D(dumpInstr)
	nlassert(instr.Opcode < CVPInstruction::OpcodeCount);
	out = instrToName[instr.Opcode];
	uint nbOp = instr.getNumUsedSrc();
	std::string destOperand;
	dumpOperand(instr.Dest, true, destOperand, inputs);
	out += destOperand;
	for(uint k = 0; k < nbOp; ++k)
	{
		out += ", ";
		std::string srcOperand;
		dumpOperand(instr.getSrc(k), false, srcOperand, inputs);
		out += srcOperand;
	}
	out +="; \n";
}

// ***************************************************************************

static const char *inputToDecl[CVPOperand::InputRegisterCount] =
{
	"dcl_position v0",
	"dcl_blendweight v1",
	"dcl_normal v2",
	"dcl_color0 v3",
	"dcl_color1 v4",
	"dcl_fog v5",
	"dcl_blendindices v6",
	"",
	"dcl_texcoord0 v8",
	"dcl_texcoord1 v9",
	"dcl_texcoord2 v10",
	"dcl_texcoord3 v11",
	"dcl_texcoord4 v12",
	"dcl_texcoord5 v13",
	"dcl_texcoord6 v14",
	"dcl_texcoord7 v15",
};

// ***************************************************************************

void dump(const CVPParser::TProgram &prg, std::string &dest)
{
	H_AUTO_D3D(dump)
	// Set of input registers used
	set<uint> inputs;

	string program;
	for(uint k = 0; k < prg.size(); ++k)
	{
		std::string instr;
		dumpInstr(prg[k], instr, inputs);
		program += instr;
	}

	// Write the header
	dest = "vs.1.1\n";
	set<uint>::iterator ite = inputs.begin();
	while (ite != inputs.end())
	{
		dest += inputToDecl[*ite] + string("\n");
		ite++;
	}
	dest += program;
}

// ***************************************************************************

std::string CDriverD3D::programSourceName(const IProgram::CSource &source)
{
	const char *profile = NULL;
	switch (source.Profile)
	{
	case IProgram::nelvp: profile = "nelvp"; break;
	case IProgram::vs_1_1: profile = "vs_1_1"; break;
	case IProgram::vs_2_0: profile = "vs_2_0"; break;
	case IProgram::ps_1_1: profile = "ps_1_1"; break;
	case IProgram::ps_1_2: profile = "ps_1_2"; break;
	case IProgram::ps_1_3: profile = "ps_1_3"; break;
	case IProgram::ps_1_4: profile = "ps_1_4"; break;
	case IProgram::ps_2_0: profile = "ps_2_0"; break;
	default: break;
	}
	std::string name;
	if (!source.DisplayName.empty())
		name = "'" + source.DisplayName + "' ";
	name += profile ? NLMISC::toString("(%s)", profile) : NLMISC::toString("(0x%08x)", (uint32)source.Profile);
	return name;
}

// ***************************************************************************

/// Where the position "(line,column):" begins in a line of the messages of the assembler, npos in a line without one
static std::string::size_type assemblerPosition(const std::string &line)
{
	for (std::string::size_type open = line.find('('); open != std::string::npos; open = line.find('(', open + 1))
	{
		std::string::size_type i = open + 1;
		const std::string::size_type row = i;
		while (i < line.size() && line[i] >= '0' && line[i] <= '9')
			++i;
		if (i == row || i >= line.size() || line[i] != ',')
			continue;
		const std::string::size_type column = ++i;
		while (i < line.size() && line[i] >= '0' && line[i] <= '9')
			++i;
		if (i != column && i + 1 < line.size() && line[i] == ')' && line[i + 1] == ':')
			return open;
	}
	return std::string::npos;
}

ID3DXBuffer *CDriverD3D::assembleShader(const char *text, size_t length, std::string &error)
{
	ID3DXBuffer *code = NULL;
	ID3DXBuffer *messages = NULL;
	const HRESULT hr = D3DXAssembleShader(text, (UINT)length, NULL, NULL, 0, &code, &messages);
	// what the assembler says, its lines on one line (an assembly that fails may say nothing), each from its position in
	// the text: the assembler names the text it was given as a file "memory" in the current folder of the process
	std::string said;
	if (messages)
	{
		const char *p = (const char *)messages->GetBufferPointer();
		const size_t size = messages->GetBufferSize();
		std::string line;
		for (size_t i = 0; i <= size; ++i)
		{
			const bool end = i == size || !p[i];
			if (!end && p[i] != '\n')
			{
				if (p[i] != '\r')
					line += p[i];
				continue;
			}
			const std::string::size_type position = assemblerPosition(line);
			if (position != std::string::npos)
				line.erase(0, position);
			if (!line.empty())
			{
				if (!said.empty())
					said += "; ";
				said += line;
			}
			line.clear();
			if (end)
				break;
		}
		while (!said.empty() && (said[said.size() - 1] == ' ' || said[said.size() - 1] == ';'))
			said.resize(said.size() - 1);
		messages->Release();
	}
	if (hr == D3D_OK && code)
		return code;
	if (code)
		code->Release();
	error = said.empty() ? NLMISC::toString("the assembler says nothing of it (0x%08x)", (uint32)hr) : said;
	return NULL;
}

// ***************************************************************************

bool CDriverD3D::compileVertexProgram(NL3D::CVertexProgram *program)
{
	// Program setuped ?
	if (program->m_DrvInfo == NULL)
	{
		if (program->m_CompileFailed)
			return false;
		if (m_Diagnostics & DiagnosticRefuseVertexPrograms)
		{
			setCompileFailed(program);
			return false;
		}

		// Try vs_2_0 source first (native D3D VS from Cg)
		IProgram::CSource *vs20Source = NULL;
		for (uint i = 0; i < program->getSourceNb(); ++i)
		{
			if (program->getSource(i)->Profile == CVertexProgram::vs_2_0)
			{
				vs20Source = program->getSource(i);
				break;
			}
		}
		// why the vs_2_0 source did not build, said once below with what follows from it
		std::string vs20Failure;
		if (vs20Source && supportVertexProgram(CVertexProgram::vs_2_0))
		{
			_GPUPrgDrvInfos.push_front(NULL);
			ItGPUPrgDrvInfoPtrList itTex = _GPUPrgDrvInfos.begin();
			CVertexProgamDrvInfosD3D *drvInfo;
			*itTex = drvInfo = new CVertexProgamDrvInfosD3D(this, itTex);

			// Create a driver info structure
			program->m_DrvInfo = *itTex;

			std::string error;
			ID3DXBuffer *code = assembleShader(vs20Source->SourcePtr, vs20Source->SourceLen, error);
			if (code)
			{
				const HRESULT hr = _DeviceInterface->CreateVertexShader((DWORD *)code->GetBufferPointer(), &(drvInfo->Shader));
				code->Release();
				if (hr != D3D_OK)
				{
					drvInfo->Shader = NULL;
					vs20Failure = NLMISC::toString("the device refuses its shader (CreateVertexShader 0x%08x)", (uint32)hr);
				}
			}
			else
				vs20Failure = "its source does not assemble: " + error;

			if (vs20Failure.empty())
			{
				// Set parameters for assembly programs
				drvInfo->ParamIndices = vs20Source->ParamIndices;

				// Build the feature info
				program->buildInfo(vs20Source);

				return true;
			}

			// vs_2_0 failed (hardware may not support it), fall through to nelvp
			delete drvInfo;
			program->m_DrvInfo = NULL;
		}

		// Fall back to nelvp, where the display takes it: not on one whose vertex programs are disabled, which would
		// build a program it never activates
		IProgram::CSource *source = NULL;
		for (uint i = 0; i < program->getSourceNb() && supportVertexProgram(CVertexProgram::nelvp); ++i)
		{
			if (program->getSource(i)->Profile == CVertexProgram::nelvp)
			{
				source = program->getSource(i);
				break;
			}
		}
		if (!vs20Failure.empty())
		{
			if (!source)
			{
				nlwarning("Direct3D driver: the vertex program %s is not built, %s, and it has no nelvp source", programSourceName(*vs20Source).c_str(), vs20Failure.c_str());
				setCompileFailed(program);
				return false;
			}
			nlwarning("Direct3D driver: the vertex program %s does not build, %s: its nelvp source is built instead", programSourceName(*vs20Source).c_str(), vs20Failure.c_str());
		}
		if (!source)
		{
			// the profiles of the sources tried above that the display takes: none on a device without vertex shaders
			IProgram::TProfile taken[2];
			uint count = 0;
			if (supportVertexProgram(CVertexProgram::vs_2_0))
				taken[count++] = CVertexProgram::vs_2_0;
			if (supportVertexProgram(CVertexProgram::nelvp))
				taken[count++] = CVertexProgram::nelvp;
			setNoSourceTaken(program, VertexProgram, taken, count);
			return false;
		}

		_GPUPrgDrvInfos.push_front (NULL);
		ItGPUPrgDrvInfoPtrList itTex = _GPUPrgDrvInfos.begin();
		CVertexProgamDrvInfosD3D *drvInfo;
		*itTex = drvInfo = new CVertexProgamDrvInfosD3D(this, itTex);

		// Create a driver info structure
		program->m_DrvInfo = *itTex;

		/** Check with our parser if the program will works with other implemented extensions, too. (EXT_vertex_shader ..).
		  * There are some incompatibilities.
		  */
		CVPParser parser;
		CVPParser::TProgram parsedProgram;
		std::string errorOutput;
		bool result = parser.parse(source->SourcePtr, parsedProgram, errorOutput);
		if (!result)
		{
			nlwarning("Direct3D driver: the vertex program %s is not built, its source does not parse: %s", programSourceName(*source).c_str(), errorOutput.c_str());
			delete drvInfo;
			program->m_DrvInfo = NULL;
			setCompileFailed(program);
			#ifdef NL_DEBUG_D3D
				nlassert(0);
			#endif // NL_DEBUG_D3D
			return false;
		}

		// tmp fix for Radeon 8500/9000/9200
		// Currently they hang when PaletteSkin / SkinWeight are present in the vertex declaration, but not used
		// so disable them in the vertex declaration
		// We don't use these component in vertex programs currently..
		#ifdef NL_DEBUG
			for(uint k = 0; k < parsedProgram.size(); ++k)
			{
				for(uint l = 0; l < parsedProgram[k].getNumUsedSrc(); ++l)
				{
					const CVPOperand &op = parsedProgram[k].getSrc(l);
					if (op.Type == CVPOperand::InputRegister)
					{
						nlassert(op.Value.InputRegisterValue != CVPOperand::IWeight);
						nlassert(op.Value.InputRegisterValue != CVPOperand::IPaletteSkin);
					}
				}
			}
		#endif

		// Dump the vertex program
		std::string dest;
		dump(parsedProgram, dest);
#ifdef NL_DEBUG_D3D
		nlinfo("Assemble Vertex Shader : ");
		string::size_type lineBegin = 0;
		string::size_type lineEnd;
		while ((lineEnd = dest.find('\n', lineBegin)) != string::npos)
		{
			nlinfo("%s", dest.substr (lineBegin, lineEnd-lineBegin).c_str());
			lineBegin = lineEnd+1;
		}
		nlinfo("%s", dest.substr (lineBegin, lineEnd-lineBegin).c_str());
#endif // NL_DEBUG_D3D

		std::string failure;
		ID3DXBuffer *code = assembleShader(dest.c_str(), dest.size(), failure);
		if (code)
		{
			const HRESULT hr = _DeviceInterface->CreateVertexShader((DWORD *)code->GetBufferPointer(), &(drvInfo->Shader));
			code->Release();
			if (hr != D3D_OK)
			{
				drvInfo->Shader = NULL;
				failure = NLMISC::toString("the device refuses its shader (CreateVertexShader 0x%08x)", (uint32)hr);
			}
		}
		else
			failure = "the vs.1.1 text the driver makes of it does not assemble: " + failure;
		if (!failure.empty())
		{
			nlwarning("Direct3D driver: the vertex program %s is not built, %s", programSourceName(*source).c_str(), failure.c_str());
			delete drvInfo;
			program->m_DrvInfo = NULL;
			setCompileFailed(program);
			return false;
		}

		// Set parameters for assembly programs
		drvInfo->ParamIndices = source->ParamIndices;

		// Build the feature info
		program->buildInfo(source);
	}

	return true;
}

// ***************************************************************************

bool CDriverD3D::activeVertexProgram (CVertexProgram *program)
{
	H_AUTO_D3D(CDriverD3D_activeVertexProgram )
	if (_DisableHardwareVertexProgram)
	{
		// (refused as a program without a source the display takes, which is said once and marked on the program)
		if (program)
			CDriverD3D::compileVertexProgram(program);
		return false;
	}

	// Set the vertex program
	if (program)
	{
		// (a program that is refused leaves none active)
		if (!CDriverD3D::compileVertexProgram(program))
		{
			CDriverD3D::activeVertexProgram(NULL);
			return false;
		}

		CVertexProgamDrvInfosD3D *info = NLMISC::safe_cast<CVertexProgamDrvInfosD3D *>((IProgramDrvInfos*)program->m_DrvInfo);
		_VertexProgramUser = program;
		setVertexProgram (info->Shader, program);

		/* D3DRS_FOGSTART and D3DRS_FOGEND must be set with [1, 0] else the fog doesn't work properly on VertexShader and non-VertexShader objects
		(random fog flicking) with Geforce4 TI 4200 (drivers 53.03 and 45.23). The other cards seam to interpret the "oFog"'s values using D3DRS_FOGSTART,
		D3DRS_FOGEND.
		Related to setUniformFog().
		 */
		float z = 0;
		float o = 1;
		setRenderState (D3DRS_FOGSTART, *((DWORD*) (&o)));
		setRenderState (D3DRS_FOGEND, *((DWORD*) (&z)));
	}
	else
	{
		setVertexProgram (NULL, NULL);
		_VertexProgramUser = NULL;

		// Set the old fog range
		setRenderState (D3DRS_FOGSTART, *((DWORD*) (&_FogStart)));
		setRenderState (D3DRS_FOGEND, *((DWORD*) (&_FogEnd)));
	}

	return true;
}

// ***************************************************************************

void CDriverD3D::enableVertexProgramDoubleSidedColor(bool /* doubleSided */)
{
	H_AUTO_D3D(CDriverD3D_enableVertexProgramDoubleSidedColor)
}

// ***************************************************************************

bool CDriverD3D::supportVertexProgramDoubleSidedColor() const
{
	H_AUTO_D3D(CDriverD3D_supportVertexProgramDoubleSidedColor)
	// Not supported under D3D
	return false;
}

// ***************************************************************************

void CDriverD3D::disableHardwareVertexProgram()
{
	H_AUTO_D3D(CDriverD3D_disableHardwareVertexProgram)
	_DisableHardwareVertexProgram = true;
	_VertexProgram = false;
}

// ***************************************************************************

} // NL3D
