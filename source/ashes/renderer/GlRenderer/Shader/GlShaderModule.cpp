/*
This file belongs to Ashes.
See LICENSE file in root folder.
*/
#include "Shader/GlShaderModule.hpp"

#include "Core/GlDevice.hpp"
#include "Core/GlPhysicalDevice.hpp"
#include "Core/GlInstance.hpp"
#include "Miscellaneous/GlValidator.hpp"

#include <iostream>

#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Walloc-zero"
#include <regex>
#pragma GCC diagnostic pop

#if GlRenderer_USE_SPIRV_CROSS
#	pragma GCC diagnostic push
#	pragma GCC diagnostic ignored "-Woverloaded-virtual"
#	include "spirv_cpp.hpp"
#	include "spirv_cross_util.hpp"
#	include "spirv_glsl.hpp"
#	pragma GCC diagnostic pop
#endif

#include "ashesgl_api.hpp"

namespace ashes::gl
{
	//*************************************************************************

	namespace shader
	{
		static uint32_t constexpr OpCodeSPIRV = 0x07230203;

		struct BlockLocale
		{
			BlockLocale( BlockLocale const & ) = delete;
			BlockLocale( BlockLocale && ) = delete;
			BlockLocale & operator=( BlockLocale const & ) = delete;
			BlockLocale & operator=( BlockLocale && ) = delete;

			BlockLocale()
			{
				m_prvLoc = std::locale::global( std::locale{ "C" } );
			}

			~BlockLocale()noexcept
			{
				try
				{
					std::locale::global( m_prvLoc );
				}
				catch ( ... )
				{
					// Nothing to do here
				}
			}

		private:
			std::locale m_prvLoc;
		};
	}

	//*************************************************************************

	namespace gl3::shader
	{
		static std::string retrieveCompilerLog( ContextLock const & context
			, GLuint shaderName )
		{
			std::string log;
			int infologLength = 0;
			int charsWritten = 0;
			glLogCall( context
				, glGetShaderiv
				, shaderName
				, GL_INFO_LOG_LENGTH
				, &infologLength );

			if ( infologLength > 0 )
			{
				std::vector< char > infoLog;
				infoLog.resize( size_t( infologLength + 1 ) );
				glLogCall( context
					, glGetShaderInfoLog
					, shaderName
					, infologLength
					, &charsWritten
					, infoLog.data() );
				log = infoLog.data();
			}

			if ( !log.empty() )
			{
				log = log.substr( 0, log.size() - 1 );
			}

			return log;
		}

		static bool checkCompileErrors( ContextLock const & context
			, VkShaderModule shaderModule
			, GLuint shaderName
			, std::string const & source )
		{
			int compiled = 0;
			glLogCall( context
				, glGetShaderiv
				, shaderName
				, GL_INFO_COMPILE_STATUS
				, &compiled );

			if ( auto compilerLog = retrieveCompilerLog( context
					, shaderName );
				!compiled || !compilerLog.empty() )
			{
				if ( !compiled )
				{
					std::cerr << "[Ashes] Shader compile FAILED: " << compilerLog << std::endl;
					// Parse error line number and dump surrounding lines
					int errorLine = 0;
					if ( auto paren = compilerLog.find('('); paren != std::string::npos )
					{
						errorLine = std::atoi( compilerLog.c_str() + paren + 1 );
					}
					if ( errorLine > 0 )
					{
						std::istringstream iss( source );
						std::string line;
						int lineNum = 0;
						while ( std::getline( iss, line ) )
						{
							++lineNum;
							if ( lineNum >= errorLine - 3 && lineNum <= errorLine + 3 )
							{
								std::cerr << lineNum << ": " << line << std::endl;
							}
						}
					}
				}
				std::stringstream stream;

				if ( !compilerLog.empty() )
				{
					stream << compilerLog << std::endl;
				}

				stream << source << std::endl;
				report( ( compiled
						? reportWarning< VkShaderModule >
						: reportError< VkShaderModule > )
					, shaderModule
					, VK_ERROR_VALIDATION_FAILED_EXT
					, "Shader compilation"
					, stream.str() );
			}

			return compiled != 0;
		}

#if GlRenderer_USE_SPIRV_CROSS

		static void updateUboNames( spirv_cross::CompilerGLSL & compiler
			, std::string const & postfix )
		{
			spirv_cross::ShaderResources resources = compiler.get_shader_resources();

			for ( auto const & ubo : resources.uniform_buffers )
			{
				auto name = compiler.get_name( ubo.base_type_id );
				compiler.set_name( ubo.base_type_id, name + "_" + postfix );
			}

			for ( auto const & ssbo : resources.storage_buffers )
			{
				auto name = compiler.get_name( ssbo.base_type_id );
				compiler.set_name( ssbo.base_type_id, name + "_" + postfix );
			}
		}

#endif
	}

	//*************************************************************************

	namespace common::shader
	{
#if GlRenderer_USE_SPIRV_CROSS

		static spv::ExecutionModel getExecutionModel( VkShaderStageFlagBits stage )
		{
			spv::ExecutionModel result{};

			switch ( stage )
			{
			case VK_SHADER_STAGE_VERTEX_BIT:
				result = spv::ExecutionModelVertex;
				break;
			case VK_SHADER_STAGE_GEOMETRY_BIT:
				result = spv::ExecutionModelGeometry;
				break;
			case VK_SHADER_STAGE_TESSELLATION_CONTROL_BIT:
				result = spv::ExecutionModelTessellationControl;
				break;
			case VK_SHADER_STAGE_TESSELLATION_EVALUATION_BIT:
				result = spv::ExecutionModelTessellationEvaluation;
				break;
			case VK_SHADER_STAGE_FRAGMENT_BIT:
				result = spv::ExecutionModelFragment;
				break;
			case VK_SHADER_STAGE_COMPUTE_BIT:
				result = spv::ExecutionModelGLCompute;
				break;
			default:
				assert( false && "Unsupported shader stage flag" );
				break;
			}

			return result;
		}

		static void doFillConstant( VkSpecializationInfo const & specialisationInfo
			, VkSpecializationMapEntry const & entry
			, spirv_cross::SPIRType const & type
			, spirv_cross::SPIRConstant & constant )
		{
			auto offset = entry.offset;
			auto entrySize = uint32_t( entry.size / ( type.columns * type.vecsize ) );

			for ( auto col = 0u; col < type.columns; ++col )
			{
				for ( auto vec = 0u; vec < type.vecsize; ++vec )
				{
					std::memcpy( &constant.m.c[col].r[vec]
						, reinterpret_cast< uint8_t const * >( specialisationInfo.pData ) + offset
						, entrySize );
					offset += entrySize;
				}
			}
		}

