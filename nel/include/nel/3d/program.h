/**
 * \file program.h
 * \brief IProgram
 * \date 2013-09-07 15:00GMT
 * \author Jan Boon (Kaetemi)
 * IProgram
 */

// NeL - MMORPG Framework <https://wiki.ryzom.dev/>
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

#ifndef NL3D_PROGRAM_H
#define NL3D_PROGRAM_H
#include <nel/misc/types_nl.h>

// STL includes

// NeL includes
#include <nel/misc/smart_ptr.h>

// Project includes
#include <nel/3d/uniform_buffer_format.h>

namespace NL3D {

// Max sampler/constant stages for the GL3 driver.
// Raising this increases megashader code size (unrolled per-stage) and material UBO size.
// GL 3.3 guarantees 16 fragment texture units; some hardware supports 32.
static const uint32 IDRV_PROGRAM_MAXSAMPLERS = 8;

// List typedef.
class	IDriver;
class	IProgramDrvInfos;
typedef	std::list<IProgramDrvInfos*>	TGPUPrgDrvInfoPtrList;
typedef	TGPUPrgDrvInfoPtrList::iterator		ItGPUPrgDrvInfoPtrList;

// Class for interaction of vertex program with Driver.
// IProgramDrvInfos represent the real data of the GPU program, stored into the driver (eg: just a GLint for opengl).
class IProgramDrvInfos : public NLMISC::CRefCount
{
private:
	IDriver					*_Driver;
	ItGPUPrgDrvInfoPtrList	_DriverIterator;

public:
	IProgramDrvInfos (IDriver *drv, ItGPUPrgDrvInfoPtrList it);
	// The virtual dtor is important.
	virtual ~IProgramDrvInfos(void);

	virtual uint getUniformIndex(const char *name) const = 0;
};

// Features exposed by a program. Used to set builtin parameters on user provided shaders.
// This is only used for user provided shaders, not for builtin shaders, 
// as it is a slow method which has to go through all of the options every time.
// Builtin shaders should set all flags to 0.
// Example:
//   User shader flags Matrices in the Vertex Program:
//   -> When rendering with a material, the driver will call setUniformDriver,
//      which will check if the flag Matrices exists, and if so, it will use
//      the index cache to find which matrices are needed by the shader,
//      and set those which are found.
// This does not work extremely efficient, but it's the most practical option
// for passing builtin parameters onto user provided shaders.
// Note: May need additional flags related to scene sorting, etcetera.
struct CProgramFeatures
{
	CProgramFeatures() : DriverFlags(0), MaterialFlags(0), VPVertexFormat(0), NelvpRegisterCount(0), OutputsSpecularColor(false), OutputsWorldSpacePosition(false), InputsWorldSpaceNormal(false), InputsWorldSpacePosition(false), SupportPPL(false), NoUniforms(false), NoBuiltinUniforms(false), OnlyUBOs(false), UsesLightTableUBO(false), UsesCameraUBO(false), UsesObjectUBO(false), UsesMaterialUBO(false) { }

	// Driver builtin parameters
	enum TDriverFlags
	{
		// Matrices
		Matrices								= 0x00000001,

		// Fog
		Fog										= 0x00000002,
	};
	uint32 DriverFlags;

	enum TMaterialFlags
	{
		/// Use the CMaterial texture stages as the textures for a Pixel Program
		TextureStages							= 0x00000001,
		TextureMatrices							= 0x00000002,
	};
	// Material builtin parameters
	uint32 MaterialFlags;

	/// VP output varyings as CVertexBuffer vertex format flags.
	/// When a user VP is active, the builtin PP uses this to declare matching inputs.
	uint16 VPVertexFormat;

	/// Number of nelvp constant registers used by a converted nelvp program.
	/// Determines the UBO size (N * 16 bytes). 0 means not a nelvp-converted program.
	uint16 NelvpRegisterCount;

	/// Whether this VP outputs a separate specular color varying (for post-texture addition).
	bool OutputsSpecularColor;

	/// Whether this VP outputs world-space position at location 0 (instead of eye-space ecPos).
	/// When set, the builtin PP computes fog from radial world-space distance.
	/// When false, location 0 carries eye-space position and fog uses planar depth.
	/// Also used for PPL activation: when the builtin PP is paired with a user VP
	/// that does not use UsesObjectUBO, per-pixel lighting is only activated if this
	/// flag is set (indicating the VP outputs the world-space data PPL needs).
	bool OutputsWorldSpacePosition;

