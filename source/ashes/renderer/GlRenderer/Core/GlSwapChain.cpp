#include "Core/GlSwapChain.hpp"

#include <iostream>

#include "Command/Commands/GlCommandBase.hpp"
#include "Command/GlQueue.hpp"
#include "Core/GlDevice.hpp"
#include "Core/GlSurface.hpp"
#include "Image/GlImage.hpp"
#include "Image/GlImageView.hpp"
#include "Miscellaneous/GlCallLogger.hpp"
#include "RenderPass/GlFrameBuffer.hpp"

#include "ashesgl_api.hpp"

namespace ashes::gl
{
	namespace swapchain
	{
		static VkImage createImage( VkDevice device
			, VkAllocationCallbacks const * allocInfo
			, VkFormat format
			, VkExtent2D dimensions
			, VkDeviceMemory & deviceMemory )
		{
			VkImage result;
			auto err = allocate( result
				, allocInfo
				, device
				, VkImageCreateInfo{ VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO
					, nullptr
					, 0u
					, VK_IMAGE_TYPE_2D
					, format
					, VkExtent3D{ dimensions.width, dimensions.height, 1u }
					, 1u
					, 1u
					, VK_SAMPLE_COUNT_1_BIT
					, VK_IMAGE_TILING_OPTIMAL
					, VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT
					, {} // sharingMode
					, {} // queueFamilyIndexCount
					, {} // pQueueFamilyIndices
					, {} // initialLayout
				}
				, true );

			if ( err != VK_SUCCESS )
			{
				throw ashes::Exception{ err, "Swapchain image allocation" };
			}

#if VK_EXT_debug_utils
			get( device )->setDebugUtilsObjectName( { VK_STRUCTURE_TYPE_DEBUG_UTILS_OBJECT_NAME_INFO_EXT
				, nullptr
				, VK_OBJECT_TYPE_IMAGE
				, uint64_t( result )
				, "SwapchainImage" } );
#elif VK_EXT_debug_marker
			get( device )->debugMarkerSetObjectName( { VK_STRUCTURE_TYPE_DEBUG_MARKER_OBJECT_NAME_INFO_EXT
				, nullptr
				, VK_DEBUG_REPORT_OBJECT_TYPE_IMAGE_EXT
				, uint64_t( result )
				, "SwapchainImage" } )const;
#endif

			auto requirements = get( result )->getMemoryRequirements();
			uint32_t deduced = deduceMemoryType( device
				, requirements.memoryTypeBits
				, VK_MEMORY_HEAP_DEVICE_LOCAL_BIT );
			err = allocate( deviceMemory
				, allocInfo
				, device
				, VkMemoryAllocateInfo{ VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO, nullptr, requirements.size, deduced } );

			if ( err != VK_SUCCESS )
			{
				deallocate( result
					, allocInfo );
				throw ashes::Exception{ err, "Swapchain image memory allocation" };
			}

#if VK_EXT_debug_utils
			get( device )->setDebugUtilsObjectName( { VK_STRUCTURE_TYPE_DEBUG_UTILS_OBJECT_NAME_INFO_EXT
				, nullptr
				, VK_OBJECT_TYPE_DEVICE_MEMORY
				, uint64_t( result )
				, "SwapchainImageMem" } );
#elif VK_EXT_debug_marker
			get( device )->debugMarkerSetObjectName( { VK_STRUCTURE_TYPE_DEBUG_MARKER_OBJECT_NAME_INFO_EXT
				, nullptr
				, VK_DEBUG_REPORT_OBJECT_TYPE_DEVICE_MEMORY_EXT
				, uint64_t( result )
				, "SwapchainImageMem" } )const;
#endif

			get( deviceMemory )->bindImage( result, 0u );
			return result;
		}

