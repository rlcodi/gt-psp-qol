/* SPDX-License-Identifier: MIT
 * Standalone entry point for the Gran Turismo PSP Career 1.1.1 grid engine.
 */
#include <pspkernel.h>
#include <pspiofilemgr.h>
#include <pspmodulemgr.h>
#include <stdint.h>
#include <string.h>

PSP_MODULE_INFO("GTPSPQoLAutoGrid", PSP_MODULE_USER, 0, 1);
const unsigned int module_start_thread_parameter[4] = {3, 0x0A, 0x2000, 0};

static void zero(void *p, unsigned bytes)
{
    memset(p, 0, bytes);
}

static int name_matches(const char *name)
{
    return strcmp(name, "PDIAPP") == 0;
}

static int mapped(const SceKernelModuleInfo *info, uintptr_t address, unsigned size)
{
    unsigned i;
    for (i = 0; i < (unsigned char)info->nsegment && i < 4; ++i) {
        uintptr_t start = (uintptr_t)info->segmentaddr[i];
        unsigned length = (unsigned)info->segmentsize[i];
        if (info->segmentsize[i] > 0 && address >= start &&
            address - start <= length && size <= length - (address - start))
            return 1;
    }
    return 0;
}

static uint32_t gtc_jal(uintptr_t target)
{
    return 0x0C000000u | (((uint32_t)target >> 2) & 0x03FFFFFFu);
}

#include "grid_patch.h"

static void report(const char *value)
{
    static const char *const roots[] = {"ms0:/PSP", "ef0:/PSP"};
    unsigned i;
    for (i = 0; i < sizeof(roots) / sizeof(roots[0]); ++i) {
        char path[64];
        SceUID file;
        strcpy(path, roots[i]);
        strcat(path, "/PLUGINS");
        sceIoMkdir(path, 0777);
        strcat(path, "/GTPSPQoL");
        sceIoMkdir(path, 0777);
        strcat(path, "/grid.ini");
        file = sceIoOpen(path, PSP_O_WRONLY | PSP_O_CREAT | PSP_O_TRUNC, 0666);
        if (file >= 0) {
            sceIoWrite(file, value, 7);
            sceIoClose(file);
        }
    }
}

int module_start(SceSize argc, void *argv)
{
    (void)argc;
    (void)argv;
    report("grid=0\n");
    gtc_grid_install();
    if (gtc_grid_state == 0x71u)
        report("grid=8\n");
    return 0;
}
