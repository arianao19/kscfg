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

bool parse_args(const std::vector<std::string> &argv, Args *out, std::string *err) {
    static const char *kFlags[] = {"yes", "dry-run", "help", "all", "read-only", NULL};
    for (size_t i = 0; i < argv.size(); ++i) {
        const std::string &a = argv[i];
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
            bool is_flag = false;
            for (size_t k = 0; kFlags[k] != 0; ++k) {
                if (name == kFlags[k]) is_flag = true;
            }
            if (is_flag) {
                if (!value.empty()) {
                    *err = "flag --" + name + " does not take a value";
                    return false;
                }
                out->flags.push_back(name);
            } else {
                if (eq == std::string::npos) {
                    if (i + 1 >= argv.size()) {
                        *err = "option --" + name + " requires a value";
                        return false;
                    }
                    value = argv[++i];
                }
                out->opts[name] = value;
            }
        } else {
            out->positional.push_back(a);
        }
    }
    return true;
}

bool parse_int(const std::string &s, int *out) {
    if (s.empty()) return false;
    int v = 0;
    for (size_t i = 0; i < s.size(); ++i) {
        if (s[i] < '0' || s[i] > '9') return false;
        if (v > 100000) return false;
        v = v * 10 + (s[i] - '0');
    }
    *out = v;
    return true;
}

std::string trim(const std::string &s) {
    size_t a = 0;
    size_t b = s.size();
    while (a < b && (s[a] == ' ' || s[a] == '\t' || s[a] == '\r' || s[a] == '\n')) ++a;
    while (b > a && (s[b - 1] == ' ' || s[b - 1] == '\t' || s[b - 1] == '\r' ||
                     s[b - 1] == '\n')) --b;
    return s.substr(a, b - a);
}

bool split_tokens(const std::string &spec, std::vector<std::string> *out) {
    out->clear();
    size_t i = 0;
    while (i < spec.size()) {
        while (i < spec.size() && (spec[i] == ',' || spec[i] == ' ' || spec[i] == '\t')) ++i;
        if (spec.compare(i, 3, "{ }") == 0) { // official press/release marker
            out->push_back(" ");
            i += 3;
            continue;
        }
        size_t start = i;
        while (i < spec.size() && spec[i] != ',' && spec[i] != ' ' && spec[i] != '\t') ++i;
        if (i > start) {
            std::string tok = spec.substr(start, i - start);
            if (tok.size() >= 2 && tok[0] == '{' && tok[tok.size() - 1] == '}') {
                tok = tok.substr(1, tok.size() - 2);
            }
            if (tok.empty()) return false;
            out->push_back(tok);
        }
    }
    return !out->empty();
}

bool parse_rgb(const std::string &spec, int *r, int *g, int *b) {
    size_t c1 = spec.find(',');
    if (c1 == std::string::npos) return false;
    size_t c2 = spec.find(',', c1 + 1);
    if (c2 == std::string::npos) return false;
    if (spec.find(',', c2 + 1) != std::string::npos) return false;
    int rv = 0, gv = 0, bv = 0;
    if (!parse_int(trim(spec.substr(0, c1)), &rv)) return false;
    if (!parse_int(trim(spec.substr(c1 + 1, c2 - c1 - 1)), &gv)) return false;
    if (!parse_int(trim(spec.substr(c2 + 1)), &bv)) return false;
    if (rv > 255 || gv > 255 || bv > 255) return false;
    *r = rv;
    *g = gv;
    *b = bv;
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
        "  kscfg-cli zmk-info --device PATH\n"
        "  kscfg-cli set-led --source DIR --profile N --indicator 1..6 --func F [--rgb R,G,B] [--yes|--dry-run]\n"
        "  kscfg-cli set-setting ...   (refused: settings.txt is read-only, as in the official app)\n"
        "\n"
        "Other SmartSet models: add --model advantage2|freestyle-pro|freestyle-edge|\n"
        "freestyle-edge-rgb|tko|savant-elite2 to validate, view, set-remap, set-taphold,\n"
        "set-macro, disable (remap to null), reset (back to default), disable-macro (removes the\n"
        "macro) (--layer top|fn|keypad or 0|1; --profile defaults to\n"
        "the active one). Savant Elite2: kscfg-cli set-pedal --model savant-elite2 --source DIR\n"
        "--pedal lpedal|mpedal|rpedal|jack1..4 --tokens a,b [--yes|--dry-run]. Only the layout\n"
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
    if (!args.has_opt("profile") || !parse_int(args.opt("profile"), profile) ||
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
    for (int p = first; p <= last; ++p) {
        Error pe = ws.load_profile(p);
        if (!pe.ok()) {
            if (pe.code == ERR_NOT_FOUND) continue;
            print_error(pe);
            ++total_errors;
            continue;
        }
        ValidationReport r = ws.validation(p);
        if (r.issues.empty()) {
            std::printf("profile %d: OK\n", p);
        } else {
            std::printf("profile %d:\n", p);
            for (size_t i = 0; i < r.issues.size(); ++i) print_issue(r.issues[i]);
            total_errors += r.count(SEV_ERROR);
        }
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
            std::printf("- %s\n", d[i].text.c_str());
        } else if (d[i].kind == DiffLine::INSERT_LINE) {
            std::printf("+ %s\n", d[i].text.c_str());
        }
    }
}

