//=============================================================================
//	FILE:						parse_gap.h
//	SYSTEM:				 	game asset packer
//	DESCRIPTION:
//-----------------------------------------------------------------------------
//	COPYRIGHT:			(C)Copyright 2019 Adrian Purser. All Rights Reserved.
//	LICENCE:				MIT
//	MAINTAINER:			AJP - Adrian Purser <ade@arcadestuff.com>
//	CREATED:				25-SEP-2019 Adrian Purser <ade@arcadestuff.com>
//=============================================================================
#ifndef GUARD_ADE_GAME_ASSET_PACKER_PARSE_GAP_H
#define GUARD_ADE_GAME_ASSET_PACKER_PARSE_GAP_H

#include <cstdint>
#include <vector>
#include <string>
#include <memory>
#include <mutex>
#include <map>
#include <utility>
#include "assets.h"
#include "filesystem.h"
#include "export.h"
#include "source_tilemap.h"

namespace gap
{

struct CommandLine
{
	std::string 																	command;
	std::unordered_map<std::string,std::string>		args;
};

class ParserGAP
{
private:
	gap::FileSystem &																	m_filesystem;
	std::unique_ptr<gap::assets::Assets>							m_p_assets;
	std::mutex																				m_mutex;

	std::vector<gap::exporter::ExportInfo>						m_export_info;

	int																								m_current_source_image				= -1;
//	int 																							m_current_image_group					= 0;
	int																								m_current_tileset							= -1;
	int																								m_current_colourmap						= -1;
	std::unique_ptr<gap::tilemap::SourceTileMap>			m_p_current_tilemap;

	// Names as stored in the GBIN (cut to the field size), mapped to the full
	// name and the line it came from. Used to find names that clash once cut.
	using StoredNames = std::map<std::string,std::pair<std::string,int>>;
	StoredNames																				m_stored_group_names;
	StoredNames																				m_stored_file_names;
	StoredNames																				m_stored_colourmap_names;

public:
	ParserGAP(gap::FileSystem & filesystem);
	~ParserGAP() = default;
	ParserGAP(const ParserGAP &) = delete;
	ParserGAP & operator=(const ParserGAP &) = delete;

	std::unique_ptr<gap::assets::Assets>		parse(std::string_view source);

	void								enumerate_exports(std::function<bool(const gap::exporter::ExportInfo &)> callback);

private:
	int									parse_line(std::string_view line,int line_number);
	int									on_error(int line_number,const std::string & error_message) {std::cerr << "Line " << line_number << ": " << error_message << '\n';return -1;}
	int									on_warning(int line_number,const std::string & warning_message) {std::cerr << "Line " << line_number << ": Warning: " << warning_message << '\n';return 0;}
	int									check_stored_name(int line_number, StoredNames & stored, std::string_view what, const std::string & name, std::size_t max_length);

	int									command_meta(int line_number,const CommandLine & args);
	int									command_colourmap(int line_number,const CommandLine & args);
	int 								command_loadimage(int line_number,const CommandLine & args);
	int 								command_imagegroup(int line_number,const CommandLine & args);
	int 								command_image(int line_number,const CommandLine & args);
	int 								command_imagearray(int line_number,const CommandLine & args);
	int 								command_imagesequence(int line_number,const CommandLine & args);
	int 								command_imageframe(int line_number,const CommandLine & args);
	int 								command_export(int line_number,const CommandLine & args);
	int 								command_file(int line_number,const CommandLine & args);
	int 								command_tileset(int line_number,const CommandLine & args);
	int 								command_tile(int line_number,const CommandLine & args);
	int 								command_tilearray(int line_number,const CommandLine & args);
	int 								command_tilemap(int line_number,const CommandLine & args);
	int									command_loadtilemap(int line_number,const CommandLine & args);
	int									command_soundsample(int line_number,const CommandLine & args);
};


} // namespace gap

#endif // ! defined GUARD_ADE_GAME_ASSET_PACKER_PARSE_GAP_H