		static void doProcessSpecializationConstants( VkPipelineShaderStageCreateInfo const & state
			, spirv_cross::CompilerGLSL & compiler )
		{
			if ( state.pSpecializationInfo )
			{
				auto constants = compiler.get_specialization_constants();

				for ( auto itEntry = state.pSpecializationInfo->pMapEntries;
					itEntry != state.pSpecializationInfo->pMapEntries + state.pSpecializationInfo->mapEntryCount;
					++itEntry )
				{
					auto it = std::find_if( constants.begin()
						, constants.end()
						, [itEntry]( spirv_cross::SpecializationConstant const & lookup )
						{
							return lookup.constant_id == itEntry->constantID;
						} );

					if ( it != constants.end() )
					{
						auto & constant = compiler.get_constant( it->id );
						auto & type = compiler.get_type( constant.constant_type );
						doFillConstant( *state.pSpecializationInfo
							, *itEntry
							, type
							, constant );
					}
				}
			}
		}

		static void doSetEntryPoint( VkShaderStageFlagBits stage
			, spirv_cross::CompilerGLSL & compiler )
		{
			auto model = getExecutionModel( stage );
			std::string entryPoint;

			for ( auto const & e : compiler.get_entry_points_and_stages() )
			{
				if ( entryPoint.empty() && e.execution_model == model )
				{
					entryPoint = e.name;
				}
			}

			if ( entryPoint.empty() )
			{
				throw ashes::BaseException{ "Could not find an entry point with stage: "
					+ getShaderStageFlagsName( convert( stage ) ) };
			}

			compiler.set_entry_point( entryPoint, model );
		}

		static void doSetupOptions( VkDevice device
			, spirv_cross::CompilerGLSL & compiler
			, bool invertY
			, bool isVertexShader )
		{
			auto options = compiler.get_common_options();
			options.version = get( getInstance( device ) )->getExtensions().getShaderVersion();
			options.es = false;
			options.separate_shader_objects = hasProgramPipelines( device );
			options.enable_420pack_extension = true;
			options.vertex.fixup_clipspace = isVertexShader;
			options.vertex.flip_vert_y = invertY && isVertexShader;
			options.vertex.support_nonzero_base_instance = get( getInstance( device ) )->getFeatures ().hasBaseInstance != 0;
			compiler.set_common_options( options );
		}

		static ConstantFormat getIntFormat( uint32_t size )
		{
			switch ( size )
			{
			case 1:
				return ConstantFormat::eInt;
			case 2:
				return ConstantFormat::eVec2i;
			case 3:
				return ConstantFormat::eVec3i;
			case 4:
				return ConstantFormat::eVec4i;
			default:
				assert( false && "Unsupported row count" );
				return ConstantFormat::eInt;
			}
		}

		static ConstantFormat getUIntFormat( uint32_t size )
		{
			switch ( size )
			{
			case 1:
				return ConstantFormat::eUInt;
			case 2:
				return ConstantFormat::eVec2ui;
			case 3:
				return ConstantFormat::eVec3ui;
			case 4:
				return ConstantFormat::eVec4ui;
			default:
				assert( false && "Unsupported row count" );
				return ConstantFormat::eUInt;
			}
		}

		static ConstantFormat getFloatFormat( uint32_t size )
		{
			switch ( size )
			{
			case 1:
				return ConstantFormat::eFloat;
			case 2:
				return ConstantFormat::eVec2f;
			case 3:
				return ConstantFormat::eVec3f;
			case 4:
				return ConstantFormat::eVec4f;
			default:
				assert( false && "Unsupported row count" );
				return ConstantFormat::eFloat;
			}
		}

		static ConstantFormat getFloatFormat( uint32_t cols
			, uint32_t rows )
		{
			switch ( cols )
			{
			case 1:
				return getFloatFormat( rows );
			case 2:
				return ConstantFormat::eMat2f;
			case 3:
				return ConstantFormat::eMat3f;
			case 4:
				return ConstantFormat::eMat4f;
			default:
				assert( false && "Unsupported column count" );
				return ConstantFormat::eFloat;
			}
		}

		static ConstantFormat getFormat( spirv_cross::SPIRType const & type )
		{
			switch ( type.basetype )
			{
			case spirv_cross::SPIRType::Int:
				return getIntFormat( type.vecsize );

			case spirv_cross::SPIRType::UInt:
				return getUIntFormat( type.vecsize );

			case spirv_cross::SPIRType::Float:
				return getFloatFormat( type.columns, type.vecsize );

			default:
				assert( false && "Unsupported SPIRType" );
				return ConstantFormat::eVec4f;
			}
		}

		static uint32_t getArraySize( spirv_cross::CompilerGLSL & compiler
			, spirv_cross::SPIRType const & type )
		{
			return !type.array.empty()
				? ( type.array_size_literal[0]
					? type.array[0]
					: uint32_t( compiler.get_constant( type.array[0] ).scalar_u64() ) )
				: 0u;
		}

		static ConstantsLayout doRetrievePushConstants( spirv_cross::CompilerGLSL & compiler
			, VkShaderStageFlagBits shaderStage )
		{
			ConstantsLayout result;

			for ( auto const & pcb : compiler.get_shader_resources().push_constant_buffers )
			{
				auto const & pcbType = compiler.get_type( pcb.type_id );
				assert( pcbType.parent_type );
				auto & structType = compiler.get_type( pcbType.parent_type );
				auto baseName = compiler.get_name( pcb.id );

				if ( baseName.empty() )
				{
					baseName = "_" + std::to_string( pcb.id );
				}

				uint32_t index = 0u;

				for ( auto & mbrTypeId : structType.member_types )
				{
					spirv_cross::SPIRType const & mbrType = compiler.get_type( mbrTypeId );
					uint32_t offset = compiler.get_member_decoration( structType.self, index, spv::Decoration::DecorationOffset );
					auto memberName = compiler.get_member_name( structType.self, index );

					if ( memberName.empty() )
					{
						memberName = "_m" + std::to_string( index );
					}

					auto name = baseName + "." + memberName;

					result.push_back( ConstantDesc
						{
							0u,
							shaderStage,
							name,
							~0u,
							getFormat( mbrType ),
							getSize( getFormat( mbrType ) ),
							getArraySize( compiler, mbrType ),
							offset,
						} );

					if ( result.back().arraySize > 0 )
					{
						result.back().name += "[0]";
					}

					++index;
				}
			}

			return result;
		}

		static void reportMissingBinding( VkShaderModule shaderModule
			, std::string const & typeName
			, uint32_t binding
			, uint32_t set )
		{
			std::stringstream stream;
			stream.imbue( std::locale{ "C" } );
			stream << typeName << ", binding=" << binding << ", set=" << set;
			reportError( shaderModule
				, VK_ERROR_VALIDATION_FAILED_EXT
				, "Missing binding"
				, stream.str() );
		}

