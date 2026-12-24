// SPDX-License-Identifier: GPL-3.0-or-later
#include "legacy_workspace.h"

#include <algorithm>

#include "adv360_catalog.h"
#include "adv360_layout.h"
#include "device_registry.h"

namespace kinesis {

namespace {

const int kMaxProfiles = 9;

std::string strip_trailing_slashes(const std::string &p) {
    std::string out = p;
    while (out.size() > 1 && out[out.size() - 1] == '/') out.erase(out.size() - 1);
    return out;
}

// "layout3.txt" -> 3, else 0.
int profile_from_file(const std::string &name) {
    const std::string n = ascii_lower(ascii_trim(name));
    if (n.size() == 11 && n.compare(0, 6, "layout") == 0 && n.compare(7, 4, ".txt") == 0 &&
        n[6] >= '1' && n[6] <= '9') {
        return n[6] - '0';
    }
    return 0;
}

Error no_cotrigger() {
    return make_error(ERR_UNSUPPORTED, "co-triggers are not supported for this model yet");
}

} // namespace

LegacyWorkspace::LegacyWorkspace()
    : desc_(0), family_(0), dvorak_(false), active_profile_(1) {}

Error LegacyWorkspace::open(FileSystem *fs, const std::string &device_root,
                            const std::string &app_data_dir, const std::string &descriptor_id,
                            LegacyWorkspace *out) {
    if (!fs || !out) return make_error(ERR_INVALID_ARGUMENT, "filesystem and output are required");
    if (device_root.empty() || app_data_dir.empty()) {
        return make_error(ERR_INVALID_ARGUMENT, "device root and app data dir are required");
    }
    const DeviceDescriptor *d = find_descriptor_by_id(descriptor_id);
    if (!d || d->dialect == "adv360") {
        return make_error(ERR_INVALID_ARGUMENT, "not a legacy SmartSet model", 0, descriptor_id);
    }
    const FamilyDef *f = find_family(d->id);
    if (!f) return make_error(ERR_INTERNAL, "no official layout data for model", 0, d->id);

    LegacyWorkspace ws;
    ws.fs_ = fs;
    ws.desc_ = d;
    ws.family_ = f;
    ws.root_ = strip_trailing_slashes(device_root);
    ws.app_ = strip_trailing_slashes(app_data_dir);
    bool exists = false;
    bool is_dir = false;
    Error e = fs->stat(ws.root_, &exists, &is_dir);
    if (!e.ok()) return e;
    if (!exists || !is_dir) return make_error(ERR_NOT_FOUND, "device folder does not exist", 0, ws.root_);

    const std::string settings_path =
        join_path(join_path(ws.root_, d->settings_folder), d->settings_file);
    std::string sbytes;
    bool sexists = false;
    e = read_if_exists(fs, settings_path, &sbytes, &sexists);
    if (!e.ok()) return e;
    if (!sexists && d->id == "savant-elite2") {
        std::string pbytes;
        e = read_if_exists(fs, join_path(join_path(ws.root_, d->layout_folder), "pedals.txt"),
                           &pbytes, &sexists);
        if (!e.ok()) return e;
    }
    if (!sexists) {
        // Model chosen by hand on the wrong v-Drive (e.g. a Freestyle on an Advantage 360 folder).
        return make_error(ERR_NOT_FOUND,
                          "model file missing: this folder is not a v-Drive for " +
                              d->display_name,
                          0, settings_path);
    }
    std::string startup;
    LegacySettings::parse(sbytes).get("startup_file", &startup);
    startup = ascii_trim(startup);
    if (d->id == "advantage2") {
        // LoadStateSettings lowercases startup_file; the layout loader then requires "qwerty"
        // (checked first) or "dvorak" in the name and refuses anything else
        // (u_file_service.pas LoadStateSettings, u_form_main_adv2.pas LoadLayout).
        startup = ascii_lower(startup);
        if (startup.empty()) {
            return make_error(ERR_VALIDATION, "active/state.txt has no startup_file", 0, settings_path);
        }
        if (!TransactionEngine::is_safe_path_component(startup)) {
            return make_error(ERR_VALIDATION, "unsafe startup_file in state.txt", 0, startup);
        }
        if (startup.find("qwerty") != std::string::npos) {
            ws.dvorak_ = false;
        } else if (startup.find("dvorak") != std::string::npos) {
            ws.dvorak_ = true;
        } else {
            return make_error(ERR_VALIDATION,
                              "startup_file in state.txt is not a qwerty or dvorak layout file", 0,
                              startup);
        }
        ws.adv2_file_ = startup;
    } else if (!ws.is_pedal_device()) {
        const int p = profile_from_file(startup);
        if (p > 0) ws.active_profile_ = p;
    }
    ws.profiles_.assign(static_cast<size_t>(kMaxProfiles + 1), ProfileState());
    *out = ws;
    return Error();
}

bool LegacyWorkspace::is_pedal_device() const { return desc_->id == "savant-elite2"; }
int LegacyWorkspace::first_profile() const { return 1; }
int LegacyWorkspace::last_profile() const {
    return (is_pedal_device() || desc_->id == "advantage2") ? 1 : desc_->last_programmable_profile;
}
int LegacyWorkspace::layer_count() const { return is_pedal_device() ? 1 : 2; }
int LegacyWorkspace::family_layer(int layer) const { return (dvorak_ ? 2 : 0) + layer; }
std::string LegacyWorkspace::layer_label(int layer) const {
    if (layer < 0 || layer >= layer_count()) return std::string();
    return family_->layer_labels[family_layer(layer)];
}

std::string LegacyWorkspace::layout_rel_path(int profile) const {
    if (is_pedal_device()) return "active/pedals.txt";
    if (desc_->id == "advantage2") return "active/" + adv2_file_;
    return desc_->layout_folder + "/" + desc_->layout_file_prefix + format_uint(profile) + ".txt";
}

std::string LegacyWorkspace::read_only_note() const {
    if (is_pedal_device()) return "Only active/pedals.txt is written.";
    if (desc_->id == "advantage2") {
        return "Only the active layout file is written; state.txt is read-only "
               "(switch QWERTY/Dvorak on the keyboard).";
    }
    return "Only layouts/layoutN.txt is written; settings and lighting files are read-only "
           "(load profiles with the keyboard's SmartSet shortcuts).";
}

LegacyWorkspace::ProfileState *LegacyWorkspace::state(int profile) {
    if (profile < first_profile() || profile > last_profile()) return 0;
    return &profiles_[static_cast<size_t>(profile)];
}
const LegacyWorkspace::ProfileState *LegacyWorkspace::state(int profile) const {
    if (profile < first_profile() || profile > last_profile()) return 0;
    return &profiles_[static_cast<size_t>(profile)];
}

void LegacyWorkspace::reparse(ProfileState *st, const std::string &bytes) const {
    if (is_pedal_device()) {
        st->pedals = Se2PedalsFile::parse(bytes);
    } else {
        const LegacyDialect dialect =
            desc_->id == "advantage2" ? LEGACY_DIALECT_ADV2 : LEGACY_DIALECT_FS;
        st->layout = LegacyLayout::parse(bytes, dialect, family_, family_layer(0));
    }
}

Error LegacyWorkspace::load_profile(int profile) {
    ProfileState *st = state(profile);
    if (!st) return make_error(ERR_INVALID_ARGUMENT, "profile out of range for this model");
    if (st->loaded) return Error();
    const std::string path = join_path(root_, layout_rel_path(profile));
    std::string bytes;
    bool exists = false;
    Error e = read_if_exists(fs_, path, &bytes, &exists);
    if (!e.ok()) return e;
    // A missing profile file is a valid empty layout (the official app creates it on save).
    st->exists = exists;
    st->session.load(bytes);
    reparse(st, bytes);
    st->loaded = true;
    return Error();
}

bool LegacyWorkspace::layout_exists(int profile) const {
    const ProfileState *st = state(profile);
    return st && st->exists;
}
const LegacyLayout &LegacyWorkspace::layout(int profile) const { return state(profile)->layout; }
const Se2PedalsFile &LegacyWorkspace::pedals() const { return state(1)->pedals; }
const EditSession &LegacyWorkspace::layout_session(int profile) const {
    return state(profile)->session;
}

std::vector<std::string> LegacyWorkspace::positions(int layer) const {
    const int fl = family_layer(layer);
    std::vector<std::string> out;
    for (int i = 0; i < family_->key_count; ++i) {
        const FamilyKeyDef &k = family_->keys[i];
        if ((k.editable_mask & (1u << fl)) && k.position[fl][0] != '\0') out.push_back(k.position[fl]);
    }
    return out;
}

std::vector<ActionChoice> LegacyWorkspace::actions() const {
    std::vector<ActionChoice> out;
    for (int i = 0; i < family_->action_count; ++i) {
        const FamilyActionDef &a = family_->actions[i];
        if ((a.flags & FAMILY_ACTION_WRITABLE) == 0 || (a.flags & FAMILY_ACTION_HIDDEN)) continue;
        ActionChoice c;
        c.token = a.token;
        c.label = a.label;
        c.group = a.group;
        out.push_back(c);
    }
    return out;
}

std::string LegacyWorkspace::describe(int profile, int layer, const std::string &position,
                                      bool *custom) const {
    if (custom) *custom = false;
    const FamilyKeyDef *k = family_find_key(*family_, family_layer(layer), position);
    return k ? describe_key(profile, layer, *k, custom) : std::string();
}

std::string LegacyWorkspace::describe_key(int profile, int layer, const FamilyKeyDef &key,
                                          bool *custom) const {
    if (custom) *custom = false;
    const ProfileState *st = state(profile);
    const int fl = family_layer(layer);
    if (fl < 0 || fl >= FAMILY_MAX_LAYERS) return std::string();
    const std::string pos = key.position[fl];
    if (st && st->loaded && is_pedal_device()) {
        // Last line for the pedal wins, as in LoadPedals.
        for (size_t i = st->pedals.line_count(); i-- > 0;) {
            const PedalLine &l = st->pedals.line(i);
            if (l.valid && !l.disabled && l.pedal == ascii_lower(pos)) {
                if (custom) *custom = true;
                return l.body.empty() ? std::string("(none)") : l.body;
            }
        }
        return std::string();
    }
    if (st && st->loaded && !pos.empty()) {
        size_t idx = 0;
        std::string text;
        if (st->layout.find_effective_binding(layer, pos, &idx)) {
            const Adv360Entry &e = st->layout.line(idx).entry;
            text = (e.kind == ADV360_ENTRY_TAPHOLD)
                       ? e.taphold.tap + " / hold " + e.taphold.hold
                       : e.action;
        }
        if (st->layout.find_effective_macro(layer, pos, &idx)) {
            text += text.empty() ? "macro" : " + macro";
        }
        if (!text.empty()) {
            if (custom) *custom = true;
            return text;
        }
    }
    return key.default_action[fl];
}

Error LegacyWorkspace::apply_text(int profile, const std::string &bytes) {
    ProfileState *st = state(profile);
    st->session.apply(bytes);
    reparse(st, bytes);
    return Error();
}

Error LegacyWorkspace::set_remap(int profile, int layer, const std::string &position,
                                 const std::string &action) {
    if (is_pedal_device()) return set_pedal(position, std::vector<std::string>(1, action));
    Error e = load_profile(profile);
    if (!e.ok()) return e;
    LegacyLayout edited = state(profile)->layout;
    e = edited.set_remap(layer, position, action);
    if (!e.ok()) return e;
    return apply_text(profile, edited.serialize());
}

Error LegacyWorkspace::set_taphold(int profile, int layer, const std::string &position,
                                   const std::string &tap, int ms, const std::string &hold) {
    if (!desc_->has_taphold) return make_error(ERR_UNSUPPORTED, "model has no tap-and-hold");
    Error e = load_profile(profile);
    if (!e.ok()) return e;
    LegacyLayout edited = state(profile)->layout;
    e = edited.set_taphold(layer, position, tap, ms, hold);
    if (!e.ok()) return e;
    return apply_text(profile, edited.serialize());
}

Error LegacyWorkspace::set_macro(int profile, int layer, const std::string &trigger,
                                 const std::string &cotrigger,
                                 const std::vector<std::string> &tokens) {
    if (!cotrigger.empty()) return no_cotrigger();
    if (is_pedal_device()) return set_pedal(trigger, tokens);
    Error e = load_profile(profile);
    if (!e.ok()) return e;
    LegacyLayout edited = state(profile)->layout;
    e = edited.set_macro(layer, std::vector<std::string>(), trigger, tokens);
    if (!e.ok()) return e;
    return apply_text(profile, edited.serialize());
}

Error LegacyWorkspace::disable_key(int profile, int layer, const std::string &position) {
    if (is_pedal_device()) return set_pedal(position, std::vector<std::string>());
    return SmartSetWorkspace::disable_key(profile, layer, position);
}

Error LegacyWorkspace::reset_binding(int profile, int layer, const std::string &position) {
    if (is_pedal_device()) return set_pedal(position, std::vector<std::string>());
    Error e = load_profile(profile);
    if (!e.ok()) return e;
    LegacyLayout edited = state(profile)->layout;
    e = edited.reset_binding(layer, position);
    if (!e.ok()) return e;
    return apply_text(profile, edited.serialize());
}

Error LegacyWorkspace::reset_macro(int profile, int layer, const std::string &trigger,
                                   const std::string &cotrigger) {
    if (!cotrigger.empty()) return no_cotrigger();
    if (is_pedal_device()) return set_pedal(trigger, std::vector<std::string>());
    Error e = load_profile(profile);
    if (!e.ok()) return e;
    LegacyLayout edited = state(profile)->layout;
    e = edited.reset_macro(layer, std::vector<std::string>(), trigger);
    if (!e.ok()) return e;
    return apply_text(profile, edited.serialize());
}

Error LegacyWorkspace::set_pedal(const std::string &pedal, const std::vector<std::string> &tokens) {
    if (!is_pedal_device()) return make_error(ERR_UNSUPPORTED, "not a pedal device");
    Error e = load_profile(1);
    if (!e.ok()) return e;
    if (!family_find_key(*family_, 0, pedal)) {
        return make_error(ERR_INVALID_ARGUMENT, "unknown pedal", 0, pedal);
    }
    // GetPedalText: one plain action -> [pedal]>[a]; several or press/release -> {pedal}>{..}
    bool multi = tokens.size() > 1;
    std::string body;
    for (size_t i = 0; i < tokens.size(); ++i) {
        const std::string &tok = tokens[i];
        e = check_legacy_macro_key(family_, tok);
        if (!e.ok()) return e;
        if (tok[0] == '-' || tok[0] == '+' || legacy_is_delay_token(tok)) multi = true;
    }
    for (size_t i = 0; i < tokens.size(); ++i) {
        body += multi ? ("{" + tokens[i] + "}") : ("[" + tokens[i] + "]");
    }
    Se2PedalsFile edited = state(1)->pedals;
    e = edited.set_pedal(pedal, multi, body);
    if (!e.ok()) return e;
    return apply_text(1, edited.serialize());
}

Error LegacyWorkspace::undo(int profile) {
    ProfileState *st = state(profile);
    if (!st || !st->loaded) return make_error(ERR_INVALID_ARGUMENT, "profile not loaded");
    Error e = st->session.undo();
    if (!e.ok()) return e;
    reparse(st, st->session.current());
    return Error();
}

Error LegacyWorkspace::redo(int profile) {
    ProfileState *st = state(profile);
    if (!st || !st->loaded) return make_error(ERR_INVALID_ARGUMENT, "profile not loaded");
    Error e = st->session.redo();
    if (!e.ok()) return e;
    reparse(st, st->session.current());
    return Error();
}

Error LegacyWorkspace::reload_profile(int profile) {
    ProfileState *st = state(profile);
    if (!st) return make_error(ERR_INVALID_ARGUMENT, "profile out of range for this model");
    const ProfileState draft = *st;
    *st = ProfileState();
    Error e = load_profile(profile);
    if (!e.ok()) *st = draft; // an unreadable drive must not cost the user the draft
    return e;
}

Error LegacyWorkspace::restore_backup(int profile, const std::string &backup_name) {
    if (!TransactionEngine::is_safe_path_component(backup_name)) {
        return make_error(ERR_INVALID_ARGUMENT, "invalid backup name");
    }
    Error e = load_profile(profile);
    if (!e.ok()) return e;
    // All models share app-data/backups; only restore a backup this model and profile made.
    const std::string dir = join_path(join_path(app_, "backups"), backup_name);
    std::string manifest;
    bool mexists = false;
    e = read_if_exists(fs_, join_path(dir, "manifest.txt"), &manifest, &mexists);
    if (!e.ok()) return e;
    if (!mexists) return make_error(ERR_NOT_FOUND, "backup has no manifest", 0, backup_name);
    const std::string want = "\nprofile=" + desc_->id + "-profile-" + format_uint(profile) + "\n";
    if (("\n" + manifest).find(want) == std::string::npos) {
        return make_error(ERR_VALIDATION, "backup was made for another model or profile", 0,
                          backup_name);
    }
    const std::string path = join_path(dir, layout_rel_path(profile));
    std::string bytes;
    bool exists = false;
    e = read_if_exists(fs_, path, &bytes, &exists);
    if (!e.ok()) return e;
    if (!exists) return make_error(ERR_NOT_FOUND, "backup has no file for this profile", 0, backup_name);
    return apply_text(profile, bytes);
}

bool LegacyWorkspace::profile_dirty(int profile) const {
    const ProfileState *st = state(profile);
    return st && st->loaded && st->session.dirty();
}

ValidationReport LegacyWorkspace::validation(int profile) const {
    ValidationReport r;
    const ProfileState *st = state(profile);
    if (!st || !st->loaded) return r;
    if (is_pedal_device()) {
        st->pedals.validate(&r, family_);
    } else {
        validate_legacy_layout(st->layout, legacy_limits_for(desc_->id), &r);
    }
    return r;
}

std::vector<FileChange> LegacyWorkspace::plan(int profile) const {
    std::vector<FileChange> out;
    if (profile_dirty(profile)) {
        const EditSession &s = state(profile)->session;
        out.push_back(FileChange(layout_rel_path(profile), s.current(), s.base()));
    }
    return out;
}

Error LegacyWorkspace::check_conflicts(int profile) const {
    if (!profile_dirty(profile)) return Error();
    const ProfileState *st = state(profile);
    std::string disk;
    bool exists = false;
    const std::string path = join_path(root_, layout_rel_path(profile));
    Error e = read_if_exists(fs_, path, &disk, &exists);
    if (!e.ok()) return e;
    if (exists != st->exists || disk != st->session.base()) {
        return make_error(ERR_CONFLICT, "layout file changed on disk", 0, layout_rel_path(profile));
    }
    return Error();
}

Error LegacyWorkspace::apply(int profile, const std::string &timestamp, TransactionResult *result,
                             ProgressObserver *observer) {
    Error e = load_profile(profile);
    if (!e.ok()) return e;
    e = check_conflicts(profile);
    if (!e.ok()) return e;
    ValidationReport report = validation(profile);
    for (size_t i = 0; i < report.issues.size(); ++i) {
        if (report.issues[i].severity == SEV_ERROR) {
            return make_error(ERR_VALIDATION, report.issues[i].message, report.issues[i].line,
                              report.issues[i].code);
        }
    }
    std::vector<FileChange> changes = plan(profile);
    if (changes.empty()) return make_error(ERR_INVALID_ARGUMENT, "no changes to write");
    e = fs_->make_dirs(app_);
    if (!e.ok()) return e;
    TransactionRequest req;
    req.device_root = root_;
    req.app_data_dir = app_;
    req.profile = desc_->id + "-profile-" + format_uint(profile);
    req.timestamp = timestamp;
    req.changes = changes;
    TransactionEngine engine(fs_);
    TransactionResult exec;
    e = engine.execute(req, &exec, observer);
    if (!e.ok()) return e;
    ProfileState *st = state(profile);
    st->session.load(changes[0].new_bytes);
    st->exists = true;
    reparse(st, changes[0].new_bytes);
    if (result) *result = exec;
    return Error();
}

} // namespace kinesis
