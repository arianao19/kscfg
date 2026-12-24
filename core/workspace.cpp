// SPDX-License-Identifier: GPL-3.0-or-later
#include "workspace.h"

#include <algorithm>

#include "adv360_catalog.h"
#include "presets.h"

namespace kinesis {

namespace {
std::string dirname_of_rel(const std::string &rel) {
    size_t pos = rel.find_last_of('/');
    if (pos == std::string::npos) return std::string();
    return rel.substr(0, pos);
}


// Absolute form of a path whose last components may not exist yet.
Error resolve_path(FileSystem *fs, const std::string &path, std::string *out) {
    std::string head = path;
    std::string tail;
    for (;;) {
        bool exists = false;
        Error e = fs->stat(head, &exists, 0);
        if (!e.ok()) return e;
        if (exists) break;
        const size_t slash = head.find_last_of("/\\");
        const std::string name = head.substr(slash == std::string::npos ? 0 : slash + 1);
        const std::string parent =
            slash == std::string::npos ? std::string(".") : head.substr(0, slash ? slash : 1);
        // ".." after a folder that does not exist yet cannot be resolved, so it is refused.
        if (name == ".." || parent == head) {
            return make_error(ERR_INVALID_ARGUMENT, "path cannot be resolved", 0, path);
        }
        tail = "/" + name + tail;
        head = parent;
    }
    Error e = fs->real_path(head, out);
    if (e.ok()) {
        if (!tail.empty() && !out->empty() && (*out)[out->size() - 1] == '/') out->erase(out->size() - 1);
        *out += tail;
    }
    return e;
}

// v-Drives are FAT, so compare without case; "\\" and "/" both separate folders on Windows.
std::string comparable_path(const std::string &path) {
    std::string out = ascii_lower(path);
    for (size_t i = 0; i < out.size(); ++i) if (out[i] == '\\') out[i] = '/';
    while (!out.empty() && out[out.size() - 1] == '/') out.erase(out.size() - 1);
    return out + "/";
}
} // namespace

Adv360Workspace::Adv360Workspace()
    : profiles_(static_cast<size_t>(ADV360_PROFILE_COUNT + 1)) {}

Error Adv360Workspace::open(FileSystem *fs, const std::string &device_root,
                            const std::string &app_data_dir, Adv360Workspace *out) {
    if (!fs) return make_error(ERR_INTERNAL, "no filesystem");
    if (!out) return make_error(ERR_INVALID_ARGUMENT, "null workspace output");
    if (device_root.empty() || app_data_dir.empty()) {
        return make_error(ERR_INVALID_ARGUMENT, "device root and app data dir are required");
    }
    Adv360Workspace ws;
    ws.fs_ = fs;
    ws.root_ = device_root;
    while (ws.root_.size() > 1 && ws.root_[ws.root_.size() - 1] == '/') {
        ws.root_.erase(ws.root_.size() - 1);
    }
    ws.app_ = app_data_dir;
    while (ws.app_.size() > 1 && ws.app_[ws.app_.size() - 1] == '/') {
        ws.app_.erase(ws.app_.size() - 1);
    }

    bool exists = false;
    bool is_dir = false;
    Error e = fs->stat(ws.root_, &exists, &is_dir);
    if (!e.ok()) return e;
    if (!exists || !is_dir) {
        return make_error(ERR_NOT_FOUND, "device folder does not exist", 0, ws.root_);
    }

    const std::string settings_path = join_path(ws.root_, settings_rel_path());
    e = fs->stat(settings_path, &exists, &is_dir);
    if (!e.ok()) return e;
    if (!exists || is_dir) {
        return make_error(ERR_NOT_FOUND, "settings/settings.txt is missing", 0, settings_path);
    }
    std::string settings_bytes;
    e = fs->read_file(settings_path, &settings_bytes);
    if (!e.ok()) return e;
    ws.settings_ = Adv360Settings::parse(settings_bytes);
    ws.profiles_.assign(static_cast<size_t>(ADV360_PROFILE_COUNT + 1), ProfileState());
    *out = ws;
    return Error();
}

std::string Adv360Workspace::layer_label(int layer) const {
    return ascii_trim(adv360_layer_token(layer));
}

std::vector<std::string> Adv360Workspace::positions(int) const {
    size_t count = 0;
    const Adv360PositionDef *all = adv360_positions(&count);
    std::vector<std::string> out;
    for (size_t i = 0; i < count; ++i) if (all[i].programmable) out.push_back(all[i].token);
    return out;
}

std::vector<ActionChoice> Adv360Workspace::actions() const {
    size_t count = 0;
    const Adv360ActionDef *all = adv360_actions(&count);
    std::vector<ActionChoice> out(count);
    for (size_t i = 0; i < count; ++i) {
        out[i].token = all[i].token;
        out[i].label = all[i].description;
        out[i].group = all[i].group;
    }
    return out;
}

std::string Adv360Workspace::describe(int profile, int layer, const std::string &position,
                                      bool *custom) const {
    std::string text;
    const ProfileState *st = state(profile);
    if (st && st->loaded) {
        size_t idx = 0;
        if (st->layout.find_effective_binding(layer, position, &idx)) {
            text = adv360_entry_text(st->layout.line(idx).entry);
        }
        const std::vector<Adv360Macro> macros = st->layout.macros_on(layer, position);
        for (size_t i = 0; i < macros.size(); ++i) {
            if (!text.empty()) text += " + ";
            text += adv360_format_macro(macros[i].trigger, macros[i].cotrigger, macros[i].tokens);
        }
    }
    if (custom) *custom = !text.empty();
    if (text.empty() && !adv360_default_action(layer, position, &text)) text = "(uncertain)";
    return text;
}

Adv360Workspace::ProfileState *Adv360Workspace::state(int profile) {
    if (profile < 1 || profile > ADV360_PROFILE_COUNT) return 0;
    return &profiles_[static_cast<size_t>(profile)];
}

const Adv360Workspace::ProfileState *Adv360Workspace::state(int profile) const {
    if (profile < 1 || profile > ADV360_PROFILE_COUNT) return 0;
    return &profiles_[static_cast<size_t>(profile)];
}

std::string Adv360Workspace::layout_rel_path(int profile) const {
    return std::string("layouts/") + adv360_layout_file_name(profile);
}

std::string Adv360Workspace::led_rel_path(int profile) const {
    return std::string("lighting/") + adv360_led_file_name(profile);
}

void Adv360Workspace::revalidate(ProfileState *st) {
    st->layout_report = ValidationReport();
    st->led_report = ValidationReport();
    validate_adv360_layout(st->layout, &st->layout_report);
    validate_adv360_led(st->led, &st->led_report);
}

Error Adv360Workspace::load_profile(int profile) {
    ProfileState *st = state(profile);
    if (!st) return make_error(ERR_INVALID_ARGUMENT, "profile must be 1..9");
    if (st->loaded) return Error();

    const std::string layout_path = join_path(root_, layout_rel_path(profile));
    const std::string led_path = join_path(root_, led_rel_path(profile));
    bool lexists = false;
    bool ldir = false;
    Error e = fs_->stat(layout_path, &lexists, &ldir);
    if (!e.ok()) return e;
    if (!lexists || ldir) {
        return make_error(ERR_NOT_FOUND, "layout file is missing", 0, layout_path);
    }
    std::string layout_bytes;
    e = fs_->read_file(layout_path, &layout_bytes);
    if (!e.ok()) return e;
    st->layout = Adv360Layout::parse(layout_bytes);
    st->layout_session.load(layout_bytes);
    st->layout_exists = true;

    bool eexists = false;
    bool edir = false;
    e = fs_->stat(led_path, &eexists, &edir);
    if (!e.ok()) return e;
    if (eexists && !edir) {
        std::string led_bytes;
        e = fs_->read_file(led_path, &led_bytes);
        if (!e.ok()) return e;
        st->led = Adv360LedFile::parse(led_bytes);
        st->led_session.load(led_bytes);
        st->led_on_disk = true;
    } else {
        st->led = Adv360LedFile::parse("");
        st->led_session.load("");
        st->led_on_disk = false;
    }
    revalidate(st);
    st->loaded = true;
    return Error();
}

const Adv360Layout &Adv360Workspace::layout(int profile) const {
    return state(profile)->layout;
}
const Adv360LedFile &Adv360Workspace::led(int profile) const {
    return state(profile)->led;
}
bool Adv360Workspace::layout_exists(int profile) const {
    return state(profile)->layout_exists;
}
// On the device, or in a draft (import/restore) that has not been undone.
bool Adv360Workspace::has_led(const ProfileState &st) {
    return st.led_on_disk || !st.led_session.current().empty();
}
bool Adv360Workspace::led_exists(int profile) const {
    return has_led(*state(profile));
}
const EditSession &Adv360Workspace::layout_session(int profile) const {
    return state(profile)->layout_session;
}
const EditSession &Adv360Workspace::led_session(int profile) const {
    return state(profile)->led_session;
}

// One user action: the files it changed form one undo step.
void Adv360Workspace::commit(ProfileState *st, const std::string &layout, const std::string &led) {
    UndoStep step;
    step.layout = layout != st->layout_session.current();
    step.led = led != st->led_session.current();
    if (!step.layout && !step.led) return;
    st->layout_session.apply(layout);
    st->led_session.apply(led);
    st->undo.push_back(step);
    st->redo.clear();
    reparse(st);
}

void Adv360Workspace::reparse(ProfileState *st) {
    st->layout = Adv360Layout::parse(st->layout_session.current());
    st->led = Adv360LedFile::parse(st->led_session.current());
    revalidate(st);
}

Error Adv360Workspace::set_remap(int profile, int layer, const std::string &position,
                                 const std::string &action) {
    Error e = load_profile(profile);
    if (!e.ok()) return e;
    ProfileState *st = state(profile);
    Adv360Layout edited = st->layout;
    e = edited.set_remap(layer, position, action);
    if (e.ok()) commit(st, edited.serialize(), st->led_session.current());
    return e;
}

Error Adv360Workspace::set_taphold(int profile, int layer, const std::string &position,
                                   const std::string &tap, int ms,
                                   const std::string &hold) {
    Error e = load_profile(profile);
    if (!e.ok()) return e;
    ProfileState *st = state(profile);
    Adv360Layout edited = st->layout;
    e = edited.set_taphold(layer, position, tap, ms, hold);
    if (e.ok()) commit(st, edited.serialize(), st->led_session.current());
    return e;
}

Error Adv360Workspace::set_macro(int profile, int layer, const std::string &trigger,
                                 const std::string &cotrigger,
                                 const std::vector<std::string> &tokens) {
    Error e = load_profile(profile);
    if (!e.ok()) return e;
    ProfileState *st = state(profile);
    Adv360Layout edited = st->layout;
    e = edited.set_macro(layer, trigger, cotrigger, tokens);
    if (e.ok()) commit(st, edited.serialize(), st->led_session.current());
    return e;
}

Error Adv360Workspace::reset_binding(int profile, int layer,
                                     const std::string &position) {
    Error e = load_profile(profile);
    if (!e.ok()) return e;
    ProfileState *st = state(profile);
    Adv360Layout edited = st->layout;
    e = edited.reset_binding(layer, position);
    if (e.ok()) commit(st, edited.serialize(), st->led_session.current());
    return e;
}

Error Adv360Workspace::reset_macro(int profile, int layer, const std::string &trigger,
                                   const std::string &cotrigger) {
    Error e = load_profile(profile);
    if (!e.ok()) return e;
    ProfileState *st = state(profile);
    Adv360Layout edited = st->layout;
    e = edited.reset_macro(layer, trigger, cotrigger);
    if (e.ok()) commit(st, edited.serialize(), st->led_session.current());
    return e;
}

Error Adv360Workspace::set_led(int profile, int indicator, const std::string &func,
                               bool has_rgb, int r, int g, int b) {
    Error e = load_profile(profile);
    if (!e.ok()) return e;
    ProfileState *st = state(profile);
    if (!has_led(*st)) {
        return make_error(ERR_NOT_FOUND, "lighting file is missing for profile",
                          0, led_rel_path(profile));
    }
    Adv360LedFile edited = Adv360LedFile::parse(st->led_session.current());
    e = edited.upsert_line(indicator, func, has_rgb, r, g, b);
    if (e.ok()) commit(st, st->layout_session.current(), edited.serialize());
    return e;
}

Error Adv360Workspace::undo(int profile) { return step_history(profile, true); }
Error Adv360Workspace::redo(int profile) { return step_history(profile, false); }

Error Adv360Workspace::step_history(int profile, bool undo) {
    Error e = load_profile(profile);
    if (!e.ok()) return e;
    ProfileState *st = state(profile);
    std::vector<UndoStep> &from = undo ? st->undo : st->redo;
    std::vector<UndoStep> &to = undo ? st->redo : st->undo;
    if (from.empty()) return make_error(ERR_NOT_FOUND, undo ? "nothing to undo" : "nothing to redo");
    const UndoStep step = from.back();
    if (step.layout) e = undo ? st->layout_session.undo() : st->layout_session.redo();
    if (e.ok() && step.led) e = undo ? st->led_session.undo() : st->led_session.redo();
    if (!e.ok()) return e;
    from.pop_back();
    to.push_back(step);
    reparse(st);
    return Error();
}

Error Adv360Workspace::apply_preset(int profile, const std::string &preset_id) {
    Error e = load_profile(profile);
    if (!e.ok()) return e;
    ProfileState *st = state(profile);
    Adv360Layout edited = st->layout;
    e = adv360_apply_preset(&edited, preset_id);
    if (e.ok()) commit(st, edited.serialize(), st->led_session.current());
    return e;
}

Error Adv360Workspace::reload_profile(int profile) {
    ProfileState *st = state(profile);
    if (!st) return make_error(ERR_INVALID_ARGUMENT, "profile must be 1..9");
    const ProfileState draft = *st;
    *st = ProfileState();
    Error e = load_profile(profile);
    if (!e.ok()) *st = draft; // an unreadable drive must not cost the user the draft
    return e;
}

Error Adv360Workspace::reload_settings() {
    const std::string path = join_path(root_, settings_rel_path());
    std::string bytes;
    Error e = fs_->read_file(path, &bytes);
    if (!e.ok()) return e;
    settings_ = Adv360Settings::parse(bytes);
    return Error();
}

Error Adv360Workspace::restore_backup(int profile, const std::string &backup_name) {
    if (!TransactionEngine::is_safe_path_component(backup_name)) {
        return make_error(ERR_INVALID_ARGUMENT, "invalid backup name");
    }
    Error e = load_profile(profile);
    if (!e.ok()) return e;
    const std::string backup_root = join_path(join_path(app_, "backups"), backup_name);
    std::string manifest;
    bool exists = false;
    e = read_if_exists(fs_, join_path(backup_root, "manifest.txt"), &manifest, &exists);
    if (!e.ok()) return e;
    if (!exists) return make_error(ERR_NOT_FOUND, "backup not found or has no manifest", 0, backup_name);
    // All models share app-data/backups, and other models use the same layouts/layoutN.txt name.
    if (manifest.find("\nprofile=profile-" + format_uint(profile) + "\n") == std::string::npos) {
        return make_error(ERR_VALIDATION, "backup was made for another model or profile", 0,
                          backup_name);
    }
    return load_draft_from(profile, backup_root);
}

// Reads every file first, so a failed read cannot leave half of the draft applied.
Error Adv360Workspace::load_draft_from(int profile, const std::string &dir) {
    ProfileState *st = state(profile);
    std::string layout;
    std::string led;
    bool layout_found = false;
    bool led_found = false;
    Error e = read_if_exists(fs_, join_path(dir, layout_rel_path(profile)), &layout, &layout_found);
    if (e.ok()) e = read_if_exists(fs_, join_path(dir, led_rel_path(profile)), &led, &led_found);
    if (!e.ok()) return e;
    if (!layout_found && !led_found) {
        return make_error(ERR_NOT_FOUND, "folder has no files for this profile", 0, dir);
    }
    commit(st, layout_found ? layout : st->layout_session.current(),
           led_found ? led : st->led_session.current());
    return Error();
}

Error Adv360Workspace::export_snapshot(int profile, const std::string &dest_dir) const {
    const ProfileState *st = state(profile);
    if (!st || !st->loaded) {
        return make_error(ERR_NOT_FOUND, "profile is not loaded");
    }
    if (dest_dir.empty()) return make_error(ERR_INVALID_ARGUMENT, "empty export directory");
    std::string root_abs;
    std::string dest_abs;
    Error e = resolve_path(fs_, root_, &root_abs);
    if (e.ok()) e = resolve_path(fs_, dest_dir, &dest_abs);
    if (!e.ok()) return e;
    root_abs = comparable_path(root_abs);
    if (comparable_path(dest_abs).compare(0, root_abs.size(), root_abs) == 0) {
        return make_error(ERR_INVALID_ARGUMENT, "export destination must be outside device root");
    }
    bool exists = false;
    bool is_dir = false;
    e = fs_->stat(dest_dir, &exists, &is_dir);
    if (!e.ok()) return e;
    if (exists) {
        if (!is_dir) return make_error(ERR_INVALID_ARGUMENT, "export path is not a directory");
        std::vector<std::string> names;
        e = fs_->list_dir(dest_dir, &names);
        if (!e.ok()) return e;
        if (!names.empty()) return make_error(ERR_BUSY, "export directory is not empty", 0, dest_dir);
    } else {
        e = fs_->make_dirs(dest_dir);
        if (!e.ok()) return e;
    }
    std::vector<FileChange> files;
    files.push_back(FileChange(layout_rel_path(profile), st->layout_session.current()));
    if (has_led(*st)) {
        files.push_back(FileChange(led_rel_path(profile), st->led_session.current()));
    }
    files.push_back(FileChange(settings_rel_path(), settings_.serialize()));

    std::string manifest = "version=1\nprofile=" + format_uint(profile) + "\n";
    for (size_t i = 0; i < files.size(); ++i) {
        const std::string full = join_path(dest_dir, files[i].rel_path);
        e = fs_->make_dirs(join_path(dest_dir, dirname_of_rel(files[i].rel_path)));
        if (!e.ok()) return e;
        e = fs_->write_file(full, files[i].new_bytes);
        if (!e.ok()) return e;
        manifest += "file=" + files[i].rel_path + "\tchecksum=" +
                    TransactionEngine::checksum_hex(files[i].new_bytes) + "\n";
    }
    return fs_->write_file(join_path(dest_dir, "manifest.txt"), manifest);
}

Error Adv360Workspace::import_snapshot(int profile, const std::string &src_dir) {
    if (src_dir.empty()) return make_error(ERR_INVALID_ARGUMENT, "empty import directory");
    Error e = load_profile(profile);
    if (!e.ok()) return e;
    bool exists = false;
    bool is_dir = false;
    e = fs_->stat(src_dir, &exists, &is_dir);
    if (!e.ok()) return e;
    if (!exists || !is_dir) return make_error(ERR_NOT_FOUND, "import directory not found", 0, src_dir);
    std::string manifest;
    e = fs_->read_file(join_path(src_dir, "manifest.txt"), &manifest);
    if (!e.ok()) return make_error(ERR_NOT_FOUND, "manifest.txt missing in import snapshot");
    if (manifest.compare(0, 9, "version=1") != 0 ||
        (manifest.size() > 9 && manifest[9] >= '0' && manifest[9] <= '9')) {
        return make_error(ERR_UNSUPPORTED, "unsupported snapshot manifest version");
    }
    return load_draft_from(profile, src_dir);
}

bool Adv360Workspace::profile_dirty(int profile) const {
    const ProfileState *st = state(profile);
    if (!st || !st->loaded) return false;
    return st->layout_session.dirty() || st->led_session.dirty();
}

ValidationReport Adv360Workspace::validation(int profile) const {
    ValidationReport out;
    const ProfileState *st = state(profile);
    if (st) {
        out.issues.insert(out.issues.end(), st->layout_report.issues.begin(),
                          st->layout_report.issues.end());
        out.issues.insert(out.issues.end(), st->led_report.issues.begin(),
                          st->led_report.issues.end());
    }
    ValidationReport sr;
    validate_adv360_settings(settings_, &sr);
    out.issues.insert(out.issues.end(), sr.issues.begin(), sr.issues.end());
    return out;
}

std::vector<FileChange> Adv360Workspace::plan(int profile) const {
    std::vector<FileChange> changes;
    const ProfileState *st = state(profile);
    if (st && st->loaded) {
        if (st->layout_session.dirty()) {
            changes.push_back(FileChange(layout_rel_path(profile), st->layout_session.current(),
                                         st->layout_session.base()));
        }
        if (st->led_session.dirty()) {
            changes.push_back(FileChange(led_rel_path(profile), st->led_session.current(),
                                         st->led_session.base()));
        }
    }
    return changes;
}

Error Adv360Workspace::check_conflicts(int profile) const {
    const std::vector<FileChange> changes = plan(profile);
    for (size_t i = 0; i < changes.size(); ++i) {
        std::string disk;
        bool exists = false;
        Error e = read_if_exists(fs_, join_path(root_, changes[i].rel_path), &disk, &exists);
        if (!e.ok()) return e;
        if (disk != changes[i].base_bytes) {
            return make_error(ERR_CONFLICT, "file changed on disk", 0, changes[i].rel_path);
        }
    }
    return Error();
}

Error Adv360Workspace::apply(int profile, const std::string &timestamp,
                             TransactionResult *result, ProgressObserver *observer) {
    Error e = load_profile(profile);
    if (!e.ok()) return e;
    e = check_conflicts(profile);
    if (!e.ok()) return e;
    ValidationReport report = validation(profile);
    if (report.has_errors()) {
        for (size_t i = 0; i < report.issues.size(); ++i) {
            if (report.issues[i].severity == SEV_ERROR) {
                return make_error(ERR_VALIDATION, report.issues[i].message,
                                  report.issues[i].line, report.issues[i].code);
            }
        }
        return make_error(ERR_VALIDATION, "validation errors block write");
    }
    std::vector<FileChange> changes = plan(profile);
    if (changes.empty()) return make_error(ERR_INVALID_ARGUMENT, "no changes to write");
    e = fs_->make_dirs(app_);
    if (!e.ok()) return e;
    TransactionRequest req;
    req.device_root = root_;
    req.app_data_dir = app_;
    req.profile = "profile-" + format_uint(profile);
    req.timestamp = timestamp;
    req.changes = changes;
    TransactionEngine engine(fs_);
    TransactionResult exec_result;
    e = engine.execute(req, &exec_result, observer);
    if (!e.ok()) return e;

    // Refresh sessions and parsed models from the new in-memory content (disk was verified).
    ProfileState *st = state(profile);
    for (size_t i = 0; i < changes.size(); ++i) {
        if (changes[i].rel_path == layout_rel_path(profile)) {
            st->layout_session.load(changes[i].new_bytes);
            st->layout = Adv360Layout::parse(changes[i].new_bytes);
        } else {
            st->led_session.load(changes[i].new_bytes);
            st->led = Adv360LedFile::parse(changes[i].new_bytes);
            st->led_on_disk = true;
        }
    }
    st->undo.clear();
    st->redo.clear();
    revalidate(st);
    if (result) *result = exec_result;
    return Error();
}

} // namespace kinesis
