/*
This file belongs to Ashes.
See LICENSE file in root folder.
*/
#include "Command/Commands/GlCommandBase.hpp"

#include "Core/GlContextLock.hpp"
#include "Miscellaneous/GlDeviceMemory.hpp"
#include "Core/GlDevice.hpp"
#include "RenderPass/GlFrameBuffer.hpp"

#include "ashesgl_api.hpp"

#include <cstring>
#include <algorithm>
#include <cstdlib>
#include <iostream>
#include <vector>

extern "C" unsigned char glIsEnabled( unsigned int cap );
extern "C" unsigned int glGetError( void );
extern "C" void glGetBufferParameteriv( unsigned int target, unsigned int pname, int * params );
extern "C" void glBindBuffer( unsigned int target, unsigned int buffer );
extern "C" void glGetIntegerv( unsigned int pname, int* data );
extern "C" void glGetIntegeri_v( unsigned int target, unsigned int index, int * data );
extern "C" void glGetInteger64i_v( unsigned int target, unsigned int index, int64_t * data );
extern "C" void glGetFloati_v( unsigned int target, unsigned int index, float * data );
extern "C" void glGetVertexAttribiv( unsigned int index, unsigned int pname, int * params );
extern "C" void glGetVertexAttribPointerv( unsigned int index, unsigned int pname, void ** pointer );
extern "C" int glGetUniformLocation( unsigned int program, const char* name );
extern "C" void glUniform1i( int location, int v0 );

using ashes::operator==;
using ashes::operator!=;

namespace ashes::gl
{
	static void traceBaseInstanceBindings( ContextLock const & context
		, uint32_t firstInstance
		, uint32_t instanceCount )
	{
		if ( !std::getenv( "ASHES_TRACE_INSTANCE_BINDINGS" ) )
		{
			return;
		}

		static uint64_t count = 0u;
		++count;
		if ( count > 64u && ( count > 20000u || count % 200u != 0u ) )
		{
			return;
		}

		GLint program = 0;
		GLint framebuffer = 0;
		GLint vao = 0;
		glGetIntegerv( 0x8B8D, &program );
		glGetIntegerv( 0x8CA6, &framebuffer );
		glGetIntegerv( 0x85B5, &vao );
		std::cerr << "[Ashes instance bindings] draw=" << count
			<< " program=" << program << " fbo=" << framebuffer << " vao=" << vao
			<< " first=" << firstInstance << " count=" << instanceCount;
		for ( GLuint index = 0u; index < 8u; ++index )
		{
			GLint enabled = 0;
			glGetVertexAttribiv( index, 0x8622, &enabled );
			if ( !enabled )
			{
				continue;
			}
			GLint buffer = 0;
			GLint stride = 0;
			GLint divisor = 0;
			void * offset = nullptr;
			glGetVertexAttribiv( index, 0x889F, &buffer );
			glGetVertexAttribiv( index, 0x8624, &stride );
			glGetVertexAttribiv( index, 0x88FE, &divisor );
			glGetVertexAttribPointerv( index, 0x8645, &offset );
			std::cerr << " attr" << index << "=" << buffer << ":" << offset
				<< ":" << stride << ":" << divisor;
		}
		for ( GLuint index = 0u; index < 8u; ++index )
		{
			GLint buffer = 0;
			glGetIntegeri_v( 0x8A28, index, &buffer );
			if ( buffer )
			{
				int64_t start = 0;
				int64_t size = 0;
				glGetInteger64i_v( 0x8A29, index, &start );
				glGetInteger64i_v( 0x8A2A, index, &size );
				std::cerr << " ubo" << index << "=" << buffer << ":" << start << ":" << size;
			}
		}
		for ( GLuint index = 0u; index < 8u; ++index )
		{
			GLint buffer = 0;
			glGetIntegeri_v( 0x90D3 /* GL_SHADER_STORAGE_BUFFER_BINDING */, index, &buffer );
			if ( buffer )
			{
				int64_t start = 0;
				int64_t size = 0;
				glGetInteger64i_v( 0x90D4 /* GL_SHADER_STORAGE_BUFFER_START */, index, &start );
				glGetInteger64i_v( 0x90D5 /* GL_SHADER_STORAGE_BUFFER_SIZE */, index, &size );
				std::cerr << " ssbo" << index << "=" << buffer << ":" << start << ":" << size;
			}
		}
		GLint activeTexture = 0;
		glGetIntegerv( 0x84E0 /* GL_ACTIVE_TEXTURE */, &activeTexture );
		for ( GLuint index = 0u; index < 8u; ++index )
		{
			context->glActiveTexture( GlTextureUnit( GL_TEXTURE0 + index ) );
			GLint texture = 0;
			GLint sampler = 0;
			glGetIntegerv( 0x8069 /* GL_TEXTURE_BINDING_2D */, &texture );
			glGetIntegeri_v( 0x8919 /* GL_SAMPLER_BINDING */, index, &sampler );
			if ( texture || sampler )
			{
				std::cerr << " tex" << index << "=" << texture << ":" << sampler;
			}
		}
		context->glActiveTexture( GlTextureUnit( activeTexture ) );
		std::cerr << '\n';
	}

	static void traceBaseInstanceDraw( ContextLock const & context
		, char const * kind
		, uint32_t firstInstance
		, uint32_t instanceCount )
	{
		static uint32_t traceCount = 0u;

		if ( !std::getenv( "ASHES_DEBUG_RENDER" ) || traceCount >= 32u )
		{
			return;
		}

		++traceCount;
		GLint program = 0;
		GLint framebuffer = 0;
		GLint readFramebuffer = 0;
		GLint viewport[4]{};
		glGetIntegerv( 0x8B8D, &program );
		glGetIntegerv( 0x8CA6, &framebuffer );
		glGetIntegerv( 0x8CAA, &readFramebuffer );
		glGetIntegerv( 0x0BA2, viewport );

		if ( viewport[2] <= 0 || viewport[3] <= 0 )
		{
			return;
		}

		std::vector< uint8_t > pixels( size_t( viewport[2] ) * size_t( viewport[3] ) * 4u );
		context->m_glBindFramebuffer( GL_READ_FRAMEBUFFER, GLuint( framebuffer ) );
		context->m_glReadPixels( viewport[0], viewport[1]
			, viewport[2], viewport[3]
			, GL_FORMAT_RGBA, GL_UNSIGNED_BYTE, pixels.data() );
		context->m_glBindFramebuffer( GL_READ_FRAMEBUFFER, GLuint( readFramebuffer ) );
		size_t nonBlackPixels = 0u;

		for ( size_t i = 0u; i < pixels.size(); i += 4u )
		{
			if ( pixels[i] || pixels[i + 1u] || pixels[i + 2u] )
			{
				++nonBlackPixels;
			}
		}

		std::cerr << "[Ashes base draw pixels] kind=" << kind
			<< " program=" << program
			<< " fbo=" << framebuffer
			<< " viewport=" << viewport[2] << "x" << viewport[3]
			<< " firstInstance=" << firstInstance
			<< " instances=" << instanceCount
			<< " nonBlackPixels=" << nonBlackPixels
			<< " error=" << context->m_glGetError() << std::endl;
	}