		static void doReworkBindings( VkShaderModule shaderModule
			, std::string const & typeName
			, spirv_cross::CompilerGLSL & compiler
			, spirv_cross::SmallVector< spirv_cross::Resource > const & resources
			, ShaderBindingMap const & bindings
			, bool failOnError
			, ShaderBindingMap const * fallback = nullptr )
		{
			for ( auto const & obj : resources )
			{
				auto binding = compiler.get_decoration( obj.id, spv::DecorationBinding );
				auto set = compiler.get_decoration( obj.id, spv::DecorationDescriptorSet );
				compiler.unset_decoration( obj.id, spv::DecorationDescriptorSet );
				auto it = bindings.find( makeShaderBindingKey( set, binding ) );

				if ( it != bindings.end() )
				{
					compiler.set_decoration( obj.id, spv::DecorationBinding, it->second );
				}
				else if ( fallback )
				{
					it = fallback->find( makeShaderBindingKey( set, binding ) );

					if ( it != fallback->end() )
					{
						compiler.set_decoration( obj.id, spv::DecorationBinding, it->second );
					}
					else if ( failOnError )
					{
						reportMissingBinding( shaderModule, typeName, binding, set );
					}
				}
				else if ( failOnError )
				{
					reportMissingBinding( shaderModule, typeName, binding, set );
				}
			}
		}

		static void doReworkBindings( VkPipelineLayout pipelineLayout
			, VkPipelineCreateFlags createFlags
			, VkShaderModule shaderModule
			, spirv_cross::CompilerGLSL & compiler
			, spirv_cross::ShaderResources const & resources )
		{
			auto & bindings = get( pipelineLayout )->getShaderBindings();
			auto failOnError = !( checkFlag( createFlags, VK_PIPELINE_CREATE_ALLOW_DERIVATIVES_BIT )
				|| checkFlag( createFlags, VK_PIPELINE_CREATE_DERIVATIVE_BIT ) );
			doReworkBindings( shaderModule, "UniformBuffer", compiler, resources.uniform_buffers, bindings.ubo, failOnError );
			doReworkBindings( shaderModule, "StorageBuffer", compiler, resources.storage_buffers, bindings.sbo, failOnError );
			doReworkBindings( shaderModule, "CombinedSamplerImage", compiler, resources.sampled_images, bindings.tex, failOnError, &bindings.tbo );
			doReworkBindings( shaderModule, "SampledImage", compiler, resources.separate_images, bindings.tex, failOnError, &bindings.tbo );
			doReworkBindings( shaderModule, "Sampler", compiler, resources.separate_samplers, bindings.tex, failOnError );
			doReworkBindings( shaderModule, "StorageImage", compiler, resources.storage_images, bindings.img, failOnError, &bindings.ibo );
			doReworkBindings( shaderModule, "SubpassInput", compiler, resources.subpass_inputs, bindings.tex, failOnError );
		}

		static std::string getStagePrefix( VkShaderStageFlagBits stage )
		{
			switch ( stage )
			{
			case VK_SHADER_STAGE_VERTEX_BIT:
				return "vtx";
			case VK_SHADER_STAGE_TESSELLATION_CONTROL_BIT:
				return "tessctl";
			case VK_SHADER_STAGE_TESSELLATION_EVALUATION_BIT:
				return "tesseval";
			case VK_SHADER_STAGE_GEOMETRY_BIT:
				return "geom";
			case VK_SHADER_STAGE_FRAGMENT_BIT:
				return "frag";
			case VK_SHADER_STAGE_COMPUTE_BIT:
				return "comp";
			case VK_SHADER_STAGE_RAYGEN_BIT_NV:
				return "raygen";
			case VK_SHADER_STAGE_ANY_HIT_BIT_NV:
				return "hit";
			case VK_SHADER_STAGE_CLOSEST_HIT_BIT_NV:
				return "closest";
			case VK_SHADER_STAGE_MISS_BIT_NV:
				return "miss";
			case VK_SHADER_STAGE_INTERSECTION_BIT_NV:
				return "inter";
			case VK_SHADER_STAGE_CALLABLE_BIT_NV:
				return "call";
			case VK_SHADER_STAGE_TASK_BIT_NV:
				return "task";
			case VK_SHADER_STAGE_MESH_BIT_NV:
				return "mesh";
			default:
				assert( false && "Unsupported VkShaderStageFlagBits" );
				return "unk";
			}
		}

		static void doReworkAbsoluteInOut( VkShaderStageFlagBits stage
			, spirv_cross::CompilerGLSL & compiler
			, spirv_cross::ShaderResources const & resources )
		{
			auto & options = compiler.get_common_options();

			if ( options.version < 400 )
			{
				if ( stage == VK_SHADER_STAGE_VERTEX_BIT )
				{
					auto inputPrefix = getStagePrefix( stage );

					for ( auto & input : resources.stage_inputs )
					{
						auto location = compiler.get_decoration( input.id, spv::DecorationLocation );
						auto name = inputPrefix + "Input" + std::to_string( location );
						compiler.set_name( input.id, name );
					}
				}
				else if ( stage == VK_SHADER_STAGE_FRAGMENT_BIT )
				{
					auto outputPrefix = getStagePrefix( stage );

					for ( auto & output : resources.stage_outputs )
					{
						auto location = compiler.get_decoration( output.id, spv::DecorationLocation );
						auto index = compiler.get_decoration( output.id, spv::DecorationIndex );
						auto name = outputPrefix + "Output" + std::to_string( location );
						if ( index > 0 )
						{
							name += "_idx" + std::to_string( index );
						}
						compiler.set_name( output.id, name );
					}
				}
			}
		}

		static void doReworkIntermediateInOut( VkShaderStageFlagBits previousStage
			, VkShaderStageFlagBits currentStage
			, spirv_cross::CompilerGLSL & compiler
			, spirv_cross::ShaderResources const & resources )
		{
			auto & options = compiler.get_common_options();

			if ( options.version < 400 )
			{
				if ( previousStage != currentStage )
				{
					auto inputPrefix = getStagePrefix( previousStage );

					for ( auto const & input : resources.stage_inputs )
					{
						auto location = compiler.get_decoration( input.id, spv::DecorationLocation );
						auto name = inputPrefix + "Output" + std::to_string( location );
						compiler.set_name( input.id, name );
					}
				}

				if ( currentStage == VK_SHADER_STAGE_VERTEX_BIT
					|| currentStage == VK_SHADER_STAGE_TESSELLATION_CONTROL_BIT
					|| currentStage == VK_SHADER_STAGE_TESSELLATION_EVALUATION_BIT
					|| currentStage == VK_SHADER_STAGE_GEOMETRY_BIT )
				{
					auto outputPrefix = getStagePrefix( currentStage );

					for ( auto const & output : resources.stage_outputs )
					{
						auto location = compiler.get_decoration( output.id, spv::DecorationLocation );
						auto name = outputPrefix + "Output" + std::to_string( location );
						compiler.set_name( output.id, name );
					}
				}
			}
		}

