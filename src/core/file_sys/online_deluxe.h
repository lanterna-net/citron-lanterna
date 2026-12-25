// SPDX-FileCopyrightText: Copyright 2026 citron Emulator Project
// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

#include <array>
#include <vector>

#include "common/common_types.h"
#include "core/file_sys/vfs/vfs_types.h"

// [Lanterna] SSBU Online Deluxe only works in Quickplay if Smash's server names point to one of the
// two addresses written in its libssbusync.nro. This gives the game the player's own copy with one
// of them changed to the server in use. The file on disk is never touched, so turning Lanterna off
// or installing another version needs nothing else. Preterna does the same on the console.
namespace FileSys::OnlineDeluxe {

constexpr u64 SSBU_TITLE_ID = 0x01006A800016E000ULL;
constexpr std::array<u8, 4> KNOWN_SERVER{3, 135, 232, 168};

// Changes `from` to `to` in every place the plugin loads it (three in 1.4.3, two in 2.0.0), or nothing
// at all if there is none or one of them is written another way.
bool SwapServer(std::vector<u8>& nro, const std::array<u8, 4>& from, const std::array<u8, 4>& to);

// A RomFS layer with only the changed plugin, or nullptr if there is nothing to change.
VirtualDir MakeLayer(const std::vector<VirtualDir>& layers);

// A RomFS "ext" layer that hides libssbu_oc_bridge.nro, which comes in ssbusync.zip. It talks to an
// overclock program of the console: here the game would wait for it forever with a black screen.
VirtualDir HideOverclock();

} // namespace FileSys::OnlineDeluxe