	void apply( ContextLock const & context
		, CmdActiveTexture const & cmd )
	{
		glLogCall( context
			, glActiveTexture
			, GlTextureUnit( GL_TEXTURE0 + cmd.binding ) );
	}

	void apply( ContextLock const & context
		, CmdApplyDepthRanges const & cmd )
	{
		glLogCall( context
			, glDepthRangeArrayv
			, GLuint( cmd.first )
			, GLsizei( cmd.count )
			, cmd.depthRanges.data() );
	}

	void apply( ContextLock const & context
		, CmdApplyScissor const & cmd )
	{
		glLogCall( context
			, glScissor
			, GLint( cmd.scissor.offset.x )
			, GLint( cmd.scissor.offset.y )
			, GLsizei( cmd.scissor.extent.width )
			, GLsizei( cmd.scissor.extent.height ) );
	}

	void apply( ContextLock const & context
		, CmdApplyScissors const & cmd )
	{
		glLogCall( context
			, glScissorArrayv
			, GLuint( cmd.first )
			, GLsizei( cmd.count )
			, cmd.scissors.data() );
	}

	void apply( ContextLock const & context
		, CmdApplyViewport const & cmd )
	{
		glLogCall( context
			, glViewport
			, GLint( cmd.viewport.x )
			, GLint( cmd.viewport.y )
			, GLsizei( cmd.viewport.width )
			, GLsizei( cmd.viewport.height ) );
		glLogCall( context
			, glDepthRange
			, GLclampf( cmd.viewport.minDepth )
			, GLclampf( cmd.viewport.maxDepth ) );
		if ( std::getenv( "ASHES_TRACE_VIEWPORT" ) )
		{
			static uint32_t count = 0u;
			if ( count++ < 32u )
			{
				std::cerr << "[Ashes viewport] single=" << cmd.viewport.x << "," << cmd.viewport.y
					<< "," << cmd.viewport.width << "," << cmd.viewport.height
					<< " error=" << context->m_glGetError() << '\n';
			}
		}
	}

	void apply( ContextLock const & context
		, CmdApplyViewports const & cmd )
	{
		static uint32_t count = 0u;
		auto trace = std::getenv( "ASHES_TRACE_VIEWPORT" ) && cmd.count
			&& ( count < 16u || ( cmd.viewports[2] <= 100.0f && cmd.viewports[3] <= 32.0f ) )
			&& count < 100u;
		if ( trace )
		{
			context->m_glViewportArrayv( GLuint( cmd.first ), GLsizei( cmd.count ), cmd.viewports.data() );
			auto error = context->m_glGetError();
			float actual[4]{};
			glGetFloati_v( 0x0BA2, GLuint( cmd.first ), actual );
			std::cerr << "[Ashes viewport] array=" << cmd.viewports[0] << "," << cmd.viewports[1]
				<< "," << cmd.viewports[2] << "," << cmd.viewports[3]
				<< " actual=" << actual[0] << "," << actual[1] << "," << actual[2] << "," << actual[3]
				<< " error=" << error << '\n';
			++count;
		}
		else
		{
			glLogCall( context
				, glViewportArrayv
				, GLuint( cmd.first )
				, GLsizei( cmd.count )
				, cmd.viewports.data() );
		}
	}

	void apply( ContextLock const & context
		, CmdBeginQuery const & cmd )
	{
		glLogCall( context
			, glBeginQuery
			, GlQueryType( cmd.target )
			, GLuint( cmd.query ) );
	}

	void apply( ContextLock const & context
		, CmdBindBuffer const & cmd )
	{
		glLogCall( context
			, glBindBuffer
			, cmd.target
			, cmd.name );
		if ( std::getenv( "ASHES_DEBUG_TEXSUB" ) && cmd.target == GL_BUFFER_TARGET_PIXEL_UNPACK )
		{
			GLint bound = -1;
			glGetIntegerv( 0x88EF, &bound );
			auto const isBuffer = ashes::gl::getContext( context ).m_glIsBuffer( cmd.name );
			std::cerr << "[Ashes bind PIXEL_UNPACK] name=" << cmd.name
				<< " target=" << uint32_t( cmd.target )
				<< " isBuffer=" << int( isBuffer )
				<< " context=" << static_cast< void const * >( &ashes::gl::getContext( context ) )
				<< " boundNow=" << bound
				<< " ptr=" << ( void * ) ashes::gl::getContext( context ).m_glBindBuffer
				<< " err=" << glGetError() << std::endl;
			glBindBuffer( 0x88EC, cmd.name );
			glGetIntegerv( 0x88EF, &bound );
			GLint sz = -1;
			if ( bound ) glGetBufferParameteriv( 0x88EC, GL_BUFFER_PARAMETER_SIZE, &sz );
			std::cerr << "[Ashes bind PIXEL_UNPACK direct] boundNow=" << bound
				<< " size=" << sz << " err=" << glGetError() << std::endl;
		}
	}

	void apply( ContextLock const & context
		, CmdBindBufferRange const & cmd )
	{
		glLogCall( context
			, glBindBufferRange
			, cmd.target
			, cmd.binding
			, cmd.name
			, GLintptr( cmd.offset )
			, GLsizeiptr( cmd.range ) );

	}

	void apply( ContextLock const & context
		, CmdBindContextState const & cmd )
	{
		cmd.stack->apply( context, *cmd.state );
	}

	void apply( ContextLock const & context
		, CmdBindFramebuffer const & cmd )
	{
		if ( cmd.fbo != nullptr )
		{
			glLogCall( context
				, glBindFramebuffer
				, cmd.target
				, get( cmd.fbo )->getInternal() );
		}
		else
		{
			glLogCall( context
				, glBindFramebuffer
				, cmd.target
				, 0u );
		}
	}

	void apply( ContextLock const & context
		, CmdBindSrcFramebuffer const & cmd )
	{
		get( context.getDevice() )->ensureBlitFbos();
		auto fbo = get( context.getDevice() )->getBlitSrcFbo();

		if ( get( fbo )->getInternal() == GL_INVALID_INDEX )
		{
			glLogCall( context
				, glGenFramebuffers
				, 1
				, &get( fbo )->getInternal() );
		}

		glLogCall( context
			, glBindFramebuffer
			, cmd.target
			, get( fbo )->getInternal() );
	}

	void apply( ContextLock const & context
		, CmdBindDstFramebuffer const & cmd )
	{
		get( context.getDevice() )->ensureBlitFbos();
		auto fbo = get( context.getDevice() )->getBlitDstFbo();

		if ( get( fbo )->getInternal() == GL_INVALID_INDEX )
		{
			glLogCall( context
				, glGenFramebuffers
				, 1
				, &get( fbo )->getInternal() );
		}

		glLogCall( context
			, glBindFramebuffer
			, cmd.target
			, get( fbo )->getInternal() );
	}

	void apply( ContextLock const & context
		, CmdBindImage const & cmd )
	{
		glLogCall( context
			, glBindImageTexture
			, cmd.binding
			, cmd.name
			, GLint( cmd.baseMipLevel )
			, cmd.layerCount != 0 ? GL_TRUE : GL_FALSE
			, GLint( cmd.baseArrayLayer )
			, GL_ACCESS_TYPE_READ_WRITE
			, cmd.internal );
	}