	/// Whether this PP requires a world-space normal varying at location 2 from the VP.
	/// When set, the builtin VP transforms the normal to world space before output.
	/// When false, the VP still outputs the normal varying (object-space) if the VB
	/// has normals — user PPs may consume it directly. The builtin PP only supports
	/// world-space normals as input; object-space normals are only used by user PPs.
	/// Also used for PPL activation: see InputsWorldSpacePosition.
	bool InputsWorldSpaceNormal;

	/// Whether this PP requires world-space position at location 0 from the VP.
	/// When set, the builtin VP outputs PZB-relative world-space position.
	/// When false, the VP still outputs eye-space ecPos at location 0 when fog is enabled.
	/// Also used for PPL activation: when the builtin VP is paired with a user PP
	/// that does not use UsesObjectUBO, per-pixel lighting is only activated if both
	/// InputsWorldSpacePosition and InputsWorldSpaceNormal are set.
	bool InputsWorldSpacePosition;

	/// Whether this program supports per-pixel lighting
	/// If this is false, per-pixel lighting will not be used while this program is active,
	/// otherwise it depends on the availability of the Object UBO and world space varyings.
	bool SupportPPL;

	/// When set, the program has no uniforms or UBOs at all. The driver skips
	/// the entire uniform setup pass for this program stage, including UBO uploads.
	bool NoUniforms;

	/// When set, the program does not use any driver-set builtin uniforms or UBOs,
	/// but may have its own uniforms set by the application. The driver skips
	/// the builtin uniform setup for this stage (same optimization as NoUniforms),
	/// but the distinction matters for future shader priority/sorting decisions.
	bool NoBuiltinUniforms;

	/// When set, the program only uses UBOs and has no individual uniforms.
	/// The driver skips the per-draw getUniformIndex/glProgramUniform calls
	/// for this program stage but still uploads UBOs.
	bool OnlyUBOs;

	// UBO flags
	/// Whether this VP reads lights from a UBO light table + per-object indices/factors.
	bool UsesLightTableUBO;

	/// Whether this program reads camera/fog/clip state from a UBO (binding 0).
	bool UsesCameraUBO;

	/// Whether this program reads per-object state (matrices, light indices, etc.) from a UBO (binding 2).
	/// Programs with UsesObjectUBO are assumed to support per-pixel lighting dynamically
	/// at runtime via the nlWorldSpacePosition, nlWorldSpaceNormal, and nlNumPerPixelLights
	/// uniforms in the NlModel UBO block. The driver will activate PPL for such programs
	/// whenever lights request it, without requiring the static world-space feature flags.
	bool UsesObjectUBO;

	/// Whether this program reads material properties from a UBO (binding 3).
	bool UsesMaterialUBO;
};

// Stucture used to cache the indices of builtin parameters which are used by the drivers
// Not used for parameters of specific nl3d programs
struct CProgramIndex
{
	// clang-format off
	enum TName
	{
		ModelView, 
		ModelViewInverse, 
		ModelViewTranspose, 
		ModelViewInverseTranspose, 

		Projection, 
		ProjectionInverse, 
		ProjectionTranspose, 
		ProjectionInverseTranspose, 

		ModelViewProjection, 
		ModelViewProjectionInverse, 
		ModelViewProjectionTranspose, 
		ModelViewProjectionInverseTranspose,

		NormalMatrix,
		ViewMatrix,

		Fog,
		FogParams,
		FogColor,
		FogDensity,

		Color,
		//DiffuseColor,

		AlphaRef,

		Constant0,
		Constant1,
		Constant2,
		Constant3,
		Constant4,
		Constant5,
		Constant6,
		Constant7,
		Constant8,
		Constant9,
		Constant10,
		Constant11,
		Constant12,
		Constant13,
		Constant14,
		Constant15,
		Constant16,
		Constant17,
		Constant18,
		Constant19,
		Constant20,
		Constant21,
		Constant22,
		Constant23,
		Constant24,
		Constant25,
		Constant26,
		Constant27,
		Constant28,
		Constant29,
		Constant30,
		Constant31,

