// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

// A game on several floppy disks asks for another one while it plays. This checks that the core
// says it can change disks (the program shows "Change disc" only then) and has what that needs.
//   np2kai_disk_test reader_core_pc98.so

#include <cstdio>

#include <dlfcn.h>

#include "reader_core.h"

int main(int count, char** arguments) {
    void* const core = count == 2 ? dlopen(arguments[1], RTLD_NOW | RTLD_LOCAL) : nullptr;
    const auto get = core != nullptr ? reinterpret_cast<reader_core_get_fn>(dlsym(core, READER_CORE_ENTRY)) : nullptr;
    const reader_core_api* const api = get != nullptr ? get(READER_CORE_API_VERSION) : nullptr;
    const reader_core_info* const info = api != nullptr ? api->info() : nullptr;
    if (info == nullptr) {
        std::fprintf(stderr, "the core could not be opened: %s\n", count == 2 ? dlerror() : "name it");
        return 1;
    }
    if ((info->features & READER_CORE_HAS_DISCS) == 0) {
        std::fprintf(stderr, "FAILED: the core does not say that it can change disks\n");
        return 1;
    }
    if (api->disc_count == nullptr || api->disc_current == nullptr || api->disc_insert == nullptr || api->disc_add == nullptr) {
        std::fprintf(stderr, "FAILED: a function to change disks is missing\n");
        return 1;
    }
    std::puts("disks can be changed");
    return 0;
}