	void apply( ContextLock const & context
		, CmdBindSampler const & cmd )
	{
		glLogCall( context
			, glBindSampler
			, cmd.binding
			, cmd.name );
	}

	void apply( ContextLock const & context
		, CmdBindTexture const & cmd )
	{
		glLogCall( context
			, glBindTexture
			, cmd.type
			, cmd.name );
	}

	void apply( ContextLock const & context
		, CmdBindVextexArray const & cmd )
	{
		if ( cmd.vao )
		{
			glLogCall( context
				, glBindVertexArray
				, cmd.vao->getVao() );
		}
		else
		{
			glLogCall( context
				, glBindVertexArray
				, 0u );
		}
	}

	void apply( ContextLock const & context
		, CmdBindVextexArrayObject const & cmd )
	{
		glLogCall( context
			, glBindVertexArray
			, cmd.vao );
	}

	void apply( ContextLock const & context
		, CmdBlendConstants const & cmd )
	{
		glLogCall( context
			, glBlendColor
			, cmd.blendConstant0
			, cmd.blendConstant1
			, cmd.blendConstant2
			, cmd.blendConstant3 );
	}

	void apply( ContextLock const & context
		, CmdBlendEquation const & cmd )
	{
		glLogCall( context
			, glBlendEquationSeparatei
			, cmd.index
			, cmd.color
			, cmd.alpha );
	}

	void apply( ContextLock const & context
		, CmdBlendFunc const & cmd )
	{
		glLogCall( context
			, glBlendFuncSeparatei
			, cmd.index
			, cmd.colorSrc
			, cmd.colorDst
			, cmd.alphaSrc
			, cmd.alphaDst );
	}

	void apply( ContextLock const & context
		, CmdBlitFramebuffer const & cmd )
	{
		glLogCall( context
			, glBlitFramebuffer
			, cmd.srcL
			, cmd.srcT
			, cmd.srcR
			, cmd.srcB
			, cmd.dstL
			, cmd.dstT
			, cmd.dstR
			, cmd.dstB
			, cmd.mask
			, cmd.filter );
	}

	void apply( ContextLock const & context
		, CmdCheckFramebuffer const & )
	{
		auto status = glLogNonVoidCall( context
			, glCheckFramebufferStatus
			, GL_FRAMEBUFFER );
		checkCompleteness( context.getDevice(), status );
	}

	void apply( ContextLock const & context
		, CmdCleanupFramebuffer const & cmd )
	{
		if ( ( *cmd.fbo ) != GL_INVALID_INDEX )
		{
			glLogCall( context
				, glDeleteFramebuffers
				, 1
				, cmd.fbo );
		}
	}

	void apply( ContextLock const & context
		, CmdClearBack const & cmd )
	{
		glLogCall( context
			, glClear
			, cmd.mask );
	}

	void apply( ContextLock const & context
		, CmdClearBackColour const & cmd )
	{
		glLogCall( context
			, glClearColor
			, cmd.color.float32[0]
			, cmd.color.float32[1]
			, cmd.color.float32[2]
			, cmd.color.float32[3] );
	}

	void apply( ContextLock const & context
		, CmdClearBackDepth const & cmd )
	{
		glLogCall( context
			, glClearDepth
			, cmd.depth );
	}

	void apply( ContextLock const & context
		, CmdClearBackStencil const & cmd )
	{
		glLogCall( context
			, glClearStencil
			, cmd.stencil );
	}

	void apply( ContextLock const & context
		, CmdClearBackDepthStencil const & cmd )
	{
		glLogCall( context
			, glClearDepth
			, cmd.depth );
		glLogCall( context
			, glClearStencil
			, cmd.stencil );
	}

	void apply( ContextLock const & context
		, CmdClearColour const & cmd )
	{
		if ( std::getenv( "ASHES_DEBUG_RENDER" ) )
		{
			static uint32_t clearTraceCount = 0u;
			if ( clearTraceCount < 128u )
			{
				GLint framebuffer = 0;
				glGetIntegerv( 0x8CA6, &framebuffer );
				std::cerr << "[Ashes clear] fbo=" << framebuffer
					<< " attachment=" << cmd.colourIndex
					<< " color=" << cmd.color.float32[0] << ","
					<< cmd.color.float32[1] << ","
					<< cmd.color.float32[2] << ","
					<< cmd.color.float32[3] << std::endl;
				++clearTraceCount;
			}
		}
		glLogCall( context
			, glClearBufferfv
			, GL_CLEAR_TARGET_COLOR
			, GLint( cmd.colourIndex )
			, cmd.color.float32 );
	}

	void apply( ContextLock const & context
		, CmdClearDepth const & cmd )
	{
		glLogCall( context
			, glDepthMask
			, GL_TRUE );
		glLogCall( context
			, glClearBufferfv
			, GL_CLEAR_TARGET_DEPTH
			, 0
			, &cmd.depth );
	}

	void apply( ContextLock const & context
		, CmdClearDepthStencil const & cmd )
	{
		glLogCall( context
			, glDepthMask
			, GL_TRUE );
		glLogCall( context
			, glClearBufferfi
			, GL_CLEAR_TARGET_DEPTH_STENCIL
			, 0
			, cmd.depthStencil.depth
			, GLint( cmd.depthStencil.stencil ) );
	}

	void apply( ContextLock const & context
		, CmdClearStencil const & cmd )
	{
		glLogCall( context
			, glDepthMask
			, GL_TRUE );
		glLogCall( context
			, glClearBufferiv
			, GL_CLEAR_TARGET_STENCIL
			, 0u
			, &cmd.stencil );
	}

	void apply( ContextLock const & context
		, CmdClearTexSubColor const & cmd )
	{
		glLogCall( context
			, glClearTexSubImage
			, cmd.name
			, GLint( cmd.mipLevel )
			, cmd.offset.x
			, cmd.offset.y
			, cmd.offset.z
			, GLsizei( cmd.extent.width )
			, GLsizei( cmd.extent.height )
			, GLsizei( cmd.extent.depth )
			, cmd.format
			, cmd.type
			, &cmd.color );
	}

	void apply( ContextLock const & context
		, CmdClearTexColorF const & cmd )
	{
		glLogCall( context
			, glClearTexImage
			, cmd.name
			, GLint( cmd.mipLevel )
			, cmd.format
			, GL_TYPE_F32
			, cmd.color.data() );
	}

	void apply( ContextLock const & context
		, CmdClearTexColorUI const & cmd )
	{
		glLogCall( context
			, glClearTexImage
			, cmd.name
			, GLint( cmd.mipLevel )
			, cmd.format
			, GL_TYPE_UI32
			, cmd.color.data() );
	}

	void apply( ContextLock const & context
		, CmdClearTexColorSI const & cmd )
	{
		glLogCall( context
			, glClearTexImage
			, cmd.name
			, GLint( cmd.mipLevel )
			, cmd.format
			, GL_TYPE_I32
			, cmd.color.data() );
	}