		Sampler0,
		Sampler1,
		Sampler2,
		Sampler3,
		Sampler4,
		Sampler5,
		Sampler6,
		Sampler7,
		Sampler8,
		Sampler9,
		Sampler10,
		Sampler11,
		Sampler12,
		Sampler13,
		Sampler14,
		Sampler15,
		Sampler16,
		Sampler17,
		Sampler18,
		Sampler19,
		Sampler20,
		Sampler21,
		Sampler22,
		Sampler23,
		Sampler24,
		Sampler25,
		Sampler26,
		Sampler27,
		Sampler28,
		Sampler29,
		Sampler30,
		Sampler31,

		TexMatrix0,
		TexMatrix1,
		TexMatrix2,
		TexMatrix3,

		TexGen0ObjectPlaneS,
		TexGen0ObjectPlaneT,
		TexGen0ObjectPlaneP,
		TexGen0ObjectPlaneQ,

		TexGen1ObjectPlaneS,
		TexGen1ObjectPlaneT,
		TexGen1ObjectPlaneP,
		TexGen1ObjectPlaneQ,

		TexGen2ObjectPlaneS,
		TexGen2ObjectPlaneT,
		TexGen2ObjectPlaneP,
		TexGen2ObjectPlaneQ,

		TexGen3ObjectPlaneS,
		TexGen3ObjectPlaneT,
		TexGen3ObjectPlaneP,
		TexGen3ObjectPlaneQ,

		TexGen0EyePlaneS,
		TexGen0EyePlaneT,
		TexGen0EyePlaneP,
		TexGen0EyePlaneQ,

		TexGen1EyePlaneS,
		TexGen1EyePlaneT,
		TexGen1EyePlaneP,
		TexGen1EyePlaneQ,

		TexGen2EyePlaneS,
		TexGen2EyePlaneT,
		TexGen2EyePlaneP,
		TexGen2EyePlaneQ,

		TexGen3EyePlaneS,
		TexGen3EyePlaneT,
		TexGen3EyePlaneP,
		TexGen3EyePlaneQ,

		SelfIllumination,

		Light0DirOrPos,
		Light1DirOrPos,
		Light2DirOrPos,
		Light3DirOrPos,
		Light4DirOrPos,
		Light5DirOrPos,
		Light6DirOrPos,
		Light7DirOrPos,

		Light0ColAmb,
		Light1ColAmb,
		Light2ColAmb,
		Light3ColAmb,
		Light4ColAmb,
		Light5ColAmb,
		Light6ColAmb,
		Light7ColAmb,

		Light0ColDiff,
		Light1ColDiff,
		Light2ColDiff,
		Light3ColDiff,
		Light4ColDiff,
		Light5ColDiff,
		Light6ColDiff,
		Light7ColDiff,

		Light0ColSpec,
		Light1ColSpec,
		Light2ColSpec,
		Light3ColSpec,
		Light4ColSpec,
		Light5ColSpec,
		Light6ColSpec,
		Light7ColSpec,

		Light0Shininess,
		Light1Shininess,
		Light2Shininess,
		Light3Shininess,
		Light4Shininess,
		Light5Shininess,
		Light6Shininess,
		Light7Shininess,

		Light0ConstAttn,
		Light1ConstAttn,
		Light2ConstAttn,
		Light3ConstAttn,
		Light4ConstAttn,
		Light5ConstAttn,
		Light6ConstAttn,
		Light7ConstAttn,

		Light0LinAttn,
		Light1LinAttn,
		Light2LinAttn,
		Light3LinAttn,
		Light4LinAttn,
		Light5LinAttn,
		Light6LinAttn,
		Light7LinAttn,

		Light0QuadAttn,
		Light1QuadAttn,
		Light2QuadAttn,
		Light3QuadAttn,
		Light4QuadAttn,
		Light5QuadAttn,
		Light6QuadAttn,
		Light7QuadAttn,

		Light0SpotDir,
		Light1SpotDir,
		Light2SpotDir,
		Light3SpotDir,
		Light4SpotDir,
		Light5SpotDir,
		Light6SpotDir,
		Light7SpotDir,

		Light0SpotCutoff,
		Light1SpotCutoff,
		Light2SpotCutoff,
		Light3SpotCutoff,
		Light4SpotCutoff,
		Light5SpotCutoff,
		Light6SpotCutoff,
		Light7SpotCutoff,

