/*
This file belongs to Ashes.
See LICENSE file in root folder.
*/
#pragma once

#include "renderer/GlRenderer/GlRendererPrerequisites.hpp"

namespace ashes::gl
{
	class Semaphore
		: public AutoIdIcdObject< Semaphore >
	{
	public:
		Semaphore( VkAllocationCallbacks const * allocInfo
			, VkDevice device );
		~Semaphore()noexcept;

		void signal( ContextLock const & context );
		void wait( ContextLock const & context
			, bool consume = true );
		void reset( ContextLock const & context );

		VkDevice getDevice()const
		{
			return m_device;
		}

	private:
		VkDevice m_device;
		GLsync m_sync{};
	};
}
