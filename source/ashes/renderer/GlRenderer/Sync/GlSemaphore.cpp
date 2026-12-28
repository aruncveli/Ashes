/*
This file belongs to Ashes.
See LICENSE file in root folder.
*/
#include "Sync/GlSemaphore.hpp"

#include "Core/GlDevice.hpp"

#include "ashesgl_api.hpp"

#include <limits>

namespace ashes::gl
{
	Semaphore::Semaphore( [[maybe_unused]] VkAllocationCallbacks const * allocInfo
		, VkDevice device )
		: m_device{ device }
	{
		registerObject( m_device, *this );
	}

	Semaphore::~Semaphore()noexcept
	{
		unregisterObject( m_device, *this );

		if ( m_sync )
		{
			auto context = get( m_device )->getContext();
			glLogCall( context
				, glDeleteSync
				, m_sync );
		}
	}

	void Semaphore::signal( ContextLock const & context )
	{
		if ( m_sync )
		{
			throw ashes::Exception{ VK_ERROR_INITIALIZATION_FAILED, "Semaphore signaled before its previous signal was waited" };
		}

		m_sync = glLogNonVoidCall( context
			, glFenceSync
			, GL_WAIT_FLAG_SYNC_GPU_COMMANDS_COMPLETE
			, 0u );

		if ( !m_sync )
		{
			throw ashes::Exception{ VK_ERROR_DEVICE_LOST, "OpenGL failed to create a semaphore fence" };
		}

		glLogEmptyCall( context
			, glFlush );
	}

	void Semaphore::wait( ContextLock const & context
		, bool consume )
	{
		if ( !m_sync )
		{
			throw ashes::Exception{ VK_ERROR_INITIALIZATION_FAILED, "Waiting on an unsignaled semaphore" };
		}

		auto result = glLogNonVoidCall( context
			, glClientWaitSync
			, m_sync
			, GL_WAIT_FLAG_SYNC_FLUSH_COMMANDS_BIT
			, std::numeric_limits< GLuint64 >::max() );

		if ( result != GL_WAIT_RESULT_ALREADY_SIGNALED
			&& result != GL_WAIT_RESULT_CONDITION_SATISFIED )
		{
			throw ashes::Exception{ VK_ERROR_DEVICE_LOST, "OpenGL failed while waiting for a semaphore" };
		}

		if ( consume )
		{
			reset( context );
		}
	}

	void Semaphore::reset( ContextLock const & context )
	{
		if ( m_sync )
		{
			glLogCall( context
				, glDeleteSync
				, m_sync );
			m_sync = nullptr;
		}
	}
}
