/*
This file belongs to Ashes.
See LICENSE file in root folder
*/
#include "GlX11Context.hpp"

#if __linux__

#include "ashesgl_api.hpp"

#include <EGL/egl.h>
#include <GL/glx.h>
#include <X11/Xatom.h>
#include <X11/extensions/Xrandr.h>

#include <unistd.h>
#include <iostream>
#include <sstream>
#include <cstdlib>
#include <cstring>
#include <cstdio>

extern "C" int g_frameDrawCount;

namespace ashes::gl
{
	namespace ctxt
	{
#if !defined( NDEBUG )

		static const int GL_CONTEXT_CREATION_DEFAULT_FLAGS = GL_CONTEXT_FLAG_FORWARD_COMPATIBLE_BIT | GL_CONTEXT_FLAG_DEBUG_BIT;
		static const int GL_CONTEXT_CREATION_DEFAULT_MASK = GL_CONTEXT_CORE_PROFILE_BIT;

#else

		static const int GL_CONTEXT_CREATION_DEFAULT_FLAGS = GL_CONTEXT_FLAG_FORWARD_COMPATIBLE_BIT;
		static const int GL_CONTEXT_CREATION_DEFAULT_MASK = GL_CONTEXT_CORE_PROFILE_BIT;

#endif

		static XVisualInfo * createVisualInfoWithoutFBConfig( Display * dpy
			, std::vector< int > arrayAttribs
			, int screen )
		{
			XVisualInfo * result = glXChooseVisual( dpy, screen, arrayAttribs.data() );

			if ( !result )
			{
				std::cerr << "glXChooseVisual failed" << std::endl;
			}

			return result;
		}

		static XVisualInfo * createVisualInfoWithFBConfig( Display * dpy
			, std::vector< int > arrayAttribs
			, int screen
			, GLXFBConfig & fbConfig )
		{
			XVisualInfo * visualInfo = nullptr;
			int nbElements = 0;
			auto fbConfigs = glXChooseFBConfig( dpy, screen, arrayAttribs.data(), &nbElements );

			if ( !fbConfigs )
			{
				// First try failed, we try a default FBConfig
				std::cerr << "glXChooseFBConfig failed, using default FB config" << std::endl;
				int data = 0;
				fbConfigs = glXChooseFBConfig( dpy, screen, &data, &nbElements );

				if ( !fbConfigs )
				{
					// Last FBConfig try failed, we try from XVisualInfo
					std::cerr << "Default glXChooseFBConfig failed" << std::endl;
					visualInfo = createVisualInfoWithoutFBConfig( dpy, arrayAttribs, screen );
				}
			}

			if ( fbConfigs )
			{
				int i = 0;

				while ( i < nbElements && !visualInfo )
				{
					fbConfig = fbConfigs[i];
					visualInfo = glXGetVisualFromFBConfig( dpy, fbConfig );
					++i;
				}

				if ( !visualInfo )
				{
					std::cerr << "glXgetVisualFromFBConfig failed" << std::endl;
				}
			}

			return visualInfo;
		}
	}

	X11Context::X11Context( VkInstance instance
		, VkXlibSurfaceCreateInfoKHR createInfo
		, ContextImpl const * mainContext )
		: ContextImpl{ instance }
		, xlibCreateInfo{ std::move( createInfo ) }
		, m_display{ xlibCreateInfo.dpy }
		, m_window{ xlibCreateInfo.window }
		, m_mainContext{ static_cast< X11Context const * >( mainContext ) }
	{
	}

	X11Context::X11Context( VkInstance instance
		, VkDisplaySurfaceCreateInfoKHR createInfo
		, ContextImpl const * mainContext )
		: ContextImpl{ instance }
		, displayCreateInfo{ std::move( createInfo ) }
		, m_display{ XOpenDisplay( nullptr ) }
		, m_mainContext{ static_cast< X11Context const * >( mainContext ) }
	{
	}

	X11Context::~X11Context()noexcept
	{
		glXDestroyContext( m_display, m_glxContext );

		if ( displayCreateInfo.sType )
		{
			XDestroyWindow( m_display, m_window );
			XFreeColormap( m_display, m_map );
			XCloseDisplay( m_display );
		}
	}