	void apply( ContextLock const & context
		, CmdClearTexDepth const & cmd )
	{
		glLogCall( context
			, glClearTexImage
			, cmd.name
			, GLint( cmd.mipLevel )
			, cmd.format
			, cmd.type
			, &cmd.depth );
	}

	void apply( ContextLock const & context
		, CmdClearTexDepthStencil const & cmd )
	{
		glLogCall( context
			, glClearTexImage
			, cmd.name
			, GLint( cmd.mipLevel )
			, cmd.format
			, cmd.type
			, &cmd.depthStencil.depth );
	}

	void apply( ContextLock const & context
		, CmdClearTexStencil const & cmd )
	{
		glLogCall( context
			, glClearTexImage
			, cmd.name
			, GLint( cmd.mipLevel )
			, cmd.format
			, cmd.type
			, &cmd.stencil );
	}

	void apply( ContextLock const & context
		, CmdColorMask const & cmd )
	{
		glLogCall( context
			, glColorMaski
			, cmd.index
			, cmd.r
			, cmd.g
			, cmd.b
			, cmd.a );
	}

	void apply( ContextLock const & context
		, CmdCompressedTexSubImage1D const & cmd )
	{
		glLogCall( context
			, glCompressedTexSubImage1D
			, cmd.copyTarget
			, GLint( cmd.mipLevel )
			, cmd.x
			, GLsizei( cmd.width )
			, cmd.format
			, GLsizei( cmd.imageSize )
			, getBufferOffset( cmd.bufferOffset ) );
	}

	void apply( ContextLock const & context
		, CmdCompressedTexSubImage2D const & cmd )
	{
		glLogCall( context
			, glCompressedTexSubImage2D
			, cmd.copyTarget
			, GLint( cmd.mipLevel )
			, cmd.x
			, cmd.y
			, GLsizei( cmd.width )
			, GLsizei( cmd.height )
			, cmd.format
			, GLsizei( cmd.imageSize )
			, getBufferOffset( cmd.bufferOffset ) );
	}

	void apply( ContextLock const & context
		, CmdCompressedTexSubImage3D const & cmd )
	{
		glLogCall( context
			, glCompressedTexSubImage3D
			, cmd.copyTarget
			, GLint( cmd.mipLevel )
			, cmd.x
			, cmd.y
			, cmd.z
			, GLsizei( cmd.width )
			, GLsizei( cmd.height )
			, GLsizei( cmd.depth )
			, cmd.format
			, GLsizei( cmd.imageSize )
			, getBufferOffset( cmd.bufferOffset ) );
	}

	void apply( ContextLock const & context
		, CmdCopyBufferSubData const & cmd )
	{
		if ( std::getenv( "ASHES_TRACE_INSTANCE_BINDINGS" ) )
		{
			static uint32_t count = 0u;
			if ( count++ < 512u )
			{
				GLint src = 0;
				GLint dst = 0;
				glGetIntegerv( 0x8F36, &src );
				glGetIntegerv( 0x8F37, &dst );
				std::cerr << "[Ashes buffer copy] src=" << src << ":" << cmd.copy.srcOffset
					<< " dst=" << dst << ":" << cmd.copy.dstOffset
					<< " size=" << cmd.copy.size << '\n';
			}
		}
		glLogCall( context
			, glCopyBufferSubData
			, cmd.srcTarget
			, cmd.dstTarget
			, GLintptr( cmd.copy.srcOffset )
			, GLintptr( cmd.copy.dstOffset )
			, GLsizeiptr( cmd.copy.size ) );
	}

	void apply( ContextLock const & context
		, CmdCopyImageSubData const & cmd )
	{
		glLogCall( context
			, glCopyImageSubData
			, cmd.srcName
			, cmd.srcTarget
			, GLint( cmd.copy.srcSubresource.mipLevel )
			, cmd.copy.srcOffset.x
			, cmd.copy.srcOffset.y
			, ( cmd.copy.srcSubresource.baseArrayLayer
				? GLint( cmd.copy.srcSubresource.baseArrayLayer )
				: GLint( cmd.copy.srcOffset.z ) )
			, cmd.dstName
			, cmd.dstTarget
			, GLint( cmd.copy.dstSubresource.mipLevel )
			, cmd.copy.dstOffset.x
			, cmd.copy.dstOffset.y
			, ( cmd.copy.dstSubresource.baseArrayLayer
				? GLint( cmd.copy.dstSubresource.baseArrayLayer )
				: GLint( cmd.copy.dstOffset.z ) )
			, GLsizei( cmd.copy.extent.width )
			, GLsizei( cmd.copy.extent.height )
			, ( cmd.copy.srcSubresource.layerCount > 1u
				? GLsizei( cmd.copy.srcSubresource.layerCount )
				: GLsizei( cmd.copy.extent.depth ) ) );
	}

	void apply( ContextLock const & context
		, CmdCullFace const & cmd )
	{
		glLogCall( context
			, glCullFace
			, cmd.value );
	}

	void apply( ContextLock const & context
		, CmdDepthFunc const & cmd )
	{
		glLogCall( context
			, glDepthFunc
			, cmd.value );
	}

	void apply( ContextLock const & context
		, CmdDepthMask const & cmd )
	{
		glLogCall( context
			, glDepthMask
			, GLboolean( cmd.value ) );
	}

	void apply( ContextLock const & context
		, CmdDepthRange const & cmd )
	{
		glLogCall( context
			, glDepthRange
			, cmd.min
			, cmd.max );
	}

	void apply( ContextLock const & context
		, CmdDisable const & cmd )
	{
		glLogCall( context
			, glDisable
			, cmd.value );
	}

	void apply( ContextLock const & context
		, CmdDispatch const & cmd )
	{
		glLogCall( context
			, glDispatchCompute
			, cmd.groupCountX
			, cmd.groupCountY
			, cmd.groupCountZ );
	}

	void apply( ContextLock const & context
		, CmdDispatchIndirect const & cmd )
	{
		glLogCall( context
			, glDispatchComputeIndirect
			, GLintptr( getBufferOffset( intptr_t( cmd.offset ) ) ) );
	}

	void apply( ContextLock const & context
		, CmdDownloadMemory const & cmd )
	{
		if ( std::getenv( "ASHES_TRACE_INSTANCE_BINDINGS" ) )
		{
			static uint32_t count = 0u;
			if ( count++ < 512u )
			{
				std::cerr << "[Ashes shadow download] buffer=" << get( cmd.memory )->getInternal()
					<< " offset=" << cmd.offset << " size=" << cmd.size << '\n';
			}
		}
		get( cmd.memory )->download( context
			, cmd.offset
			, cmd.size );
	}

