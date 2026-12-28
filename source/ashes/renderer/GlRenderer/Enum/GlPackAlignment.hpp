/*
This file belongs to Ashes.
See LICENSE file in root folder
*/
#pragma once

namespace ashes::gl
{
	enum GlPackAlignment
		: uint32_t
	{
		GL_UNPACK_SWAP_BYTES = 0x0CF0,
		GL_UNPACK_ROW_LENGTH = 0x0CF2,
		GL_UNPACK_SKIP_ROWS = 0x0CF3,
		GL_UNPACK_SKIP_PIXELS = 0x0CF4,
		GL_UNPACK_ALIGNMENT = 0x0CF5,
		GL_UNPACK_IMAGE_HEIGHT = 0x806E,
		GL_UNPACK_SKIP_IMAGES = 0x806D,
		GL_PACK_ROW_LENGTH = 0x0D02,
		GL_PACK_ALIGNMENT = 0x0D05,
	};
	std::string getName( GlPackAlignment value );
	inline std::string toString( GlPackAlignment value ) { return getName( value ); }
}