	void X11Context::preInitialise( int reqMajor, int reqMinor ) try
	{
		if ( xlibCreateInfo.sType )
		{
			XWindowAttributes attribs;

			if ( XGetWindowAttributes( m_display, m_window, &attribs ) )
			{
				 m_screenIndex = XScreenNumberOfScreen( attribs.screen );

				// Try to find FBConfig matching the window's visual
				XVisualInfo viTemplate;
				viTemplate.visualid = XVisualIDFromVisual( attribs.visual );
				viTemplate.screen = m_screenIndex;
				int nitems = 0;
				auto matchedVi = XGetVisualInfo( m_display
					, VisualIDMask | VisualScreenMask
					, &viTemplate
					, &nitems );

				if ( matchedVi && nitems > 0 )
				{
					m_visualInfo = matchedVi;
					std::cerr << "[Ashes] X11Context: matched window visual 0x"
						<< std::hex << m_visualInfo->visualid << std::dec
						<< " depth=" << m_visualInfo->depth << std::endl;
					// Find FBConfig for this visual
					int fbcount = 0;
					auto fbConfigs = glXGetFBConfigs( m_display, m_screenIndex, &fbcount );
					bool found = false;
					for ( int i = 0; i < fbcount; ++i )
					{
						auto vi = glXGetVisualFromFBConfig( m_display, fbConfigs[i] );
						if ( vi && vi->visualid == m_visualInfo->visualid )
						{
							m_fbConfig = fbConfigs[i];
							found = true;
							XFree( vi );
							break;
						}
						if ( vi ) XFree( vi );
					}
					std::cerr << "[Ashes] X11Context: fbConfig "
						<< (found ? "FOUND" : "NOT FOUND")
						<< " (searched " << fbcount << " configs)" << std::endl;
					XFree( fbConfigs );
				}
				else
				{
					std::cerr << "[Ashes] X11Context: could NOT match window visual (nitems="
						<< nitems << ")" << std::endl;
				}
			}
			else
			{
				m_screenIndex = XDefaultScreen( m_display );
			}
		}
		else
		{
			m_screenIndex = getScreenIndex( displayCreateInfo.displayMode );
		}

		int major{ 0 };
		int minor{ 0 };
		bool ok = glXQueryVersion( m_display, &major, &minor );

		if ( ok )
		{
			m_glxVersion = major * 10 + minor;
		}

		std::vector< int > attribList
		{
			GLX_RENDER_TYPE, GLX_RGBA_BIT,
			GLX_DRAWABLE_TYPE, GLX_WINDOW_BIT,
			GLX_DOUBLEBUFFER, GL_TRUE,
			GLX_RED_SIZE, 1,
			GLX_GREEN_SIZE, 1,
			GLX_BLUE_SIZE, 1,
			0
		};

		attribList.push_back( 0 );

		if ( !m_visualInfo )
		{
			m_visualInfo = ctxt::createVisualInfoWithFBConfig( m_display, attribList, m_screenIndex, m_fbConfig );
		}

		if ( !m_visualInfo )
		{
			throw ashes::BaseException{ "Could not retrieve visual info." };
		}

		m_glxContext = glXCreateContext( m_display
			, m_visualInfo
			, ( m_mainContext
				? m_mainContext->m_glxContext
				: nullptr )
			, GL_TRUE );

		if ( !m_glxContext )
		{
			throw ashes::BaseException{ "Could not create a rendering context." };
		}

		doLoadSytemFunctions();
		auto & extensions = get( instance )->getExtensions();
		m_major = std::max( reqMajor, int( extensions.getMajor() ) );
		m_minor = std::max( reqMinor, int( extensions.getMinor() ) );
	}
	catch ( std::exception & )
	{
		disable();

		if ( m_glxContext )
		{
			glXDestroyContext( m_display, m_glxContext );
		}

		throw;
	}

	void X11Context::postInitialise()
	{
		if ( displayCreateInfo.sType )
		{
			doInitialiseDisplay();
		}

		doCreateModernContext();
	}

	void X11Context::enable()const
	{
		auto result = glXMakeCurrent( m_display, m_window, m_glxContext );
		static bool first = true;
		if ( first )
		{
			first = false;
			std::cerr << "[Ashes] glXMakeCurrent(display=" << m_display
				<< " window=0x" << std::hex << m_window << std::dec
				<< " ctx=" << m_glxContext << ") = " << result << std::endl;
		}
	}

	void X11Context::disable()const noexcept
	{
		glXMakeCurrent( m_display, 0, nullptr );
	}

	void X11Context::swapBuffers()const
	{
		static int swapCount = 0;
		++swapCount;

		// Import the per-frame draw counter from GlCommandBase.cpp
		if ( swapCount > 3 && swapCount <= 200 )
		{
			std::cerr << "[Ashes] frame #" << swapCount << " draws=" << g_frameDrawCount << std::endl;
		}
		g_frameDrawCount = 0;

		glXSwapBuffers( m_display, m_window );
	}

