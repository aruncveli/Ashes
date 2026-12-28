/*
This file belongs to Ashes.
See LICENSE file in root folder.
*/
#include "Command/Commands/GlBindComputePipelineCommand.hpp"

#include "Core/GlDevice.hpp"
#include "Pipeline/GlPipeline.hpp"

#include "ashesgl_api.hpp"

namespace ashes::gl
{
	void buildBindComputePipelineCommand( ContextStateStack & stack
		, VkPipeline pipeline
		, [[maybe_unused]] VkPipelineBindPoint bindingPoint
		, CmdList & list )
	{
		glLogCommand( list, "BindComputePipelineCommand" );

		if ( stack.getCurrentProgram() != get( pipeline )->getCompProgram() )
		{
			if ( hasProgramPipelines( get( pipeline )->getDevice() ) )
			{
				list.push_back( makeCmd< OpType::eUseProgramPipeline >( get( pipeline )->getCompProgram() ) );
			}
			else
			{
				list.push_back( makeCmd< OpType::eUseProgram >( get( pipeline )->getCompProgram() ) );
			}
			stack.setCurrentProgram( get( pipeline )->getCompProgram() );
		}
	}

	void buildUnbindComputePipelineCommand( ContextStateStack & stack
		, VkDevice device
		, CmdList & list )
	{
		stack.setCurrentProgram( 0u );
		if ( hasProgramPipelines( device ) )
		{
			list.push_back( makeCmd< OpType::eUseProgramPipeline >( 0u ) );
		}
		else
		{
			list.push_back( makeCmd< OpType::eUseProgram >( 0u ) );
		}
	}
}
