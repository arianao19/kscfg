// SPDX-License-Identifier: GPL-3.0-or-later
// Headless CLI for kscfg. Thin client of Adv360Workspace + PosixFileSystem.
#include <cerrno>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <map>
#include <string>
#include <vector>

#include "adv360_catalog.h"
#include "descriptor.h"
#include "device_registry.h"
#include "diff.h"
#include "legacy_workspace.h"
#include "platform/platform.h"
#include "presets.h"
#include "workspace.h"
#include "zmk_edit.h"
#include "zmk_studio.h"

using namespace kinesis;

namespace {

struct Args {
    std::vector<std::string> positional;
    std::map<std::string, std::string> opts;
    std::vector<std::string> flags;
    bool has_flag(const std::string &f) const {
        for (size_t i = 0; i < flags.size(); ++i) {
            if (flags[i] == f) return true;
        }
        return false;
    }
    bool has_opt(const std::string &k) const { return opts.find(k) != opts.end(); }
    std::string opt(const std::string &k) const {
        std::map<std::string, std::string>::const_iterator it = opts.find(k);
        return it == opts.end() ? std::string() : it->second;
    }
};

void print_error(const Error &e) {
    std::fprintf(stderr, "error: %s", e.message.c_str());
    if (!e.detail.empty()) std::fprintf(stderr, " (%s)", e.detail.c_str());
    if (e.line > 0) std::fprintf(stderr, " [line %d]", e.line);
    std::fprintf(stderr, "\n");
}

bool in_list(const char *const *list, const std::string &name) {
    for (size_t i = 0; list[i] != 0; ++i) if (name == list[i]) return true;
    return false;
}

// Commands that end in a reviewed write to the keyboard files.
bool is_edit_command(const std::string &cmd) {
    static const char *kEdits[] = {"set-remap", "set-taphold", "set-macro", "disable",
                                   "disable-macro", "reset", "set-pedal", "set-led", "set-setting",
                                   "preset", "restore", "import", "zmk-set", 0};
    return in_list(kEdits, cmd);
}

bool parse_args(const std::vector<std::string> &argv, Args *out, std::string *err) {
    static const char *kFlags[] = {"yes", "dry-run", "help", "read-only", 0};
    static const char *kOptions[] = {"source", "app-data", "model", "profile", "layer", "position",
                                     "action", "tap", "ms", "hold", "trigger", "cotrigger",
                                     "tokens", "pedal", "indicator", "func", "rgb", "key", "value",
                                     "id", "backup", "dest", "from", "device", "behavior",
                                     "param1", "param2", 0};
    for (size_t i = 0; i < argv.size(); ++i) {
        const std::string &a = argv[i];
        if (a.empty()) {
            *err = "empty argument";
            return false;
        }
        if (a.size() > 2 && a[0] == '-' && a[1] == '-') {
            std::string name;
            std::string value;
            size_t eq = a.find('=');
            if (eq != std::string::npos) {
                name = a.substr(2, eq - 2);
                value = a.substr(eq + 1);
            } else {
                name = a.substr(2);
            }
            if (in_list(kFlags, name)) {
                if (eq != std::string::npos) {
                    *err = "flag --" + name + " does not take a value";
                    return false;
                }
                out->flags.push_back(name);
            } else {
                // A mistyped --dry-run or --read-only must never turn into a real write.
                if (!in_list(kOptions, name)) {
                    *err = "unknown option --" + name;
                    return false;
                }
                if (eq == std::string::npos) {
                    if (i + 1 >= argv.size() || argv[i + 1].compare(0, 2, "--") == 0) {
                        *err = "option --" + name + " requires a value";
                        return false;
                    }
                    value = argv[++i];
                }
                out->opts[name] = value;
            }
        } else if (a == "-h") {
            out->flags.push_back("help");
        } else if (a[0] == '-' || (!out->positional.empty() && out->positional[0] != "help")) {
            *err = "unexpected argument " + a;
            return false;
        } else {
            out->positional.push_back(a);
        }
    }
    return true;
}

void print_usage() {
    std::printf(
        "kscfg CLI\n"
        "\n"
        "Usage:\n"
        "  kscfg-cli devices\n"
        "  kscfg-cli inspect --source DIR [--profile 1..9]\n"
        "  kscfg-cli view --source DIR --profile 1..9 --layer base|keypad|fn1|fn2|fn3 [--position POS]\n"
        "  kscfg-cli validate --source DIR [--profile 1..9]\n"
        "  kscfg-cli set-remap --source DIR --profile N --layer L --position P --action A [--yes|--dry-run]\n"
        "  kscfg-cli set-taphold --source DIR --profile N --layer L --position P --tap T --ms N --hold H [--yes|--dry-run]\n"
        "  kscfg-cli set-macro --source DIR --profile N --layer L --trigger G [--cotrigger C] --tokens a,b,c [--yes|--dry-run]\n"
        "  kscfg-cli disable --source DIR --profile N --layer L --position P [--yes|--dry-run]\n"
        "  kscfg-cli disable-macro --source DIR --profile N --layer L --trigger G [--cotrigger C] [--yes|--dry-run]\n"
        "  kscfg-cli presets\n"
        "  kscfg-cli preset --source DIR --profile N --id dvorak|colemak|workman|mac-thumbs|linux-thumbs [--yes|--dry-run]\n"
        "  kscfg-cli backups --source DIR [--app-data DIR]\n"
        "  kscfg-cli restore --source DIR --profile N --backup TIMESTAMP [--yes|--dry-run]\n"
        "  kscfg-cli export --source DIR --profile N --dest DIR\n"
        "  kscfg-cli import --source DIR --profile N --from DIR [--yes|--dry-run]\n"
        "  kscfg-cli eject --source DIR --yes\n"
        "  kscfg-cli unlock [--app-data DIR] [--yes]   (show/clear an interrupted write lock)\n"
        "  kscfg-cli zmk-ports\n"
        "  kscfg-cli zmk-info --device PATH|ble:ID   (ZMK Studio over USB or Bluetooth, read-only)\n"
        "  kscfg-cli zmk-keymap --device D [--layer NAME|ID]\n"
        "  kscfg-cli zmk-behaviors --device D   (what a ZMK key can do, with its parameters)\n"
        "  kscfg-cli zmk-set --device D --layer NAME|ID --position N --action KEY [--yes|--dry-run]\n"
        "  kscfg-cli zmk-set --device D --layer NAME|ID --position N --behavior NAME|ID [--param1 V] [--param2 V]\n"
        "            [--yes|--dry-run]   (KEY: a, lshf+a, vol+ or a ZMK code like 0x70004)\n"
        "  kscfg-cli set-led --source DIR --profile N --indicator 1..6 --func F [--rgb R,G,B] [--yes|--dry-run]\n"
        "  kscfg-cli set-setting ...   (refused: settings.txt is read-only, as in the official app)\n"
        "\n"
        "Other SmartSet models: add --model advantage2|freestyle-pro|freestyle-edge|\n"
        "freestyle-edge-rgb|tko|savant-elite2 to validate, view, set-remap, set-taphold,\n"
        "set-macro, disable (remap to null), reset (back to default), disable-macro (removes the\n"
        "macro), backups, restore (--layer top|fn|keypad or 0|1, default top; --profile defaults to\n"
        "the active one). Savant Elite2: kscfg-cli set-pedal --model savant-elite2 --source DIR\n"
        "--pedal lpedal|mpedal|rpedal|jack1..4 --tokens a,b [--yes|--dry-run]; disable --pedal P\n"
        "clears a pedal. Only the layout\n"
        "or pedal file is written; settings and lighting stay read-only.\n"
        "\n"
        "Common edit options: --app-data DIR (default: platform config dir).\n"
        "Safety: --read-only forbids all mutating commands; inspect/validate/view never write.\n"
        "Without --yes, edits print the plan and require explicit confirmation (TTY prompt or --yes).\n");
}

void print_issue(const ValidationIssue &is) {
    const char *sev = "INFO";
    if (is.severity == SEV_WARNING) sev = "WARN";
    else if (is.severity == SEV_ERROR) sev = "ERROR";
    std::printf("  %s %s", sev, is.code.c_str());
    if (is.line > 0) std::printf(" line %d", is.line);
    std::printf(": %s\n", is.message.c_str());
}

std::string app_data_from(const Args &args) {
    if (args.has_opt("app-data")) return args.opt("app-data");
    return platform_app_data_dir("kscfg");
}

bool require_source(const Args &args, std::string *source) {
    if (!args.has_opt("source")) {
        std::fprintf(stderr, "error: --source DIR is required\n");
        return false;
    }
    *source = args.opt("source");
    return true;
}

bool require_profile(const Args &args, int *profile) {
    if (!args.has_opt("profile") || !parse_uint(args.opt("profile"), profile) ||
        *profile < 1 || *profile > 9) {
        std::fprintf(stderr, "error: --profile must be 1..9\n");
        return false;
    }
    return true;
}

bool require_layer(const Args &args, int *layer) {
    if (!args.has_opt("layer")) {
        std::fprintf(stderr, "error: --layer is required\n");
        return false;
    }
    *layer = adv360_layer_from_name(args.opt("layer"));
    if (*layer < 0) {
        std::fprintf(stderr, "error: --layer must be base|keypad|fn1|fn2|fn3\n");
        return false;
    }
    return true;
}

void print_layout_entry(const Adv360Entry &e) {
    if (e.kind == ADV360_ENTRY_REMAP) {
        std::printf("[%s]>[%s]", e.position.c_str(), e.action.c_str());
    } else if (e.kind == ADV360_ENTRY_TAPHOLD) {
        std::printf("[%s]>[%s][t&h%d][%s]", e.taphold.position.c_str(),
                    e.taphold.tap.c_str(), e.taphold.ms, e.taphold.hold.c_str());
    } else if (e.kind == ADV360_ENTRY_MACRO) {
        if (e.macro.has_cotrigger) std::printf("{%s}", e.macro.cotrigger.c_str());
        std::printf("{%s}>", e.macro.trigger.c_str());
        for (size_t i = 0; i < e.macro.tokens.size(); ++i) {
            std::printf("{%s}", e.macro.tokens[i].c_str());
        }
    }
}

int cmd_devices() {
    PlatformFileSystem fs;
    std::vector<VolumeInfo> volumes;
    Error e = platform_list_volumes(&volumes);
    if (!e.ok()) {
        print_error(e);
        return 1;
    }
    int found = 0;
    for (size_t i = 0; i < volumes.size(); ++i) {
        const DeviceDescriptor *d = find_descriptor_by_label(volumes[i].label);
        if (!d) continue;
        if (d->id == "adv360-smartset") {
            bool settings_exists = false;
            bool is_dir = false;
            Error se = fs.stat(volumes[i].path + "/settings/settings.txt", &settings_exists, &is_dir);
            bool layouts_exists = false;
            Error le = fs.stat(volumes[i].path + "/layouts", &layouts_exists, &is_dir);
            if (!se.ok() || !le.ok() || !settings_exists || !layouts_exists) continue;
            Adv360Workspace ws;
            Error oe = Adv360Workspace::open(&fs, volumes[i].path,
                                            platform_app_data_dir("kscfg"), &ws);
            if (!oe.ok()) continue;
            std::printf("%s\t%s\tdescriptor=%s\tactive=%d\tfirmware=%s\tmodel=%s\n",
                        volumes[i].label.c_str(), volumes[i].path.c_str(), d->id.c_str(),
                        ws.active_profile(), ws.firmware_right().c_str(), ws.model().c_str());
            ++found;
        } else {
            bool settings_exists = false;
            bool is_dir = false;
            Error se = fs.stat(volumes[i].path + "/" + d->settings_folder + "/" + d->settings_file,
                               &settings_exists, &is_dir);
            if (!se.ok()) continue;
            std::printf("%s\t%s\tdescriptor=%s\tmodel=%s\tdialect=%s\tread_only_probe=%s\n",
                        volumes[i].label.c_str(), volumes[i].path.c_str(), d->id.c_str(),
                        d->display_name.c_str(), d->dialect.c_str(),
                        settings_exists ? "settings-present" : "settings-absent");
            ++found;
        }
    }
    if (found == 0) {
        std::printf("No supported Kinesis v-Drive detected.\n");
        size_t count = 0;
        const DeviceDescriptor *all = device_descriptors(&count);
        for (size_t i = 0; i < count; ++i) {
            std::printf("  %s (%s): %s\n", all[i].display_name.c_str(), all[i].id.c_str(),
                        all[i].open_vdrive_instruction.c_str());
        }
    }
    return 0;
}

int cmd_inspect(const Args &args) {
    std::string source;
    if (!require_source(args, &source)) return 2;
    PlatformFileSystem fs;
    Adv360Workspace ws;
    Error e = Adv360Workspace::open(&fs, source, app_data_from(args), &ws);
    if (!e.ok()) {
        print_error(e);
        return 1;
    }
    std::printf("device: %s\n", adv360_smartset_descriptor().display_name.c_str());
    std::printf("source: %s\n", ws.device_root().c_str());
    std::printf("model: %s\n", ws.model().c_str());
    std::printf("firmware: %s\n", ws.firmware_right().c_str());
    std::printf("active_profile: %d\n", ws.active_profile());
    int only = 0;
    bool only_set = args.has_opt("profile");
    if (only_set && !require_profile(args, &only)) return 2;
    int first = only_set ? only : 1;
    int last = only_set ? only : ADV360_PROFILE_COUNT;
    for (int p = first; p <= last; ++p) {
        Error pe = ws.load_profile(p);
        if (!pe.ok()) {
            std::printf("profile %d: missing/unreadable (%s)\n", p, pe.message.c_str());
            continue;
        }
        const Adv360Layout &l = ws.layout(p);
        ValidationReport r = ws.validation(p);
        std::printf("profile %d: lines=%d macros=%d leds=%d errors=%d warnings=%d\n",
                    p, static_cast<int>(l.line_count()), l.enabled_macro_count_all(),
                    static_cast<int>(ws.led(p).line_count()), r.count(SEV_ERROR),
                    r.count(SEV_WARNING));
        for (size_t i = 0; i < r.issues.size(); ++i) print_issue(r.issues[i]);
    }
    return 0;
}

int cmd_view(const Args &args) {
    std::string source;
    if (!require_source(args, &source)) return 2;
    int profile = 0;
    int layer = -1;
    if (!require_profile(args, &profile)) return 2;
    if (!require_layer(args, &layer)) return 2;
    PlatformFileSystem fs;
    Adv360Workspace ws;
    Error e = Adv360Workspace::open(&fs, source, app_data_from(args), &ws);
    if (!e.ok()) {
        print_error(e);
        return 1;
    }
    e = ws.load_profile(profile);
    if (!e.ok()) {
        print_error(e);
        return 1;
    }
    const Adv360Layout &layout = ws.layout(profile);
    std::string only_pos = args.has_opt("position") ? ascii_lower(args.opt("position")) : "";
    if (!only_pos.empty() && !adv360_is_position(only_pos)) {
        std::fprintf(stderr, "error: unknown position %s\n", only_pos.c_str());
        return 2;
    }
    size_t count = 0;
    const Adv360PositionDef *positions = adv360_positions(&count);
    for (size_t i = 0; i < count; ++i) {
        if (!positions[i].programmable) continue;
        if (!only_pos.empty() && only_pos != positions[i].token) continue;
        std::printf("%-5s ", positions[i].token);
        size_t idx = 0;
        std::string def;
        const bool has_def = adv360_default_action(layer, positions[i].token, &def);
        if (layout.find_effective_binding(layer, positions[i].token, &idx)) {
            std::printf("custom ");
            print_layout_entry(layout.line(idx).entry);
            std::printf("\n");
        } else {
            std::printf("default ");
            if (has_def) std::printf("%s\n", def.c_str());
            else std::printf("(uncertain)\n");
        }
    }
    return 0;
}

int cmd_validate(const Args &args) {
    std::string source;
    if (!require_source(args, &source)) return 2;
    PlatformFileSystem fs;
    Adv360Workspace ws;
    Error e = Adv360Workspace::open(&fs, source, app_data_from(args), &ws);
    if (!e.ok()) {
        print_error(e);
        return 1;
    }
    int only = 0;
    bool only_set = args.has_opt("profile");
    if (only_set && !require_profile(args, &only)) return 2;
    int first = only_set ? only : 1;
    int last = only_set ? only : ADV360_PROFILE_COUNT;
    int total_errors = 0;
    int checked = 0;
    for (int p = first; p <= last; ++p) {
        Error pe = ws.load_profile(p);
        if (!pe.ok()) {
            if (pe.code == ERR_NOT_FOUND && !only_set) continue;
            print_error(pe);
            ++total_errors;
            continue;
        }
        ++checked;
        ValidationReport r = ws.validation(p);
        if (r.issues.empty()) {
            std::printf("profile %d: OK\n", p);
        } else {
            std::printf("profile %d:\n", p);
            for (size_t i = 0; i < r.issues.size(); ++i) print_issue(r.issues[i]);
            total_errors += r.count(SEV_ERROR);
        }
    }
    if (checked == 0 && total_errors == 0) {
        std::fprintf(stderr, "error: no layout files found\n");
        return 1;
    }
    return total_errors == 0 ? 0 : 1;
}

void print_diff_preview(const std::string &rel, const std::string &old_bytes,
                        const std::string &new_bytes) {
    std::vector<DiffLine> d = diff_lines(old_bytes, new_bytes);
    int changes = 0;
    for (size_t i = 0; i < d.size(); ++i) {
        if (d[i].kind != DiffLine::EQUAL) ++changes;
    }
    std::printf("--- %s (%d changed line%s)\n", rel.c_str(), changes,
                changes == 1 ? "" : "s");
    for (size_t i = 0; i < d.size(); ++i) {
        if (d[i].kind == DiffLine::DELETE_LINE) {
            std::printf("- %s\n", printable(d[i].text).c_str());
        } else if (d[i].kind == DiffLine::INSERT_LINE) {
            std::printf("+ %s\n", printable(d[i].text).c_str());
        }
    }
}

int finish_workspace_change(const Args &args, Adv360Workspace &ws, int work_profile);

int cmd_edit(const Args &args) {
    const std::string cmd = args.positional[0];
    std::string source;
    if (!require_source(args, &source)) return 2;
    PlatformFileSystem fs;
    Adv360Workspace ws;
    Error e = Adv360Workspace::open(&fs, source, app_data_from(args), &ws);
    if (!e.ok()) {
        print_error(e);
        return 1;
    }

    int profile = 0;
    int layer = -1;
    if (cmd == "set-remap" || cmd == "set-taphold" || cmd == "set-macro" ||
        cmd == "disable" || cmd == "disable-macro") {
        if (!require_profile(args, &profile)) return 2;
        if (!require_layer(args, &layer)) return 2;
        if (cmd == "set-remap") {
            if (!args.has_opt("position") || !args.has_opt("action")) {
                std::fprintf(stderr, "error: --position and --action are required\n");
                return 2;
            }
            e = ws.set_remap(profile, layer, args.opt("position"), args.opt("action"));
        } else if (cmd == "set-taphold") {
            int ms = 0;
            if (!args.has_opt("position") || !args.has_opt("tap") || !args.has_opt("ms") ||
                !args.has_opt("hold") || !parse_uint(args.opt("ms"), &ms)) {
                std::fprintf(stderr, "error: --position --tap --ms --hold are required\n");
                return 2;
            }
            e = ws.set_taphold(profile, layer, args.opt("position"), args.opt("tap"), ms,
                               args.opt("hold"));
        } else if (cmd == "set-macro") {
            std::vector<std::string> tokens;
            if (!args.has_opt("trigger") || !args.has_opt("tokens") ||
                !split_tokens(args.opt("tokens"), &tokens)) {
                std::fprintf(stderr, "error: --trigger and non-empty --tokens are required\n");
                return 2;
            }
            e = ws.set_macro(profile, layer, args.opt("trigger"), args.opt("cotrigger"), tokens);
        } else if (cmd == "disable-macro") {
            if (!args.has_opt("trigger")) {
                std::fprintf(stderr, "error: --trigger is required\n");
                return 2;
            }
            e = ws.disable_macro(profile, layer, args.opt("trigger"), args.opt("cotrigger"));
        } else {
            if (!args.has_opt("position")) {
                std::fprintf(stderr, "error: --position is required\n");
                return 2;
            }
            e = ws.disable_binding(profile, layer, args.opt("position"));
        }
    } else if (cmd == "set-led") {
        if (!require_profile(args, &profile)) return 2;
        int indicator = 0;
        if (!args.has_opt("indicator") || !parse_uint(args.opt("indicator"), &indicator) ||
            indicator < 1 || indicator > 6 || !args.has_opt("func")) {
            std::fprintf(stderr, "error: --indicator 1..6 and --func are required\n");
            return 2;
        }
        const std::string func = ascii_lower(args.opt("func"));
        bool has_rgb = args.has_opt("rgb");
        int r = 0, g = 0, b = 0;
        if (has_rgb && !parse_rgb(args.opt("rgb"), &r, &g, &b)) {
            std::fprintf(stderr, "error: --rgb expects R,G,B in 0..255\n");
            return 2;
        }
        e = ws.set_led(profile, indicator - 1, func, has_rgb, r, g, b);
    } else {
        std::fprintf(stderr, "error: unknown edit command %s\n", cmd.c_str());
        return 2;
    }

    if (!e.ok()) {
        print_error(e);
        return 1;
    }

    return finish_workspace_change(args, ws, profile);
}

// Asks unless --yes or --dry-run is given. Returns -1 to go ahead, else the exit code.
int confirm_change(const Args &args) {
    if (args.has_flag("dry-run")) return 0;
    if (args.has_flag("yes")) return -1;
    if (!platform_stdin_is_tty()) {
        std::fprintf(stderr, "error: confirmation required; re-run with --yes\n");
        return 2;
    }
    std::printf("Apply these changes? [y/N] ");
    std::fflush(stdout);
    char line[32];
    if (!std::fgets(line, sizeof(line), stdin) || (line[0] != 'y' && line[0] != 'Y')) {
        std::printf("cancelled; nothing written\n");
        return 1;
    }
    return -1;
}

// Shows issues and the full diff, then asks. Returns -1 to go ahead, else the exit code.
int review_change(const Args &args, const ValidationReport &report,
                  const std::vector<FileChange> &changes, int changed, const std::string &note) {
    if (report.has_errors()) {
        std::fprintf(stderr, "validation errors block write:\n");
        for (size_t i = 0; i < report.issues.size(); ++i) {
            if (report.issues[i].severity == SEV_ERROR) print_issue(report.issues[i]);
        }
        return 1;
    }
    if (report.has_warnings()) {
        std::printf("warnings (require acknowledgement via --yes):\n");
        for (size_t i = 0; i < report.issues.size(); ++i) {
            if (report.issues[i].severity == SEV_WARNING) print_issue(report.issues[i]);
        }
    }
    if (changes.empty()) {
        std::fprintf(stderr, "no changes to write\n");
        return 1;
    }
    std::printf("plan: %d changed line%s\n", changed, changed == 1 ? "" : "s");
    for (size_t i = 0; i < changes.size(); ++i) {
        print_diff_preview(changes[i].rel_path, changes[i].base_bytes, changes[i].new_bytes);
    }
    if (!note.empty()) std::printf("%s\n", note.c_str());
    return confirm_change(args);
}

int report_written(const Error &e, const TransactionResult &res, const std::string &reload) {
    if (!e.ok()) { print_error(e); return 1; }
    std::printf("written: %d file%s\n", static_cast<int>(res.written.size()),
                res.written.size() == 1 ? "" : "s");
    for (size_t i = 0; i < res.written.size(); ++i) std::printf("  %s\n", res.written[i].c_str());
    std::printf("backup: %s\n%s\n", res.backup_dir.c_str(), reload.c_str());
    return 0;
}

int finish_workspace_change(const Args &args, Adv360Workspace &ws, int work_profile) {
    const int rc = review_change(args, ws.validation(work_profile), ws.plan(work_profile),
                                 ws.changed_line_count(work_profile), "");
    if (rc >= 0) return rc;
    TransactionResult res;
    const Error e = ws.apply(work_profile, platform_timestamp_now(), &res);
    return report_written(e, res, adv360_smartset_descriptor().reload_instruction);
}

int print_backups(const std::vector<std::string> &backups) {
    if (backups.empty()) std::printf("no backups\n");
    for (size_t i = 0; i < backups.size(); ++i) std::printf("%s\n", backups[i].c_str());
    return 0;
}

int legacy_layer(const std::string &s, int *out) {
    const std::string v = ascii_lower(ascii_trim(s));
    if (v.empty() || v == "0" || v == "top" || v == "base") { *out = 0; return 1; }
    if (v == "1" || v == "fn" || v == "keypad" || v == "kp") { *out = 1; return 1; }
    return 0;
}

// --model <legacy id>: Advantage2 / Freestyle / TKO / Savant Elite2 through LegacyWorkspace.
int cmd_legacy(const Args &args, const std::string &cmd) {
    if (!args.has_opt("source")) {
        std::fprintf(stderr, "error: --source DIR is required\n");
        return 2;
    }
    PlatformFileSystem fs;
    LegacyWorkspace ws;
    Error e = LegacyWorkspace::open(&fs, args.opt("source"), app_data_from(args), args.opt("model"),
                                    &ws);
    if (!e.ok()) { print_error(e); return 1; }
    if (cmd == "backups") return print_backups(ws.list_backups());
    int profile = ws.active_profile();
    if (args.has_opt("profile") && (!parse_uint(args.opt("profile"), &profile) ||
                                    profile < ws.first_profile() || profile > ws.last_profile())) {
        std::fprintf(stderr, "error: --profile must be %d..%d for this model\n", ws.first_profile(),
                     ws.last_profile());
        return 2;
    }
    int layer = 0;
    if (args.has_opt("layer") && !legacy_layer(args.opt("layer"), &layer)) {
        std::fprintf(stderr, "error: --layer must be top|fn|keypad (or 0|1)\n");
        return 2;
    }
    e = ws.load_profile(profile);
    if (!e.ok()) { print_error(e); return 1; }
    if (cmd == "validate") {
        ValidationReport r = ws.validation(profile);
        std::printf("%s %s profile %d: errors=%d warnings=%d\n", ws.descriptor().display_name.c_str(),
                    ws.layout_rel_path(profile).c_str(), profile, r.count(SEV_ERROR),
                    r.count(SEV_WARNING));
        for (size_t i = 0; i < r.issues.size(); ++i) print_issue(r.issues[i]);
        return r.has_errors() ? 1 : 0;
    }
    if (cmd == "view") {
        const FamilyDef &f = ws.family();
        const int fl = ws.family_layer(layer);
        std::printf("%s profile %d layer %s\n", ws.descriptor().display_name.c_str(), profile,
                    ws.layer_label(layer).c_str());
        if (args.has_opt("position") && !family_find_key(f, fl, args.opt("position"))) {
            std::fprintf(stderr, "error: unknown position %s\n", args.opt("position").c_str());
            return 2;
        }
        for (int i = 0; i < f.key_count; ++i) {
            const FamilyKeyDef &k = f.keys[i];
            if (k.position[fl][0] == '\0') continue;
            if (args.has_opt("position") && ascii_lower(args.opt("position")) != ascii_lower(k.position[fl])) continue;
            bool custom = false;
            const std::string text = ws.describe_key(profile, layer, k, &custom);
            std::printf("%-10s %s %s\n", k.position[fl], custom ? "custom " : "default",
                        text.c_str());
        }
        return 0;
    }
    std::vector<std::string> tokens;
    if (cmd == "set-remap") {
        e = ws.set_remap(profile, layer, args.opt("position"), args.opt("action"));
    } else if (cmd == "set-taphold") {
        int ms = 0;
        if (!parse_uint(args.opt("ms"), &ms)) { std::fprintf(stderr, "error: --ms N required\n"); return 2; }
        e = ws.set_taphold(profile, layer, args.opt("position"), args.opt("tap"), ms, args.opt("hold"));
    } else if (cmd == "set-macro") {
        if (args.has_opt("cotrigger")) {
            std::fprintf(stderr, "error: --cotrigger is not supported for this model yet\n");
            return 2;
        }
        if (!split_tokens(args.opt("tokens"), &tokens)) { std::fprintf(stderr, "error: --tokens required\n"); return 2; }
        e = ws.set_macro(profile, layer, args.opt("trigger"), tokens);
    } else if (cmd == "disable" && ws.is_pedal_device()) {
        e = ws.set_pedal(args.opt("pedal"), tokens);
    } else if (cmd == "disable") {
        e = ws.set_remap(profile, layer, args.opt("position"), "null"); // official disable
    } else if (cmd == "reset") {
        e = ws.reset_binding(profile, layer, args.opt("position"));
    } else if (cmd == "disable-macro") {
        if (args.has_opt("cotrigger")) {
            std::fprintf(stderr, "error: --cotrigger is not supported for this model yet\n");
            return 2;
        }
        e = ws.reset_macro(profile, layer, args.opt("trigger"));
    } else if (cmd == "set-pedal") {
        if (!split_tokens(args.opt("tokens"), &tokens)) {
            std::fprintf(stderr, "error: --tokens required (use disable --pedal P to clear a pedal)\n");
            return 2;
        }
        e = ws.set_pedal(args.opt("pedal"), tokens);
    } else if (cmd == "restore") {
        if (!args.has_opt("backup")) { std::fprintf(stderr, "error: --backup is required\n"); return 2; }
        e = ws.restore_backup(profile, args.opt("backup"));
    } else {
        std::fprintf(stderr, "error: %s is not available with --model %s\n", cmd.c_str(),
                     args.opt("model").c_str());
        return 2;
    }
    if (!e.ok()) { print_error(e); return 1; }

    const int rc = review_change(args, ws.validation(profile), ws.plan(profile),
                                 ws.changed_line_count(profile),
                                 "note: " + ws.descriptor().display_name + " file format from the "
                                 "official SmartSet app; not yet tested on this hardware by the "
                                 "community.");
    if (rc >= 0) return rc;
    TransactionResult res;
    e = ws.apply(profile, platform_timestamp_now(), &res);
    return report_written(e, res, ws.descriptor().reload_instruction);
}

int cmd_presets() {
    size_t count = 0;
    const Adv360PresetDef *presets = adv360_presets(&count);
    for (size_t i = 0; i < count; ++i) {
        std::printf("%s\t%s\t%s\n", presets[i].id, presets[i].label, presets[i].description);
    }
    return 0;
}

int cmd_preset(const Args &args) {
    std::string source;
    if (!require_source(args, &source)) return 2;
    int profile = 0;
    if (!require_profile(args, &profile)) return 2;
    if (!args.has_opt("id")) {
        std::fprintf(stderr, "error: --id is required\n");
        return 2;
    }
    PlatformFileSystem fs;
    Adv360Workspace ws;
    Error e = Adv360Workspace::open(&fs, source, app_data_from(args), &ws);
    if (!e.ok()) { print_error(e); return 1; }
    e = ws.apply_preset(profile, args.opt("id"));
    if (!e.ok()) { print_error(e); return 1; }
    return finish_workspace_change(args, ws, profile);
}

int cmd_backups(const Args &args) {
    std::string source;
    if (!require_source(args, &source)) return 2;
    PlatformFileSystem fs;
    Adv360Workspace ws;
    Error e = Adv360Workspace::open(&fs, source, app_data_from(args), &ws);
    if (!e.ok()) { print_error(e); return 1; }
    return print_backups(ws.list_backups());
}

int cmd_restore(const Args &args) {
    std::string source;
    if (!require_source(args, &source)) return 2;
    int profile = 0;
    if (!require_profile(args, &profile)) return 2;
    if (!args.has_opt("backup")) {
        std::fprintf(stderr, "error: --backup is required\n");
        return 2;
    }
    PlatformFileSystem fs;
    Adv360Workspace ws;
    Error e = Adv360Workspace::open(&fs, source, app_data_from(args), &ws);
    if (!e.ok()) { print_error(e); return 1; }
    e = ws.restore_backup(profile, args.opt("backup"));
    if (!e.ok()) { print_error(e); return 1; }
    return finish_workspace_change(args, ws, profile);
}

int cmd_export(const Args &args) {
    std::string source;
    if (!require_source(args, &source)) return 2;
    int profile = 0;
    if (!require_profile(args, &profile)) return 2;
    if (!args.has_opt("dest")) {
        std::fprintf(stderr, "error: --dest is required\n");
        return 2;
    }
    PlatformFileSystem fs;
    Adv360Workspace ws;
    Error e = Adv360Workspace::open(&fs, source, app_data_from(args), &ws);
    if (!e.ok()) { print_error(e); return 1; }
    e = ws.load_profile(profile);
    if (!e.ok()) { print_error(e); return 1; }
    e = ws.export_snapshot(profile, args.opt("dest"));
    if (!e.ok()) { print_error(e); return 1; }
    std::printf("exported profile %d to %s\n", profile, args.opt("dest").c_str());
    return 0;
}

int cmd_import(const Args &args) {
    std::string source;
    if (!require_source(args, &source)) return 2;
    int profile = 0;
    if (!require_profile(args, &profile)) return 2;
    if (!args.has_opt("from")) {
        std::fprintf(stderr, "error: --from is required\n");
        return 2;
    }
    PlatformFileSystem fs;
    Adv360Workspace ws;
    Error e = Adv360Workspace::open(&fs, source, app_data_from(args), &ws);
    if (!e.ok()) { print_error(e); return 1; }
    e = ws.import_snapshot(profile, args.opt("from"));
    if (!e.ok()) { print_error(e); return 1; }
    return finish_workspace_change(args, ws, profile);
}

int cmd_eject(const Args &args) {
    std::string source;
    if (!require_source(args, &source)) return 2;
    if (!args.has_flag("yes")) {
        std::fprintf(stderr, "error: eject is explicit; re-run with --yes\n");
        return 2;
    }
    Error e = platform_eject_volume(source);
    if (!e.ok()) { print_error(e); return 1; }
    std::printf("ejected %s\n", source.c_str());
    return 0;
}

int cmd_unlock(const Args &args) {
    PlatformFileSystem fs;
    const std::string app = app_data_from(args);
    JournalInfo info;
    Error e = inspect_transaction_state(&fs, app, &info);
    if (!e.ok()) { print_error(e); return 1; }
    std::printf("lock: %s\nlast phase: %s\nbackup: %s\n", info.lock_present ? "present" : "none",
                info.phase.empty() ? "-" : info.phase.c_str(),
                info.backup_dir.empty() ? "-" : info.backup_dir.c_str());
    if (!info.lock_present) return 0;
    if (info.interrupted()) {
        std::printf("a write was interrupted: inspect the device and restore the backup above "
                    "(kscfg-cli restore) if a file is incomplete\n");
    }
    if (!args.has_flag("yes")) {
        std::printf("re-run with --yes to clear the lock\n");
        return 2;
    }
    e = clear_write_lock(&fs, app);
    if (!e.ok()) { print_error(e); return 1; }
    std::printf("lock cleared\n");
    return 0;
}

int cmd_zmk_ports() {
    std::vector<std::string> ports = platform_list_serial_ports();
    if (ports.empty()) std::printf("no USB serial (CDC ACM) devices found\n");
    for (size_t i = 0; i < ports.size(); ++i) std::printf("%s\n", ports[i].c_str());
    std::vector<BleDevice> ble;
    const Error e = platform_list_ble_devices(&ble);
    if (!e.ok()) std::printf("Bluetooth: %s\n", e.message.c_str());
    else if (ble.empty()) std::printf("no connected Bluetooth keyboard with ZMK Studio found\n");
    for (size_t i = 0; i < ble.size(); ++i) {
        std::printf("ble:%s\t%s\n", ble[i].id.c_str(), printable(ble[i].name).c_str());
    }
    return 0;
}

// One open connection to a ZMK Studio keyboard, over USB or Bluetooth.
class ZmkLink {
public:
    ZmkLink() : rpc_(0) {}
    ~ZmkLink() { delete rpc_; }
    // Returns the exit code, 0 when open.
    int open(const Args &args) {
        if (!args.has_opt("device")) {
            std::fprintf(stderr, "error: --device PATH or ble:ID is required (see zmk-ports)\n");
            return 2;
        }
        const std::string device = args.opt("device");
        const bool use_ble = device.compare(0, 4, "ble:") == 0;
        const Error e = use_ble ? ble_.open(device.substr(4)) : serial_.open(device);
        if (!e.ok()) { print_error(e); return 1; }
        rpc_ = new ZmkRpc(use_ble ? static_cast<ZmkTransport *>(&ble_) : &serial_);
        return 0;
    }
    ZmkRpc &rpc() { return *rpc_; }

private:
    ZmkLink(const ZmkLink &);
    ZmkLink &operator=(const ZmkLink &);
    PlatformSerialTransport serial_;
    BleTransport ble_;
    ZmkRpc *rpc_;
};

int cmd_zmk_info(const Args &args) {
    ZmkLink link;
    const int failed = link.open(args);
    if (failed) return failed;
    ZmkRpc &rpc = link.rpc();
    ZmkDeviceInfo info;
    Error e = rpc.get_device_info(&info);
    if (!e.ok()) { print_error(e); return 1; }
    std::printf("zmk_name: %s\n", info.name.c_str());
    std::printf("zmk_serial: %s\n", info.serial.c_str());
    ZmkKeymap keymap;
    e = rpc.get_keymap(&keymap);
    if (!e.ok()) { print_error(e); return 1; }
    std::printf("layers: %d available=%u max_layer_name=%u\n",
                static_cast<int>(keymap.layers.size()), keymap.available_layers,
                keymap.max_layer_name_length);
    for (size_t i = 0; i < keymap.layers.size(); ++i) {
        std::printf("layer %u %s bindings=%d\n", keymap.layers[i].id,
                    keymap.layers[i].name.c_str(),
                    static_cast<int>(keymap.layers[i].bindings.size()));
    }
    return 0;
}

int cmd_zmk_behaviors(const Args &args) {
    ZmkLink link;
    const int failed = link.open(args);
    if (failed) return failed;
    std::vector<ZmkBehavior> behaviors;
    const Error e = link.rpc().get_behaviors(&behaviors);
    if (!e.ok()) { print_error(e); return 1; }
    for (size_t i = 0; i < behaviors.size(); ++i) {
        std::printf("%u\t%s\n", behaviors[i].id, printable(behaviors[i].name).c_str());
        const std::vector<std::string> params = zmk_describe_parameters(behaviors[i]);
        for (size_t p = 0; p < params.size(); ++p) std::printf("\t  %s\n", params[p].c_str());
    }
    return 0;
}

int cmd_zmk_keymap(const Args &args) {
    ZmkLink link;
    const int failed = link.open(args);
    if (failed) return failed;
    ZmkKeymap keymap;
    std::vector<ZmkBehavior> behaviors;
    Error e = link.rpc().get_keymap(&keymap);
    if (e.ok()) e = link.rpc().get_behaviors(&behaviors);
    size_t only = keymap.layers.size();
    if (e.ok() && args.has_opt("layer")) e = zmk_find_layer(keymap, args.opt("layer"), &only);
    if (!e.ok()) { print_error(e); return 1; }
    for (size_t l = 0; l < keymap.layers.size(); ++l) {
        if (only < keymap.layers.size() && l != only) continue;
        const ZmkLayer &layer = keymap.layers[l];
        std::printf("layer %u %s\n", layer.id, printable(layer.name).c_str());
        for (size_t i = 0; i < layer.bindings.size(); ++i) {
            std::printf("  %d\t%s\n", static_cast<int>(i),
                        zmk_describe_binding(layer.bindings[i], behaviors, keymap).c_str());
        }
    }
    return 0;
}

int cmd_zmk_set(const Args &args) {
    int position = 0;
    if (!args.has_opt("layer") || !parse_uint(args.opt("position"), &position) ||
        args.has_opt("action") == args.has_opt("behavior") ||
        (args.has_opt("action") && (args.has_opt("param1") || args.has_opt("param2")))) {
        std::fprintf(stderr, "error: zmk-set needs --layer, --position N and either --action KEY or --behavior NAME "
                             "[--param1 V] [--param2 V]\n");
        return 2;
    }
    ZmkLink link;
    const int failed = link.open(args);
    if (failed) return failed;
    ZmkKeymap keymap;
    std::vector<ZmkBehavior> behaviors;
    size_t l = 0;
    ZmkBinding binding;
    Error e = link.rpc().get_keymap(&keymap);
    if (e.ok()) e = link.rpc().get_behaviors(&behaviors);
    if (e.ok()) e = zmk_find_layer(keymap, args.opt("layer"), &l);
    if (e.ok() && static_cast<size_t>(position) >= keymap.layers[l].bindings.size()) {
        e = make_error(ERR_VALIDATION, "layer has no such key position", 0, args.opt("position"));
    }
    if (e.ok()) {
        e = args.has_opt("action")
                ? zmk_make_binding(behaviors, keymap, "Key Press", args.opt("action"), "", &binding)
                : zmk_make_binding(behaviors, keymap, args.opt("behavior"), args.opt("param1"), args.opt("param2"),
                                   &binding);
    }
    if (!e.ok()) { print_error(e); return 1; }
    const ZmkBinding old = keymap.layers[l].bindings[static_cast<size_t>(position)];
    std::printf("layer %u %s, key %d\n- %s\n+ %s\n", keymap.layers[l].id, printable(keymap.layers[l].name).c_str(),
                position, zmk_describe_binding(old, behaviors, keymap).c_str(),
                zmk_describe_binding(binding, behaviors, keymap).c_str());
    if (zmk_same_binding(old, binding)) {
        std::printf("no changes\n");
        return 0;
    }
    bool unsaved = false;
    e = link.rpc().check_unsaved_changes(&unsaved);
    if (!e.ok()) { print_error(e); return 1; }
    if (unsaved) std::printf("note: %s\n", kZmkUnsavedNote);
    const int rc = confirm_change(args);
    if (rc >= 0) return rc;
    e = zmk_write_binding(&link.rpc(), keymap.layers[l].id, position, old, binding);
    if (!e.ok()) { print_error(e); return 1; }
    std::printf("saved in the keyboard and read back\n");
    return 0;
}

} // namespace

