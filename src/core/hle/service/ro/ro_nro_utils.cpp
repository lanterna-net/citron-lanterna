// SPDX-FileCopyrightText: Copyright 2023 yuzu Emulator Project
// SPDX-License-Identifier: GPL-2.0-or-later

#ifdef HAS_NCE
#include "common/logging.h"
#include "common/scope_exit.h"
#include "common/settings.h"
#include "core/arm/nce/patcher.h"
#include "core/core.h"
#include "core/device_memory.h"
#include "core/hle/kernel/k_shared_memory.h"
#include "core/hle/kernel/kernel.h"
#include "core/hle/kernel/svc_results.h"
#include "core/memory.h"
#endif

#include "core/hle/kernel/k_process.h"
#include "core/hle/service/ro/ro_nro_utils.h"
#include "core/hle/service/ro/ro_results.h"

namespace Service::RO {

namespace {

struct ProcessMemoryRegion {
    u64 address;
    u64 size;
};

size_t GetTotalProcessMemoryRegionSize(const ProcessMemoryRegion* regions, size_t num_regions) {
    size_t total = 0;

    for (size_t i = 0; i < num_regions; ++i) {
        total += regions[i].size;
    }

    return total;
}

size_t SetupNroProcessMemoryRegions(ProcessMemoryRegion* regions, u64 nro_heap_address,
                                    u64 nro_heap_size, u64 bss_heap_address, u64 bss_heap_size) {
    // Reset region count.
    size_t num_regions = 0;

    // We always want a region for the nro.
    regions[num_regions++] = {nro_heap_address, nro_heap_size};

    // If we have bss, create a region for bss.
    if (bss_heap_size > 0) {
        regions[num_regions++] = {bss_heap_address, bss_heap_size};
    }

    return num_regions;
}

Result SetProcessMemoryPermission(Kernel::KProcess* process, u64 address, u64 size,
                                  Kernel::Svc::MemoryPermission permission) {
    auto& page_table = process->GetPageTable();

    // Set permission.
    R_RETURN(page_table.SetProcessMemoryPermission(address, size, permission));
}

Result UnmapProcessCodeMemory(Kernel::KProcess* process, u64 process_code_address,
                              const ProcessMemoryRegion* regions, size_t num_regions) {
    // Get the total process memory region size.
    const size_t total_size = GetTotalProcessMemoryRegionSize(regions, num_regions);

    auto& page_table = process->GetPageTable();

    // Unmap each region in order.
    size_t cur_offset = total_size;
    for (size_t i = 0; i < num_regions; ++i) {
        // We want to unmap in reverse order.
        const auto& cur_region = regions[num_regions - 1 - i];

        // Subtract to update the current offset.
        cur_offset -= cur_region.size;

        // Unmap.
        R_TRY(page_table.UnmapCodeMemory(process_code_address + cur_offset, cur_region.address,
                                         cur_region.size));
    }

    R_SUCCEED();
}

Result EnsureGuardPages(Kernel::KProcessPageTable& page_table, u64 map_address, u64 map_size) {
    Kernel::KMemoryInfo memory_info;
    Kernel::Svc::PageInfo page_info;

    // Ensure page before mapping is unmapped.
    R_TRY(page_table.QueryInfo(std::addressof(memory_info), std::addressof(page_info),
                               map_address - 1));
    R_UNLESS(memory_info.GetSvcState() == Kernel::Svc::MemoryState::Free,
             Kernel::ResultInvalidState);

    // Ensure page after mapping is unmapped.
    R_TRY(page_table.QueryInfo(std::addressof(memory_info), std::addressof(page_info),
                               map_address + map_size));
    R_UNLESS(memory_info.GetSvcState() == Kernel::Svc::MemoryState::Free,
             Kernel::ResultInvalidState);

    // Successfully verified guard pages.
    R_SUCCEED();
}

Result MapProcessCodeMemory(u64* out, Kernel::KProcess* process, const ProcessMemoryRegion* regions,
                            size_t num_regions, std::mt19937_64& generate_random) {
    auto& page_table = process->GetPageTable();
    const u64 alias_code_start =
        GetInteger(page_table.GetAliasCodeRegionStart()) / Kernel::PageSize;
    const u64 alias_code_size = page_table.GetAliasCodeRegionSize() / Kernel::PageSize;

    for (size_t trial = 0; trial < 64; trial++) {
        // Generate a new trial address.
        const u64 mapped_address =
            (alias_code_start + (generate_random() % alias_code_size)) * Kernel::PageSize;

        const auto MapRegions = [&] {
            // Map the regions in order.
            u64 mapped_size = 0;
            for (size_t i = 0; i < num_regions; ++i) {
                // If we fail, unmap up to where we've mapped.
                ON_RESULT_FAILURE {
                    R_ASSERT(UnmapProcessCodeMemory(process, mapped_address, regions, i));
                };

                // Map the current region.
                R_TRY(page_table.MapCodeMemory(mapped_address + mapped_size, regions[i].address,
                                               regions[i].size));

                mapped_size += regions[i].size;
            }

            // If we fail, unmap all mapped regions.
            ON_RESULT_FAILURE {
                R_ASSERT(UnmapProcessCodeMemory(process, mapped_address, regions, num_regions));
            };

            // Ensure guard pages.
            R_RETURN(EnsureGuardPages(page_table, mapped_address, mapped_size));
        };

        if (R_SUCCEEDED(MapRegions())) {
            // Set the output address.
            *out = mapped_address;
            R_SUCCEED();
        }
    }

    // We failed to map anything.
    R_THROW(RO::ResultOutOfAddressSpace);
}

} // namespace

Result MapNro(u64* out_base_address, Kernel::KProcess* process, u64 nro_heap_address,
              u64 nro_heap_size, u64 bss_heap_address, u64 bss_heap_size,
              std::mt19937_64& generate_random) {
    // Set up the process memory regions.
    std::array<ProcessMemoryRegion, 2> regions{};
    const size_t num_regions = SetupNroProcessMemoryRegions(
        regions.data(), nro_heap_address, nro_heap_size, bss_heap_address, bss_heap_size);

    // Re-map the nro/bss as code memory in the destination process.
    R_RETURN(MapProcessCodeMemory(out_base_address, process, regions.data(), num_regions,
                                  generate_random));
}

Result SetNroPerms(Kernel::KProcess* process, u64 base_address, u64 rx_size, u64 ro_size,
                   u64 rw_size) {
    const u64 rx_offset = 0;
    const u64 ro_offset = rx_offset + rx_size;
    const u64 rw_offset = ro_offset + ro_size;

    R_TRY(SetProcessMemoryPermission(process, base_address + rx_offset, rx_size,
                                     Kernel::Svc::MemoryPermission::ReadExecute));
    R_TRY(SetProcessMemoryPermission(process, base_address + ro_offset, ro_size,
                                     Kernel::Svc::MemoryPermission::Read));
    R_TRY(SetProcessMemoryPermission(process, base_address + rw_offset, rw_size,
                                     Kernel::Svc::MemoryPermission::ReadWrite));

    R_SUCCEED();
}

#ifdef HAS_NCE
Result PatchNroForNce(Core::System& system, NroPatch* out_patch, Kernel::KProcess* process,
                      u64 base_address, u64 rx_size, u64 total_size) {
    *out_patch = {};
    if (!Settings::IsNceEnabled() || !process->IsApplication()) {
        R_SUCCEED();
    }

    auto& kernel = system.Kernel();
    auto& memory = process->GetMemory();
    std::vector<u8> text(rx_size);
    memory.ReadBlock(base_address, text.data(), text.size());
    if (!Core::NCE::Patcher::NeedsPatch(text)) {
        R_SUCCEED();
    }

    // The section goes after the NRO, leaving a guard page. Look further if that place is taken.
    for (const u64 gap_pages : {0x1ULL, 0x10ULL, 0x100ULL, 0x1000ULL}) {
        // The patcher appends its section to the image, so make the image reach up to it.
        const u64 distance = total_size + gap_pages * Kernel::PageSize;
        const Kernel::CodeSet::Segment code{
            .offset = 0, .addr = 0, .size = static_cast<u32>(rx_size)};
        Kernel::PhysicalMemory image(distance);
        std::memcpy(image.data(), text.data(), text.size());

        Core::NCE::Patcher patcher;
        R_UNLESS(patcher.PatchText(image, code) && patcher.CanRelocateBranches() &&
                     patcher.GetPatchMode() == Core::NCE::PatchMode::PostData,
                 RO::ResultOutOfAddressSpace);

        // The process looks these up without a lock, so do not add them to it: without them, an SVC
        // returns to the NRO in the general way, which is slower but always valid.
        Core::NCE::EntryTrampolines unused;
        patcher.RelocateAndCopy(base_address, code, image, std::addressof(unused));

        const u64 patch_address = base_address + distance;
        const u64 patch_size = patcher.GetSectionSize();
        constexpr auto Permission = Kernel::Svc::MemoryPermission::ReadExecute;

        auto* shmem = Kernel::KSharedMemory::Create(kernel);
        R_UNLESS(shmem != nullptr, Kernel::ResultOutOfResource);
        SCOPE_EXIT {
            shmem->Close();
        };
        R_TRY(shmem->Initialize(system.DeviceMemory(), process, Permission, Permission,
                                patch_size));
        Kernel::KSharedMemory::Register(kernel, shmem);
        std::memcpy(shmem->GetPointer(), image.data() + distance, patch_size);

        if (R_FAILED(shmem->Map(*process, patch_address, patch_size, Permission))) {
            continue;
        }
        ON_RESULT_FAILURE {
            R_ASSERT(shmem->Unmap(*process, patch_address, patch_size));
        };
        R_TRY(process->AddSharedMemory(shmem, patch_address, patch_size));

        memory.WriteBlock(base_address, image.data(), rx_size);

        // Guest addresses are host addresses here.
        const auto ClearCache = [](u64 address, u64 size) {
            auto* begin = reinterpret_cast<char*>(address);
            __builtin___clear_cache(begin, begin + size);
        };
        ClearCache(patch_address, patch_size);
        ClearCache(base_address, rx_size);

        LOG_INFO(Service_LDR, "NCE patched NRO: base={:#x}, patch={:#x}, patch_size={:#x}",
                 base_address, patch_address, patch_size);
        *out_patch = {shmem, patch_address, patch_size};
        R_SUCCEED();
    }

    R_THROW(RO::ResultOutOfAddressSpace);
}

void UnmapNroPatch(Kernel::KProcess* process, const NroPatch& patch) {
    if (patch.memory == nullptr) {
        return;
    }
    R_ASSERT(patch.memory->Unmap(*process, patch.address, patch.size));
    process->RemoveSharedMemory(patch.memory, patch.address, patch.size);
}
#endif

Result UnmapNro(Kernel::KProcess* process, u64 base_address, u64 nro_heap_address,
                u64 nro_heap_size, u64 bss_heap_address, u64 bss_heap_size) {
    // Set up the process memory regions.
    std::array<ProcessMemoryRegion, 2> regions{};
    const size_t num_regions = SetupNroProcessMemoryRegions(
        regions.data(), nro_heap_address, nro_heap_size, bss_heap_address, bss_heap_size);

    // Unmap the nro/bss.
    R_RETURN(UnmapProcessCodeMemory(process, base_address, regions.data(), num_regions));
}

} // namespace Service::RO
