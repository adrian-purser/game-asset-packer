//=============================================================================
//	FILE:					log.h
//	SYSTEM:				Game Asset Packer
//	DESCRIPTION:
//-----------------------------------------------------------------------------
//  COPYRIGHT:		(C)Copyright 2026 Adrian Purser. All Rights Reserved.
//	LICENCE:
//	MAINTAINER:		AJP - Adrian Purser <ade&arcadestuff.com>
//	CREATED:			28-NOV-2026 Adrian Purser <ade&arcadestuff.com>
//=============================================================================
#ifndef GUARD_ADE_GAMES_ASSET_PACKER_LOG_H
#define GUARD_ADE_GAMES_ASSET_PACKER_LOG_H

#include <vector>
#include <cstdint>
#include "assets.h"
#include "configuration.h"

namespace gap
{

inline void log_error(std::string_view message) {std::cerr << message << '\n';}

} // namespace gap

#endif // ! defined GUARD_ADE_GAMES_ASSET_PACKER_LOG_H