int main(int argc, char **argv) {
    std::vector<std::string> raw;
    for (int i = 1; i < argc; ++i) raw.push_back(std::string(argv[i]));
    Args args;
    std::string parse_err;
    if (!parse_args(raw, &args, &parse_err)) {
        std::fprintf(stderr, "error: %s\n", parse_err.c_str());
        return 2;
    }
    if (args.positional.empty() || args.positional[0] == "help" || args.has_flag("help")) {
        print_usage();
        return 0;
    }
    const std::string cmd = args.positional[0];
    if (args.has_flag("dry-run") && !is_edit_command(cmd)) {
        std::fprintf(stderr, "error: %s does not support --dry-run\n", cmd.c_str());
        return 2;
    }
    if (args.has_flag("read-only") && (is_edit_command(cmd) || cmd == "eject" || cmd == "unlock")) {
        std::fprintf(stderr, "error: --read-only forbids mutating command %s\n", cmd.c_str());
        return 2;
    }
    if (args.has_opt("model")) {
        const DeviceDescriptor *d = find_descriptor_by_id(args.opt("model"));
        if (!d) {
            std::fprintf(stderr, "error: unknown --model %s\n", args.opt("model").c_str());
            return 2;
        }
        if (d->dialect != "adv360") return cmd_legacy(args, cmd);
    }
    if (cmd == "set-pedal") {
        std::fprintf(stderr, "error: set-pedal needs --model savant-elite2\n");
        return 2;
    }
    if (cmd == "devices") return cmd_devices();
    if (cmd == "inspect") return cmd_inspect(args);
    if (cmd == "view") return cmd_view(args);
    if (cmd == "validate") return cmd_validate(args);
    if (cmd == "presets") return cmd_presets();
    if (cmd == "preset") return cmd_preset(args);
    if (cmd == "backups") return cmd_backups(args);
    if (cmd == "restore") return cmd_restore(args);
    if (cmd == "export") return cmd_export(args);
    if (cmd == "import") return cmd_import(args);
    if (cmd == "eject") return cmd_eject(args);
    if (cmd == "unlock") return cmd_unlock(args);
    if (cmd == "zmk-ports") return cmd_zmk_ports();
    if (cmd == "zmk-info") return cmd_zmk_info(args);
    if (cmd == "zmk-keymap") return cmd_zmk_keymap(args);
    if (cmd == "zmk-behaviors") return cmd_zmk_behaviors(args);
    if (cmd == "zmk-set") return cmd_zmk_set(args);
    if (cmd == "set-remap" || cmd == "set-taphold" || cmd == "set-macro" ||
        cmd == "disable" || cmd == "disable-macro" || cmd == "set-led") {
        return cmd_edit(args);
    }
    if (cmd == "set-setting") {
        std::fprintf(stderr, "error: settings.txt is read-only (official app never writes it); use the "
                             "keyboard: SmartSet + 1-9 profile, SmartSet + Right Ctrl + L lock\n");
        return 1;
    }
    std::fprintf(stderr, "error: unknown command %s (try --help)\n", cmd.c_str());
    return 2;
}