		static VkImageView createImageView( VkDevice device
			, VkAllocationCallbacks const * allocInfo
			, VkImage image
			, VkFormat format )
		{
			VkImageView result{};

			if ( auto err = allocate( result
					, allocInfo
					, device
					, VkImageViewCreateInfo
					{
						VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO,
						nullptr,
						0,
						image,
						VK_IMAGE_VIEW_TYPE_2D,
						format,
						VkComponentMapping{},
						VkImageSubresourceRange{ VkImageAspectFlagBits::VK_IMAGE_ASPECT_COLOR_BIT, 0u, 1u, 0u, 1u },
					} );
				err != VK_SUCCESS )
			{
				throw ashes::Exception{ err, "Swapchain image allocation" };
			}

#if VK_EXT_debug_utils
			get( device )->setDebugUtilsObjectName( { VK_STRUCTURE_TYPE_DEBUG_UTILS_OBJECT_NAME_INFO_EXT
				, nullptr
				, VK_OBJECT_TYPE_IMAGE_VIEW
				, uint64_t( result )
				, "SwapchainImageView" } );
#elif VK_EXT_debug_marker
			get( device )->debugMarkerSetObjectName( { VK_STRUCTURE_TYPE_DEBUG_MARKER_OBJECT_NAME_INFO_EXT
				, nullptr
				, VK_DEBUG_REPORT_OBJECT_TYPE_IMAGE_VIEW_EXT
				, uint64_t( result )
				, "SwapchainImageView" } )const;
#endif

			return result;
		}
	}

	SwapchainKHR::SwapchainKHR( VkAllocationCallbacks const * allocInfo
		, VkDevice device
		, VkSwapchainCreateInfoKHR createInfo )
		: m_allocInfo{ allocInfo }
		, m_device{ device }
		, m_createInfo{ std::move( createInfo ) }
	{
		get( m_device )->link( m_createInfo.surface );
		m_createInfo.imageExtent.height = std::max( 1u, m_createInfo.imageExtent.height );
		m_createInfo.imageExtent.width = std::max( 1u, m_createInfo.imageExtent.width );

		m_image = swapchain::createImage( device
			, m_allocInfo
			, m_createInfo.imageFormat
			, m_createInfo.imageExtent
			, m_deviceMemory );

		if ( hasTextureViews( device ) )
		{
			try
			{
				m_view = swapchain::createImageView( device
					, m_allocInfo
					, m_image
					, m_createInfo.imageFormat );
			}
			catch ( ashes::Exception & )
			{
				deallocate( m_deviceMemory
					, m_allocInfo );
				deallocate( m_image
					, m_allocInfo );
				throw;
			}
		}

		auto context = get( m_device )->getContext();
		std::cerr << "[Ashes] SwapchainKHR ctor: ctx=" << &context.getContext()
			<< " img=" << get( m_image )->getInternal()
			<< " view=" << (m_view ? get( m_view )->getInternal() : 0u)
			<< std::endl;
		glLogCall( context
			, glGenFramebuffers
			, 1
			, &m_internal );
		glLogCall( context
			, glBindFramebuffer
			, GL_FRAMEBUFFER
			, m_internal );
		glLogCall( context
			, glFramebufferTexture2D
			, GL_FRAMEBUFFER
			, GL_ATTACHMENT_POINT_COLOR0
			, GL_TEXTURE_2D
			, get( m_image )->getInternal()
			, 0u );
		checkCompleteness( get( this )
			, context->glCheckFramebufferStatus( GL_FRAMEBUFFER ) );
		{
			auto sts = context->glCheckFramebufferStatus( GL_FRAMEBUFFER );
			std::cerr << "[Ashes] SwapchainKHR ctor FBO status: fbo=" << m_internal
				<< " status=0x" << std::hex << sts << std::dec
				<< " format=" << m_createInfo.imageFormat
				<< " imgTarget=0x" << std::hex << get( m_image )->getTarget()
				<< " imgIntFmt=0x" << get( m_image )->getInternalFormat() << std::dec
				<< " extent=" << m_createInfo.imageExtent.width << "x" << m_createInfo.imageExtent.height
				<< std::endl;
		}
		glLogCall( context
			, glBindFramebuffer
			, GL_FRAMEBUFFER
			, 0 );
		registerObject( m_device, *this );
		get( m_device )->setSwapchainImageId( get( m_image )->getInternal() );
	}

	SwapchainKHR::~SwapchainKHR()noexcept
	{
		unregisterObject( m_device, *this );
		{
			auto context = get( m_device )->getContext();
			glLogCall( context
				, glDeleteFramebuffers
				, 1
				, &m_internal );

			if ( m_presentFbo )
			{
				// m_presentFbo was created on the surface's own context (FBOs are not
				// shared between GL contexts), so it must be deleted there too.
				auto surfaceContext = get( m_createInfo.surface )->getContext();
				glLogCall( surfaceContext
					, glDeleteFramebuffers
					, 1
					, &m_presentFbo );
			}

			if ( hasTextureViews( m_device ) )
			{
				deallocate( m_view
					, m_allocInfo );
			}

			deallocate( m_deviceMemory
				, m_allocInfo );
			deallocate( m_image
				, m_allocInfo );
		}
		get( m_device )->unlink();
	}