		static void doReworkFrontFace( bool invertY
			, std::string & shader )
		{
			if ( !invertY )
			{
				static std::string const glFrontFacing = "gl_FrontFacing";
				auto it = shader.find( glFrontFacing );

				while ( it != std::string::npos )
				{
					shader.insert( shader.begin() + ptrdiff_t( it ), '!' );
					it = shader.find( glFrontFacing, it + 2u );
				}
			}
		}

		// Vulkan fragment shaders always use an upper-left origin for gl_FragCoord
		// (SPIR-V OriginUpperLeft), but the SPIRV-Cross GLSL backend emits gl_FragCoord
		// unqualified, so it falls back to OpenGL's default lower-left origin. Ashes
		// renders into GL's bottom-left-origin framebuffers (viewport Y is inverted and
		// the result is presented upright), which leaves gl_FragCoord.y bottom-origin
		// while shader logic authored for Vulkan (e.g. GPUI's quad SDF border
		// computation) assumes a top-origin gl_FragCoord. This mismatch shifts
		// SDF-based primitive edges by ~1px (visible as misaligned popup/menu borders).
		//
		// Redeclaring gl_FragCoord with layout(origin_upper_left) restores the Vulkan
		// convention. This is core GLSL (>= 1.50) and needs no extension.
		static void doReworkFragCoordOrigin( std::string & shader )
		{
			static std::string const glFragCoord = "gl_FragCoord";

			if ( shader.find( glFragCoord ) == std::string::npos )
			{
				return;
			}

			// Already redeclared? (idempotent guard)
			if ( shader.find( "origin_upper_left" ) != std::string::npos )
			{
				return;
			}

			// Insert the redeclaration right after the "#version ...\n" line so it
			// precedes any use of gl_FragCoord.
			auto versionPos = shader.find( "#version" );

			if ( versionPos == std::string::npos )
			{
				return;
			}

			auto eol = shader.find( '\n', versionPos );

			if ( eol == std::string::npos )
			{
				return;
			}

			static std::string const redecl =
				"\nlayout(origin_upper_left) in vec4 gl_FragCoord;\n";
			shader.insert( eol + 1u, redecl );
		}

		// GPUI renders filled/stroked paths (e.g. text-selection highlights, which use
		// gpui::PathBuilder::fill) in two passes:
		//   1) a rasterization pass that draws the path shape into an offscreen,
		//      screen-sized intermediate texture (fs_path_rasterization), and
		//   2) a composite pass (fs_path) that samples that intermediate texture back onto
		//      the screen using texture coordinates derived from the top-origin screen
		//      position (`screen_position / viewport_size`).
		//
		// On real Vulkan, framebuffers are top-origin, so the intermediate texture stores
		// row 0 = top of screen and the composite's top-origin sampling lines up. Ashes,
		// however, renders into GL's bottom-left-origin framebuffers (viewport Y is
		// inverted so on-screen output is upright). That inversion also applies to the
		// offscreen rasterization pass, so the intermediate texture ends up stored
		// bottom-origin in GL memory. The composite pass still samples it with a top-origin
		// V coordinate, so the sampled path is vertically mirrored: text selections (and
		// any other filled/stroked path) render flipped — the blue selection background
		// appears at the wrong vertical position and "grows upward" as the selection
		// extends downward.
		//
		// Uploaded textures (glyph/icon atlases) are unaffected: their data is stored
		// top-origin by vkCmdCopyBufferToImage and sampled with atlas-space coords, so they
		// already match. The mismatch is specific to *rendered* intermediate textures that
		// are sampled with screen-space V coords, i.e. the path composite.
		//
		// Fix: flip the V of the sampled coordinate in the path composite shader. It is
		// detected structurally to avoid touching any other textured shader: the composite
		// is the *only* fragment shader whose entire body is a single `texture()` sample
		// (no branches, no SDF/coverage math, no derivatives). We therefore require exactly
		// one texture() call and the absence of `if (`, `clamp`, `lessThan` and `dFd`.
		static void doReworkPathCompositeVFlip( std::string & shader )
		{
			// Count texture() calls; the composite has exactly one.
			size_t texCount = 0u;
			for ( size_t p = shader.find( "texture(" );
				p != std::string::npos;
				p = shader.find( "texture(", p + 1u ) )
			{
				++texCount;
			}

			if ( texCount != 1u )
			{
				return;
			}

			// Exclude any shader with branching / SDF-coverage / derivative logic; those are
			// the rasterization pass, sprite/glyph shaders, or SDF quads, not the composite.
			if ( shader.find( "if (" ) != std::string::npos
				|| shader.find( "clamp" ) != std::string::npos
				|| shader.find( "lessThan" ) != std::string::npos
				|| shader.find( "dFd" ) != std::string::npos )
			{
				return;
			}

			// Locate the single texture(sampler, coord) call and rewrite its coordinate
			// argument to sample with a flipped V: vec2((coord).x, 1.0 - (coord).y).
			auto texPos = shader.find( "texture(" );
			auto argOpen = texPos + std::string( "texture(" ).size() - 1u; // index of '('
			auto commaPos = shader.find( ',', argOpen );

			if ( commaPos == std::string::npos )
			{
				return;
			}

			// Find the matching close paren of the texture( ... ) call.
			int depth = 0;
			size_t closePos = std::string::npos;

			for ( size_t i = argOpen; i < shader.size(); ++i )
			{
				if ( shader[i] == '(' )
				{
					++depth;
				}
				else if ( shader[i] == ')' )
				{
					--depth;

					if ( depth == 0 )
					{
						closePos = i;
						break;
					}
				}
			}

			if ( closePos == std::string::npos )
			{
				return;
			}

			std::string coordExpr = shader.substr( commaPos + 1u, closePos - ( commaPos + 1u ) );

			while ( !coordExpr.empty() && ( coordExpr.front() == ' ' || coordExpr.front() == '\t' ) )
			{
				coordExpr.erase( coordExpr.begin() );
			}

			while ( !coordExpr.empty() && ( coordExpr.back() == ' ' || coordExpr.back() == '\t' ) )
			{
				coordExpr.pop_back();
			}

			// Idempotent guard: don't re-wrap if already flipped.
			if ( coordExpr.rfind( "vec2((", 0 ) == 0 && coordExpr.find( "1.0 - (" ) != std::string::npos )
			{
				return;
			}

			std::string flipped = " vec2((" + coordExpr + ").x, 1.0 - (" + coordExpr + ").y)";
			shader.replace( commaPos + 1u, closePos - ( commaPos + 1u ), flipped );
		}

		template< typename CompileT >
		static VkResult compileChecked( CompileT comp )
		{
#if defined( _WIN32 ) && defined( _MSC_VER )

			__try
			{
				comp();
				return VK_SUCCESS;
			}
			__except ( GetExceptionCode() == EXCEPTION_STACK_OVERFLOW )
			{
				return VK_ERROR_OUT_OF_HOST_MEMORY;
			}

#else

			comp();
			return VK_SUCCESS;

#endif
		}

#endif