	void apply( ContextLock const & context
		, CmdDraw const & cmd )
	{
		traceBaseInstanceBindings( context, 0u, cmd.instCount );
		static uint32_t drawTraceCount = 0u;
		if ( std::getenv( "ASHES_DEBUG_RENDER" ) && drawTraceCount < 32u )
		{
			GLint program = 0;
			GLint framebuffer = 0;
			GLint viewport[4]{};
			glGetIntegerv( 0x8B8D, &program );
			glGetIntegerv( 0x8CA6, &framebuffer );
			glGetIntegerv( 0x0BA2, viewport );
			std::cerr << "[Ashes draw] arrays program=" << program
				<< " fbo=" << framebuffer
				<< " viewport=" << viewport[0] << "," << viewport[1] << " "
				<< viewport[2] << "x" << viewport[3]
				<< " first=" << cmd.firstVertex
				<< " count=" << cmd.vtxCount
				<< " instances=" << cmd.instCount << std::endl;
			++drawTraceCount;
		}
		// Set SPIRV_Cross_BaseInstance = 0 for non-base-instance draws
		{
			GLint prog = 0;
			glGetIntegerv( 0x8B8D /*GL_CURRENT_PROGRAM*/, &prog );
			if ( prog != 0 )
			{
				int loc = glGetUniformLocation( prog, "SPIRV_Cross_BaseInstance" );
				if ( loc >= 0 )
					glUniform1i( loc, 0 );
			}
		}
		glLogCall( context
			, glDrawArraysInstanced
			, cmd.mode
			, GLint( cmd.firstVertex )
			, GLsizei( cmd.vtxCount )
			, GLsizei( cmd.instCount ) );
		if ( std::getenv( "ASHES_DEBUG_RENDER" ) && drawTraceCount <= 32u )
		{
			std::cerr << "[Ashes draw result] error=" << context->m_glGetError() << std::endl;
		}
		if ( std::getenv( "ASHES_DEBUG_RENDER" ) && drawTraceCount <= 6u )
		{
			GLint framebuffer = 0;
			GLint readFramebuffer = 0;
			GLint viewport[4]{};
			glGetIntegerv( 0x8CA6, &framebuffer );
			glGetIntegerv( 0x8CAA, &readFramebuffer );
			glGetIntegerv( 0x0BA2, viewport );
			if ( viewport[2] > 0 && viewport[3] > 0 )
			{
				std::vector< uint8_t > pixels( size_t( viewport[2] ) * size_t( viewport[3] ) * 4u );
				context->m_glBindFramebuffer( GL_READ_FRAMEBUFFER, GLuint( framebuffer ) );
				context->m_glReadPixels( viewport[0], viewport[1]
					, viewport[2], viewport[3]
					, GL_FORMAT_RGBA, GL_UNSIGNED_BYTE, pixels.data() );
				context->m_glBindFramebuffer( GL_READ_FRAMEBUFFER, GLuint( readFramebuffer ) );
				size_t nonBlackPixels = 0u;
				for ( size_t i = 0u; i < pixels.size(); i += 4u )
				{
					if ( pixels[i] || pixels[i + 1u] || pixels[i + 2u] )
					{
						++nonBlackPixels;
					}
				}
				std::cerr << "[Ashes draw pixels] fbo=" << framebuffer
					<< " previousReadFbo=" << readFramebuffer
					<< " size=" << viewport[2] << "x" << viewport[3]
					<< " nonBlackPixels=" << nonBlackPixels
					<< " error=" << context->m_glGetError() << std::endl;
			}
		}
	}

	void apply( ContextLock const & context
		, CmdDrawBaseInstance const & cmd )
	{
		traceBaseInstanceBindings( context, cmd.firstInstance, cmd.instCount );
		// Set SPIRV_Cross_BaseInstance uniform (NVIDIA 390: gl_BaseInstanceARB broken)
		{
			GLint prog = 0;
			glGetIntegerv( 0x8B8D /*GL_CURRENT_PROGRAM*/, &prog );
			if ( prog != 0 )
			{
				int loc = glGetUniformLocation( prog, "SPIRV_Cross_BaseInstance" );
				if ( loc >= 0 )
					glUniform1i( loc, int( cmd.firstInstance ) );
			}
		}
		glLogCall( context
			, glDrawArraysInstancedBaseInstance
			, cmd.mode
			, GLint( cmd.firstVertex )
			, GLsizei( cmd.vtxCount )
			, GLsizei( cmd.instCount )
			, GLuint( cmd.firstInstance ) );
		traceBaseInstanceDraw( context
			, "arrays"
			, cmd.firstInstance
			, cmd.instCount );
	}

	void apply( ContextLock const & context
		, CmdDrawBuffer const & cmd )
	{
		glLogCall( context
			, glDrawBuffer
			, cmd.target );
	}

	void apply( ContextLock const & context
		, CmdDrawBuffers const & cmd )
	{
		glLogCall( context
			, glDrawBuffers
			, GLsizei( cmd.count )
			, cmd.targets.data() );
	}

	void apply( ContextLock const & context
		, CmdDrawIndexed const & cmd )
	{
		traceBaseInstanceBindings( context, 0u, cmd.instCount );
		static uint32_t drawTraceCount = 0u;
		if ( std::getenv( "ASHES_DEBUG_RENDER" ) && drawTraceCount < 32u )
		{
			GLint program = 0;
			GLint framebuffer = 0;
			GLint viewport[4]{};
			glGetIntegerv( 0x8B8D, &program );
			glGetIntegerv( 0x8CA6, &framebuffer );
			glGetIntegerv( 0x0BA2, viewport );
			std::cerr << "[Ashes draw] indexed program=" << program
				<< " fbo=" << framebuffer
				<< " viewport=" << viewport[0] << "," << viewport[1] << " "
				<< viewport[2] << "x" << viewport[3]
				<< " count=" << cmd.indexCount
				<< " instances=" << cmd.instCount << std::endl;
			++drawTraceCount;
		}
		{
			GLint prog = 0;
			glGetIntegerv( 0x8B8D, &prog );
			if ( prog != 0 )
			{
				int loc = glGetUniformLocation( prog, "SPIRV_Cross_BaseInstance" );
				if ( loc >= 0 )
					glUniform1i( loc, 0 );
			}
		}
		glLogCall( context
			, glDrawElementsInstancedBaseVertex
			, cmd.mode
			, GLsizei( cmd.indexCount )
			, cmd.type
			, getBufferOffset( intptr_t( cmd.indexOffset ) )
			, GLsizei( cmd.instCount )
			, GLint( cmd.vertexOffset ) );
		if ( std::getenv( "ASHES_DEBUG_RENDER" ) && drawTraceCount <= 32u )
		{
			std::cerr << "[Ashes draw result] error=" << context->m_glGetError() << std::endl;
		}
	}

	void apply( ContextLock const & context
		, CmdDrawIndexedBaseInstance const & cmd )
	{
		traceBaseInstanceBindings( context, cmd.firstInstance, cmd.instCount );
		// Set SPIRV_Cross_BaseInstance uniform (NVIDIA 390: gl_BaseInstanceARB broken)
		{
			GLint prog = 0;
			glGetIntegerv( 0x8B8D /*GL_CURRENT_PROGRAM*/, &prog );
			if ( prog != 0 )
			{
				int loc = glGetUniformLocation( prog, "SPIRV_Cross_BaseInstance" );
				if ( loc >= 0 )
					glUniform1i( loc, int( cmd.firstInstance ) );
			}
		}
		glLogCall( context
			, glDrawElementsInstancedBaseVertexBaseInstance
			, cmd.mode
			, GLsizei( cmd.indexCount )
			, cmd.type
			, getBufferOffset( intptr_t( cmd.indexOffset ) )
			, GLsizei( cmd.instCount )
			, GLint( cmd.vertexOffset )
			, GLuint( cmd.firstInstance ) );
		traceBaseInstanceDraw( context
			, "indexed"
			, cmd.firstInstance
			, cmd.instCount );
	}