		Light0SpotExp,
		Light1SpotExp,
		Light2SpotExp,
		Light3SpotExp,
		Light4SpotExp,
		Light5SpotExp,
		Light6SpotExp,
		Light7SpotExp,

		ClipPlane0,
		ClipPlane1,
		ClipPlane2,
		ClipPlane3,
		ClipPlane4,
		ClipPlane5,

		EmbmMatrix0,
		EmbmMatrix1,
		EmbmMatrix2,
		EmbmMatrix3,

		Bump0ScaleBias,
		Bump1ScaleBias,

		// Megashader control uniforms
		NlLighting,
		NlLightMode0,
		NlLightMode1,
		NlLightMode2,
		NlLightMode3,
		NlLightMode4,
		NlLightMode5,
		NlLightMode6,
		NlLightMode7,
		NlTexGenMode0,
		NlTexGenMode1,
		NlTexGenMode2,
		NlTexGenMode3,
		NlVertexColorLighted,
		NlVertexFormat,
		NlClipPlaneMask,
		NlShader,
		NlTextureActive,
		NlTexEnvMode0,
		NlTexEnvMode1,
		NlTexEnvMode2,
		NlTexEnvMode3,
		NlAlphaTest,
		NlFogMode,
		NlWorldSpaceNormal,
		NlWorldSpacePosition,
		NlNumPerPixelLights,
		NlFogEnabled,
		NlUVRouting,
		CameraForward,
		SamplerCube0,
		SamplerCube1,
		SamplerCube2,
		SamplerCube3,

		// Light table per-object uniforms
		NlLightIndex0,
		NlLightIndex1,
		NlLightIndex2,
		NlLightIndex3,
		NlLightIndex4,
		NlLightIndex5,
		NlLightIndex6,
		NlLightIndex7,
		NlLightFactor0,
		NlLightFactor1,
		NlLightFactor2,
		NlLightFactor3,
		NlLightFactor4,
		NlLightFactor5,
		NlLightFactor6,
		NlLightFactor7,
		NlAttenuationInFactors,
		NlMaterialDiffuse,
		NlMaterialSpecular,
		NlMaterialShininess,
		NlMaterialAmbient,
		PzbCameraPos,
		CameraWorldPos,
		NlLightMapScale,
		SpecularTexMtx,

		// Per-pixel lighting uniforms for pixel programs (raw values, not pre-multiplied)
		NlPpLightMode0, NlPpLightMode1, NlPpLightMode2, NlPpLightMode3,
		NlPpLightMode4, NlPpLightMode5, NlPpLightMode6, NlPpLightMode7,
		PpLight0DirOrPos, PpLight1DirOrPos, PpLight2DirOrPos, PpLight3DirOrPos,
		PpLight4DirOrPos, PpLight5DirOrPos, PpLight6DirOrPos, PpLight7DirOrPos,
		PpLight0ColDiff, PpLight1ColDiff, PpLight2ColDiff, PpLight3ColDiff,
		PpLight4ColDiff, PpLight5ColDiff, PpLight6ColDiff, PpLight7ColDiff,
		PpLight0ColSpec, PpLight1ColSpec, PpLight2ColSpec, PpLight3ColSpec,
		PpLight4ColSpec, PpLight5ColSpec, PpLight6ColSpec, PpLight7ColSpec,
		PpLight0ConstAttn, PpLight1ConstAttn, PpLight2ConstAttn, PpLight3ConstAttn,
		PpLight4ConstAttn, PpLight5ConstAttn, PpLight6ConstAttn, PpLight7ConstAttn,
		PpLight0LinAttn, PpLight1LinAttn, PpLight2LinAttn, PpLight3LinAttn,
		PpLight4LinAttn, PpLight5LinAttn, PpLight6LinAttn, PpLight7LinAttn,
		PpLight0QuadAttn, PpLight1QuadAttn, PpLight2QuadAttn, PpLight3QuadAttn,
		PpLight4QuadAttn, PpLight5QuadAttn, PpLight6QuadAttn, PpLight7QuadAttn,
		PpLight0SpotDir, PpLight1SpotDir, PpLight2SpotDir, PpLight3SpotDir,
		PpLight4SpotDir, PpLight5SpotDir, PpLight6SpotDir, PpLight7SpotDir,
		PpLight0SpotCutoff, PpLight1SpotCutoff, PpLight2SpotCutoff, PpLight3SpotCutoff,
		PpLight4SpotCutoff, PpLight5SpotCutoff, PpLight6SpotCutoff, PpLight7SpotCutoff,
		PpLight0SpotExp, PpLight1SpotExp, PpLight2SpotExp, PpLight3SpotExp,
		PpLight4SpotExp, PpLight5SpotExp, PpLight6SpotExp, PpLight7SpotExp,

