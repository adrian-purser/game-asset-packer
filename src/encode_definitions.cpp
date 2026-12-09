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
#include "encode_definitions.h"

namespace gap
{

static std::string 
to_identifier(std::string name)
{
	std::transform(begin(name), end(name), begin(name), ::toupper);
	std::ranges::replace(name,'-','_');
	if(!name.empty() && std::isdigit(name.front()))
		name.insert(0,1,'_');
	return name;
}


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

		for(auto [num,nam] : groups)
		{
			auto grpnam = to_identifier(nam);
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

				for(auto [num,nam] : images)
				{
					auto imgnam = to_identifier(nam);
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

			for(auto & [num,name] : sequences)
				definitions.append(std::format("\t{:24} = {},\n",to_identifier(name),num));
			definitions.append("};\n} // namespace sequence\n\n");
		}
	}

	definitions.append("} // namespace image\n\n");

	//---------------------------------------------------------------------------
	//	TileSets
	//---------------------------------------------------------------------------
	definitions.append("namespace tileset\n{\n\nenum\n{\n");
	assets.enumerate_tilesets([&](const gap::tileset::TileSet & tileset)->bool
		{
			auto id = to_identifier(tileset.name);
			if(!id.empty())		// Unnamed tilesets have no identifier; skip them as for groups and images.
				definitions.append(std::format("\t{:24} = {},\n",id,tileset.id));
			return true;
		});
	definitions.append("};\n\n} // namespace tileset\n\n");

	//---------------------------------------------------------------------------
	//	Sound Samples
	//---------------------------------------------------------------------------
	
	int id=0;
	assets.enumerate_sound_samples([&](const gap::sound::SoundSample & sample)->bool
		{
			if(id == 0)
				definitions.append("namespace soundsamples\n{\n\nenum\n{\n");
			definitions.append(std::format("\t{:24} = {},\n",to_identifier(sample.name),id));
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



	std::vector<std::uint8_t> def;
	def.assign(begin(definitions),end(definitions));
	return def;
}


} // namespace gap

