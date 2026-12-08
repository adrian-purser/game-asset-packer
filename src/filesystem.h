//=============================================================================
//	FILE:					filesystem.h
//	SYSTEM:				Game Asset Packer
//	DESCRIPTION:
//-----------------------------------------------------------------------------
//  COPYRIGHT:		(C)Copyright 2019 Adrian Purser. All Rights Reserved.
//	LICENCE:
//	MAINTAINER:		AJP - Adrian Purser <ade&arcadestuff.com>
//	CREATED:			26-SEP-2019 Adrian Purser <ade&arcadestuff.com>
//=============================================================================
#ifndef GUARD_ADE_GAMES_ASSET_PACKER_FILESYSTEM_H
#define GUARD_ADE_GAMES_ASSET_PACKER_FILESYSTEM_H

#include <print>
#include <string_view>
#include "configuration.h"
#include "utility/loadfile.h"

namespace gap
{

class FileSystem
{
private:
	std::vector<std::filesystem::path>	m_paths;

public:
	FileSystem() = default;
	~FileSystem() = default;

	void												mount(const std::filesystem::path & path)	
															{
																std::println("MOUNT: {}",path.string());
																m_paths.push_back(path);
															}

	std::vector<std::uint8_t>		load( std::string_view filename )																					
															{
																while(!filename.empty() && ((filename.front() == '/') || (filename.front() == '\\')))
																	filename.remove_prefix(1);

																if(filename.empty())
																	return {};

																std::println("LOAD:  {}",filename);
																for(const auto & path : m_paths)
																{
																	auto full_path = path / filename;
																	std::println("    Trying: {}",full_path.string());
																	if(std::filesystem::exists(full_path) && std::filesystem::is_regular_file(full_path))
																		return ade::loadfile(full_path.string());
																}
																return {};
															}

};


} // namespace gap

#endif // ! defined GUARD_ADE_GAMES_ASSET_PACKER_FILESYSTEM_H