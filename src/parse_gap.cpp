//=============================================================================
//	FILE:						parse_gap.cpp
//	SYSTEM:				 	game asset packer
//	DESCRIPTION:
//-----------------------------------------------------------------------------
//	COPYRIGHT:			(C)Copyright 2019 Adrian Purser. All Rights Reserved.
//	LICENCE:				MIT
//	MAINTAINER:			AJP - Adrian Purser <ade@arcadestuff.com>
//	CREATED:				25-SEP-2019 Adrian Purser <ade@arcadestuff.com>
//=============================================================================

#include <iostream>
#include <regex>
#include <string>
#include <string_view>
#include <filesystem>
#include <algorithm>
#include <cctype>
#include <format>
#include <print>
#include "parse_gap.h"
#include "parse_colour_map.h"
#include "utility/hash.h"

#define GAPCMD_LOADIMAGE				"loadimage"
#define GAPCMD_IMAGE						"image"
#define GAPCMD_IMAGEGROUP				"imagegroup"
#define GAPCMD_IMAGEARRAY				"imagearray"
#define GAPCMD_IMAGESEQUENCE		"imagesequence"
#define GAPCMD_IMAGESEQ					"imageseq"
#define GAPCMD_IMAGEFRAME				"imageframe"
#define GAPCMD_TILESET					"tileset"
#define GAPCMD_TILE							"tile"
#define GAPCMD_TILEARRAY				"tilearray"
#define GAPCMD_TILEMAP					"tilemap"
#define GAPCMD_LOADTILEMAP			"loadtilemap"
#define GAPCMD_EXPORT						"export"
#define GAPCMD_FILE							"file"
#define GAPCMD_COLOURMAP				"colourmap"
#define GAPCMD_SOUNDSAMPLE			"soundsample"
#define GAPCMD_META							"meta"

using namespace std::literals::string_literals;