	VkExtent2D X11Context::getExtent()const
	{
		if ( displayCreateInfo.sType )
		{
			return displayCreateInfo.imageExtent;
		}

		VkExtent2D result{};
		XWindowAttributes attribs;

		if ( XGetWindowAttributes( m_display, m_window, &attribs ) )
		{
			result.width = attribs.x == -1 ? ~( 0u ) : attribs.width;
			result.height = attribs.y == -1 ? ~( 0u ) : attribs.height;
		}

		return result;
	}

	void X11Context::doLoadSytemFunctions() try
	{
		enable();
		std::stringstream errStream;

		if ( !getFunction( "glXCreateContextAttribsARB", glCreateContextAttribs, errStream ) )
		{
			throw ashes::BaseException{ "Couldn't retrieve glXCreateContextAttribsARB: " + errStream.str() };
		}

		getFunction( "glXSwapIntervalEXT", glXSwapInterval, errStream );
	}
	catch ( std::exception & )
	{
		disable();
		glXDestroyContext( m_display, m_glxContext );
	}

	void X11Context::doInitialiseDisplay() try
	{
		auto root = XRootWindow ( m_display, m_screenIndex );
		m_map = XCreateColormap( m_display, root, m_visualInfo->visual, AllocNone );

		if ( !m_map )
		{
			throw ashes::BaseException{ "Couldn't create X Colormap" };
		}

		auto extent = getDisplayResolution( displayCreateInfo.displayMode );
		XSetWindowAttributes swa;
		swa.colormap = m_map;
		swa.background_pixmap = 0;
		swa.border_pixel = 0;
		swa.event_mask = StructureNotifyMask;
		m_window = XCreateWindow( m_display
			, root
			, 0, 0
			, extent.width, extent.height
			, 0
			, m_visualInfo->depth
			, InputOutput
			, m_visualInfo->visual
			, CWBorderPixel | CWColormap | CWEventMask, &swa );

		if ( !m_window )
		{
			throw ashes::BaseException{ "Couldn't create X Window" };
		}

		if ( !XStoreName( m_display, m_window, "DummyWindow" ) )
		{
			throw ashes::BaseException{ "Couldn't set X Window name" };
		}

		auto wmState = XInternAtom( m_display, "_NET_WM_STATE", true );
		auto wmFullscreen = XInternAtom( m_display, "_NET_WM_STATE_FULLSCREEN", true );
		if ( !XChangeProperty( m_display
			, m_window
			, wmState
			, XA_ATOM
			, 32
			, PropModeReplace
			, reinterpret_cast< unsigned char *>( &wmFullscreen )
			, 1 ) )
		{
			throw ashes::BaseException{ "Couldn't set X Window fulsscreen" };
		}

		if ( !XMapWindow( m_display, m_window ) )
		{
			throw ashes::BaseException{ "Couldn't map X Window" };
		}

		XSync( m_display, False );
	}
	catch ( std::exception & )
	{
		disable();
		glXDestroyContext( m_display, m_glxContext );
	}

	void X11Context::doCreateModernContext() try
	{
		std::vector< int > attribList
		{
			GLX_CONTEXT_MAJOR_VERSION_ARB, m_major,
			GLX_CONTEXT_MINOR_VERSION_ARB, m_minor,
			GLX_CONTEXT_FLAGS_ARB, ctxt::GL_CONTEXT_CREATION_DEFAULT_FLAGS,
			GLX_CONTEXT_PROFILE_MASK_ARB, ctxt::GL_CONTEXT_CREATION_DEFAULT_MASK,
			0
		};

		enable();
		auto glxContext = glCreateContextAttribs( m_display
			, m_fbConfig
			, ( m_mainContext
				? m_mainContext->m_glxContext
				: nullptr )
			, true
			, attribList.data() );
		disable();
		glXDestroyContext( m_display, m_glxContext );
		m_glxContext = glxContext;
		auto result = m_glxContext != nullptr;

		if ( !result )
		{
			std::stringstream error;
			error << "Failed to create an OpenGL " << m_major << "." << m_minor << " context (0x" << std::hex << ::glGetError() << ").";
			throw ashes::BaseException{ error.str() };
		}

		if ( glXSwapInterval )
		{
			enable();
			glXSwapInterval( m_display, m_window, 0 );
			disable();
		}

		XFree( m_visualInfo );
	}
	catch ( std::exception & )
	{
		disable();
		glXDestroyContext( m_display, m_glxContext );
	}
}

#endif