	void apply( ContextLock const & context
		, CmdDrawIndexedIndirect const & cmd )
	{
		glLogCall( context
			, glMultiDrawElementsIndirect
			, cmd.mode
			, cmd.type
			, getBufferOffset( intptr_t( cmd.offset ) )
			, GLsizei( cmd.drawCount )
			, GLsizei( cmd.stride ) );
	}

	void apply( ContextLock const & context
		, CmdDrawIndirect const & cmd )
	{
		glLogCall( context
			, glMultiDrawArraysIndirect
			, cmd.mode
			, getBufferOffset( intptr_t( cmd.offset ) )
			, GLsizei( cmd.drawCount )
			, GLsizei( cmd.stride ) );
	}

	void apply( ContextLock const & context
		, CmdEnable const & cmd )
	{
		glLogCall( context
			, glEnable
			, cmd.value );
	}

	void apply( ContextLock const & context
		, CmdEndQuery const & cmd )
	{
		glLogCall( context
			, glEndQuery
			, cmd.target );
	}

	void apply( ContextLock const & context
		, CmdFillBuffer const & cmd )
	{
		uint32_t * data{};

		if ( VK_SUCCESS == get( cmd.memory )->lock( cmd.memoryOffset, cmd.dataSize, 0u, reinterpret_cast< void ** >( &data ) ) )
		{
			std::fill_n( data, cmd.dataSize / sizeof( uint32_t ), cmd.data );
			get( cmd.memory )->flush( context, cmd.memoryOffset, cmd.dataSize );
			get( cmd.memory )->unlock( context );
		}
	}

	void apply( ContextLock const & context
		, CmdFramebufferTexture const & cmd )
	{
		glLogCall( context
			, glFramebufferTexture
			, cmd.target
			, cmd.point
			, cmd.object
			, GLint( cmd.mipLevel ) );
	}

	void apply( ContextLock const & context
		, CmdFramebufferTexture1D const & cmd )
	{
		glLogCall( context
			, glFramebufferTexture1D
			, cmd.target
			, cmd.point
			, cmd.texTarget
			, cmd.object
			, GLint( cmd.mipLevel ) );
	}

	void apply( ContextLock const & context
		, CmdFramebufferTexture2D const & cmd )
	{
		glLogCall( context
			, glFramebufferTexture2D
			, cmd.target
			, cmd.point
			, cmd.texTarget
			, cmd.object
			, GLint( cmd.mipLevel ) );
	}

	void apply( ContextLock const & context
		, CmdFramebufferTexture3D const & cmd )
	{
		glLogCall( context
			, glFramebufferTexture3D
			, cmd.target
			, cmd.point
			, cmd.texTarget
			, cmd.object
			, GLint( cmd.mipLevel )
			, GLint( cmd.slice ) );
	}

	void apply( ContextLock const & context
		, CmdFramebufferTextureLayer const & cmd )
	{
		glLogCall( context
			, glFramebufferTextureLayer
			, cmd.target
			, cmd.point
			, cmd.object
			, GLint( cmd.mipLevel )
			, GLint( cmd.arrayLayer ) );
	}

	void apply( ContextLock const & context
		, CmdFrontFace const & cmd )
	{
		glLogCall( context
			, glFrontFace
			, cmd.value );
	}

	void apply( ContextLock const & context
		, CmdGenerateMipmaps const & cmd )
	{
		glLogCall( context
			, glGenerateMipmap
			, cmd.target );
	}

	void apply( ContextLock const & context
		, CmdGetCompressedTexImage const & cmd )
	{
		glLogCall( context
			, glGetCompressedTexImage
			, cmd.target
			, cmd.level
			, getBufferOffset( cmd.offset ) );
	}

	void apply( ContextLock const & context
		, CmdGetQueryResults const & cmd )
	{
		get( cmd.queryPool )->getResults( context
			, cmd.firstQuery
			, cmd.queryCount
			, cmd.stride
			, cmd.flags
			, getBufferOffset( intptr_t( cmd.bufferOffset ) ) );
	}

	void apply( ContextLock const & context
		, CmdGetTexImage const & cmd )
	{
		glLogCall( context
			, glGetTexImage
			, cmd.target
			, cmd.level
			, cmd.format
			, cmd.type
			, getBufferOffset( cmd.offset ) );
	}

	void apply( ContextLock const & context
		, CmdLineWidth const & cmd )
	{
		glLogCall( context
			, glLineWidth
			, cmd.value );
	}

	void apply( ContextLock const &
		, CmdLogCommand const & cmd )
	{
		logDebug( ( "*** " + std::string{ cmd.value } + " ***" ).c_str() );
	}

	void apply( ContextLock const & context
		, CmdLogicOp const & cmd )
	{
		glLogCall( context
			, glLogicOp
			, cmd.value );
	}

	void apply( ContextLock const & context
		, CmdMemoryBarrier const & cmd )
	{
		glLogCall( context
			, glMemoryBarrier
			, cmd.flags );
	}

	void apply( ContextLock const & context
		, CmdMinSampleShading const & cmd )
	{
		glLogCall( context
			, glMinSampleShading
			, cmd.value );
	}

	void apply( ContextLock const & context
		, CmdPatchParameter const & cmd )
	{
		glLogCall( context
			, glPatchParameteri
			, cmd.param
			, cmd.value );
	}

	void apply( ContextLock const & context
		, CmdPixelStore const & cmd )
	{
		glLogCall( context
			, glPixelStorei
			, cmd.name
			, cmd.param );
	}

	void apply( ContextLock const & context
		, CmdPolygonMode const & cmd )
	{
		glLogCall( context
			, glPolygonMode
			, GL_CULL_MODE_FRONT_AND_BACK
			, cmd.value );
	}

	void apply( ContextLock const & context
		, CmdPolygonOffset const & cmd )
	{
		glLogCall( context
			, glPolygonOffsetClamp
			, cmd.slopeFactor
			, cmd.constantFactor
			, cmd.clamp );
	}

	void apply( ContextLock const & context
		, CmdPopDebugGroup const & )
	{
		glLogEmptyCall( context
			, glPopDebugGroup );
		popDebugBlock();
	}

	void apply( ContextLock const & context
		, CmdPrimitiveRestartIndex const & cmd )
	{
		glLogCall( context
			, glPrimitiveRestartIndex
			, cmd.index );

	}

	void apply( ContextLock const & context
		, CmdProgramUniform1fv const & cmd )
	{
		glLogCall( context
			, glProgramUniform1fv
			, cmd.program
			, GLint( cmd.location )
			, 1u
			, &cmd.buffer );
	}

	void apply( ContextLock const & context
		, CmdProgramUniform2fv const & cmd )
	{
		glLogCall( context
			, glProgramUniform2fv
			, cmd.program
			, GLint( cmd.location )
			, 1u
			, cmd.buffer );
	}