		NUM_UNIFORMS
	};
	// clang-format on
	static const char *Names[NUM_UNIFORMS];
	uint Indices[NUM_UNIFORMS];
};

/**
 * \brief IProgram
 * \date 2013-09-07 15:00GMT
 * \author Jan Boon (Kaetemi)
 * A generic GPU program
 */
class IProgram : public NLMISC::CRefCount
{
public:
	enum TProfile
	{
		none = 0,

		// types
		// Vertex Shader = 0x01
		// Pixel Shader = 0x02
		// Geometry Shader = 0x03

		// nel - 0x31,type,bitfield
		nelvp = 0x31010001, // VP supported by CVertexProgramParser, similar to arbvp1, can be translated to vs_1_1

		// direct3d - 0xD9,type,major,minor
		// vertex programs
		vs_1_1 = 0xD9010101,
		vs_2_0 = 0xD9010200,
		// vs_2_sw = 0xD9010201, // not sure...
		// vs_2_x = 0xD9010202, // not sure...
		// vs_3_0 = 0xD9010300, // not supported
		// pixel programs
		ps_1_1 = 0xD9020101, 
		ps_1_2 = 0xD9020102, 
		ps_1_3 = 0xD9020103, 
		ps_1_4 = 0xD9020104, 
		ps_2_0 = 0xD9020200, 
		// ps_2_x = 0xD9020201, // not sure...
		// ps_3_0 = 0xD9020300, // not supported

		// opengl - 0x61,type,bitfield
		// vertex programs
		// vp20 = 0x61010001, // NV_vertex_program1_1, outdated
		arbvp1 = 0x61010002, // ARB_vertex_program
		vp30 = 0x61010004, // NV_vertex_program2
		vp40 = 0x61010008, // NV_vertex_program3 + NV_fragment_program3
		gp4vp = 0x61010010, // NV_gpu_program4
		gp5vp = 0x61010020, // NV_gpu_program5
		// pixel programs
		// fp20 = 0x61020001, // very limited and outdated, unnecessary
		// fp30 = 0x61020002, // NV_fragment_program, now arbfp1, redundant
		arbfp1 = 0x61020004, // ARB_fragment_program
		fp40 = 0x61020008, // NV_fragment_program2, arbfp1 with "OPTION NV_fragment_program2;\n"
		gp4fp = 0x61020010, // NV_gpu_program4
		gp5fp = 0x61020020, // NV_gpu_program5
		// geometry programs
		gp4gp = 0x61030001, // NV_gpu_program4
		gp5gp = 0x61030002, // NV_gpu_program5

		// glsl - 0x65,type,version
		glsl330v = 0x65010330, // GLSL vertex program version 330
		glsl330f = 0x65020330, // GLSL fragment program version 330
		glsl330g = 0x65030330, // GLSL geometry program version 330
		glsl300esv = 0x65010300, // GLSL ES 300 vertex program (pipeline stage, for linking)
		glsl300esf = 0x65020300, // GLSL ES 300 fragment program (pipeline stage, for linking)
		glsl300es  = 0x65000300, // GLSL ES 300 linked program (combined VP+PP)

		// VP insert — a GLSL snippet spliced into mega VP at compile time.
		// The source defines a nlPreTransform() function and optional UBO.
		// The driver compiles all mega VP variants with the insert,
		// then selects the appropriate variant at render time.
		glsl3vi    = 0x65010331, // VP insert (works for both 330 SSO and 300es linked)
	};

	struct CSource : public NLMISC::CRefCount
	{
	public:
		std::string DisplayName;

		/// Minimal required profile for this GPU program
		IProgram::TProfile Profile;

