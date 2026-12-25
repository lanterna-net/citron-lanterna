// SPDX-FileCopyrightText: Copyright 2023 yuzu Emulator Project
// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

#include <random>

#include "common/common_types.h"

namespace Core {
class System;
}

namespace Kernel {
class KProcess;
class KSharedMemory;
}

union Result;

namespace Service::RO {

Result MapNro(u64* out_base_address, Kernel::KProcess* process, u64 nro_heap_address,
              u64 nro_heap_size, u64 bss_heap_address, u64 bss_heap_size,
              std::mt19937_64& generate_random);
Result SetNroPerms(Kernel::KProcess* process, u64 base_address, u64 rx_size, u64 ro_size,
                   u64 rw_size);
#ifdef HAS_NCE
// The instructions of an NRO that cannot run natively are sent to this extra section.
struct NroPatch {
    Kernel::KSharedMemory* memory;
    u64 address;
    u64 size;
};

/// Call it once the NRO is mapped and has its permissions. Leaves out_patch empty if there is
/// nothing to patch, as in nearly every NRO that is not a mod.
Result PatchNroForNce(Core::System& system, NroPatch* out_patch, Kernel::KProcess* process,
                      u64 base_address, u64 rx_size, u64 total_size);
void UnmapNroPatch(Kernel::KProcess* process, const NroPatch& patch);
#endif

Result UnmapNro(Kernel::KProcess* process, u64 base_address, u64 nro_heap_address,
                u64 nro_heap_size, u64 bss_heap_address, u64 bss_heap_size);

} // namespace Service::RO