	void apply( ContextLock const & context
		, CmdProgramUniform3fv const & cmd )
	{
		glLogCall( context
			, glProgramUniform3fv
			, cmd.program
			, GLint( cmd.location )
			, 1u
			, cmd.buffer );
	}

	void apply( ContextLock const & context
		, CmdProgramUniform4fv const & cmd )
	{
		glLogCall( context
			, glProgramUniform4fv
			, cmd.program
			, GLint( cmd.location )
			, 1u
			, cmd.buffer );
	}

	void apply( ContextLock const & context
		, CmdProgramUniform1iv const & cmd )
	{
		glLogCall( context
			, glProgramUniform1iv
			, cmd.program
			, GLint( cmd.location )
			, 1u
			, &cmd.buffer );
	}

	void apply( ContextLock const & context
		, CmdProgramUniform2iv const & cmd )
	{
		glLogCall( context
			, glProgramUniform2iv
			, cmd.program
			, GLint( cmd.location )
			, 1u
			, cmd.buffer );
	}

	void apply( ContextLock const & context
		, CmdProgramUniform3iv const & cmd )
	{
		glLogCall( context
			, glProgramUniform3iv
			, cmd.program
			, GLint( cmd.location )
			, 1u
			, cmd.buffer );
	}

	void apply( ContextLock const & context
		, CmdProgramUniform4iv const & cmd )
	{
		glLogCall( context
			, glProgramUniform4iv
			, cmd.program
			, GLint( cmd.location )
			, 1u
			, cmd.buffer );
	}

	void apply( ContextLock const & context
		, CmdProgramUniform1uiv const & cmd )
	{
		glLogCall( context
			, glProgramUniform1uiv
			, cmd.program
			, GLint( cmd.location )
			, 1u
			, &cmd.buffer );
	}

	void apply( ContextLock const & context
		, CmdProgramUniform2uiv const & cmd )
	{
		glLogCall( context
			, glProgramUniform2uiv
			, cmd.program
			, GLint( cmd.location )
			, 1u
			, cmd.buffer );
	}

	void apply( ContextLock const & context
		, CmdProgramUniform3uiv const & cmd )
	{
		glLogCall( context
			, glProgramUniform3uiv
			, cmd.program
			, GLint( cmd.location )
			, 1u
			, cmd.buffer );
	}

	void apply( ContextLock const & context
		, CmdProgramUniform4uiv const & cmd )
	{
		glLogCall( context
			, glProgramUniform4uiv
			, cmd.program
			, GLint( cmd.location )
			, 1u
			, cmd.buffer );
	}

	void apply( ContextLock const & context
		, CmdProgramUniformMatrix2fv const & cmd )
	{
		glLogCall( context
			, glProgramUniformMatrix2fv
			, cmd.program
			, GLint( cmd.location )
			, 1u
			, cmd.transpose ? GL_TRUE : GL_FALSE
			, cmd.buffer );
	}

	void apply( ContextLock const & context
		, CmdProgramUniformMatrix3fv const & cmd )
	{
		glLogCall( context
			, glProgramUniformMatrix3fv
			, cmd.program
			, GLint( cmd.location )
			, 1u
			, cmd.transpose ? GL_TRUE : GL_FALSE
			, cmd.buffer );
	}

	void apply( ContextLock const & context
		, CmdProgramUniformMatrix4fv const & cmd )
	{
		glLogCall( context
			, glProgramUniformMatrix4fv
			, cmd.program
			, GLint( cmd.location )
			, 1u
			, cmd.transpose ? GL_TRUE : GL_FALSE
			, cmd.buffer );
	}

	void apply( ContextLock const & context
		, CmdPushDebugGroup const & cmd )
	{
		pushDebugBlock( cmd.message );
		glLogCall( context
			, glPushDebugGroup
			, cmd.source
			, cmd.id
			, cmd.length
			, cmd.message );

	}

	void apply( ContextLock const & context
		, CmdReadBuffer const & cmd )
	{
		glLogCall( context
			, glReadBuffer
			, cmd.point );
	}

	void apply( ContextLock const & context
		, CmdReadPixels const & cmd )
	{
		glLogCall( context
			, glReadPixels
			, cmd.x
			, cmd.y
			, GLsizei( cmd.width )
			, GLsizei( cmd.height )
			, cmd.format
			, cmd.type
			, getBufferOffset( cmd.offset ) );
	}

	void apply( ContextLock const &
		, CmdResetEvent const & cmd )
	{
		get( cmd.event )->reset();
	}

	void apply( ContextLock const &
		, CmdSetEvent const & cmd )
	{
		get( cmd.event )->set();
	}

	void apply( ContextLock const & context
		, CmdSetLineWidth const & cmd )
	{
		glLogCall( context
			, glLineWidth
			, cmd.width );
	}

	void apply( ContextLock const & context
		, CmdStencilFunc const & cmd )
	{
		glLogCall( context
			, glStencilFuncSeparate
			, cmd.face
			, cmd.op
			, GLint( cmd.ref )
			, cmd.compMask );
	}

	void apply( ContextLock const & context
		, CmdStencilMask const & cmd )
	{
		glLogCall( context
			, glStencilMaskSeparate
			, cmd.face
			, cmd.mask );
	}

	void apply( ContextLock const & context
		, CmdStencilOp const & cmd )
	{
		glLogCall( context
			, glStencilOpSeparate
			, cmd.face
			, cmd.fail
			, cmd.depthFail
			, cmd.pass );
	}

	void apply( ContextLock const & context
		, CmdTexParameteri const & cmd )
	{
		glLogCall( context
			, glTexParameteri
			, cmd.target
			, cmd.name
			, cmd.param );
	}

	void apply( ContextLock const & context
		, CmdTexParameterf const & cmd )
	{
		glLogCall( context
			, glTexParameterf
			, cmd.target
			, cmd.name
			, cmd.param );
	}

	void apply( ContextLock const & context
		, CmdTexSubImage1D const & cmd )
	{
		glLogCall( context
			, glTexSubImage1D
			, cmd.copyTarget
			, GLint( cmd.mipLevel )
			, cmd.x
			, GLsizei( cmd.width )
			, cmd.format
			, cmd.type
			, getBufferOffset( cmd.bufferOffset ) );
	}

	void apply( ContextLock const & context
		, CmdTexSubImage2D const & cmd )
	{
		if ( std::getenv( "ASHES_DEBUG_TEXSUB" ) )
		{
			GLint unpackBuf = 0, rowLen = 0, imgHeight = 0, align = 0;
			glGetIntegerv( GL_UNPACK_ROW_LENGTH, &rowLen );
			glGetIntegerv( GL_UNPACK_IMAGE_HEIGHT, &imgHeight );
			glGetIntegerv( GL_UNPACK_ALIGNMENT, &align );
			glGetIntegerv( 0x88EF /* GL_PIXEL_UNPACK_BUFFER_BINDING */, &unpackBuf );
			GLint bufSize = 0;
			if ( unpackBuf )
			{
				glGetBufferParameteriv( 0x88EC /* GL_PIXEL_UNPACK_BUFFER */
					, GL_BUFFER_PARAMETER_SIZE, &bufSize );
			}
			std::cerr << "[Ashes texsub2d] target=" << getName( cmd.copyTarget )
				<< " mip=" << cmd.mipLevel
				<< " xy=" << cmd.x << "," << cmd.y
				<< " size=" << cmd.width << "x" << cmd.height
				<< " fmt=" << getName( cmd.format )
				<< " type=" << getName( cmd.type )
				<< " offset=" << cmd.bufferOffset
				<< " pbo=" << unpackBuf << " pboSize=" << bufSize
				<< " rowLen=" << rowLen << " imgHeight=" << imgHeight
				<< " align=" << align << std::endl;
		}
		glLogCall( context
			, glTexSubImage2D
			, cmd.copyTarget
			, GLint( cmd.mipLevel )
			, cmd.x
			, cmd.y
			, GLsizei( cmd.width )
			, GLsizei( cmd.height )
			, cmd.format
			, cmd.type
			, getBufferOffset( cmd.bufferOffset ) );
	}

