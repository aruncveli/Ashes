#include "GlRendererPrerequisites.hpp"

namespace ashes::gl
{
	std::string getName( GlPackAlignment value )
	{
		switch ( value )
		{
		case GL_UNPACK_ALIGNMENT:
			return "GL_UNPACK_ALIGNMENT";

		case GL_UNPACK_ROW_LENGTH:
			return "GL_UNPACK_ROW_LENGTH";

		case GL_UNPACK_IMAGE_HEIGHT:
			return "GL_UNPACK_IMAGE_HEIGHT";

		case GL_UNPACK_SKIP_ROWS:
			return "GL_UNPACK_SKIP_ROWS";

		case GL_UNPACK_SKIP_PIXELS:
			return "GL_UNPACK_SKIP_PIXELS";

		case GL_UNPACK_SKIP_IMAGES:
			return "GL_UNPACK_SKIP_IMAGES";

		case GL_UNPACK_SWAP_BYTES:
			return "GL_UNPACK_SWAP_BYTES";

		case GL_PACK_ALIGNMENT:
			return "GL_PACK_ALIGNMENT";

		case GL_PACK_ROW_LENGTH:
			return "GL_PACK_ROW_LENGTH";

		default:
			assert( false && "Unsupported GlPackAlignment" );
			return "GlPackAlignment_UNKNOWN";
		}
	}
}