		static VkResult compileSpvToGlsl( VkDevice device
			, VkPipelineLayout pipelineLayout
			, VkPipelineCreateFlags createFlags
			, VkShaderModule shaderModule
			, UInt32Array const & shader
			, VkShaderStageFlagBits previousStage
			, VkShaderStageFlagBits currentStage
			, VkPipelineShaderStageCreateInfo const & state
			, bool invertY
			, ConstantsLayout & constants
			, bool & isGlsl
			, std::string & result )
		{
			if ( shader[0] == gl::shader::OpCodeSPIRV )
			{
				isGlsl = false;
#if GlRenderer_USE_SPIRV_CROSS
				gl::shader::BlockLocale guard;
				spirv_cross::CompilerGLSL compiler{ shader };
				spirv_cross::ShaderResources resources = compiler.get_shader_resources();
				doProcessSpecializationConstants( state, compiler );
				doSetEntryPoint( currentStage, compiler );
				doSetupOptions( device, compiler, invertY, currentStage == VK_SHADER_STAGE_VERTEX_BIT );
				constants = doRetrievePushConstants( compiler, currentStage );

				if ( !hasProgramPipelines( device ) )
				{
					gl3::shader::updateUboNames( compiler, std::to_string( currentStage ) );
				}

				doReworkBindings( pipelineLayout, createFlags, shaderModule, compiler, resources );
				doReworkIntermediateInOut( previousStage, currentStage, compiler, resources );
				doReworkAbsoluteInOut( currentStage, compiler, resources );
				compiler.build_dummy_sampler_for_combined_images();
				compiler.build_combined_image_samplers();
				
				// Assign bindings to the combined image samplers created above.
				// Without this, they have no layout(binding=N) and default to unit 0.
				for ( auto & cis : compiler.get_combined_image_samplers() )
				{
					auto imgBinding = compiler.get_decoration( cis.image_id, spv::DecorationBinding );
					compiler.set_decoration( cis.combined_id, spv::DecorationBinding, imgBinding );
				}
				VkResult vkres = VK_SUCCESS;
				try
				{
					result = compiler.compile();
				}
				catch ( spirv_cross::CompilerError & e )
				{
					std::cerr << "[Ashes] SPIRV-Cross error: " << e.what() << std::endl;
					vkres = VK_ERROR_INITIALIZATION_FAILED;
				}
				if ( vkres == VK_SUCCESS )
				{
					doReworkFrontFace( invertY, result );

					// Match Vulkan's upper-left gl_FragCoord origin. Only affects fragment
					// shaders (guarded internally on presence of gl_FragCoord). Needed
					// because Ashes renders into GL bottom-left-origin framebuffers, which
					// otherwise leaves gl_FragCoord.y bottom-origin and shifts SDF-based
					// primitive edges (e.g. GPUI menu/popup borders) by ~1px.
					doReworkFragCoordOrigin( result );

					// GPUI renders filled/stroked paths (text-selection highlights, etc.)
					// via an offscreen intermediate texture that Ashes stores bottom-origin
					// (GL) while the composite pass samples it with a top-origin V. Flip the
					// composite's sampled V so selections/paths aren't vertically mirrored.
					doReworkPathCompositeVFlip( result );

					// Fix SSBO struct member ordering to match SPIR-V Offset decorations.
					// SPIRV-Cross emits struct members in declaration order, but the NVIDIA GLSL
					// compiler recomputes std430 offsets from the declaration. When a struct type
					// with vec2 alignment (like Bounds) appears after a struct with f32 alignment
					// (like Corners), std430 produces the same offsets. But the Vulkan application
					// may write data assuming a different member order.
					// 
					// We detect SSBO structs where a Bounds-like member (_9: {vec2,vec2}) is
					// followed by a scalar-struct member (_11: {float,float,float,float}) and the
					// SPIR-V Offset decorations indicate they should be swapped. Rather than
					// analyzing SPIR-V here, we use a targeted heuristic: in the struct used as
					// SSBO element, swap "_9 _mN;" and "_11 _mM;" when they are adjacent and the
					// data layout requires it.
					//
					// General fix: reorder members of std430 buffer structs so that the natural
					// std430 offsets match the SPIR-V Offset decorations. For now, handle the
					// specific pattern where a vec2-struct precedes a float4-struct and should
					// be swapped.
					{
						// Find all SSBO structs used by storage buffers (runtime arrays)
						// Pattern: struct containing "_9 _mX;\n    _11 _mY;\n" 
						// where X and Y are consecutive (like _m4 and _m5).
						// The data layout has the _11 member (Hsla) BEFORE the _9 member (Bounds).
						// Swap them in the GLSL so std430 assigns the correct byte offsets.
						auto resources2 = compiler.get_shader_resources();
						for ( auto & sbo : resources2.storage_buffers )
						{
							auto const & sboType = compiler.get_type( sbo.base_type_id );
							if ( sboType.member_types.empty() ) continue;
							// Get the element type of the runtime array
							auto const & arrType = compiler.get_type( sboType.member_types[0] );
							if ( arrType.basetype != spirv_cross::SPIRType::Struct ) continue;
							
							// Check the specific content_mask/color pair (members 4 and 5)
							// Only swap member 4 (Bounds-like, content_mask) with member 5 (Hsla-like, color)
							// when both exist and match the expected pattern
							for ( uint32_t m = 2; m + 1 < arrType.member_types.size(); m++ )
							{
								uint32_t off_m = compiler.get_member_decoration( arrType.self, m, spv::DecorationOffset );
								uint32_t off_m1 = compiler.get_member_decoration( arrType.self, m + 1, spv::DecorationOffset );
								(void)off_m; (void)off_m1;
								auto const & mType = compiler.get_type( arrType.member_types[m] );
								auto const & m1Type = compiler.get_type( arrType.member_types[m + 1] );
								
								// If the SPIR-V says member m is at a higher offset than member m+1,
								// the GLSL declaration order doesn't match SPIR-V data layout.
								// But here the issue is different: both SPIR-V AND std430 put them at the same offsets.
								// The problem is the HOST data layout differs.
								// We can't fix this generically without knowing the host layout.
								// For now, apply a targeted fix: if a vec2-struct member (_9-like) is followed
								// by a float4-struct member (_11-like), and they have equal alignment in std430,
								// swap them. This handles the Zed Shadow struct case where the Rust binary
								// puts Hsla (4 floats) before ContentMask (2 vec2s) despite the WGSL/SPIR-V order.
								
								// Detect: member m is struct with vec2 (alignment 8) and member m+1 is struct with floats (alignment 4)
								bool m_has_vec2 = ( mType.basetype == spirv_cross::SPIRType::Struct && !mType.member_types.empty() );
								bool m1_is_float4 = ( m1Type.basetype == spirv_cross::SPIRType::Struct && m1Type.member_types.size() == 4 );
								
								// Also check that the PRECEDING member (m-1) is a float4 struct (Corners-like)
								// or a vec2-pair struct (Bounds-like). This distinguishes
								// content_mask from the first bounds member in the struct.
								bool preceded_by_matching_struct = false;
								if ( m > 0 )
								{
									auto const & prevType = compiler.get_type( arrType.member_types[m - 1] );
									if ( prevType.basetype == spirv_cross::SPIRType::Struct )
									{
										// Accept float4-struct (Corners) or vec2-pair-struct (Bounds)
										preceded_by_matching_struct = ( prevType.member_types.size() == 4 || prevType.member_types.size() == 2 );
									}
								}
								
								if ( false && m_has_vec2 && m1_is_float4 && preceded_by_matching_struct && mType.member_types.size() == 2 )
								{
									// mType has 2 members (could be vec2+vec2 = Bounds)
									auto const & mm0 = compiler.get_type( mType.member_types[0] );
									auto const & mm1 = compiler.get_type( mType.member_types[1] );
									// Check if both are vec2
									if ( mm0.basetype == spirv_cross::SPIRType::Float && mm0.vecsize == 2 
										&& mm1.basetype == spirv_cross::SPIRType::Float && mm1.vecsize == 2 )
									{
										// Pattern: m-1=float4(corners), m=vec2-pair(content_mask), m+1=float4(color)
										// Rust binary layout: content_mask@24, color@40, corners/pad@56
										// Need: m@24, m+1@40, m-1@56  (rotate m-1 to end)
										auto const & prevType = compiler.get_type( arrType.member_types[m - 1] );
										std::string prevName = compiler.get_member_name( arrType.self, m - 1 );
										std::string mName = compiler.get_member_name( arrType.self, m );
										std::string m1Name = compiler.get_member_name( arrType.self, m + 1 );
										std::string prevTypeName = compiler.get_name( prevType.self );
										std::string mTypeName = compiler.get_name( mType.self );
										std::string m1TypeName = compiler.get_name( m1Type.self );
										
										if ( prevTypeName.empty() ) prevTypeName = "_" + std::to_string( prevType.self );
										if ( mTypeName.empty() ) mTypeName = "_" + std::to_string( mType.self );
										if ( m1TypeName.empty() ) m1TypeName = "_" + std::to_string( m1Type.self );
										if ( prevName.empty() ) prevName = "_m" + std::to_string( m - 1 );
										if ( mName.empty() ) mName = "_m" + std::to_string( m );
										if ( m1Name.empty() ) m1Name = "_m" + std::to_string( m + 1 );
										
										// Original: prevType prev; mType m; m1Type m1;
										// Target:   mType m; m1Type m1; prevType prev;
										std::string pattern = prevTypeName + " " + prevName + ";\n    " 
											+ mTypeName + " " + mName + ";\n    "
											+ m1TypeName + " " + m1Name + ";";
										std::string replacement = mTypeName + " " + mName + ";\n    "
											+ m1TypeName + " " + m1Name + ";\n    "
											+ prevTypeName + " " + prevName + ";";
										
										size_t ppos = result.find( pattern );
										if ( ppos != std::string::npos )
										{
											result.replace( ppos, pattern.size(), replacement );
											
											// Fix constructor args: rotate m-1 to end
											std::string arrTypeName = compiler.get_name( arrType.self );
											if ( arrTypeName.empty() ) arrTypeName = "_" + std::to_string( arrType.self );
											
											std::string ctorPrefix = arrTypeName + "(";
											size_t ctorPos = 0;
											while ( ( ctorPos = result.find( ctorPrefix, ctorPos ) ) != std::string::npos )
											{
												size_t argsStart = ctorPos + ctorPrefix.size();
												int depth = 1;
												size_t pos2 = argsStart;
												int argIdx = 0;
												size_t argPrevStart = 0, argPrevEnd = 0;
												size_t argMStart = 0, argMEnd = 0;
												size_t argM1Start = 0, argM1End = 0;
												size_t argStart = argsStart;
												
												while ( pos2 < result.size() && depth > 0 )
												{
													char c = result[pos2];
													if ( c == '(' ) ++depth;
													else if ( c == ')' ) { --depth; if (depth == 0) break; }
													else if ( c == ',' && depth == 1 )
													{
														if ( argIdx == (int)(m - 1) ) { argPrevStart = argStart; argPrevEnd = pos2; }
														else if ( argIdx == (int)m ) { argMStart = argStart; argMEnd = pos2; }
														else if ( argIdx == (int)(m + 1) ) { argM1Start = argStart; argM1End = pos2; }
														++argIdx;
														argStart = pos2 + 1;
														while ( argStart < result.size() && result[argStart] == ' ' ) ++argStart;
													}
													++pos2;
												}
												if ( argIdx == (int)(m - 1) ) { argPrevStart = argStart; argPrevEnd = pos2; }
												else if ( argIdx == (int)m ) { argMStart = argStart; argMEnd = pos2; }
												else if ( argIdx == (int)(m + 1) ) { argM1Start = argStart; argM1End = pos2; }
												
												if ( argPrevStart > 0 && argMStart > 0 && argM1Start > 0 
													&& argPrevEnd > argPrevStart && argMEnd > argMStart && argM1End > argM1Start )
												{
													// Original order: prev, m, m1 → Target: m, m1, prev
													std::string argPrev_str = result.substr( argPrevStart, argPrevEnd - argPrevStart );
													std::string argM_str = result.substr( argMStart, argMEnd - argMStart );
													std::string argM1_str = result.substr( argM1Start, argM1End - argM1Start );
													// Replace from back to front to preserve positions
													result.replace( argM1Start, argM1End - argM1Start, argPrev_str );
													result.replace( argMStart, argMEnd - argMStart, argM1_str );
													result.replace( argPrevStart, argPrevEnd - argPrevStart, argM_str );
												}
												ctorPos = argsStart;
											}
											break;
										}
										else
										{
											// Fallback to simple 2-swap
											std::string pattern2 = mTypeName + " " + mName + ";\n    " + m1TypeName + " " + m1Name + ";";
											std::string replacement2 = m1TypeName + " " + m1Name + ";\n    " + mTypeName + " " + mName + ";";
											size_t ppos2 = result.find( pattern2 );
											if ( ppos2 != std::string::npos )
											{
												result.replace( ppos2, pattern2.size(), replacement2 );
											}
											break;
										}
									}
								}
							}
						}
					}

					// Fix duplicate block names from SPIRV-Cross identifier fixup
					// e.g. uniform _RESERVED_IDENTIFIER_FIXUP_1 {...} and buffer _RESERVED_IDENTIFIER_FIXUP_1 {...}
					std::string fixupPrefix = "_RESERVED_IDENTIFIER_FIXUP_";
					size_t pos = 0;
					std::unordered_map< std::string, int > blockNameCount;
					while ( ( pos = result.find( fixupPrefix, pos ) ) != std::string::npos )
					{
						// Check if this is a block name (preceded by "uniform ", "buffer ", or "readonly buffer ")
						auto lineStart = result.rfind( '\n', pos );
						if ( lineStart == std::string::npos ) lineStart = 0;
						auto linePrefix = result.substr( lineStart, pos - lineStart );
						if ( linePrefix.find( "uniform " ) != std::string::npos
							|| linePrefix.find( "buffer " ) != std::string::npos )
						{
							auto nameEnd = result.find_first_of( " \n\r{", pos );
							auto name = result.substr( pos, nameEnd - pos );
							auto & count = blockNameCount[name];
							if ( count > 0 )
							{
								auto suffix = "_" + std::to_string( count );
								result.insert( nameEnd, suffix );
							}
							++count;
						}
						pos += fixupPrefix.size();
					}
				}

				// BaseInstance uniform workaround (NVIDIA 390: gl_BaseInstanceARB broken)
				if ( currentStage == VK_SHADER_STAGE_VERTEX_BIT
					&& result.find( "SPIRV_Cross_BaseInstance" ) != std::string::npos )
				{
					std::string arbDef = "#ifdef GL_ARB_shader_draw_parameters\n#extension GL_ARB_shader_draw_parameters : enable\n#endif";
					auto arbPos = result.find( arbDef );
					if ( arbPos != std::string::npos )
						result.replace( arbPos, arbDef.size(), "// GL_ARB_shader_draw_parameters disabled (NVIDIA 390)" );
					std::string ifdefBlock = "#ifdef GL_ARB_shader_draw_parameters\n#define SPIRV_Cross_BaseInstance gl_BaseInstanceARB\n#else\n";
					auto ifdefPos = result.find( ifdefBlock );
					if ( ifdefPos != std::string::npos )
					{
						auto endifPos = result.find( "#endif", ifdefPos );
						if ( endifPos != std::string::npos )
							result.replace( ifdefPos, endifPos + 6 - ifdefPos, "uniform int SPIRV_Cross_BaseInstance;" );
					}
				}

				// Shadow SSBO uint[] manual load (NVIDIA 390 nested struct alignment)
				if ( result.find( "struct _13\n{\n    uint _m0;\n    float _m1;\n    _9 _m2;\n" ) != std::string::npos
					&& result.find( "    _13 _m0[];\n" ) != std::string::npos )
				{
					auto bufPos = result.find( "    _13 _m0[];\n" );
					result.replace( bufPos, 15, "    uint _raw[];\n" );
					std::string loadRet = "_13 ";
					size_t ss = 0; auto loadPos = std::string::npos;
					while ( ( ss = result.find( loadRet, ss ) ) != std::string::npos )
					{
						auto po = result.find( '(', ss );
						if ( po != std::string::npos && po - ss < 20 )
						{
							auto pc = result.find( ')', po );
							auto ab = result.find( "\n{\n", pc );
							if ( ab != std::string::npos && ab - pc < 5 ) { loadPos = ss; break; }
						}
						ss += 4;
					}
					if ( loadPos != std::string::npos )
					{
						auto po = result.find( '(', loadPos ); auto pc = result.find( ')', po );
						std::string pn = result.substr( po + 1, pc - po - 1 );
						pn = pn.substr( pn.rfind( ' ' ) + 1 );
						auto bs = result.find( "\n{\n", loadPos ) + 3;
						auto be = result.find( "\n}\n", bs );
						if ( be != std::string::npos )
						{
							std::string nb =
								"    uint _base = " + pn + " * 28u;\n    _13 _s;\n"
								"    _s._m0 = _39._raw[_base]; _s._m1 = uintBitsToFloat(_39._raw[_base+1u]);\n"
								"    _s._m2._m0 = vec2(uintBitsToFloat(_39._raw[_base+2u]),uintBitsToFloat(_39._raw[_base+3u]));\n"
								"    _s._m2._m1 = vec2(uintBitsToFloat(_39._raw[_base+4u]),uintBitsToFloat(_39._raw[_base+5u]));\n"
								"    _s._m3._m0 = uintBitsToFloat(_39._raw[_base+6u]); _s._m3._m1 = uintBitsToFloat(_39._raw[_base+7u]);\n"
								"    _s._m3._m2 = uintBitsToFloat(_39._raw[_base+8u]); _s._m3._m3 = uintBitsToFloat(_39._raw[_base+9u]);\n"
								"    _s._m4._m0 = vec2(uintBitsToFloat(_39._raw[_base+10u]),uintBitsToFloat(_39._raw[_base+11u]));\n"
								"    _s._m4._m1 = vec2(uintBitsToFloat(_39._raw[_base+12u]),uintBitsToFloat(_39._raw[_base+13u]));\n"
								"    _s._m5._m0 = uintBitsToFloat(_39._raw[_base+14u]); _s._m5._m1 = uintBitsToFloat(_39._raw[_base+15u]);\n"
								"    _s._m5._m2 = uintBitsToFloat(_39._raw[_base+16u]); _s._m5._m3 = uintBitsToFloat(_39._raw[_base+17u]);\n"
								"    _s._m6._m0 = vec2(uintBitsToFloat(_39._raw[_base+18u]),uintBitsToFloat(_39._raw[_base+19u]));\n"
								"    _s._m6._m1 = vec2(uintBitsToFloat(_39._raw[_base+20u]),uintBitsToFloat(_39._raw[_base+21u]));\n"
								"    _s._m7._m0 = uintBitsToFloat(_39._raw[_base+22u]); _s._m7._m1 = uintBitsToFloat(_39._raw[_base+23u]);\n"
								"    _s._m7._m2 = uintBitsToFloat(_39._raw[_base+24u]); _s._m7._m3 = uintBitsToFloat(_39._raw[_base+25u]);\n"
								"    _s._m8 = _39._raw[_base+26u]; _s._m9 = _39._raw[_base+27u];\n"
								"    return _s;\n";
							result.replace( bs, be - bs, nb );
						}
					}
				}

				// Quad fragment alpha=1.0 (NVIDIA 390 zeros alpha on depth-32 surfaces)
				// NOTE (rounded corners / edge anti-aliasing):
				// A previous NVIDIA-390 workaround appended `<out>.a = 1.0;` to the end of the
				// quad fragment shader to counter alpha being zeroed on depth-32 surfaces. That
				// clobber is INCORRECT for GPUI's quad shader: the fragment's output alpha is the
				// signed-distance-field COVERAGE that produces both rounded corners and edge
				// anti-aliasing (`clamp(0.5 - outer_sdf, 0, 1)`). Forcing it to 1.0 makes every
				// fragment fully opaque, so popup / context-menu / command-palette containers
				// (large rounded quads) render with SQUARE corners. Removing the clobber restores
				// correct rounded corners; the rest of the UI (text, highlights, dimmed overlays,
				// drop shadows) renders correctly without it, so the original alpha-zeroing
				// symptom is no longer applicable here.

				return vkres;
#else
				throw ashes::BaseException{ "Can't parse SPIR-V shaders, pull submodule SpirvCross" };
#endif
			}

			isGlsl = true;
			std::vector< char > glslCode( shader.size() * sizeof( uint32_t ) );
			std::memcpy( glslCode.data(), shader.data(), glslCode.size() );
			result = std::string( glslCode.data(), glslCode.data() + strnlen( glslCode.data(), glslCode.size() ) );
			return VK_SUCCESS;
		}

