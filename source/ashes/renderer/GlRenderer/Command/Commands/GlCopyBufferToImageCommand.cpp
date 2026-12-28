/*
This file belongs to Ashes.
See LICENSE file in root folder.
*/
#include "Command/Commands/GlCopyBufferToImageCommand.hpp"

#include "Buffer/GlBuffer.hpp"
#include "Image/GlImage.hpp"
#include "Image/GlImageView.hpp"
#include "Miscellaneous/GlCallLogger.hpp"

#include "ashesgl_api.hpp"

namespace ashes::gl
{
	void buildCopyBufferToImageCommand( ContextStateStack & stack
		, VkDevice device
		, VkBufferImageCopy copyInfo
		, GlFormat unpackFormat
		, GlType unpackType
		, DeviceMemoryBinding const & src
		, VkImage dst
		, CmdList & list )
	{
		glLogCommand( list, "CopyBufferToImageCommand" );
		copyInfo.bufferOffset += src.getOffset();

		auto copyTarget = convert( device
			, get( dst )->getType()
			, get( dst )->getArrayLayers()
			, get( dst )->getCreateFlags() );
		if ( std::getenv( "ASHES_DEBUG_TEXSUB" ) )
		{
			std::cerr << "[Ashes copyBufToImg] bindOffset=" << src.getOffset()
				<< " bindSize=" << src.getSize()
				<< " memSize=" << get( src.getParent() )->getSize()
				<< " bufOffset=" << copyInfo.bufferOffset
				<< " rowLen=" << copyInfo.bufferRowLength
				<< " imgHeight=" << copyInfo.bufferImageHeight
				<< " extent=" << copyInfo.imageExtent.width << "x" << copyInfo.imageExtent.height << "x" << copyInfo.imageExtent.depth
				<< " unpackFmt=" << getName( unpackFormat )
				<< " unpackType=" << getName( unpackType )
				<< " copyTarget=" << getName( copyTarget )
				<< " dstVkFmt=" << int( get( dst )->getFormatVk() )
				<< std::endl;
		}
		list.push_back( makeCmd< OpType::eBindBuffer >( GL_BUFFER_TARGET_PIXEL_UNPACK
			, src.getInternal() ) );
		stack.applyUnpackAlign( list, 1 );
		// Emit the alignment unconditionally as well: the state-stack dedup in
		// applyUnpackAlign can desync from the real GL state (it only emits on a tracked
		// change), leaving GL_UNPACK_ALIGNMENT at its default 4. R8 sprite tiles whose
		// width is not a multiple of 4 (e.g. gpui's monochrome icon atlas tiles) then get
		// their rows misaligned on upload and shear diagonally.
		list.push_back( makeCmd< OpType::ePixelStore >( GL_UNPACK_ALIGNMENT, 1 ) );
		// Vulkan's VkBufferImageCopy::bufferRowLength / bufferImageHeight give the
		// source buffer's row/layer stride (in texels/rows). When non-zero they may
		// differ from the destination image extent (e.g. wgpu pads each row to
		// COPY_BYTES_PER_ROW_ALIGNMENT). GL assumes tightly-packed rows unless told
		// otherwise, so forward these strides via GL_UNPACK_ROW_LENGTH /
		// GL_UNPACK_IMAGE_HEIGHT, else every row is read at the wrong offset and the
		// upload shears diagonally.
		auto const unpackRowLength = int32_t( copyInfo.bufferRowLength );
		auto const unpackImageHeight = int32_t( copyInfo.bufferImageHeight );

		bool const forwardStride = !std::getenv( "ASHES_NO_UNPACK_STRIDE" );

		if ( forwardStride && unpackRowLength != 0 )
		{
			list.push_back( makeCmd< OpType::ePixelStore >( GL_UNPACK_ROW_LENGTH, unpackRowLength ) );
		}

		if ( forwardStride && unpackImageHeight != 0 )
		{
			list.push_back( makeCmd< OpType::ePixelStore >( GL_UNPACK_IMAGE_HEIGHT, unpackImageHeight ) );
		}

		list.push_back( makeCmd< OpType::eBindTexture >( copyTarget
			, get( dst )->getInternal() ) );

		if ( isCompressedFormat( get( dst )->getFormatVk() ) )
		{
			switch ( copyTarget )
			{
			case GL_TEXTURE_1D:
				list.push_back( makeCmd< OpType::eCompressedTexSubImage1D >( copyTarget
					, copyInfo.imageSubresource.mipLevel
					, copyInfo.imageOffset.x
					, copyInfo.imageExtent.width
					, get( dst )->getInternalFormat()
					, int32_t( getSize( copyInfo.imageExtent, get( dst )->getFormatVk() ) )
					, int32_t( copyInfo.bufferOffset ) ) );
				break;

			case GL_TEXTURE_2D:
				list.push_back( makeCmd< OpType::eCompressedTexSubImage2D >( copyTarget
					, copyInfo.imageSubresource.mipLevel
					, copyInfo.imageOffset.x
					, copyInfo.imageOffset.y
					, copyInfo.imageExtent.width
					, copyInfo.imageExtent.height
					, get( dst )->getInternalFormat()
					, int32_t( getSize( copyInfo.imageExtent, get( dst )->getFormatVk() ) )
					, int32_t( copyInfo.bufferOffset ) ) );
				break;

			case GL_TEXTURE_3D:
				list.push_back( makeCmd< OpType::eCompressedTexSubImage3D >( copyTarget
					, copyInfo.imageSubresource.mipLevel
					, copyInfo.imageOffset.x
					, copyInfo.imageOffset.y
					, copyInfo.imageOffset.z
					, copyInfo.imageExtent.width
					, copyInfo.imageExtent.height
					, copyInfo.imageExtent.depth
					, get( dst )->getInternalFormat()
					, int32_t( getSize( copyInfo.imageExtent, get( dst )->getFormatVk() ) )
					, int32_t( copyInfo.bufferOffset ) ) );
				break;

			case GL_TEXTURE_1D_ARRAY:
				list.push_back( makeCmd< OpType::eCompressedTexSubImage2D >( copyTarget
					, copyInfo.imageSubresource.mipLevel
					, copyInfo.imageOffset.x
					, int32_t( copyInfo.imageSubresource.baseArrayLayer )
					, copyInfo.imageExtent.width
					, copyInfo.imageSubresource.layerCount
					, get( dst )->getInternalFormat()
					, int32_t( getSize( copyInfo.imageExtent, get( dst )->getFormatVk() ) )
					, int32_t( copyInfo.bufferOffset ) ) );
				break;

			case GL_TEXTURE_2D_ARRAY:
				list.push_back( makeCmd< OpType::eCompressedTexSubImage3D >( copyTarget
					, copyInfo.imageSubresource.mipLevel
					, copyInfo.imageOffset.x
					, copyInfo.imageOffset.y
					, int32_t( copyInfo.imageSubresource.baseArrayLayer )
					, copyInfo.imageExtent.width
					, copyInfo.imageExtent.height
					, copyInfo.imageSubresource.layerCount
					, get( dst )->getInternalFormat()
					, int32_t( getSize( copyInfo.imageExtent, get( dst )->getFormatVk() ) )
					, int32_t( copyInfo.bufferOffset ) ) );
				break;

			case GL_TEXTURE_CUBE:
				list.push_back( makeCmd< OpType::eCompressedTexSubImage2D >( GlTextureType( GL_TEXTURE_CUBE_POSITIVE_X + copyInfo.imageSubresource.baseArrayLayer )
					, copyInfo.imageSubresource.mipLevel
					, copyInfo.imageOffset.x
					, copyInfo.imageOffset.y
					, copyInfo.imageExtent.width
					, copyInfo.imageExtent.height
					, get( dst )->getInternalFormat()
					, int32_t( getSize( copyInfo.imageExtent, get( dst )->getFormatVk() ) )
					, int32_t( copyInfo.bufferOffset ) ) );
				break;

			case GL_TEXTURE_CUBE_ARRAY:
				list.push_back( makeCmd< OpType::eCompressedTexSubImage3D >( GlTextureType( GL_TEXTURE_CUBE_POSITIVE_X + ( copyInfo.imageSubresource.baseArrayLayer % 6u ) )
					, copyInfo.imageSubresource.mipLevel
					, copyInfo.imageOffset.x
					, copyInfo.imageOffset.y
					, int32_t( copyInfo.imageSubresource.baseArrayLayer / 6u )
					, copyInfo.imageExtent.width
					, copyInfo.imageExtent.height
					, copyInfo.imageSubresource.layerCount / 6u
					, get( dst )->getInternalFormat()
					, int32_t( getSize( copyInfo.imageExtent, get( dst )->getFormatVk() ) )
					, int32_t( copyInfo.bufferOffset ) ) );
				break;

			default:
				// Noop
				break;
			}
		}
		else
		{
			switch ( copyTarget )
			{
			case GL_TEXTURE_1D:
				list.push_back( makeCmd< OpType::eTexSubImage1D >( copyTarget
					, copyInfo.imageSubresource.mipLevel
					, copyInfo.imageOffset.x
					, copyInfo.imageExtent.width
					, unpackFormat
					, unpackType
					, int32_t( copyInfo.bufferOffset ) ) );
				break;

			case GL_TEXTURE_2D:
				list.push_back( makeCmd< OpType::eTexSubImage2D >( copyTarget
					, copyInfo.imageSubresource.mipLevel
					, copyInfo.imageOffset.x
					, copyInfo.imageOffset.y
					, copyInfo.imageExtent.width
					, copyInfo.imageExtent.height
					, unpackFormat
					, unpackType
					, int32_t( copyInfo.bufferOffset ) ) );
				break;

			case GL_TEXTURE_3D:
				list.push_back( makeCmd< OpType::eTexSubImage3D >( copyTarget
					, copyInfo.imageSubresource.mipLevel
					, copyInfo.imageOffset.x
					, copyInfo.imageOffset.y
					, copyInfo.imageOffset.z
					, copyInfo.imageExtent.width
					, copyInfo.imageExtent.height
					, copyInfo.imageExtent.depth
					, unpackFormat
					, unpackType
					, int32_t( copyInfo.bufferOffset ) ) );
				break;

			case GL_TEXTURE_1D_ARRAY:
				list.push_back( makeCmd< OpType::eTexSubImage2D >( copyTarget
					, copyInfo.imageSubresource.mipLevel
					, copyInfo.imageOffset.x
					, int32_t( copyInfo.imageSubresource.baseArrayLayer )
					, copyInfo.imageExtent.width
					, copyInfo.imageSubresource.layerCount
					, unpackFormat
					, unpackType
					, int32_t( copyInfo.bufferOffset ) ) );
				break;

			case GL_TEXTURE_2D_ARRAY:
				list.push_back( makeCmd< OpType::eTexSubImage3D >( copyTarget
					, copyInfo.imageSubresource.mipLevel
					, copyInfo.imageOffset.x
					, copyInfo.imageOffset.y
					, int32_t( copyInfo.imageSubresource.baseArrayLayer )
					, copyInfo.imageExtent.width
					, copyInfo.imageExtent.height
					, copyInfo.imageSubresource.layerCount
					, unpackFormat
					, unpackType
					, int32_t( copyInfo.bufferOffset ) ) );
				break;

			case GL_TEXTURE_CUBE:
				list.push_back( makeCmd< OpType::eTexSubImage2D >( GlTextureType( GL_TEXTURE_CUBE_POSITIVE_X + copyInfo.imageSubresource.baseArrayLayer )
					, copyInfo.imageSubresource.mipLevel
					, copyInfo.imageOffset.x
					, copyInfo.imageOffset.y
					, copyInfo.imageExtent.width
					, copyInfo.imageExtent.height
					, unpackFormat
					, unpackType
					, int32_t( copyInfo.bufferOffset ) ) );
				break;

			case GL_TEXTURE_CUBE_ARRAY:
				list.push_back( makeCmd< OpType::eTexSubImage3D >( GlTextureType( GL_TEXTURE_CUBE_POSITIVE_X + ( copyInfo.imageSubresource.baseArrayLayer % 6u ) )
					, copyInfo.imageSubresource.mipLevel
					, copyInfo.imageOffset.x
					, copyInfo.imageOffset.y
					, int32_t( copyInfo.imageSubresource.baseArrayLayer / 6u )
					, copyInfo.imageExtent.width
					, copyInfo.imageExtent.height
					, copyInfo.imageSubresource.layerCount / 6u
					, unpackFormat
					, unpackType
					, int32_t( copyInfo.bufferOffset ) ) );
				break;

			default:
				// Noop
				break;
			}
		}

		if ( forwardStride && unpackRowLength != 0 )
		{
			list.push_back( makeCmd< OpType::ePixelStore >( GL_UNPACK_ROW_LENGTH, 0 ) );
		}

		if ( forwardStride && unpackImageHeight != 0 )
		{
			list.push_back( makeCmd< OpType::ePixelStore >( GL_UNPACK_IMAGE_HEIGHT, 0 ) );
		}

		list.push_back( makeCmd< OpType::eBindBuffer >( GL_BUFFER_TARGET_PIXEL_UNPACK
			, 0u ) );
		list.push_back( makeCmd< OpType::eBindTexture >( copyTarget
			, 0u ) );
	}

	void buildCopyBufferToImageCommand( ContextStateStack & stack
		, VkDevice device
		, VkBufferImageCopy const & copyInfo
		, VkBuffer src
		, VkImage dst
		, CmdList & list )
	{
		auto & binding = get( src )->getMemoryBinding();

		if ( binding.isMapped() )
		{
			list.push_back( makeCmd< OpType::eUploadMemory >( binding.getParent()
				, binding.getOffset()
				, binding.getSize() ) );
		}

		buildCopyBufferToImageCommand( stack
			, device
			, copyInfo
			, get( dst )->getUnpackFormat()
			, get( dst )->getUnpackType()
			, binding
			, dst
			, list );
	}
}
