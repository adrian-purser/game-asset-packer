//=============================================================================
//	FILE:					encode_definitions.cpp
//	SYSTEM:				Game Asset Packer
//	DESCRIPTION:
//-----------------------------------------------------------------------------
//  COPYRIGHT:		(C)Copyright 2022 Adrian Purser. All Rights Reserved.
//	LICENCE:
//	MAINTAINER:		AJP - Adrian Purser <ade&arcadestuff.com>
//	CREATED:			30-AUG-2022 Adrian Purser <ade&arcadestuff.com>
//=============================================================================
#include <map>
#include <cstdint>
#include <format>
#include <iostream>
#include <ranges>
#include <algorithm>
#include <cctype>
#include <vector>
#include "encode_definitions.h"
#include "log.h"

namespace gap
{

// Converts an asset name to a C++ identifier: upper case, with every character
// outside [A-Z0-9_] (including spaces, punctuation and non-ASCII bytes) changed
// to '_', and a '_' added in front of a leading digit.
static std::string
to_identifier(std::string name)
{
	for(auto & ch : name)
	{
		auto c = static_cast<unsigned char>(ch);
		ch = ((c < 0x80) && (std::isalnum(c) || (c == '_'))) ? static_cast<char>(std::toupper(c)) : '_';
	}
	if(!name.empty() && std::isdigit(static_cast<unsigned char>(name.front())))
		name.insert(0,1,'_');
	return name;
}

// Checks that no two names in one enum become the same identifier, e.g.
// 'ENEMY-1' and 'ENEMY_1', or 'Idle' and 'IDLE'. Reports every clash.
class IdentifierCheck
{
private:
	std::map<std::string,std::string>	m_names;		// identifier -> original name
	std::string												m_where;
	int &															m_errors;

public:
	IdentifierCheck(std::string where, int & errors) : m_where(std::move(where)), m_errors(errors) {}