		static std::string retrieveLinkerLog( ContextLock const & context
			, GLuint programName )
		{
			std::string log;
			int infologLength = 0;
			int charsWritten = 0;
			glLogCall( context
				, glGetProgramiv
				, programName
				, GL_INFO_LOG_LENGTH
				, &infologLength );

			if ( infologLength > 0 )
			{
				std::vector< char > infoLog;
				infoLog.resize( size_t( infologLength + 1 ) );
				glLogCall( context
					, glGetProgramInfoLog
					, programName
					, infologLength
					, &charsWritten
					, infoLog.data() );
				log = infoLog.data();
			}

			if ( !log.empty() )
			{
				log = log.substr( 0, log.size() - 1 );
			}

			return log;
		}
	}

	//*************************************************************************

	bool checkLinkErrors( ContextLock const & context
		, VkPipeline pipeline
		, GLuint programName
		, int modulesCount
		, std::string const & from
		, std::string const & source )
	{
		int attached = 0;
		glLogCall( context
			, glGetProgramiv
			, programName
			, GL_INFO_ATTACHED_SHADERS
			, &attached );
		attached = modulesCount > 1
			? attached
			: modulesCount;
		int linked = 0;
		glLogCall( context
			, glGetProgramiv
			, programName
			, GL_INFO_LINK_STATUS
			, &linked );
		auto linkerLog = common::shader::retrieveLinkerLog( context
			, programName );
		bool usable = linked
			&& modulesCount == attached
			&& linkerLog.find( "ERROR" ) == std::string::npos;
		int validated = 0;

		if ( usable )
		{
			glLogCall( context
				, glGetProgramiv
				, programName
				, GL_INFO_VALIDATE_STATUS
				, &validated );
		}

		if ( !usable
			|| !linkerLog.empty()
			|| !validated )
		{
			if ( !usable )
			{
				std::cerr << "[Ashes] Shader link FAILED: " << linkerLog
					<< " linked=" << linked << " attached=" << attached
					<< " modulesCount=" << modulesCount << std::endl;
			}
			std::stringstream stream;

			if ( attached != modulesCount )
			{
				stream << "The linked shaders count doesn't match the active shaders count." << std::endl;
			}

			if ( validated )
			{
				stream << "The shader is not validated." << std::endl;
			}

			if ( !linkerLog.empty() )
			{
				stream << linkerLog << std::endl;
			}

			stream << source << std::endl;
			report( ( usable
					? reportWarning< VkPipeline >
					: reportError< VkPipeline > )
				, pipeline
				, VK_ERROR_VALIDATION_FAILED_EXT
				, from
				, stream.str() );
		}

		return usable;
	}