int finish_workspace_change(const Args &args, Adv360Workspace &ws, PlatformFileSystem &fs,
                            int work_profile);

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
                !args.has_opt("hold") || !parse_int(args.opt("ms"), &ms)) {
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
        if (!args.has_opt("indicator") || !parse_int(args.opt("indicator"), &indicator) ||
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
        if (!has_rgb && func != "batt" && func != "null" && func != "game") {
            std::fprintf(stderr, "error: --rgb is required for this LED function\n");
            return 2;
        }
        e = ws.set_led(profile, indicator - 1, func, has_rgb, r, g, b);
    } else if (cmd == "set-setting") {
        if (!args.has_opt("key") || !args.has_opt("value")) {
            std::fprintf(stderr, "error: --key and --value are required\n");
            return 2;
        }
        e = ws.patch_setting(args.opt("key"), args.opt("value"));
    } else {
        std::fprintf(stderr, "error: unknown edit command %s\n", cmd.c_str());
        return 2;
    }

    if (!e.ok()) {
        print_error(e);
        return 1;
    }

    const int work_profile = (cmd == "set-setting") ? 0 : profile;
    return finish_workspace_change(args, ws, fs, work_profile);
}

int finish_workspace_change(const Args &args, Adv360Workspace &ws, PlatformFileSystem &fs,
                            int work_profile) {
    ValidationReport report = ws.validation(work_profile);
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

    std::vector<FileChange> changes = ws.plan(work_profile);
    if (changes.empty()) {
        std::fprintf(stderr, "no changes to write\n");
        return 1;
    }
    const int changed = ws.changed_line_count(work_profile);
    std::printf("plan: %d changed line%s\n", changed, changed == 1 ? "" : "s");
    for (size_t i = 0; i < changes.size(); ++i) {
        std::string old_bytes;
        Error re = fs.read_file(ws.device_root() + "/" + changes[i].rel_path, &old_bytes);
        if (!re.ok()) old_bytes.clear();
        print_diff_preview(changes[i].rel_path, old_bytes, changes[i].new_bytes);
    }

    if (args.has_flag("dry-run")) return 0;

    bool confirmed = args.has_flag("yes");
    if (!confirmed) {
        if (platform_stdin_is_tty()) {
            std::printf("Apply these changes? [y/N] ");
            std::fflush(stdout);
            char line[32];
            if (!std::fgets(line, sizeof(line), stdin) ||
                (line[0] != 'y' && line[0] != 'Y')) {
                std::printf("cancelled; nothing written\n");
                return 1;
            }
            confirmed = true;
        } else {
            std::fprintf(stderr, "error: confirmation required; re-run with --yes\n");
            return 2;
        }
    }
    if (!confirmed) return 2;

    TransactionResult res;
    Error e = ws.apply(work_profile, platform_timestamp_now(), &res);
    if (!e.ok()) {
        print_error(e);
        return 1;
    }
    std::printf("written: %d file%s\n", static_cast<int>(res.written.size()),
                res.written.size() == 1 ? "" : "s");
    for (size_t i = 0; i < res.written.size(); ++i) {
        std::printf("  %s\n", res.written[i].c_str());
    }
    std::printf("backup: %s\n", res.backup_dir.c_str());
    std::printf("%s\n", adv360_smartset_descriptor().reload_instruction.c_str());
    return 0;
}


