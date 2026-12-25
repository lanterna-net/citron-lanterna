// SPDX-FileCopyrightText: Copyright 2026 citron Emulator Project
// SPDX-License-Identifier: GPL-2.0-or-later

#include "core/file_sys/online_deluxe.h"

#include <cstring>
#include <utility>

#include "common/logging.h"
#include "core/file_sys/vfs/vfs_vector.h"
#include "core/hle/service/sockets/sfdnsres.h"

namespace FileSys::OnlineDeluxe {

static VirtualDir PluginLayer(VirtualFile file) {
    VirtualDir dir = std::make_shared<VectorVfsDirectory>(std::vector{std::move(file)},
                                                          std::vector<VirtualDir>{}, "plugins");
    dir = std::make_shared<VectorVfsDirectory>(std::vector<VirtualFile>{},
                                               std::vector{std::move(dir)}, "skyline");
    return std::make_shared<VectorVfsDirectory>(std::vector<VirtualFile>{},
                                                std::vector{std::move(dir)});
}

bool SwapServer(std::vector<u8>& nro, const std::array<u8, 4>& from, const std::array<u8, 4>& to) {
    // An address is loaded by two ARM64 instructions: movz wN, #low; movk wN, #high, lsl #16.
    const auto movz = [](const auto& ip) { return 0x52800000U | u32(ip[0] | ip[1] << 8) << 5; };
    const auto movk = [](const auto& ip) { return 0x72A00000U | u32(ip[2] | ip[3] << 8) << 5; };
    const auto load = [&nro](std::size_t at) {
        u32 value;
        std::memcpy(&value, nro.data() + at, sizeof(value));
        return value;
    };
    if (nro.size() < 0x80 || std::memcmp(nro.data() + 0x10, "NRO0", 4) != 0) {
        return false;
    }
    const std::size_t text_size = load(0x24) & ~3U; // the code: from the start of the file to here
    if (text_size > nro.size()) {
        return false;
    }

    std::vector<std::pair<std::size_t, u32>> changes;
    for (std::size_t i = 0; i < text_size; i += 4) {
        const u32 reg = load(i) & 31;
        if (load(i) != (movk(from) | reg)) {
            continue;
        }
        std::size_t back = 4;
        while (back <= 24 && back <= i && load(i - back) != (movz(from) | reg)) {
            back += 4;
        }
        if (back > 24 || back > i) {
            return false;
        }
        changes.emplace_back(i - back, movz(to) | reg);
        changes.emplace_back(i, movk(to) | reg);
    }
    if (changes.empty()) {
        return false;
    }
    for (const auto& [at, value] : changes) {
        std::memcpy(nro.data() + at, &value, sizeof(value));
    }
    return true;
}

VirtualDir MakeLayer(const std::vector<VirtualDir>& layers) {
    const auto server = Service::Sockets::GetLanternaServerAddress();
    if (!server) {
        return nullptr;
    }
    for (const auto& layer : layers) {
        const auto file = layer->GetFileRelative("skyline/plugins/libssbusync.nro");
        if (!file) {
            continue;
        }
        auto nro = file->ReadAllBytes();
        if (!SwapServer(nro, KNOWN_SERVER, *server)) {
            LOG_WARNING(Loader, "Online Deluxe: unknown libssbusync.nro, it will not work in "
                                "Quickplay");
            return nullptr;
        }
        LOG_INFO(Loader, "Online Deluxe: libssbusync.nro adapted to Lanterna");
        return PluginLayer(std::make_shared<VectorVfsFile>(std::move(nro), file->GetName()));
    }
    return nullptr;
}

VirtualDir HideOverclock() {
    return PluginLayer(
        std::make_shared<VectorVfsFile>(std::vector<u8>{}, "libssbu_oc_bridge.nro.stub"));
}

} // namespace FileSys::OnlineDeluxe