		const char *SourcePtr;
		size_t SourceLen;
		/// Copy the source code string
		inline void setSource(const std::string &source) { SourceCopy = source; SourcePtr = &SourceCopy[0]; SourceLen = SourceCopy.size(); }
		inline void setSource(const char *source) { SourceCopy = source; SourcePtr = &SourceCopy[0]; SourceLen = SourceCopy.size(); }
		/// Set pointer to source code string without copying the string
		inline void setSourcePtr(const char *sourcePtr, size_t sourceLen) { SourceCopy.clear(); SourcePtr = sourcePtr; SourceLen = sourceLen; }
		inline void setSourcePtr(const char *sourcePtr) { SourceCopy.clear(); SourcePtr = sourcePtr; SourceLen = strlen(sourcePtr); }

		/// CVertexProgramInfo/CPixelProgramInfo/... NeL features
		CProgramFeatures Features;

		/// User UBO formats: binding point -> format.
		/// The driver generates GLSL block declarations from these during compilation.
		std::map<sint, NLMISC::CSmartPtr<CUniformBufferFormat> > UniformBufferFormats;

		/// Map with known parameter indices, used for assembly programs
		std::map<std::string, uint> ParamIndices;
		
	private:
		std::string SourceCopy;
	};

public:
	IProgram();
	virtual ~IProgram();

	// Manage the sources, not allowed after compilation.
	// Add multiple sources using different profiles, the driver will use the first one it supports.
	inline size_t getSourceNb() const { return m_Sources.size(); };
	inline CSource *getSource(size_t i) const { return m_Sources[i]; };
	inline size_t addSource(CSource *source) { nlassert(!m_Source); m_Sources.push_back(source); return (m_Sources.size() - 1); }
	inline void removeSource(size_t i) { nlassert(!m_Source); m_Sources.erase(m_Sources.begin() + i); }

	// Get the idx of a parameter (ogl: uniform, d3d: constant, etcetera) by name. Invalid name returns ~0
	inline uint getUniformIndex(const char *name) const { return m_DrvInfo->getUniformIndex(name); };
	inline uint getUniformIndex(const std::string &name) const { return m_DrvInfo->getUniformIndex(name.c_str()); };
	inline uint getUniformIndex(CProgramIndex::TName name) const { return m_Index.Indices[name]; }

	// Get feature information of the current program
	inline CSource *source() const { return m_Source; };
	inline const CProgramFeatures &features() const { return m_Source->Features; };
	inline TProfile profile() const { return m_Source->Features.NelvpRegisterCount > 0 ? nelvp : m_Source->Profile; }

	// Build feature info, called automatically by the driver after compile succeeds
	void buildInfo(CSource *source);

	// Set source without resolving uniform indices (for unlinked pipeline stages)
	inline void setBuildSrc(CSource *source) { m_Source = source; }

	// Override this to build additional info in a subclass
	virtual void buildInfo();

protected:
	/// The progam source
	std::vector<NLMISC::CSmartPtr<CSource> > m_Sources;

	/// The source used for compilation
	NLMISC::CSmartPtr<CSource> m_Source;
	CProgramIndex m_Index;

public:
	/// The driver information. For the driver implementation only.
	NLMISC::CRefPtr<IProgramDrvInfos> m_DrvInfo;

	/** Set by the driver when the program does not build with its display (IDriver::setCompileFailed), which then does
	 * not try it again at each draw. Like the driver information, it is that display's: it points to a mark the display
	 * holds and is null again when the display goes (IDriver::release), and the next display, of the same driver object
	 * or of another, tries the program again, from the source it tried or from another it takes. */
	NLMISC::CRefPtr<NLMISC::CRefCount> m_CompileFailed;

}; /* class IProgram */

/**
 * \brief CShaderProgram
 * A combined linked VP+PP shader program (non-SSO).
 * Wraps a single GPU program containing both vertex and fragment stages.
 * A single buildInfo() call resolves all uniforms from both stages.
 * Stores separate VP and PP feature copies for per-stage UBO flag queries.
 * Only used internally by the driver implementations; not exposed to user code.
 */
class CShaderProgram : public IProgram
{
public:
	CShaderProgram();
	virtual ~CShaderProgram() NL_OVERRIDE;

	/// VP-side features (for per-stage UBO flag queries)
	CProgramFeatures VPFeatures;

	/// PP-side features (for per-stage UBO flag queries)
	CProgramFeatures PPFeatures;
};

} /* namespace NL3D */

#endif /* #ifndef NL3D_PROGRAM_H */

/* end of file */