	void apply( ContextLock const & context
		, CmdTexSubImage3D const & cmd )
	{
		glLogCall( context
			, glTexSubImage3D
			, cmd.copyTarget
			, GLint( cmd.mipLevel )
			, cmd.x
			, cmd.y
			, cmd.z
			, GLsizei( cmd.width )
			, GLsizei( cmd.height )
			, GLsizei( cmd.depth )
			, cmd.format
			, cmd.type
			, getBufferOffset( cmd.bufferOffset ) );
	}

	void apply( ContextLock const & context
		, CmdUniform1fv const & cmd )
	{
		glLogCall( context
			, glUniform1fv
			, GLint( cmd.location )
			, 1u
			, &cmd.buffer );
	}

	void apply( ContextLock const & context
		, CmdUniform2fv const & cmd )
	{
		glLogCall( context
			, glUniform2fv
			, GLint( cmd.location )
			, 1u
			, cmd.buffer );
	}

	void apply( ContextLock const & context
		, CmdUniform3fv const & cmd )
	{
		glLogCall( context
			, glUniform3fv
			, GLint( cmd.location )
			, 1u
			, cmd.buffer );
	}

	void apply( ContextLock const & context
		, CmdUniform4fv const & cmd )
	{
		glLogCall( context
			, glUniform4fv
			, GLint( cmd.location )
			, 1u
			, cmd.buffer );
	}

	void apply( ContextLock const & context
		, CmdUniform1iv const & cmd )
	{
		glLogCall( context
			, glUniform1iv
			, GLint( cmd.location )
			, 1u
			, &cmd.buffer );
	}

	void apply( ContextLock const & context
		, CmdUniform2iv const & cmd )
	{
		glLogCall( context
			, glUniform2iv
			, GLint( cmd.location )
			, 1u
			, cmd.buffer );
	}

	void apply( ContextLock const & context
		, CmdUniform3iv const & cmd )
	{
		glLogCall( context
			, glUniform3iv
			, GLint( cmd.location )
			, 1u
			, cmd.buffer );
	}

	void apply( ContextLock const & context
		, CmdUniform4iv const & cmd )
	{
		glLogCall( context
			, glUniform4iv
			, GLint( cmd.location )
			, 1u
			, cmd.buffer );
	}

	void apply( ContextLock const & context
		, CmdUniform1uiv const & cmd )
	{
		glLogCall( context
			, glUniform1uiv
			, GLint( cmd.location )
			, 1u
			, &cmd.buffer );
	}

	void apply( ContextLock const & context
		, CmdUniform2uiv const & cmd )
	{
		glLogCall( context
			, glUniform2uiv
			, GLint( cmd.location )
			, 1u
			, cmd.buffer );
	}

	void apply( ContextLock const & context
		, CmdUniform3uiv const & cmd )
	{
		glLogCall( context
			, glUniform3uiv
			, GLint( cmd.location )
			, 1u
			, cmd.buffer );
	}

	void apply( ContextLock const & context
		, CmdUniform4uiv const & cmd )
	{
		glLogCall( context
			, glUniform4uiv
			, GLint( cmd.location )
			, 1u
			, cmd.buffer );
	}

	void apply( ContextLock const & context
		, CmdUniformMatrix2fv const & cmd )
	{
		glLogCall( context
			, glUniformMatrix2fv
			, GLint( cmd.location )
			, 1u
			, cmd.transpose ? GL_TRUE : GL_FALSE
			, cmd.buffer );
	}

	void apply( ContextLock const & context
		, CmdUniformMatrix3fv const & cmd )
	{
		glLogCall( context
			, glUniformMatrix3fv
			, GLint( cmd.location )
			, 1u
			, cmd.transpose ? GL_TRUE : GL_FALSE
			, cmd.buffer );
	}

	void apply( ContextLock const & context
		, CmdUniformMatrix4fv const & cmd )
	{
		glLogCall( context
			, glUniformMatrix4fv
			, GLint( cmd.location )
			, 1u
			, cmd.transpose ? GL_TRUE : GL_FALSE
			, cmd.buffer );
	}

	void apply( ContextLock const & context
		, CmdUpdateBuffer const & cmd )
	{
		glLogCall( context
			, glBindBuffer
			, GL_BUFFER_TARGET_COPY_WRITE
			, get( cmd.memory )->getInternal() );
		glLogCall( context
			, glBufferSubData
			, GL_BUFFER_TARGET_COPY_WRITE
			, GLintptr( cmd.memoryOffset )
			, GLsizeiptr( cmd.dataSize )
			, cmd.pData );
		glLogCall( context
			, glBindBuffer
			, GL_BUFFER_TARGET_COPY_WRITE
			, 0 );
	}

	void apply( ContextLock const & context
		, CmdUploadMemory const & cmd )
	{
		if ( std::getenv( "ASHES_TRACE_INSTANCE_BINDINGS" ) )
		{
			static uint32_t count = 0u;
			if ( count++ < 1024u )
			{
				std::cerr << "[Ashes shadow upload] buffer=" << get( cmd.memory )->getInternal()
					<< " offset=" << cmd.offset << " size=" << cmd.size << '\n';
			}
		}
		get( cmd.memory )->upload( context
			, cmd.offset
			, cmd.size );
	}

	void apply( ContextLock const & context
		, CmdUseProgram const & cmd )
	{
		glLogCall( context
			, glUseProgram
			, cmd.program );
	}

	void apply( ContextLock const & context
		, CmdUseProgramPipeline const & cmd )
	{
		glLogCall( context
			, glBindProgramPipeline
			, cmd.program );
	}

	void apply( ContextLock const &
		, CmdWaitEvents const & cmd )
	{
		auto count = 0u;

		do
		{
			count = uint32_t( std::count_if( cmd.events.begin()
				, cmd.events.end()
				, []( VkEvent event )
				{
					return get( event )->getStatus() == VK_EVENT_SET
						|| get( event )->getStatus() == VK_EVENT_RESET;
				} ) );
			std::this_thread::sleep_for( std::chrono::nanoseconds{ 10 } );
		}
		while ( count != cmd.events.size() );
	}

	void apply( ContextLock const & context
		, CmdWriteTimestamp const & cmd )
	{
		glLogCall( context
			, glQueryCounter
			, cmd.name
			, GL_QUERY_TYPE_TIMESTAMP );
	}
}