	uint32_t SwapchainKHR::getImageCount()const
	{
		return 1u;
	}

	VkImageArray SwapchainKHR::getImages()const
	{
		VkImageArray result;
		result.emplace_back( m_image );
		return result;
	}

	VkResult SwapchainKHR::acquireNextImage( uint32_t & imageIndex )const
	{
		imageIndex = 0u;
		return VK_SUCCESS;
	}

	VkResult SwapchainKHR::present()const
	{
		auto srcExtent = m_createInfo.imageExtent;
		auto dstExtent = m_createInfo.imageExtent;

		if ( get( m_createInfo.surface )->isDisplay() )
		{
			dstExtent = get( m_createInfo.surface )->getDisplayCreateInfo().imageExtent;
		}

		// The final blit-to-window + buffer swap MUST happen on the context that owns
		// THIS swapchain's surface (i.e. the one whose GL drawable is this swapchain's
		// window), NOT on the device's single shared render context.
		//
		// The device context (Device::getContext(), == the FIRST surface's context) is
		// permanently bound to the first/main window's drawable. Rendering into the
		// swapchain image happens there. But if we also *present* through it, then for a
		// SECONDARY window (e.g. Zed's settings window opened with Ctrl+,) we would blit
		// that window's image into the MAIN window's back buffer and swap the MAIN
		// window's drawable. The two windows then fight over the main drawable every
		// frame, which manifests as the secondary window's content flashing in and out
		// (and bleeding into the main window).
		//
		// Each SurfaceKHR owns its own Context, created as a *shared* context with the
		// device/main context, so GL texture objects (the swapchain image) are visible in
		// both. Container objects like framebuffers are NOT shared between GL contexts,
		// however, so we cannot reuse m_internal (created on the device context) here; we
		// lazily create a dedicated read-FBO (m_presentFbo) inside the surface context and
		// attach the shared image texture to it for the blit.

		// Ensure all rendering issued into the swapchain image on the device context is
		// flushed before another (shared) context reads it. Required by the GL spec for
		// cross-context object sharing.
		{
			auto renderContext = get( m_device )->getContext();
			glLogEmptyCall( renderContext
				, glFlush );
		}

		auto context = get( m_createInfo.surface )->getContext();

		if ( context->hasPushDebugGroup() )
		{
			glLogCall( context
				, glPushDebugGroup
				, GL_DEBUG_SOURCE_APPLICATION
				, 1u
				, -1
				, "Swapchain final swap" );
		}

		if ( !m_presentFbo )
		{
			glLogCall( context
				, glGenFramebuffers
				, 1
				, &m_presentFbo );
		}

		glLogCall( context
			, glBindFramebuffer
			, GL_READ_FRAMEBUFFER
			, m_presentFbo );
		glLogCall( context
			, glFramebufferTexture2D
			, GL_READ_FRAMEBUFFER
			, GL_ATTACHMENT_POINT_COLOR0
			, GL_TEXTURE_2D
			, ( hasTextureViews( m_device )
				? get( m_view )->getInternal()
				: get( m_image )->getInternal() )
			, 0u );
		glLogCall( context
			, glReadBuffer
			, GL_ATTACHMENT_POINT_COLOR0 );
		glLogCall( context
			, glBindFramebuffer
			, GL_DRAW_FRAMEBUFFER
			, 0 );
		glLogCall( context
			, glBlitFramebuffer
			, 0, 0, GLint( srcExtent.width ), GLint( srcExtent.height )
			, 0, 0, GLint( dstExtent.width ), GLint( dstExtent.height )
			, GL_COLOR_BUFFER_BIT, GL_FILTER_LINEAR );
		glLogCall( context
			, glBindFramebuffer
			, GL_READ_FRAMEBUFFER
			, 0 );
		context->swapBuffers();

		if ( context->hasPushDebugGroup() )
		{
			glLogEmptyCall( context
				, glPopDebugGroup );
		}

		return VK_SUCCESS;
	}
}