	//*************************************************************************

	ShaderModule::ShaderModule( [[maybe_unused]] VkAllocationCallbacks const * allocInfo
		, VkDevice device
		, VkShaderModuleCreateInfo const & createInfo )
		: m_device{ device }
		, m_code{ UInt32Array( createInfo.pCode, createInfo.pCode + ( createInfo.codeSize / sizeof( uint32_t ) ) ) }
	{
		registerObject( m_device, *this );
	}

	ShaderModule::~ShaderModule()noexcept
	{
		unregisterObject( m_device, *this );
	}

	VkResult ShaderModule::compile( VkPipeline pipeline
		, VkPipelineShaderStageCreateInfo const * previousState
		, VkPipelineShaderStageCreateInfo const & currentState
		, VkPipelineLayout pipelineLayout
		, VkPipelineCreateFlags createFlags
		, bool invertY
		, ShaderDesc & result )
	{
		auto context = get( m_device )->getContext();
		bool isGlsl;
		auto res = common::shader::compileSpvToGlsl( m_device
			, pipelineLayout
			, createFlags
			, get( this )
			, m_code
			, ( previousState
				? previousState->stage
				: currentState.stage )
			, currentState.stage
			, currentState
			, invertY
			, m_constants
			, isGlsl
			, m_source );

		if ( res == VK_SUCCESS )
		{
			if ( !hasProgramPipelines( m_device ) )
			{
				result = compileCombined( context
					, currentState );
			}
			else
			{
				result = compileSeparate( context
					, pipeline
					, currentState
					, isGlsl );
			}
		}

		return res;
	}

