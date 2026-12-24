// SPDX-License-Identifier: GPL-3.0-or-later
// Terminal front end for every SmartSet v-Drive and for ZMK Studio keyboards, on every system.
#include <cstdio>
#include <string>
#include <vector>

#include "adv360_catalog.h"
#include "device_registry.h"
#include "legacy_workspace.h"
#include "platform/platform.h"
#include "tui_model.h"
#include "tui_term.h"
#include "tui_zmk.h"
#include "workspace.h"
#include "zmk_link.h"

using namespace kinesis;

namespace {

int fail(const Error &e) {
    std::fprintf(stderr, "error: %s", e.message.c_str());
    if (!e.detail.empty()) std::fprintf(stderr, " (%s)", e.detail.c_str());
    std::fprintf(stderr, "\n");
    return 1;
}

int run(TuiScreen &screen) {
    if (!tui_term_enter()) {
        std::fprintf(stderr, "error: TUI requires an interactive terminal (use kscfg-cli for scripts)\n");
        return 2;
    }
    while (!screen.quit()) {
        int rows = 24;
        int cols = 80;
        tui_term_size(&rows, &cols);
        tui_term_draw(screen.render_lines(rows, cols), rows, cols);
        TuiKey key;
        if (!tui_term_read_key(&key)) break;
        screen.handle_key(key, platform_timestamp_now());
    }
    tui_term_leave();
    if (!screen.farewell().empty()) std::printf("%s\n", printable(screen.farewell()).c_str());
    return 0;
}

int run_zmk(const std::string &device) {
    ZmkLink link;
    Error e = link.open(device);
    if (!e.ok()) return fail(e);
    ZmkTui screen(&link.rpc());
    e = screen.init();
    return e.ok() ? run(screen) : fail(e);
}

int run_smartset(const std::string &source, const DeviceDescriptor &model, const std::string &app_data,
                 int profile) {
    PlatformFileSystem fs;
    Adv360Workspace adv;
    LegacyWorkspace legacy;
    const bool is_adv = model.dialect == "adv360";
    Error e = is_adv ? Adv360Workspace::open(&fs, source, app_data, &adv)
                     : LegacyWorkspace::open(&fs, source, app_data, model.id, &legacy);
    if (!e.ok()) return fail(e);
    TuiModel screen(is_adv ? static_cast<SmartSetWorkspace *>(&adv) : &legacy, is_adv ? &adv : 0,
                    platform_eject_volume, profile);
    e = screen.init();
    return e.ok() ? run(screen) : fail(e);
}

} // namespace

int main(int argc, char **argv) {
    std::string source;
    std::string app_data;
    std::string device;
    const DeviceDescriptor *model = 0;
    int profile = 0;
    for (int i = 1; i < argc; ++i) {
        const std::string a(argv[i]);
        const bool has_value = i + 1 < argc;
        if (a == "--help" || a == "-h") {
            std::printf("kscfg TUI\n"
                        "Usage: kscfg-tui [--source DIR] [--model ID] [--profile 1..9] [--app-data DIR]\n"
                        "       kscfg-tui --device PATH|ble:ID   (ZMK Studio; list: kscfg-cli zmk-ports)\n"
                        "Without --source, opens the first SmartSet v-Drive found. Models:");
            size_t count = 0;
            const DeviceDescriptor *all = device_descriptors(&count);
            for (size_t m = 0; m < count; ++m) std::printf(" %s", all[m].id.c_str());
            std::printf("\n");
            return 0;
        } else if (a == "--source" && has_value) {
            source = argv[++i];
        } else if (a == "--app-data" && has_value) {
            app_data = argv[++i];
        } else if (a == "--device" && has_value) {
            device = argv[++i];
        } else if (a == "--model" && has_value) {
            model = find_descriptor_by_id(argv[++i]);
            if (!model) {
                std::fprintf(stderr, "error: unknown --model %s (see --help)\n", argv[i]);
                return 2;
            }
        } else if (a == "--profile" && has_value) {
            if (!parse_uint(argv[++i], &profile) || profile < 1 || profile > 9) {
                std::fprintf(stderr, "error: --profile must be 1..9\n");
                return 2;
            }
        } else {
            std::fprintf(stderr, "error: unknown argument %s\n", a.c_str());
            return 2;
        }
    }
    if (!device.empty()) return run_zmk(device);
    if (app_data.empty()) app_data = platform_app_data_dir("kscfg");
    if (source.empty()) {
        PlatformFileSystem fs;
        std::vector<VolumeInfo> volumes;
        const DeviceDescriptor *found = 0;
        if (!platform_list_volumes(&volumes).ok() ||
            !find_smartset_volume(&fs, volumes, &source, &found)) {
            std::fprintf(stderr, "error: no SmartSet v-Drive detected\n%s\n"
                                 "For a ZMK Studio keyboard use --device (list: kscfg-cli zmk-ports).\n",
                         adv360_smartset_descriptor().open_vdrive_instruction.c_str());
            return 1;
        }
        if (!model) model = found;
    }
    if (!model) {
        PlatformFileSystem fs;
        const Error e = identify_smartset(&fs, source, &model);
        if (!e.ok()) return fail(e);
    }
    return run_smartset(source, *model, app_data, profile);
}