int legacy_layer(const std::string &s, int *out) {
    const std::string v = ascii_lower(trim(s));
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
    const std::string app = args.has_opt("app-data") ? args.opt("app-data")
                                                     : platform_app_data_dir("kscfg");
    LegacyWorkspace ws;
    Error e = LegacyWorkspace::open(&fs, args.opt("source"), app, args.opt("model"), &ws);
    if (!e.ok()) { print_error(e); return 1; }
    int profile = ws.active_profile();
    if (args.has_opt("profile") && (!parse_int(args.opt("profile"), &profile) ||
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
        if (!parse_int(args.opt("ms"), &ms)) { std::fprintf(stderr, "error: --ms N required\n"); return 2; }
        e = ws.set_taphold(profile, layer, args.opt("position"), args.opt("tap"), ms, args.opt("hold"));
    } else if (cmd == "set-macro") {
        if (args.has_opt("cotrigger")) {
            std::fprintf(stderr, "error: --cotrigger is not supported for this model yet\n");
            return 2;
        }
        if (!split_tokens(args.opt("tokens"), &tokens)) { std::fprintf(stderr, "error: --tokens required\n"); return 2; }
        e = ws.set_macro(profile, layer, args.opt("trigger"), tokens);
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
        if (args.has_opt("tokens") && !split_tokens(args.opt("tokens"), &tokens)) {
            std::fprintf(stderr, "error: invalid --tokens\n");
            return 2;
        }
        e = ws.set_pedal(args.opt("pedal"), tokens);
    } else {
        std::fprintf(stderr, "error: %s is not available with --model %s\n", cmd.c_str(),
                     args.opt("model").c_str());
        return 2;
    }
    if (!e.ok()) { print_error(e); return 1; }

    ValidationReport report = ws.validation(profile);
    if (report.has_errors()) {
        std::fprintf(stderr, "validation errors block write:\n");
        for (size_t i = 0; i < report.issues.size(); ++i) {
            if (report.issues[i].severity == SEV_ERROR) print_issue(report.issues[i]);
        }
        return 1;
    }
    for (size_t i = 0; i < report.issues.size(); ++i) {
        if (report.issues[i].severity == SEV_WARNING) print_issue(report.issues[i]);
    }
    std::vector<FileChange> changes = ws.plan(profile);
    if (changes.empty()) { std::fprintf(stderr, "no changes to write\n"); return 1; }
    const int changed = ws.changed_line_count(profile);
    std::printf("plan: %d changed line%s\n", changed, changed == 1 ? "" : "s");
    print_diff_preview(changes[0].rel_path, ws.layout_session(profile).base(), changes[0].new_bytes);
    std::printf("note: %s file format from the official SmartSet app; not yet tested on this "
                "hardware by the community.\n", ws.descriptor().display_name.c_str());
    if (args.has_flag("dry-run")) return 0;
    if (!args.has_flag("yes")) {
        std::fprintf(stderr, "error: confirmation required; re-run with --yes\n");
        return 2;
    }
    TransactionResult res;
    e = ws.apply(profile, platform_timestamp_now(), &res);
    if (!e.ok()) { print_error(e); return 1; }
    std::printf("written: %s\nbackup: %s\n%s\n", changes[0].rel_path.c_str(), res.backup_dir.c_str(),
                ws.descriptor().reload_instruction.c_str());
    return 0;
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
    return finish_workspace_change(args, ws, fs, profile);
}

int cmd_backups(const Args &args) {
    std::string source;
    if (!require_source(args, &source)) return 2;
    PlatformFileSystem fs;
    Adv360Workspace ws;
    Error e = Adv360Workspace::open(&fs, source, app_data_from(args), &ws);
    if (!e.ok()) { print_error(e); return 1; }
    std::vector<std::string> backups = ws.list_backups();
    if (backups.empty()) {
        std::printf("no backups\n");
        return 0;
    }
    for (size_t i = 0; i < backups.size(); ++i) std::printf("%s\n", backups[i].c_str());
    return 0;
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
    return finish_workspace_change(args, ws, fs, profile);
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
    return finish_workspace_change(args, ws, fs, profile);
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
    if (ports.empty()) {
        std::printf("no USB serial (CDC ACM) devices found\n");
        return 0;
    }
    for (size_t i = 0; i < ports.size(); ++i) std::printf("%s\n", ports[i].c_str());
    return 0;
}

int cmd_zmk_info(const Args &args) {
    if (!args.has_opt("device")) {
        std::fprintf(stderr, "error: --device PATH is required (read-only ZMK Studio query)\n");
        return 2;
    }
    PlatformSerialTransport transport;
    Error e = transport.open(args.opt("device"));
    if (!e.ok()) { print_error(e); return 1; }
    ZmkRpc rpc(&transport);
    ZmkDeviceInfo info;
    e = rpc.get_device_info(&info);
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
    std::printf("BLE: %s\n", zmk_ble_available_platform() ? "available" :
                zmk_ble_unavailable_reason().c_str());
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
    if (args.has_flag("read-only") &&
        (cmd == "set-remap" || cmd == "set-taphold" || cmd == "set-macro" ||
         cmd == "disable" || cmd == "disable-macro" || cmd == "set-led" ||
         cmd == "set-setting" || cmd == "preset" || cmd == "restore" ||
         cmd == "import" || cmd == "eject" || cmd == "unlock" || cmd == "set-pedal" ||
         cmd == "reset")) {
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
    if (cmd == "set-remap" || cmd == "set-taphold" || cmd == "set-macro" ||
        cmd == "disable" || cmd == "disable-macro" || cmd == "set-led" ||
        cmd == "set-setting") {
        return cmd_edit(args);
    }
    std::fprintf(stderr, "error: unknown command %s (try --help)\n", cmd.c_str());
    return 2;
}
