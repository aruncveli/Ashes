/*
This file belongs to Ashes.
See LICENSE file in root folder.
*/
#include "Command/Commands/GlCopyBufferCommand.hpp"

#include "Buffer/GlBuffer.hpp"

#include "ashesgl_api.hpp"

namespace ashes::gl
{
	namespace copybuf
	{
		static void adjustCopyInfo( DeviceMemoryBinding const & binding
			, VkDeviceSize & offset )
		{
			offset += binding.getOffset();
		}
	}

	void buildCopyBufferCommand( VkBufferCopy copyInfo
		, VkBuffer src
		, VkBuffer dst
		, CmdList & list )
	{
		glLogCommand( list, "CopyBufferCommand" );

		// For HOST_COHERENT mapped memory, sync CPU data to GL buffer before reading.
		auto & srcBinding = get( src )->getMemoryBinding();

		if ( srcBinding.isMapped() )
		{
			list.push_back( makeCmd< OpType::eUploadMemory >( srcBinding.getParent()
				, srcBinding.getOffset()
				, srcBinding.getSize() ) );
		}

		auto & dstBinding = get( dst )->getMemoryBinding();
		copybuf::adjustCopyInfo( srcBinding, copyInfo.srcOffset );
		copybuf::adjustCopyInfo( dstBinding, copyInfo.dstOffset );

		if ( copyInfo.size == WholeSize )
		{
			copyInfo.size = std::min( get( src )->getMemoryBinding().getSize()
				, get( dst )->getMemoryBinding().getSize() );
		}

		auto dstOffset = copyInfo.dstOffset;
		auto dstSize = copyInfo.size;
		list.push_back( makeCmd< OpType::eBindBuffer >( GL_BUFFER_TARGET_COPY_READ
			, get( src )->getInternal() ) );
		list.push_back( makeCmd< OpType::eBindBuffer >( GL_BUFFER_TARGET_COPY_WRITE
			, get( dst )->getInternal() ) );
		list.push_back( makeCmd< OpType::eCopyBufferSubData >( GL_BUFFER_TARGET_COPY_READ
			, GL_BUFFER_TARGET_COPY_WRITE
			, std::move( copyInfo ) ) );
		list.push_back( makeCmd< OpType::eBindBuffer >( GL_BUFFER_TARGET_COPY_WRITE
			, 0u ) );
		list.push_back( makeCmd< OpType::eBindBuffer >( GL_BUFFER_TARGET_COPY_READ
			, 0u ) );
		if ( dstBinding.isMapped() )
		{
			list.push_back( makeCmd< OpType::eDownloadMemory >( dstBinding.getParent()
				, dstOffset
				, dstSize ) );
		}
	}
}