	// Returns the identifier, or an empty string for an empty name.
	std::string	add(const std::string & name)
	{
		auto id = to_identifier(name);
		if(id.empty())
			return id;
		auto [it,b_inserted] = m_names.emplace(id,name);
		if(!b_inserted)
		{
			gap::log_error(std::format("[definitions] {}: '{}' and '{}' both become the identifier '{}'. Rename one of them.", m_where, it->second, name, id));
			++m_errors;
		}
		return id;
	}
};


static
std::string
generate_header_guard_name(const gap::exporter::ExportInfo & exportinfo)
{
	std::string name {"GUARD_"};

	for(auto ch : exportinfo.name)
		name.push_back(isalnum(ch) ? toupper(ch) : '_');

	name.push_back('_');

	for(auto ch : exportinfo.filename)
		name.push_back(isalnum(ch) ? toupper(ch) : '_');

	return name;
}

std::vector<std::uint8_t>		
encode_definitions(const gap::exporter::ExportInfo & exportinfo, const gap::assets::Assets & assets,const gap::Configuration & config)
{
	(void)config;
	
	if(exportinfo.format != gap::exporter::FORMAT_C_HEADER)
		return {};

	std::string	definitions;
	int					errors = 0;

	//---------------------------------------------------------------------------
	// Add Header Guard
	//---------------------------------------------------------------------------
	auto header_guard = generate_header_guard_name(exportinfo);

	definitions.append("#ifndef ");
	definitions.append(header_guard);
	definitions.append("\n");

	definitions.append("#define ");
	definitions.append(header_guard);
	definitions.append("\n\n");

	//---------------------------------------------------------------------------
	//	Package Name
	//	Lets the game code use the package name without repeating it.
	//	GAP_PACKAGE_NAME is the name as stored in the GBIN header (at most 12
	//	characters), which is the name that load_assets() looks for.
	//---------------------------------------------------------------------------
	definitions.append(std::format("#define GAP_PACKAGE        {}\n", exportinfo.name));
	definitions.append(std::format("#define GAP_PACKAGE_NAME   \"{}\"\n", exportinfo.name.substr(0, 12)));
	definitions.append(std::format("#define GAP_GBIN_ARRAY     sg_gbin_{}\n\n", exportinfo.name));

	//---------------------------------------------------------------------------
	//	Main Namespace
	//---------------------------------------------------------------------------

	definitions.append("namespace ");
	definitions.append(exportinfo.name);
	definitions.append("\n{\n\n");

	//===========================================================================
	//	IMAGE ASSETS
	//===========================================================================

	definitions.append("namespace image\n{\n\n");

	//---------------------------------------------------------------------------
	//	Image Groups
	//---------------------------------------------------------------------------
	std::map<uint32_t,std::string>	groups;

	assets.enumerate_image_groups([&](const std::string & name,uint32_t group_number,uint16_t base, uint16_t size)->bool
		{
			(void)base;
			(void)size;

			if(!name.empty())
				groups[group_number] = name;
			return true;
		});

	if(!groups.empty())
	{
		std::string grpdef;
		IdentifierCheck check("image groups", errors);

		for(auto [num,nam] : groups)
		{
			auto grpnam = check.add(nam);
			if(!grpnam.empty())
				grpdef.append(std::format("\t{:24} = {},\n",grpnam,num));
		}
		if(!grpdef.empty())
		{
			definitions.append("namespace group\n{\nenum\n{\n");
			definitions.append(grpdef);
			definitions.append("};\n} // namespace group\n\n");
		}
	}

	//---------------------------------------------------------------------------
	//	Images
	//---------------------------------------------------------------------------
	assets.enumerate_image_groups([&](const std::string & name,uint32_t group_number,uint16_t base, uint16_t size)->bool
		{
			(void)base;
			(void)size;

			std::map<uint32_t,std::string> images;
			std::string group_name = name.empty() ? std::format("GROUP{}",group_number) : name;
			std::transform(begin(group_name),end(group_name),begin(group_name),::toupper);

			assets.enumerate_group_images(group_number,[&](int image_index,const gap::image::Image & image)->bool
				{
					if(!image.name.empty())
						images[image_index] = image.name;
					return true;
				});

			if(!images.empty())
			{
				std::string imgdef;
				IdentifierCheck check(std::format("images in group '{}'", group_name), errors);

				for(auto [num,nam] : images)
				{
					auto imgnam = check.add(nam);
					if(!imgnam.empty())
						imgdef.append(std::format("\t{:24} = {},\n",imgnam,num));
				}

				if(!imgdef.empty())
				{
					definitions.append(std::format("// GROUP: {}\n\n",group_name));
					definitions.append(std::format("namespace {}\n{}\n", to_identifier(group_name),'{'));
					definitions.append("enum\n{\n");
					definitions.append(imgdef);
					definitions.append("};\n}\n\n");
				}
			}
			return true;
		});

	//---------------------------------------------------------------------------
	//	Image Sequences
	//---------------------------------------------------------------------------
	{
		std::cout << "Enumerating Sequences...\n";
		std::map<uint32_t,std::string>	sequences;

		assets.enumerate_image_sequences( [&](uint32_t sequence_number, const gap::assets::ImageSequence & imgseq)->bool
			{	
				std::cout << "  SEQ: " << imgseq.name << " = " << sequence_number << '\n';
				sequences[sequence_number] = imgseq.name;	
				return true;
			});

		if(!sequences.empty())
		{
			definitions.append("namespace sequence\n{\nenum\n{\n");
			IdentifierCheck check("image sequences", errors);

			for(auto & [num,name] : sequences)
			{
				auto id = check.add(name);
				if(!id.empty())
					definitions.append(std::format("\t{:24} = {},\n",id,num));
			}
			definitions.append("};\n} // namespace sequence\n\n");
		}
	}

	definitions.append("} // namespace image\n\n");

	//---------------------------------------------------------------------------
	//	TileSets
	//---------------------------------------------------------------------------
	definitions.append("namespace tileset\n{\n\nenum\n{\n");
	IdentifierCheck tileset_check("tilesets", errors);
	assets.enumerate_tilesets([&](const gap::tileset::TileSet & tileset)->bool
		{
			auto id = tileset_check.add(tileset.name);
			if(!id.empty())		// Unnamed tilesets have no identifier; skip them as for groups and images.
				definitions.append(std::format("\t{:24} = {},\n",id,tileset.id));
			return true;
		});
	definitions.append("};\n\n} // namespace tileset\n\n");

	//---------------------------------------------------------------------------
	//	Sound Samples
	//---------------------------------------------------------------------------
	
	int id=0;
	IdentifierCheck sample_check("sound samples", errors);
	assets.enumerate_sound_samples([&](const gap::sound::SoundSample & sample)->bool
		{
			if(id == 0)
				definitions.append("namespace soundsamples\n{\n\nenum\n{\n");
			auto sid = sample_check.add(sample.name);
			if(!sid.empty())
				definitions.append(std::format("\t{:24} = {},\n",sid,id));
			++id;
			return true;
		});
	if(id > 0)
		definitions.append("};\n\n} // namespace soundsamples\n\n");

	//---------------------------------------------------------------------------
	definitions.append(std::format("{} // namespace {}\n\n", '}', exportinfo.name));

	//---------------------------------------------------------------------------
	// Add Header Guard endif
	//---------------------------------------------------------------------------
	definitions.append("#endif // ! defined ");
	definitions.append(header_guard);
	definitions.append("\n");



	if(errors > 0)
		return {};

	std::vector<std::uint8_t> def;
	def.assign(begin(definitions),end(definitions));
	return def;
}


} // namespace gap

