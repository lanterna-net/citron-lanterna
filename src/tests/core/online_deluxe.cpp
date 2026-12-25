// SPDX-FileCopyrightText: Copyright 2026 citron Emulator Project
// SPDX-License-Identifier: GPL-2.0-or-later

#include <cstring>

#include <catch2/catch_test_macros.hpp>

#include "core/file_sys/online_deluxe.h"
#include "core/file_sys/romfs.h"
#include "core/file_sys/vfs/vfs_vector.h"

using namespace FileSys::OnlineDeluxe;

TEST_CASE("OnlineDeluxe::SwapServer", "[core]") {
    constexpr std::array<u8, 4> lanterna{57, 156, 67, 83};
    std::vector<u8> nro(0x200);
    const auto put = [&nro](std::size_t at, u32 value) { std::memcpy(&nro[at], &value, 4); };
    const auto put_server = [&](std::size_t at, u32 reg, std::size_t gap) {
        put(at, 0x5290E060U | reg);
        put(at + 4 + gap, 0x72B51D00U | reg);
    };
    std::memcpy(&nro[0x10], "NRO0", 4);
    put(0x24, 0x180);
    put_server(0x80, 8, 0);
    put_server(0xA0, 9, 8);
    put_server(0x1A0, 8, 0); // past the code: data, never touched

    put_server(0x178, 10, 0);
    auto original = nro;
    REQUIRE(SwapServer(nro, KNOWN_SERVER, lanterna));
    u32 first;
    std::memcpy(&first, &nro[0x80], 4);
    REQUIRE(first == 0x52938728U);
    REQUIRE(std::memcmp(&nro[0x180], &original[0x180], 0x80) == 0);
    REQUIRE(SwapServer(nro, lanterna, KNOWN_SERVER));
    REQUIRE(nro == original);

    put_server(0xC0, 3, 28); // one place is written another way: nothing at all
    original = nro;
    REQUIRE(!SwapServer(nro, KNOWN_SERVER, lanterna));
    REQUIRE(nro == original);

    nro.resize(0x100);
    REQUIRE(!SwapServer(nro, KNOWN_SERVER, lanterna));
}

TEST_CASE("OnlineDeluxe::HideOverclock", "[core]") {
    using namespace FileSys;
    const auto file = [](const char* name) -> VirtualFile {
        return std::make_shared<VectorVfsFile>(std::vector<u8>{1}, name);
    };
    const auto folder = [](std::vector<VirtualFile> files, std::vector<VirtualDir> dirs,
                           const char* name) -> VirtualDir {
        return std::make_shared<VectorVfsDirectory>(std::move(files), std::move(dirs), name);
    };
    const auto plugins =
        folder({file("libssbu_oc_bridge.nro"), file("libssbusync.nro")}, {}, "plugins");
    const auto game = folder({}, {folder({}, {plugins}, "skyline")}, "");
    const auto seen = ExtractRomFS(CreateRomFS(game, HideOverclock()));
    REQUIRE(seen->GetFileRelative("skyline/plugins/libssbusync.nro") != nullptr);
    REQUIRE(seen->GetFileRelative("skyline/plugins/libssbu_oc_bridge.nro") == nullptr);
}