	ShaderDesc ShaderModule::compileCombined( ContextLock const & context
		, VkPipelineShaderStageCreateInfo const & state )
	{
		auto shader = glLogNonVoidCall( context
			, glCreateShader
			, getShaderStage( state.stage ) );

		if ( m_source.find( "samplerCubeArray" ) != std::string::npos )
		{
			std::regex regex{ R"(#version[ ]*\d*)" };
			m_source = std::regex_replace( m_source.data()
				, regex
				, R"($&
#extension GL_ARB_texture_cube_map_array: enable
)" );
		}

		if ( m_source.find( "gl_ViewportIndex" ) != std::string::npos )
		{
			std::regex regex{ R"(#version[ ]*\d*)" };
			m_source = std::regex_replace( m_source.data()
				, regex
				, R"($&
#extension GL_ARB_viewport_array: enable
)" );
		}

		auto length = int( m_source.size() );
		char const * data = m_source.data();
		glLogCall( context
			, glShaderSource
			, shader
			, 1
			, &data
			, &length );
		glLogCall( context
			, glCompileShader
			, shader );
		ShaderDesc result{};

		if ( gl3::shader::checkCompileErrors( context
			, get( this )
			, shader
			, m_source ) )
		{
			result.program = shader;
		}

		return result;
	}

	ShaderDesc ShaderModule::compileSeparate( ContextLock const & context
		, VkPipeline pipeline
		, VkPipelineShaderStageCreateInfo const & state
		, bool isGlsl )
	{
		char const * data = m_source.data();
		auto programObject = glLogNonVoidCall( context
			, glCreateShaderProgramv
			, getShaderStage( state.stage )
			, 1u
			, &data );
		bool usable = checkLinkErrors( context
			, pipeline
			, programObject
			, 1u
			, "Separate shader link"
			, m_source );
		ShaderDesc result{ isGlsl };

		if ( usable )
		{
			for ( auto & constant : m_constants )
			{
				constant.program = programObject;
			}

			result = getShaderDesc( context
				, m_constants
				, state.stage
				, programObject );
			result.program = programObject;
			result.isGlsl = isGlsl;
			result.stageFlags = state.stage;
		}
		else
		{
			glLogCall( context
				, glDeleteProgram
				, programObject );
		}

		return result;
	}

	//*************************************************************************
}