#define HASH(s)	ade::hash::hash_ascii_string_as_lower(s)
namespace gap
{


ParserGAP::ParserGAP(gap::FileSystem & filesystem)
 : m_filesystem(filesystem)
 {
 }

std::unique_ptr<gap::assets::Assets>
ParserGAP::parse(std::string_view source)
{
	m_p_assets = std::make_unique<gap::assets::Assets>();

	std::string_view::size_type linestart = 0;
	int linenumber = 1;
	bool b_error = false;

	while((linestart != std::string_view::npos) && !b_error)
	{
		auto linebreak = source.find('\n',linestart);
		auto line = (linebreak == std::string_view::npos) ? source.substr(linestart) : source.substr(linestart,linebreak-linestart);

		if(parse_line(line,linenumber))
		{
			b_error = true;
			continue;
		}

		if(linebreak == std::string_view::npos)
			break;

		linestart = linebreak+1;
		++linenumber;
	}

	if(b_error)
		return nullptr;

	return std::move(m_p_assets);
}


int
ParserGAP::parse_line(std::string_view line,int line_number)
{
	//---------------------------------------------------------------------------
	//	Tokenise the line string
	//---------------------------------------------------------------------------
	if(line.empty())
		return 0;

	gap::CommandLine	cmd;
	int 							iarg = 0;
	std::string 			token;
	std::string 			pending_space;		// Spaces/tabs outside quotes, only kept if more text follows.
	bool							b_quotes = false;

	auto parse_arg = 	[&](int line_number,const std::string & token)->std::pair<std::string,std::string>
										{
											std::string key;
											std::string val;

											auto pos = token.find('=');
											if(pos == std::string::npos)
												key = token;
											else
											{
												key = token.substr(0,pos);
												val = token.substr(pos+1);
												// Allow spaces around '=' ('name = X').
												while(!key.empty() && (key.back() == ' ' || key.back() == '\t'))	key.pop_back();
												auto first = val.find_first_not_of(" \t");
												if(first != std::string::npos && first > 0)
													val.erase(0,first);
											}

											if(key.empty())
											{
												on_error(line_number,std::format("Syntax Error! '{}'", token));
												return {};
											}
											return {key,val};
										};

	// Keys are not case sensitive, so store them in lower case. A repeated key
	// is reported, and the last value wins.
	auto add_arg = 	[&](int line_number,const std::string & token)->bool
									{
										auto arg = parse_arg(line_number,token);
										if(arg.first.empty())
											return false;
										std::string key = arg.first;
										std::transform(key.begin(),key.end(),key.begin(),[](unsigned char c){return static_cast<char>(std::tolower(c));});
										if(cmd.args.contains(key))
											on_warning(line_number,std::format("argument '{}' given more than once, using the last value", arg.first));
										cmd.args[key] = arg.second;
										return true;
									};

	for(auto ch : line)
	{
		bool b_finished = false;

		switch(ch)
		{
			case ' ' :
			case '\t' :
				if(b_quotes)
					token.push_back(ch);
				else if(!token.empty())
					pending_space.push_back(ch);	// Dropped if nothing but a comma, comment or the end of the line follows.
				break;

			case '#' :
				if(b_quotes)
				{
					token.append(pending_space);
					pending_space.clear();
					token.push_back(ch);
				}
				else
					b_finished = true;
				break;

			case ',' :
				if(!b_quotes)
				{
					pending_space.clear();
					if(iarg == 0)
					{
						if(token.empty())
							return on_error(line_number,"Missing command!");
						cmd.command = token;
					}
					else if(!token.empty())
					{
						if(!add_arg(line_number,token))
							return -1;
					}
					++iarg;
					token.clear();
				}
				else
					token.push_back(ch);
				break;

			case '"' :
				token.append(pending_space);
				pending_space.clear();
				b_quotes = !b_quotes;
				break;

			case 10 :
			case 13 :
				break;

			default :
				token.append(pending_space);
				pending_space.clear();
				token.push_back(ch);
				break;
		}

		if(b_finished)
			break;
	}

	if(b_quotes)
		return on_error(line_number,"Missing closing quote!");

	if(!token.empty())
	{
		if(iarg == 0)
		{
			if(token.empty())
				return on_error(line_number,"Missing command!");
			cmd.command = token;
		}
		else if(!token.empty())
		{
			if(!add_arg(line_number,token))
				return -1;
		}
	}

	if(cmd.command.empty())
		return 0;

	//---------------------------------------------------------------------------
	// Process the command
	//---------------------------------------------------------------------------

	int result = 0;

	auto hash = ade::hash::hash_ascii_string_as_lower(cmd.command.c_str(),cmd.command.size());

	switch(hash)
	{
		case ade::hash::hash_ascii_string_as_lower(GAPCMD_LOADIMAGE) :			result = command_loadimage(line_number,cmd); 			break;
		case ade::hash::hash_ascii_string_as_lower(GAPCMD_IMAGEGROUP) :			result = command_imagegroup(line_number,cmd);		 	break;
		case ade::hash::hash_ascii_string_as_lower(GAPCMD_IMAGE) :					result = command_image(line_number,cmd); 					break;
		case ade::hash::hash_ascii_string_as_lower(GAPCMD_IMAGEARRAY) :			result = command_imagearray(line_number,cmd); 		break;
		case ade::hash::hash_ascii_string_as_lower(GAPCMD_IMAGESEQUENCE) :	[[fallthrough]];
		case ade::hash::hash_ascii_string_as_lower(GAPCMD_IMAGESEQ) :				result = command_imagesequence(line_number,cmd); 	break;
		case ade::hash::hash_ascii_string_as_lower(GAPCMD_IMAGEFRAME) :			result = command_imageframe(line_number,cmd); 		break;
		case ade::hash::hash_ascii_string_as_lower(GAPCMD_TILESET) :				result = command_tileset(line_number,cmd); 				break;
		case ade::hash::hash_ascii_string_as_lower(GAPCMD_TILE) :						result = command_tile(line_number,cmd); 					break;
		case ade::hash::hash_ascii_string_as_lower(GAPCMD_TILEARRAY) :			result = command_tilearray(line_number,cmd); 			break;
		case ade::hash::hash_ascii_string_as_lower(GAPCMD_TILEMAP) :				result = command_tilemap(line_number,cmd); 				break;
		case ade::hash::hash_ascii_string_as_lower(GAPCMD_LOADTILEMAP) :		result = command_loadtilemap(line_number,cmd); 		break;
		case ade::hash::hash_ascii_string_as_lower(GAPCMD_EXPORT) :					result = command_export(line_number,cmd); 				break;
		case ade::hash::hash_ascii_string_as_lower(GAPCMD_FILE) :						result = command_file(line_number,cmd); 					break;
		case ade::hash::hash_ascii_string_as_lower(GAPCMD_COLOURMAP) :			result = command_colourmap(line_number,cmd); 			break;
		case ade::hash::hash_ascii_string_as_lower(GAPCMD_SOUNDSAMPLE) :		result = command_soundsample(line_number,cmd); 		break;
		case ade::hash::hash_ascii_string_as_lower(GAPCMD_META) :						result = command_meta(line_number,cmd); 					break;

		default :
			std::cerr << "GAP: Unknown command '" << cmd.command << "'\n";
			result = -1;
			break;
	}

	return result;
}

void
ParserGAP::enumerate_exports(std::function<bool(const gap::exporter::ExportInfo &)> callback)
{
	for(const auto & exportinfo : m_export_info)
		if(!callback(exportinfo))
			break;
}

int
ParserGAP::command_meta(int line_number, const CommandLine & command)
{
	for(const auto & [key,value] : command.args)
	{
		auto hash = ade::hash::hash_ascii_string_as_lower(key.c_str(),key.size());
		switch(hash)
		{
			case ade::hash::hash_ascii_string_as_lower("version") 		:	m_p_assets->set_version(std::strtol(value.c_str(),nullptr,10)); break;
			default :
				on_warning(line_number, std::format("META command - unknown argument '{}'", key));
				break;
		}
	}
	return 0;
}

int
ParserGAP::command_loadimage(int line_number, const CommandLine & command)
{

	std::string src;
	std::string format;

	for(const auto & [key,value] : command.args)
	{
		auto hash = ade::hash::hash_ascii_string_as_lower(key.c_str(),key.size());
		switch(hash)
		{
			case ade::hash::hash_ascii_string_as_lower("src") 		:	src 		= value; break;
			case ade::hash::hash_ascii_string_as_lower("format") 	:	format 	= value; break;
			default :
				on_warning(line_number, std::format("LOADIMAGE command - unknown argument '{}'", key));
				break;
		}
	}

	if(src.empty())
		return on_error(line_number,"Missing image path!");

	auto p_image = gap::image::load(src,m_filesystem);
	if(p_image == nullptr)
		return on_error(line_number,std::string("Failed to load image! - ") + src);

	if(!format.empty())
	{
		auto pf = gap::image::parse_pixelformat_name(format);
		if(!pf)
			return on_error(line_number,std::string("[loadimage] Unknown Pixel Format! - ") + format);
		if(!gap::image::is_supported_target_format(pf.value()))
			return on_error(line_number,std::format("[loadimage] Pixel format {} is not implemented yet. Use L8, A8 or AL44 instead.",format));
		p_image->set_target_pixelformat(pf.value());
	}

	m_current_source_image = m_p_assets->add_source_image(std::move(p_image));

//	std::cout << "  Image added into slot " << m_current_source_image << std::endl;

	return 0;
}

// The GBIN stores group, file and colour map names in fixed-size fields, and
// the engine looks them up by name. A name that is too long is cut, with a
// warning. Two names that are the same once cut are an error, because a
// lookup by name would find the wrong one.
int
ParserGAP::check_stored_name(int line_number, StoredNames & stored, std::string_view what, const std::string & name, std::size_t max_length)
{
	std::string cut = name.substr(0, max_length);

	if(cut.size() < name.size())
		on_warning(line_number, std::format("{} name '{}' is cut to '{}' in the GBIN (max {} characters)", what, name, cut, max_length));

	auto [it,b_inserted] = stored.emplace(cut, std::make_pair(name, line_number));
	if(!b_inserted)
	{
		if(it->second.first == name)
			return on_error(line_number, std::format("{} name '{}' is already used on line {}.", what, name, it->second.second));
		return on_error(line_number, std::format("{} name '{}' is stored as '{}', the same as '{}' on line {}. Use a shorter or different name.", what, name, cut, it->second.first, it->second.second));
	}

	return 0;
}

int
ParserGAP::command_imagegroup(int line_number, const CommandLine & command)
{

	int 					base 	= 0;
	std::string		name;

	for(const auto & [key,value] : command.args)
	{
		auto hash = ade::hash::hash_ascii_string_as_lower(key.c_str(),key.size());

		switch(hash)
		{
			case ade::hash::hash_ascii_string_as_lower("base") 		:	base	= std::strtol(value.c_str(),nullptr,10); 	break;
			case ade::hash::hash_ascii_string_as_lower("name") 		:	name	= value; 	break;

			default :
				on_warning(line_number, std::format("IMAGEGROUP command - unknown argument '{}'", key));
				break;
		}
	}

	if(name.empty())
		return on_error(line_number, "Missing parameter 'name' in imagegroup!");

	auto group = m_p_assets->add_image_group(name, base);
	if(group < 0)
		return on_error(line_number, std::format("Failed to add imagegroup '{}'!",name));

	if(check_stored_name(line_number, m_stored_group_names, "Group", name, 15) < 0)
		return -1;

	return 0;
}

int
ParserGAP::command_image(int line_number, const CommandLine & command)
{
	//TODO: Add 'scale' parameters

	assert(m_p_assets != nullptr);

	gap::image::Image	image;

	bool 		b_width 						= false;
	bool 		b_height						= false;
	bool		b_have_angle				= false;
	bool		b_have_angle_from		= false;
	bool		b_have_angle_to			= false;

	int 		count 							= 1;
	float		angle_step					= 0.0f;
	float		angle_from					= 0.0f;
	float		angle_to						= 0.0f;

	image.pixel_format = m_p_assets->get_target_pixelformat(m_current_source_image);

	for(const auto & [key,value] : command.args)
	{
		auto intval = std::strtol(value.c_str(),nullptr,10);
		auto hash = ade::hash::hash_ascii_string_as_lower(key.c_str(),key.size());
		switch(hash)
		{
			case ade::hash::hash_ascii_string_as_lower("x") 					:	image.x 				= intval; 	break;
			case ade::hash::hash_ascii_string_as_lower("y") 					:	image.y 				= intval; 	break;
			case ade::hash::hash_ascii_string_as_lower("w") 					:
			case ade::hash::hash_ascii_string_as_lower("width") 			:	image.width			= intval; 	b_width = true; break;
			case ade::hash::hash_ascii_string_as_lower("h") 					:
			case ade::hash::hash_ascii_string_as_lower("height")			:	image.height		= intval; 	b_height = true; break;
			case ade::hash::hash_ascii_string_as_lower("xo") 					:
			case ade::hash::hash_ascii_string_as_lower("xorigin")			:	image.x_origin	= intval; 	break;
			case ade::hash::hash_ascii_string_as_lower("yo") 					:
			case ade::hash::hash_ascii_string_as_lower("yorigin")			:	image.y_origin	= intval; 	break;

			case ade::hash::hash_ascii_string_as_lower("hf") 					:
			case ade::hash::hash_ascii_string_as_lower("hflip")				:	image.b_hflip		= value.empty() || (intval != 0); 	break; //!!std::strtol(value.c_str(),nullptr,10);	break;

			case ade::hash::hash_ascii_string_as_lower("vf") 					:
			case ade::hash::hash_ascii_string_as_lower("vflip")				:	image.b_vflip		= value.empty() || (intval != 0); 	break; //!!std::strtol(value.c_str(),nullptr,10);	break;

			case ade::hash::hash_ascii_string_as_lower("angle") 			:
			case ade::hash::hash_ascii_string_as_lower("rotate")			:	image.angle			= std::strtof(value.c_str(),nullptr); b_have_angle = true;	break;

			case ade::hash::hash_ascii_string_as_lower("angle-step") 	:
			case ade::hash::hash_ascii_string_as_lower("rotate-step")	:	angle_step 			= std::strtof(value.c_str(),nullptr); break;

			case ade::hash::hash_ascii_string_as_lower("angle-from") 	:
			case ade::hash::hash_ascii_string_as_lower("rotate-from")	:	angle_from			= std::strtof(value.c_str(),nullptr); b_have_angle_from=true;	break;

			case ade::hash::hash_ascii_string_as_lower("angle-to") 		:
			case ade::hash::hash_ascii_string_as_lower("rotate-to")		:	angle_to 				= std::strtof(value.c_str(),nullptr); b_have_angle_to=true;	break;

			case ade::hash::hash_ascii_string_as_lower("pf") 					:
			case ade::hash::hash_ascii_string_as_lower("format")			:	if(auto pf = gap::image::parse_pixelformat_name(value); !pf)
																																		return on_error(line_number,std::format("[image] Unknown Pixel Format! - {}",value));
																																	else if(!gap::image::is_supported_target_format(pf.value()))
																																		return on_error(line_number,std::format("[image] Pixel format {} is not implemented yet. Use L8, A8 or AL44 instead.",value));
																																	else
																																		image.pixel_format = pf.value();
																																	break;
			case ade::hash::hash_ascii_string_as_lower("name") 				:	image.name 			= value; break;

			case ade::hash::hash_ascii_string_as_lower("count")				: count						=	std::strtol(value.c_str(),nullptr,10); 	break;

			default :
				on_warning(line_number, std::format("IMAGE command - unknown argument '{}'", key));
				break;
		}
	}

	//---------------------------------------------------------------------------
	//	VALIDATE AND UPDATE PARAMETERS
	//---------------------------------------------------------------------------
	if(m_current_source_image < 0)
		return on_error(line_number,"[image] no source image - use LOADIMAGE first!");

	auto source_width 	= m_p_assets->source_image_width(m_current_source_image);
	auto source_height	= m_p_assets->source_image_height(m_current_source_image);

	image.source_image	= m_current_source_image;

	if(image.x < 0 || image.x >= source_width)
		return on_error(line_number,std::format("[image] invalid X argument, outside the source image (width {})! - {}",source_width,image.x));
	if(image.y < 0 || image.y >= source_height)
		return on_error(line_number,std::format("[image] invalid Y argument, outside the source image (height {})! - {}",source_height,image.y));

	// ----- Validate WIDTH -----
	if(b_width) // Was width specified?
	{
		if((image.x + image.width) > source_width)	
			return on_error(line_number,std::format("[image] invalid WIDTH argument, exceeds source width! - {}",image.width));
	}
	else if(image.width == 0)
		image.width = m_p_assets->source_image_width(m_current_source_image) - image.x;

	if(image.width < 0)	
		return on_error(line_number,std::format("[image] invalid WIDTH argument, negative! - {}",image.width));

	// ----- Validate HEIGHT -----
	if(b_height)	// Was height specified?
	{
		if((image.y + image.height) > source_height)	return on_error(line_number,std::format("[image] invalid HEIGHT argument, exceeds source height! - {}",image.height));
	}
	else if(image.height == 0)
		image.height = m_p_assets->source_image_height(m_current_source_image) - image.y;

	if(image.height < 0)
		return on_error(line_number,std::format("[image] invalid HEIGHT argument, negative! - {}",image.height));

	// ----- Pixel Format -----
	if(image.pixel_format == gap::image::pixelformat::UNKNOWN)
		image.pixel_format = m_p_assets->get_target_pixelformat(m_current_source_image);

	// ----- Angle -----
	if(!b_have_angle && b_have_angle_from)
			image.angle = angle_from;

	//---------------------------------------------------------------------------
	//	CREATE IMAGE/S
	//---------------------------------------------------------------------------
	if(count == 1)
	{
		if(const auto expect_index = m_p_assets->add_image(image); !expect_index.has_value())
			return on_error(line_number, std::format("[image:single] Failed to add image '{}'! - {}", image.name, expect_index.error().message()));
	}
	else
	{
		std::string name = image.name;

		// Calculate angle step
		if(b_have_angle_from && b_have_angle_to)
		{
			image.angle = angle_from;
			angle_step	= (angle_to - angle_from) / (float)count;
		}

		for(int i=0;i<count;++i)
		{
			if(!name.empty())
				image.name = std::format("{}-{:03}",name,i);
	
			if(const auto expect_index = m_p_assets->add_image(image); !expect_index.has_value())
				return on_error(line_number, std::format("[image:multi] Failed to add image '{}'! - {}", image.name, expect_index.error().message()));

			//if(m_p_assets->add_image(image))
			//	return on_error(line_number, "[image:multi] There must be an active image group when adding an image!");
			image.angle += angle_step;
		}
	}

	return 0;
}

int
ParserGAP::command_imagearray(int line_number, const CommandLine & command)
{
	assert(m_p_assets != nullptr);

	int 				x 			= 0;
	int 				y 			= 0;
	int 				width 	= 0;
	int 				height 	= 0;
	int 				xcount 	= 0;
	int 				ycount 	= 0;
	int 				xorigin	= 0;
	int 				yorigin	= 0;
	bool				hflip		= false;
	bool				vflip		= false;
	uint8_t 		format 	= m_p_assets->get_target_pixelformat(m_current_source_image);;
	std::string	name;

	for(const auto & [key,value] : command.args)
	{
		auto hash = ade::hash::hash_ascii_string_as_lower(key.c_str(),key.size());
		switch(hash)
		{
			case ade::hash::hash_ascii_string_as_lower("x") 			:	x 				= std::strtol(value.c_str(),nullptr,10); 	break;
			case ade::hash::hash_ascii_string_as_lower("y") 			:	y 				= std::strtol(value.c_str(),nullptr,10); 	break;
			case ade::hash::hash_ascii_string_as_lower("w") 			:
			case ade::hash::hash_ascii_string_as_lower("width") 	:	width			= std::strtol(value.c_str(),nullptr,10); 	break;
			case ade::hash::hash_ascii_string_as_lower("h") 			:
			case ade::hash::hash_ascii_string_as_lower("height")	:	height		= std::strtol(value.c_str(),nullptr,10); 	break;
			case ade::hash::hash_ascii_string_as_lower("xc") 			:
			case ade::hash::hash_ascii_string_as_lower("xcount")	:	xcount		= std::strtol(value.c_str(),nullptr,10); 	break;
			case ade::hash::hash_ascii_string_as_lower("yc") 			:
			case ade::hash::hash_ascii_string_as_lower("ycount")	:	ycount		= std::strtol(value.c_str(),nullptr,10); 	break;
			case ade::hash::hash_ascii_string_as_lower("xo") 			:
			case ade::hash::hash_ascii_string_as_lower("xorigin")	:	xorigin		= std::strtol(value.c_str(),nullptr,10); 	break;
			case ade::hash::hash_ascii_string_as_lower("yo") 			:
			case ade::hash::hash_ascii_string_as_lower("yorigin")	:	yorigin		= std::strtol(value.c_str(),nullptr,10); 	break;
			case ade::hash::hash_ascii_string_as_lower("hf") 			:
			case ade::hash::hash_ascii_string_as_lower("hmirror") :
			case ade::hash::hash_ascii_string_as_lower("hflip")		:	hflip			= value.empty() || (std::strtol(value.c_str(),nullptr,10) != 0);	break;
			case ade::hash::hash_ascii_string_as_lower("vf") 			:
			case ade::hash::hash_ascii_string_as_lower("vmirror") :
			case ade::hash::hash_ascii_string_as_lower("vflip")		:	vflip			= value.empty() || (std::strtol(value.c_str(),nullptr,10) != 0);	break;
			case ade::hash::hash_ascii_string_as_lower("name") 		:	name 			= value; break;
			case ade::hash::hash_ascii_string_as_lower("pf") 			:
			case ade::hash::hash_ascii_string_as_lower("format")	:	if(auto pf = gap::image::parse_pixelformat_name(value); !pf)
																																return on_error(line_number,std::format("[imagearray] Unknown Pixel Format! - {}",value));
																															else if(!gap::image::is_supported_target_format(pf.value()))
																																return on_error(line_number,std::format("[imagearray] Pixel format {} is not implemented yet. Use L8, A8 or AL44 instead.",value));
																															else
																																format = pf.value();
																															break;
			default :
				on_warning(line_number, std::format("IMAGEARRAY command - unknown argument '{}'", key));
				break;
		}
	}

	if(xcount <= 0) 	return on_error(line_number,std::string("Invalid/Missing 'xcount' parameter!"));
	if(ycount <= 0) 	return on_error(line_number,std::string("Invalid/Missing 'ycount' parameter!"));
	if(width <= 0) 		return on_error(line_number,std::string("Invalid/Missing 'width' parameter!"));
	if(height <= 0) 	return on_error(line_number,std::string("Invalid/Missing 'height' parameter!"));

	for(int yi = 0;yi < ycount;++yi)
	{
		for(int xi = 0;xi < xcount;++xi)
		{
			gap::image::Image	image;
			image.x 						= x + (xi * width);
			image.y 						= y + (yi * height);
			image.x_origin			= xorigin;
			image.y_origin			= yorigin;
			image.width					= width;
			image.height 				= height;
			image.pixel_format	= format;
			image.b_hflip				= hflip;
			image.b_vflip				= vflip;
			image.source_image	= m_current_source_image;
			if(!name.empty())
				image.name = std::format("{}_{}_{}",name,xi,yi);
			// if(m_p_assets->add_image(image))
			// 	return on_error(line_number, "[imagearray] There must be an active image group when adding an image!");
			if(const auto expect_index = m_p_assets->add_image(image); !expect_index.has_value())
				return on_error(line_number, std::format("[imagearray] Failed to add image '{}'! - {}", image.name, expect_index.error().message()));

		}
	}

	return 0;
}

int
ParserGAP::command_imagesequence(int line_number, const CommandLine & command)
{
	int					mode = gap::assets::ImageSequence::MODE_LOOP;
	std::string	name;

	for(const auto & [key,value] : command.args)
	{
		auto hash = ade::hash::hash_ascii_string_as_lower(key.c_str(),key.size());
		switch(hash)
		{
			case HASH("name") 		:	name 			= value; break;
			case HASH("mode") 		:	{
																auto modehash = ade::hash::hash_ascii_string_as_lower(value.c_str(),value.size());
																switch(modehash)
																{
																	case HASH("loop") : 	mode = gap::assets::ImageSequence::MODE_LOOP; break;
																	case HASH("bounce") : mode = gap::assets::ImageSequence::MODE_BOUNCE; break;
																	case HASH("once") : 	mode = gap::assets::ImageSequence::MODE_ONCE; break;
																	// TODO(Ade): Warn about unknown mode type
																}
															}
															break;
			default :
				on_warning(line_number, std::format("IMAGESEQUENCE command - unknown argument '{}'", key));
				break;
		}
	}

	if(name.empty())
		return on_error(line_number, "Missing parameter 'name' in image sequence!");

	if(m_p_assets->add_image_sequence(name, mode) < 0)
		return on_error(line_number, std::format("Failed to add image sequence '{}'!", name));

	return 0;
}

int
ParserGAP::command_imageframe(int line_number, const CommandLine & command)
{
	std::string		group;
	std::string		image;
	int						time 	= 1;
	int						x 		= 0;
	int						y 		= 0;
	int						count = 1;

	for(const auto & [key,value] : command.args)
	{
		auto lcvalue = value;
		std::transform(begin(lcvalue), end(lcvalue), begin(lcvalue), ::tolower);

		auto hash = ade::hash::hash_ascii_string_as_lower(key.c_str(),key.size());
		switch(hash)
		{
			case HASH("group") 		:	group 	= value; break;
			case HASH("image") 		:	image 	= value; break;
			case HASH("time") 		: time 		= std::strtol(value.c_str(),nullptr,10); break;
			case HASH("x") 				: x 			= std::strtol(value.c_str(),nullptr,10); break;
			case HASH("y") 				: y 			= std::strtol(value.c_str(),nullptr,10); break;
			case HASH("count") 		:
				if(lcvalue == "all")
					count = -1;
				else
				{
					char * p_end = nullptr;
					count = std::strtol(value.c_str(),&p_end,10);
					if(value.empty() || (*p_end != 0) || (count < 1))
						return on_error(line_number, std::format("Invalid 'count' in image frame ({})! Use a number from 1 or 'all'.", value));
				}
				break;

			default :
				on_warning(line_number, std::format("IMAGEFRAME command - unknown argument '{}'", key));
				break;
		}
	}

	if(m_p_assets->add_image_frame( group, image, time, x, y, count) < 0)
		return on_error(line_number, std::format("Failed to add image frame - {}", m_p_assets->get_last_error()));

	return 0;
}


int
ParserGAP::command_tileset(int line_number, const CommandLine & command)
{
	gap::tileset::TileSet	tileset;

	for(const auto & [key,value] : command.args)
	{
		auto hash = ade::hash::hash_ascii_string_as_lower(key.c_str(),key.size());
		switch(hash)
		{
			case ade::hash::hash_ascii_string_as_lower("w") 			:
			case ade::hash::hash_ascii_string_as_lower("width") 	:	tileset.tile_width		= std::strtol(value.c_str(),nullptr,10); 	break;
			case ade::hash::hash_ascii_string_as_lower("h") 			:
			case ade::hash::hash_ascii_string_as_lower("height")	:	tileset.tile_height		= std::strtol(value.c_str(),nullptr,10); 	break;
			case ade::hash::hash_ascii_string_as_lower("id")			:	tileset.id						= std::strtol(value.c_str(),nullptr,10); 	break;
			case ade::hash::hash_ascii_string_as_lower("pf") 			:
			case ade::hash::hash_ascii_string_as_lower("format")	:	if(auto pf = gap::image::parse_pixelformat_name(value); !pf)
																																return on_error(line_number,std::format("[tileset] Unknown Pixel Format! - {}",value));
																															else if(!gap::image::is_supported_target_format(pf.value()))
																																return on_error(line_number,std::format("[tileset] Pixel format {} is not implemented yet. Use L8, A8 or AL44 instead.",value));
																															else
																																tileset.pixel_format = pf.value();
																															break;
			case ade::hash::hash_ascii_string_as_lower("name") 		:	tileset.name 					= value; break;
			default :
				on_warning(line_number, std::format("TILESET command - unknown argument '{}'", key));
				break;
		}
	}

	// ----- If the tileset id was not specified then generate a unique id. -----
	if(tileset.id < 0)	tileset.id = m_p_assets->generate_tileset_id(m_current_tileset >= 0 ? m_current_tileset : 1);
	if(tileset.id < 0)	return on_error(line_number,std::string("Invalid/Missing 'id' parameter!"));

	// ----- If the width and height are specified then add the tileset, otherwise just make the tileset current. -----
	if((tileset.tile_width > 0) || (tileset.tile_height > 0))
	{
		if(tileset.tile_width <= 0)			return on_error(line_number,std::string("Invalid/Missing 'width' parameter!"));
		if(tileset.tile_height <= 0)		return on_error(line_number,std::string("Invalid/Missing 'height' parameter!"));

		if(tileset.pixel_format == gap::image::pixelformat::UNKNOWN)
			tileset.pixel_format = m_p_assets->get_target_pixelformat(m_current_source_image);

		m_p_assets->add_tileset(tileset);
	}

	m_current_tileset = tileset.id;

	return 0;
}

int
ParserGAP::command_tile(int line_number, const CommandLine & command)
{
	if(m_current_tileset < 0)	return on_error(line_number,std::string("No active tileset! The tile command requires an active tileset."));

	gap::tileset::Tile tile;

	tile.source_image = m_current_source_image;

	for(const auto & [key,value] : command.args)
	{
		auto intval = std::strtol(value.c_str(),nullptr,10);
		auto hash = ade::hash::hash_ascii_string_as_lower(key.c_str(),key.size());
		switch(hash)
		{
			case ade::hash::hash_ascii_string_as_lower("x") 				:	tile.x		= intval; 	break;
			case ade::hash::hash_ascii_string_as_lower("y")					:	tile.y		= intval; 	break;
			case ade::hash::hash_ascii_string_as_lower("hflip")			:	if(value.empty() || (intval != 0)) tile.transform |= gap::tileset::FLIP_HORZ; 	break;
			case ade::hash::hash_ascii_string_as_lower("vflip")			:	if(value.empty() || (intval != 0)) tile.transform |= gap::tileset::FLIP_VERT; 	break;
			case ade::hash::hash_ascii_string_as_lower("rotate")		:
			case ade::hash::hash_ascii_string_as_lower("rotation")	:
				{
					switch(std::strtol(value.c_str(),nullptr,10))
					{
						case 0 :		break;
						case 90 : 	tile.transform |= gap::tileset::ROTATE_90; break;
						case 180 : 	tile.transform |= gap::tileset::ROTATE_180; break;
						case 270 : 	tile.transform |= gap::tileset::ROTATE_270; break;
						default : 	return on_error(line_number,std::string("Invalid 'rotation' parameter! Must be one of 0, 90, 180 or 270."));
					}
				}
				break;

			default :
				on_warning(line_number, std::format("TILE command - unknown argument '{}'", key));
				break;
		}
	}

	m_p_assets->add_tile(m_current_tileset,tile);

	return 0;
}

int
ParserGAP::command_tilearray(int line_number, const CommandLine & command)
{
	if(m_current_tileset < 0)	return on_error(line_number,std::string("No active tileset! The tilearray command requires an active tileset."));

	gap::tileset::Tile tile;

	//---------------------------------------------------------------------------
	//	Parse Parameters
	//---------------------------------------------------------------------------
	uint32_t x = 0;
	uint32_t y = 0;
	uint32_t tiles_wide = 0;
	uint32_t tiles_high = 0;
	uint32_t transform = 0;

	for(const auto & [key,value] : command.args)
	{
		auto intval = std::strtol(value.c_str(),nullptr,10);
		auto hash = ade::hash::hash_ascii_string_as_lower(key.c_str(),key.size());
		switch(hash)
		{
			case ade::hash::hash_ascii_string_as_lower("x") 					:	x						= intval; 	break;
			case ade::hash::hash_ascii_string_as_lower("y")						:	y						= intval; 	break;
			case ade::hash::hash_ascii_string_as_lower("width")				:
			case ade::hash::hash_ascii_string_as_lower("tw")					:
			case ade::hash::hash_ascii_string_as_lower("tiles-wide")	:	tiles_wide 	= intval; 	break;
			case ade::hash::hash_ascii_string_as_lower("height")			:
			case ade::hash::hash_ascii_string_as_lower("th")					:
			case ade::hash::hash_ascii_string_as_lower("tiles-high")	:	tiles_high 	= intval; 	break;
			case ade::hash::hash_ascii_string_as_lower("hflip")				:	if(value.empty() || (intval != 0)) transform |= gap::tileset::FLIP_HORZ; 	break;
			case ade::hash::hash_ascii_string_as_lower("vflip")				:	if(value.empty() || (intval != 0)) transform |= gap::tileset::FLIP_VERT; 	break;
			case ade::hash::hash_ascii_string_as_lower("rotate")		:
			case ade::hash::hash_ascii_string_as_lower("rotation")	:
				{
					switch(std::strtol(value.c_str(),nullptr,10))
					{
						case 0 :		break;
						case 90 : 	transform |= gap::tileset::ROTATE_90; break;
						case 180 : 	transform |= gap::tileset::ROTATE_180; break;
						case 270 : 	transform |= gap::tileset::ROTATE_270; break;
						default : 	return on_error(line_number,std::string("Invalid 'rotation' parameter! Must be one of 0, 90, 180 or 270."));
					}
				}
				break;

			default :
				on_warning(line_number, std::format("TILEARRAY command - unknown argument '{}'", key));
				break;
		}
	}

	//---------------------------------------------------------------------------
	//	Generate tiles.
	//---------------------------------------------------------------------------
	const uint32_t tw = m_p_assets->tileset_width(m_current_tileset);
	const uint32_t th = m_p_assets->tileset_height(m_current_tileset);

	if((tw == 0) || (th == 0))	return on_error(line_number,std::string("tilearray: Unable to retrieve the tileset width/height."));

	for(uint32_t v=0;v<tiles_high;++v)
	{
		for(uint32_t h=0;h<tiles_wide;++h)
		{
			gap::tileset::Tile tile;
			tile.x 						= x + (h*tw);
			tile.y 						= y + (v*th);
			tile.transform 		= transform;
			tile.source_image	= m_current_source_image;
			m_p_assets->add_tile(m_current_tileset,tile);
		}
	}
	return 0;
}

int
ParserGAP::command_export(int line_number, const CommandLine & command)
{
	gap::exporter::ExportInfo exportinfo;

	for(const auto & [key,value] : command.args)
	{
		auto hash = ade::hash::hash_ascii_string_as_lower(key.c_str(),key.size());
		switch(hash)
		{
			case ade::hash::hash_ascii_string_as_lower("filename") :
			case ade::hash::hash_ascii_string_as_lower("path") :
				exportinfo.filename = value;
				break;

			case ade::hash::hash_ascii_string_as_lower("section") :
				exportinfo.section = value;
				break;
				
			case ade::hash::hash_ascii_string_as_lower("name") :
				exportinfo.name = value;
				break;

			case ade::hash::hash_ascii_string_as_lower("type") 			:
				{
					auto valhash = ade::hash::hash_ascii_string_as_lower(value.c_str(),value.size());
					switch(valhash)
					{
						case ade::hash::hash_ascii_string_as_lower("gbin") :				exportinfo.type = gap::exporter::TYPE_GBIN; break;
						case ade::hash::hash_ascii_string_as_lower("definitions") :	exportinfo.type = gap::exporter::TYPE_DEFINITIONS; break;
						default :																										return on_error(line_number,std::string("Unknown export type! - ") + value);
					}
				}
				break;

			case ade::hash::hash_ascii_string_as_lower("format") 			:
				{
					auto valhash = ade::hash::hash_ascii_string_as_lower(value.c_str(),value.size());
					switch(valhash)
					{
						case ade::hash::hash_ascii_string_as_lower("binary") :				exportinfo.format = gap::exporter::FORMAT_BINARY; 			break;
						case ade::hash::hash_ascii_string_as_lower("cheader") :				exportinfo.format = gap::exporter::FORMAT_C_HEADER; 		break;
						case ade::hash::hash_ascii_string_as_lower("c_array") :				exportinfo.format = gap::exporter::FORMAT_C_ARRAY; 			break;
						case ade::hash::hash_ascii_string_as_lower("cpp_vector") :		[[fallthrough]];
						case ade::hash::hash_ascii_string_as_lower("cpp_stdarray") :	return on_error(line_number,std::format("[export] format '{}' is not implemented yet. Use binary or c_array.", value));
						default :																											return on_error(line_number,std::string("Unknown export format! - ") + value);
					}
				}
				break;

			default :
				on_warning(line_number, std::format("[export] unknown argument '{}'", key));
				break;
		}
	}

	if(exportinfo.name.empty())
		return on_error(line_number,"[export] name parameter missing from export command");

	// The name is used as the C++ namespace and in the array name sg_gbin_<name>.
	{
		const auto & n = exportinfo.name;
		bool b_valid = !std::isdigit(static_cast<unsigned char>(n.front()));
		for(unsigned char c : n)
			if(!((c < 0x80) && (std::isalnum(c) || (c == '_'))))
				b_valid = false;
		if(!b_valid)
			return on_error(line_number,std::format("[export] name '{}' is not a valid C/C++ identifier. Use letters, digits and '_', not starting with a digit.", n));

		// Only the GBIN header uses the cut name; the namespace and array name keep it all.
		if((exportinfo.type == gap::exporter::TYPE_GBIN) && (n.size() > 12))
			on_warning(line_number,std::format("[export] name '{}' is cut to '{}' in the GBIN header (max 12 characters)", n, n.substr(0,12)));
	}

	if(exportinfo.filename.empty())
		return on_error(line_number,"[export] filename parameter missing from export command");

	if(exportinfo.type == gap::exporter::TYPE_UNKNOWN)
		return on_error(line_number,"[export] type parameter missing from export command (gbin or definitions)");

	if(exportinfo.format == gap::exporter::FORMAT_UNKNOWN)
		return on_error(line_number,"[export] format parameter missing from export command (binary, c_array or cheader)");

	// Only these type/format combinations produce useful output.
	bool b_valid = false;
	switch(exportinfo.type)
	{
		case gap::exporter::TYPE_GBIN :					b_valid = (exportinfo.format == gap::exporter::FORMAT_BINARY) || (exportinfo.format == gap::exporter::FORMAT_C_ARRAY); 	break;
		case gap::exporter::TYPE_DEFINITIONS :	b_valid = (exportinfo.format == gap::exporter::FORMAT_C_HEADER); 																										break;
		default :																break;
	}

	if(!b_valid)
	{
		const auto & args = command.args;
		return on_error(line_number,std::format("[export] type '{}' can't be exported as format '{}'. Use type=gbin with format=binary or c_array, or type=definitions with format=cheader.", args.at("type"), args.at("format")));
	}

	if(!exportinfo.section.empty() && (exportinfo.format != gap::exporter::FORMAT_C_ARRAY))
		on_warning(line_number,"[export] section is only used with format=c_array, ignoring it");

	m_export_info.push_back(exportinfo);

	return 0;
}

int
ParserGAP::command_file(int line_number, const CommandLine & command)
{
	gap::assets::FileInfo fileinfo;

	for(const auto & [key,value] : command.args)
	{
		auto hash = ade::hash::hash_ascii_string_as_lower(key.c_str(),key.size());
		switch(hash)
		{
			case ade::hash::hash_ascii_string_as_lower("src") 	:	fileinfo.source_path 	= value; break;
			case ade::hash::hash_ascii_string_as_lower("name") 	:	fileinfo.name 				= value; break;
			case ade::hash::hash_ascii_string_as_lower("type") 	:	fileinfo.type 				= ade::hash::fourcc(value.c_str(),value.size()); break;
			default :
				on_warning(line_number, std::format("FILE command - unknown argument '{}'", key));
				break;
		}
	}

	if(fileinfo.source_path.empty())
		return on_error(line_number,"Missing file path!");

	if(fileinfo.name.empty())
		fileinfo.name = std::filesystem::path(fileinfo.source_path).stem().string();

	if(check_stored_name(line_number, m_stored_file_names, "File", fileinfo.name, 15) < 0)
		return -1;

	fileinfo.data = m_filesystem.load(fileinfo.source_path);
	if(fileinfo.data.empty())
		return on_error(line_number,"Failed to load file '"s + fileinfo.source_path + "'!"s);

	//---------------------------------------------------------------------------
	//	Determine file type
	//---------------------------------------------------------------------------
	if(fileinfo.type == 0)
	{
		auto pos = fileinfo.source_path.find_last_of('.');
		if(pos != std::string::npos)
		{
			std::string ext(fileinfo.source_path.substr(pos+1));
			std::transform(begin(ext),end(ext),begin(ext),::toupper);
			if(!ext.empty() && (ext.size() <= 4))
				fileinfo.type = ade::hash::fourcc(ext.c_str(),ext.size());
		}
	}

	// ----- Game code is no longer packed into the assets: carts are ELF files -----
	auto is_code_type = [](uint32_t type)
		{
			// The type is a FourCC, in any case.
			std::string code;
			for(int i=0;i<4;++i)
				code.push_back(static_cast<char>(::toupper((type >> (i*8)) & 0xFF)));
			return code == "CODE";
		};
	if(is_code_type(fileinfo.type))
		return on_error(line_number, "FILE type 'CODE' is no longer supported. Game code is built into the ELF cart, not packed into the assets.");

	m_p_assets->add_file(std::move(fileinfo));

	return 0;
}

//=============================================================================
//
//	COLOURMAP
//
//=============================================================================

int
ParserGAP::command_colourmap(int line_number, const CommandLine & command)
{

	std::string src;
	std::string name;

	for(const auto & [key,value] : command.args)
	{
		auto hash = ade::hash::hash_ascii_string_as_lower(key.c_str(),key.size());
		switch(hash)
		{
			case ade::hash::hash_ascii_string_as_lower("src") 	:	src 	= value; break;
			case ade::hash::hash_ascii_string_as_lower("name") 	:	name	= value; break;
			default :
				on_warning(line_number, std::format("COLOURMAP command - unknown argument '{}'", key));
				break;
		}
	}

	if(name.empty())
		return on_error(line_number, "Name not specified for colour map!");

	int index = m_p_assets->find_colour_map(name);

	if(index >= 0)
	{
		if(src.empty())
			m_current_colourmap = index;
		else
			return on_error(line_number, "Colour map '" + name + "' already exists! Unable to load from file '" + src + "'!");
	}
	else
	{
		if(check_stored_name(line_number, m_stored_colourmap_names, "Colour map", name, 15) < 0)
			return -1;

		auto colour_map = load_colour_map(src, m_filesystem);
		if(colour_map.empty())
			return on_error(line_number,"Failed to load colour map file '" + src + "'!");
		colour_map.name = name;
		index = m_p_assets->add_colour_map(colour_map);
		m_current_colourmap = index;
	}

	return 0;
}

//=============================================================================
//
//	LOADTILEMAP
//
//=============================================================================

int
ParserGAP::command_loadtilemap(int line_number, const CommandLine & command)
{

	std::string src;
	std::string type;

	for(const auto & [key,value] : command.args)
	{
		auto hash = ade::hash::hash_ascii_string_as_lower(key.c_str(),key.size());
		switch(hash)
		{
			case ade::hash::hash_ascii_string_as_lower("src") 		:	src 	= value; break;
			case ade::hash::hash_ascii_string_as_lower("type") 		:	type 	= value; break;
			default :
				on_warning(line_number, std::format("LOADTILEMAP command - unknown argument '{}'", key));
				break;
		}
	}

	if(src.empty())			return on_error(line_number,"Missing tilemap path!");
	if(type.empty())		return on_error(line_number,"Missing tilemap type!");

	auto p_tilemap = gap::tilemap::load(src,type,m_filesystem);
	if(p_tilemap == nullptr)
		return on_error(line_number,std::string("Failed to load tilemap! - ") + src);


	m_p_current_tilemap = std::move(p_tilemap);

	return 0;
}


//=============================================================================
//
//	TILEMAP
//
//=============================================================================

/*
ID                           Numerical identifier of the tileset.
NAME                         Name of the tilemap that can be used for searching.
W or WIDTH                   Width, in tiles. (If omitted, assumes dimension of loaded tilemap)
H or HEIGHT                  Height, in tiles. (If omitted, assumes dimension of loaded tilemap)
BLKSIZE or BLOCKSIZE         Block Size, in tiles. Default = 8. (This represents the width and height of the blocks)
TILESIZE                     Tile size, in bytes. Default = auto. (If not specified, will detect size based upon the data)
LAYER                        The layer to use as the source of tile data. Default = 0
*/

int
ParserGAP::command_tilemap(int line_number, const CommandLine & command)
{
	std::string 	name;
	uint32_t 			id					= 0;
	uint32_t 			x						= 0;
	uint32_t 			y						= 0;
	uint32_t 			width				= 0;
	uint32_t 			height			= 0;
	uint32_t 			blocksize		= 8;
	uint32_t 			tilesize		= 0;
	uint32_t 			layer_id		= 0;
	bool					b_layer			= false;
	uint64_t			empty				= 0;
	bool					b_empty			= false;
	bool					b_bakeflips	= false;
	int						tileset_id	= -1;

	//---------------------------------------------------------------------------
	//	Parse Arguments
	//---------------------------------------------------------------------------
	for(const auto & [key,value] : command.args)
	{
		auto intval = std::strtol(value.c_str(),nullptr,10);
		auto hash = ade::hash::hash_ascii_string_as_lower(key.c_str(),key.size());
		switch(hash)
		{
			case ade::hash::hash_ascii_string_as_lower("name") 				:	name 			= value; break;
			case ade::hash::hash_ascii_string_as_lower("id") 					:	id				= intval; 	break;
			case ade::hash::hash_ascii_string_as_lower("x") 					:	x			 		= intval; 	break;
			case ade::hash::hash_ascii_string_as_lower("y") 					:	y					= intval; 	break;
			case ade::hash::hash_ascii_string_as_lower("width") 			:	width 		= intval; 	break;
			case ade::hash::hash_ascii_string_as_lower("height") 			:	height		= intval; 	break;
			case ade::hash::hash_ascii_string_as_lower("blksize") 		:	[[fallthrough]];
			case ade::hash::hash_ascii_string_as_lower("blocksize") 	:	blocksize = intval; 	break;
			case ade::hash::hash_ascii_string_as_lower("tilesize") 		:	tilesize 	= intval; 	break;
			case ade::hash::hash_ascii_string_as_lower("layer") 			:	layer_id 	= intval; b_layer = true; break;
			case ade::hash::hash_ascii_string_as_lower("empty") 			:	empty 		= std::strtoull(value.c_str(),nullptr,10); b_empty = true; break;
			case ade::hash::hash_ascii_string_as_lower("bakeflips") 	:	b_bakeflips = value.empty() || (intval != 0); break;
			case ade::hash::hash_ascii_string_as_lower("tileset") 		:	tileset_id 	= intval; break;
			case ade::hash::hash_ascii_string_as_lower("w") 					:	width 		= intval; 	break;
			case ade::hash::hash_ascii_string_as_lower("h") 					:	height		= intval; 	break;
			default :
				on_warning(line_number, std::format("TILEMAP command - unknown argument '{}'", key));
				break;
		}
	}

	//---------------------------------------------------------------------------
	//	Validate and update parameters
	//---------------------------------------------------------------------------
	if(m_p_current_tilemap == nullptr)
		return on_error(line_number,std::string("No tilemap has been loaded!"));

	// Without 'layer', use the first layer in the map.
	const gap::tilemap::SourceTileMapLayer * p_layer = nullptr;
	if(b_layer)
		p_layer = m_p_current_tilemap->get_layer(layer_id);
	else
		m_p_current_tilemap->enumerate_layers([&](const gap::tilemap::SourceTileMapLayer & l)->bool {p_layer = &l; return false;});

	if(p_layer == nullptr)
	{
		std::string ids;
		m_p_current_tilemap->enumerate_layers([&](const gap::tilemap::SourceTileMapLayer & l)->bool {ids += std::format("{}{}",ids.empty() ? "" : ", ",l.m_id); return true;});
		if(b_layer)
			return on_error(line_number,std::format("Layer {} not found in tilemap! Layer ids are: {}", layer_id, ids.empty() ? "none" : ids));
		return on_error(line_number,"The tilemap has no layers!");
	}
	const auto & layer = *p_layer;
	layer_id = layer.m_id;

	// The block size is stored in one byte, and the engine masks with (blocksize-1).
	if((blocksize == 0) || (blocksize > 128) || ((blocksize & (blocksize-1)) != 0))
		return on_error(line_number,std::format("Invalid Block Size ({})! It must be a power of two from 1 to 128.", blocksize));

	if(layer.m_data.empty())
		return on_error(line_number,std::format("Layer {} is empty!", layer_id));

	if((x>=layer.m_width) || (y>=layer.m_height))
		return on_error(line_number,std::format("Specified coordinates ({},{}) are outside of the tilemap area!", x,y));

	if(width == 0)		width 		= layer.m_width - x;
	if(height == 0)		height 		= layer.m_height - y;
	if(name.empty())	name			= layer.m_name;

	if((width == 0) || (height == 0))
		return on_error(line_number,std::format("Specified dimensions ({},{}) are too small", width, height));

	if(((x + width) > layer.m_width) || ((y + height) > layer.m_height))
		return on_error(line_number,std::format("Region {},{} {}x{} goes past the edge of layer {} ({}x{})!", x, y, width, height, layer_id, layer.m_width, layer.m_height));

	if((width > 0xFFFF) || (height > 0xFFFF))
		return on_error(line_number,std::format("Tilemap is too big ({}x{}), the maximum is 65535x65535!", width, height));

	//---------------------------------------------------------------------------
	//	Flipped tiles
	//
	//	By default a flipped cell keeps its tile number, and Tiled's flip flags
	//	go in the top 3 bits of the tile value (TileMap::FLAG_FLIP_BITS is set).
	//	With 'bakeflips', each tile and flip combination that the map uses is
	//	added to TILESET 'tileset' as a new, transformed tile, and the cell uses
	//	that tile instead. This assumes tile N of that tileset is tile N of the
	//	map's Tiled tileset.
	//---------------------------------------------------------------------------
	gap::tileset::TileSet * p_tileset = nullptr;
	if(b_bakeflips)
	{
		if(tileset_id < 0)
			return on_error(line_number,"'bakeflips' needs 'tileset=<id>', the TILESET to add the flipped tiles to!");
		p_tileset = m_p_assets->find_tileset(tileset_id);
		if(p_tileset == nullptr)
			return on_error(line_number,std::format("Tileset {} not found! Define it with TILESET before the TILEMAP.", tileset_id));
	}
	else if(tileset_id >= 0)
		on_warning(line_number,"'tileset' is only used with 'bakeflips', ignoring it");

	// ----- Work out each cell's tile index and flip flags -----
	std::vector<uint64_t>	indices(std::size_t(width) * height, gap::tilemap::SOURCE_TILE_EMPTY);
	std::vector<uint8_t>	flips(std::size_t(width) * height, 0);
	std::map<std::pair<uint64_t,unsigned>,uint64_t>	baked;		// (tile, flags) -> new tile
	bool			b_has_flips = false;
	uint32_t	baked_count = 0;

	for(uint32_t h=0; h<height; ++h)
		for(uint32_t w=0; w<width; ++w)
		{
			auto raw = layer.get_tile(x+w,y+h);
			if(raw == gap::tilemap::SOURCE_TILE_EMPTY)
				continue;

			const std::size_t	cell 	= (std::size_t(h) * width) + w;
			uint64_t 					index = gap::tilemap::source_tile_index(raw);
			unsigned 					flags = gap::tilemap::source_tile_flags(raw);

			if((flags != 0) && b_bakeflips)
			{
				auto it = baked.find({index,flags});
				if(it == baked.end())
				{
					if(index >= p_tileset->tiles.size())
						return on_error(line_number,std::format("Layer {} flips tile {}, but tileset {} only has {} tiles!", layer_id, index, tileset_id, p_tileset->tiles.size()));
					if((flags & gap::tileset::TILED_FLIP_DIAG) && (p_tileset->tile_width != p_tileset->tile_height))
						return on_error(line_number,std::format("Layer {} rotates tile {}, which needs square tiles, but tileset {} is {}x{}!", layer_id, index, tileset_id, p_tileset->tile_width, p_tileset->tile_height));

					gap::tileset::Tile tile = p_tileset->tiles[index];
					tile.transform = gap::tileset::combine_transform(tile.transform, flags);
					it = baked.emplace(std::make_pair(index,flags), p_tileset->tiles.size()).first;
					p_tileset->tiles.push_back(tile);
					++baked_count;
				}
				index = it->second;
				flags = 0;
			}

			indices[cell] = index;
			flips[cell] 	= static_cast<uint8_t>(flags);
			if(flags != 0)
				b_has_flips = true;
		}

	if(baked_count > 0)
		std::println("TILEMAP: added {} flipped tiles to tileset {}", baked_count, tileset_id);

	// ----- Largest tile, empty cells, and use of the empty value as a tile -----
	uint64_t	largest 		= empty;
	bool			b_has_empty = false;
	bool			b_has_zero 	= false;
	for(std::size_t cell=0; cell<indices.size(); ++cell)
	{
		if(indices[cell] == gap::tilemap::SOURCE_TILE_EMPTY)
			b_has_empty = true;
		else
		{
			largest = std::max(largest,indices[cell]);
			if((indices[cell] == empty) && (flips[cell] == 0))
				b_has_zero = true;
		}
	}

	if(b_has_empty && b_has_zero)
	{
		if(b_empty)
			return on_error(line_number,std::format("empty={} is also used as a tile number in layer {}!", empty, layer_id));
		on_warning(line_number,std::format("Layer {} uses the first tile of the tileset and has empty cells, and both are stored as 0. Set 'empty' to a tile number the map doesn't use, or keep the first tile blank.", layer_id));
	}

	// ----- Tile size: room for the largest tile, plus 3 flag bits if needed -----
	const uint32_t flag_bits = b_has_flips ? 3 : 0;
	{
		uint32_t bits=0;
		for(uint64_t v = largest; v != 0; v >>= 1)
			++bits;
		bits += flag_bits;
		const uint32_t needed = std::max<uint32_t>(1,(bits+7)/8);
		if(tilesize == 0)
			tilesize = needed;
		else if(tilesize < needed)
			return on_error(line_number,std::format("tilesize={} is too small for tile number {}{}, it needs {} bytes!", tilesize, largest, b_has_flips ? " and the 3 flip bits" : "", needed));
		if(tilesize > 8)
			return on_error(line_number,std::format("Invalid tilesize ({}), the maximum is 8!", tilesize));
	}
	const uint32_t flag_shift = (tilesize * 8) - 3;

	std::println("TILEMAP: id:{} name:'{}' pos:{},{} size:{}x{} blksize:{} tilesize:{}", id, name, x, y, width, height, blocksize, tilesize);

	uint32_t blocks_wide = std::max<uint32_t>(1,(width+(blocksize-1))/blocksize);
	uint32_t blocks_high = std::max<uint32_t>(1,(height+(blocksize-1))/blocksize);

	std::println("TILEMAP: Blocks Wide: {} Blocks High: {}",blocks_wide, blocks_high);

	//---------------------------------------------------------------------------
	//	Create TileMap
	//---------------------------------------------------------------------------
	auto p_tilemap = std::make_unique<gap::tilemap::TileMap>(id, name, width, height, blocksize, tilesize, empty);
	if(b_has_flips)
		p_tilemap->set_flags(gap::tilemap::TileMap::FLAG_FLIP_BITS);

	// Empty cells are not set, so a block with no tiles in it is never
	// allocated and its index stays INDEX_EMPTY (0xFFFE).
	for(uint32_t h=0; h<height; ++h)
	{
		for(uint32_t w=0; w<width; ++w)
		{
			const std::size_t cell = (std::size_t(h) * width) + w;
			if(indices[cell] == gap::tilemap::SOURCE_TILE_EMPTY)
				continue;
			// Tiled's flag order, H V D, from the top bit down.
			const uint64_t flags = flips[cell];
			p_tilemap->set(w,h,indices[cell] | (flags << flag_shift));
		}
	}

	p_tilemap->print();

	m_p_assets->add_tilemap(std::move(p_tilemap));

	return 0;
}

//=============================================================================
//
//	SOUND SAMPLE
//
//=============================================================================
static uint8_t
decode_sample_format(std::string fmt)
{
	std::transform(begin(fmt), end(fmt), begin(fmt), ::toupper);
	if(fmt == "S8")					return gap::sound::FORMAT_S8;
	if(fmt == "U8")					return gap::sound::FORMAT_U8;
	if(fmt == "S16")				return gap::sound::FORMAT_S16;
	if(fmt == "U16")				return gap::sound::FORMAT_U16;
	if(fmt == "IMA_ADPCM")	return gap::sound::FORMAT_IMA_ADPCM;

	return gap::sound::FORMAT_UNKNOWN;
}

int
ParserGAP::command_soundsample(int line_number,const CommandLine & command)
{
	std::string 	name;
	std::string		source;
	uint8_t				format			= gap::sound::FORMAT_UNKNOWN;	// Required format.
	uint8_t				srcformat		= gap::sound::FORMAT_UNKNOWN;	// Source format hint, for RAW files.
	uint16_t			srcrate			= 0;			// Source rate hint, for RAW files.
	uint16_t			rate				= 22050; 	// Desired rate

	//---------------------------------------------------------------------------
	//	Parse Arguments
	//---------------------------------------------------------------------------
	for(const auto & [key,value] : command.args)
	{
		auto hash = ade::hash::hash_ascii_string_as_lower(key.c_str(),key.size());
		switch(hash)
		{
			case ade::hash::hash_ascii_string_as_lower("name") 				:	name 			= value; break;
			case ade::hash::hash_ascii_string_as_lower("src") 				:	source		= value; break;
			case ade::hash::hash_ascii_string_as_lower("srcformat") 	:	srcformat	= decode_sample_format(value); break;
			case ade::hash::hash_ascii_string_as_lower("format") 			:	format		= decode_sample_format(value); break;

			case ade::hash::hash_ascii_string_as_lower("srcrate") 		:	srcrate		= std::strtol(value.c_str(),nullptr,10); 	break;
			case ade::hash::hash_ascii_string_as_lower("rate") 				:	rate			= std::strtol(value.c_str(),nullptr,10); 	break;
			default :
				on_warning(line_number, std::format("SOUNDSAMPLE command - unknown argument '{}'", key));
				break;
		}
	}

	std::print("SOUNDSAMPLE: name: {}, source: {}, srcfmt: {}, format: {}, srcrate: {}, rate: {}\n", name, source, format, srcformat, srcrate, rate);

	if(format == gap::sound::FORMAT_UNKNOWN)
		format = srcformat;

	// ----- Load the sample. -----
	auto p_sample = gap::sound::load_sound_sample(source, m_filesystem);
	if(p_sample == nullptr)
		return on_error(line_number,std::format("Failed to load sound sample! - {}", source));

	if(!name.empty())
		p_sample->name = name;

	// ----- Ensure that we have a valid source format. -----
	if((srcformat == gap::sound::FORMAT_UNKNOWN) && (p_sample->format == gap::sound::FORMAT_UNKNOWN))
		return on_error(line_number,std::format("Unable to determine the sample format for '{}'! Please specify the source format using the 'srcformat' parameter.", source));

	// ----- If we have a source format hint and it doesn't match the actual sample format then warn and use the actual sample format. -----
	if((srcformat != gap::sound::FORMAT_UNKNOWN) && (p_sample->format != gap::sound::FORMAT_UNKNOWN) && (p_sample->format != srcformat))
	{
		on_warning(line_number,std::format("Source format hint '{}' does not match the actual sample format!", srcformat));
		srcformat = p_sample->format;
	}

	
	if(srcformat == gap::sound::FORMAT_UNKNOWN)
		srcformat = p_sample->format;
	else if(p_sample->format == gap::sound::FORMAT_UNKNOWN)
		p_sample->format = srcformat;

	
	// ----- Validate the sample rates -----
	if((srcrate != 0) && (p_sample->sample_rate != 0) && (p_sample->sample_rate != srcrate))
	{
		on_warning(line_number,std::format("Source rate hint '{}' does not match the actual sample rate!", srcrate));
		srcrate = p_sample->sample_rate;
	}
	
	if(srcrate == 0)
		srcrate = p_sample->sample_rate;

	if(srcrate == 0)
		return on_error(line_number,std::format("Unable to determine the sample rate for '{}'! Please specify the source rate using the 'srcrate' parameter.", source));

	// ----- Resample/convert the sample if necessary. -----
	if((format != srcformat) || (rate != srcrate))
	{
		auto p_converted = gap::sound::convert_sample(*p_sample, format, rate);
		if(p_converted == nullptr)
			return on_error(line_number,std::format("Failed to convert sample '{}' to the desired format and rate!", source));
		p_sample = std::move(p_converted);
	}

	m_p_assets->add_sound_sample(std::move(p_sample));
	
	return 0;
}


} // namespace gap

