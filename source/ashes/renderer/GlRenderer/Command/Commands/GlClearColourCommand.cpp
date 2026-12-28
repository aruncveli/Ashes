/*
This file belongs to Ashes.
See LICENSE file in root folder.
*/
#include "Command/Commands/GlClearColourCommand.hpp"

#include "Core/GlContextStateStack.hpp"
#include "Image/GlImage.hpp"
#include "Miscellaneous/GlCallLogger.hpp"

#include "ashesgl_api.hpp"

namespace ashes::gl
{
	void buildClearColourCommand( VkDevice device
		, ContextStateStack & stack
		, VkImage image
		, [[maybe_unused]] VkImageLayout imageLayout
		, VkClearColorValue value
		, ArrayView< VkImageSubresourceRange const > ranges
		, CmdList & list )
	{
		glLogCommand( list, "ClearColourCommand" );
		stack.applyDisableBlend( list );

		if ( get( getInstance( device ) )->hasClearTexImage() )
		{
			for ( auto range : ranges )
			{
				if ( range.levelCount == RemainingArrayLayers )
				{
					range.levelCount = get( image )->getMipLevels() - range.baseMipLevel;
				}

				if ( range.layerCount == RemainingArrayLayers )
				{
					range.layerCount = get( image )->getArrayLayers() - range.baseArrayLayer;
				}

				for ( uint32_t level = range.baseMipLevel;
					level < range.baseMipLevel + range.levelCount;
					++level )
				{
					if ( range.baseArrayLayer != 0u || range.layerCount != get( image )->getArrayLayers() )
					{
						auto extent = getSubresourceDimensions( get( image )->getDimensions(), level );
						VkOffset3D offset{};
						if ( get( image )->getType() == VK_IMAGE_TYPE_1D )
						{
							offset.y = int32_t( range.baseArrayLayer );
							extent.height = range.layerCount;
							extent.depth = 1u;
						}
						else
						{
							offset.z = int32_t( range.baseArrayLayer );
							extent.depth = range.layerCount;
						}
						auto type = isUIntFormat( get( image )->getFormatVk() )
							? GL_TYPE_UI32
							: isSIntFormat( get( image )->getFormatVk() )
								? GL_TYPE_I32
								: GL_TYPE_F32;
						list.push_back( makeCmd< OpType::eClearTexSubColor >( get( image )->getInternal()
							, level, offset, extent, get( image )->getUnpackFormat(), type, value ) );
						continue;
					}

					if ( isUIntFormat( get( image )->getFormatVk() ) )
					{
						list.push_back( makeCmd< OpType::eClearTexColorUI >( get( image )->getInternal()
							, level
							, get( image )->getUnpackFormat()
							, value.uint32 ) );
					}
					else if ( isSIntFormat( get( image )->getFormatVk() ) )
					{
						list.push_back( makeCmd< OpType::eClearTexColorSI >( get( image )->getInternal()
							, level
							, get( image )->getUnpackFormat()
							, value.int32 ) );
					}
					else
					{
						list.push_back( makeCmd< OpType::eClearTexColorF >( get( image )->getInternal()
							, level
							, get( image )->getUnpackFormat()
							, value.float32 ) );
					}
				}
			}
		}
		else
		{
			std::cerr << "Unsupported command : ClearColourCommand" << std::endl;
		}
	}
}
