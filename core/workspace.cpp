// SPDX-License-Identifier: GPL-3.0-or-later
#include "workspace.h"

#include <algorithm>

#include "adv360_catalog.h"
#include "descriptor.h"
#include "diff.h"
#include "presets.h"

namespace kinesis {

namespace {
std::string join_path(const std::string &a, const std::string &b) {
    if (a.empty()) return b;
    if (b.empty()) return a;
    if (a[a.size() - 1] == '/') return a + b;
    return a + "/" + b;
}

std::string dirname_of_rel(const std::string &rel) {
    size_t pos = rel.find_last_of('/');
    if (pos == std::string::npos) return std::string();
    return rel.substr(0, pos);
}

std::string decimal_string(int value) {
    if (value == 0) return "0";
    int v = value;
    char digits[16];
    int n = 0;
    while (v > 0 && n < static_cast<int>(sizeof(digits))) {
        digits[n++] = static_cast<char>('0' + (v % 10));
        v /= 10;
    }
    std::string out;
    while (n > 0) out.push_back(digits[--n]);
    return out;
}
} // namespace

Adv360Workspace::Adv360Workspace()
    : fs_(0), profiles_(static_cast<size_t>(ADV360_PROFILE_COUNT + 1)) {}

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
    ws.settings_session_.load(settings_bytes);
    ws.profiles_.assign(static_cast<size_t>(ADV360_PROFILE_COUNT + 1), ProfileState());
    *out = ws;
    return Error();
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
        st->led_exists = true;
    } else {
        st->led = Adv360LedFile::parse("");
        st->led_session.load("");
        st->led_exists = false;
    }
    revalidate(st);
    st->loaded = true;
    return Error();
}

bool Adv360Workspace::profile_loaded(int profile) const {
    const ProfileState *st = state(profile);
    return st != 0 && st->loaded;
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
bool Adv360Workspace::led_exists(int profile) const {
    return state(profile)->led_exists;
}
const EditSession &Adv360Workspace::layout_session(int profile) const {
    return state(profile)->layout_session;
}
const EditSession &Adv360Workspace::led_session(int profile) const {
    return state(profile)->led_session;
}

Error Adv360Workspace::set_remap(int profile, int layer, const std::string &position,
                                 const std::string &action) {
    Error e = load_profile(profile);
    if (!e.ok()) return e;
    ProfileState *st = state(profile);
    Adv360Layout edited = Adv360Layout::parse(st->layout_session.current());
    e = edited.set_remap(layer, position, action);
    if (!e.ok()) return e;
    e = st->layout_session.apply(edited.serialize());
    if (!e.ok()) return e;
    st->layout = edited;
    revalidate(st);
    return Error();
}

Error Adv360Workspace::set_taphold(int profile, int layer, const std::string &position,
                                   const std::string &tap, int ms,
                                   const std::string &hold) {
    Error e = load_profile(profile);
    if (!e.ok()) return e;
    ProfileState *st = state(profile);
    Adv360Layout edited = Adv360Layout::parse(st->layout_session.current());
    e = edited.set_taphold(layer, position, tap, ms, hold);
    if (!e.ok()) return e;
    e = st->layout_session.apply(edited.serialize());
    if (!e.ok()) return e;
    st->layout = edited;
    revalidate(st);
    return Error();
}

Error Adv360Workspace::set_macro(int profile, int layer, const std::string &trigger,
                                 const std::string &cotrigger,
                                 const std::vector<std::string> &tokens) {
    Error e = load_profile(profile);
    if (!e.ok()) return e;
    ProfileState *st = state(profile);
    Adv360Layout edited = Adv360Layout::parse(st->layout_session.current());
    e = edited.set_macro(layer, trigger, cotrigger, tokens);
    if (!e.ok()) return e;
    e = st->layout_session.apply(edited.serialize());
    if (!e.ok()) return e;
    st->layout = edited;
    revalidate(st);
    return Error();
}

Error Adv360Workspace::disable_binding(int profile, int layer,
                                       const std::string &position) {
    Error e = load_profile(profile);
    if (!e.ok()) return e;
    ProfileState *st = state(profile);
    Adv360Layout edited = Adv360Layout::parse(st->layout_session.current());
    e = edited.disable_binding(layer, position);
    if (!e.ok()) return e;
    e = st->layout_session.apply(edited.serialize());
    if (!e.ok()) return e;
    st->layout = edited;
    revalidate(st);
    return Error();
}

Error Adv360Workspace::disable_macro(int profile, int layer, const std::string &trigger,
                                     const std::string &cotrigger) {
    Error e = load_profile(profile);
    if (!e.ok()) return e;
    ProfileState *st = state(profile);
    Adv360Layout edited = Adv360Layout::parse(st->layout_session.current());
    e = edited.disable_macro(layer, trigger, cotrigger);
    if (!e.ok()) return e;
    e = st->layout_session.apply(edited.serialize());
    if (!e.ok()) return e;
    st->layout = edited;
    revalidate(st);
    return Error();
}

Error Adv360Workspace::set_led(int profile, int indicator, const std::string &func,
                               bool has_rgb, int r, int g, int b) {
    Error e = load_profile(profile);
    if (!e.ok()) return e;
    ProfileState *st = state(profile);
    if (!st->led_exists) {
        return make_error(ERR_NOT_FOUND, "lighting file is missing for profile",
                          0, led_rel_path(profile));
    }
    Adv360LedFile edited = Adv360LedFile::parse(st->led_session.current());
    e = edited.upsert_line(indicator, func, has_rgb, r, g, b);
    if (!e.ok()) return e;
    e = st->led_session.apply(edited.serialize());
    if (!e.ok()) return e;
    st->led = edited;
    revalidate(st);
    return Error();
}

Error Adv360Workspace::undo_layout(int profile) {
    Error e = load_profile(profile);
    if (!e.ok()) return e;
    ProfileState *st = state(profile);
    e = st->layout_session.undo();
    if (!e.ok()) return e;
    st->layout = Adv360Layout::parse(st->layout_session.current());
    revalidate(st);
    return Error();
}

Error Adv360Workspace::redo_layout(int profile) {
    Error e = load_profile(profile);
    if (!e.ok()) return e;
    ProfileState *st = state(profile);
    e = st->layout_session.redo();
    if (!e.ok()) return e;
    st->layout = Adv360Layout::parse(st->layout_session.current());
    revalidate(st);
    return Error();
}

Error Adv360Workspace::undo_led(int profile) {
    Error e = load_profile(profile);
    if (!e.ok()) return e;
    ProfileState *st = state(profile);
    e = st->led_session.undo();
    if (!e.ok()) return e;
    st->led = Adv360LedFile::parse(st->led_session.current());
    revalidate(st);
    return Error();
}

Error Adv360Workspace::redo_led(int profile) {
    Error e = load_profile(profile);
    if (!e.ok()) return e;
    ProfileState *st = state(profile);
    e = st->led_session.redo();
    if (!e.ok()) return e;
    st->led = Adv360LedFile::parse(st->led_session.current());
    revalidate(st);
    return Error();
}

Error Adv360Workspace::apply_preset(int profile, const std::string &preset_id) {
    Error e = load_profile(profile);
    if (!e.ok()) return e;
    ProfileState *st = state(profile);
    Adv360Layout edited = Adv360Layout::parse(st->layout_session.current());
    e = adv360_apply_preset(&edited, preset_id);
    if (!e.ok()) return e;
    e = st->layout_session.apply(edited.serialize());
    if (!e.ok()) return e;
    st->layout = edited;
    revalidate(st);
    return Error();
}

Error Adv360Workspace::reload_profile(int profile) {
    ProfileState *st = state(profile);
    if (!st) return make_error(ERR_INVALID_ARGUMENT, "profile must be 1..9");
    *st = ProfileState();
    return load_profile(profile);
}

Error Adv360Workspace::reload_settings() {
    const std::string path = join_path(root_, settings_rel_path());
    std::string bytes;
    Error e = fs_->read_file(path, &bytes);
    if (!e.ok()) return e;
    settings_ = Adv360Settings::parse(bytes);
    settings_session_.load(bytes);
    return Error();
}

std::vector<std::string> Adv360Workspace::list_backups() const {
    std::vector<std::string> out;
    std::vector<std::string> names;
    if (!fs_->list_dir(join_path(app_, "backups"), &names).ok()) return out;
    for (size_t i = 0; i < names.size(); ++i) out.push_back(names[i]);
    std::sort(out.begin(), out.end());
    return out;
}

Error Adv360Workspace::restore_backup(int profile, const std::string &backup_name) {
    if (!TransactionEngine::is_safe_path_component(backup_name)) {
        return make_error(ERR_INVALID_ARGUMENT, "invalid backup name");
    }
    Error e = load_profile(profile);
    if (!e.ok()) return e;
    ProfileState *st = state(profile);
    const std::string backup_root = join_path(join_path(app_, "backups"), backup_name);
    bool exists = false;
    bool is_dir = false;
    e = fs_->stat(backup_root, &exists, &is_dir);
    if (!e.ok()) return e;
    if (!exists || !is_dir) return make_error(ERR_NOT_FOUND, "backup not found", 0, backup_name);

    bool restored_any = false;
    const std::string b_layout = join_path(backup_root, layout_rel_path(profile));
    e = fs_->stat(b_layout, &exists, &is_dir);
    if (e.ok() && exists && !is_dir) {
        std::string bytes;
        e = fs_->read_file(b_layout, &bytes);
        if (!e.ok()) return e;
        Adv360Layout tmp = Adv360Layout::parse(bytes);
        e = st->layout_session.apply(tmp.serialize());
        if (!e.ok()) return e;
        st->layout = tmp;
        restored_any = true;
    }
    const std::string b_led = join_path(backup_root, led_rel_path(profile));
    e = fs_->stat(b_led, &exists, &is_dir);
    if (e.ok() && exists && !is_dir) {
        std::string bytes;
        e = fs_->read_file(b_led, &bytes);
        if (!e.ok()) return e;
        Adv360LedFile tmp = Adv360LedFile::parse(bytes);
        e = st->led_session.apply(tmp.serialize());
        if (!e.ok()) return e;
        st->led = tmp;
        st->led_exists = true;
        restored_any = true;
    }
    const std::string b_settings = join_path(backup_root, settings_rel_path());
    e = fs_->stat(b_settings, &exists, &is_dir);
    if (adv360_smartset_descriptor().settings_writable_by_user && e.ok() && exists && !is_dir) {
        std::string bytes;
        e = fs_->read_file(b_settings, &bytes);
        if (!e.ok()) return e;
        Adv360Settings tmp = Adv360Settings::parse(bytes);
        e = settings_session_.apply(tmp.serialize());
        if (!e.ok()) return e;
        settings_ = tmp;
        restored_any = true;
    }
    if (!restored_any) {
        return make_error(ERR_NOT_FOUND, "backup has no matching files for this profile");
    }
    revalidate(st);
    return Error();
}

Error Adv360Workspace::export_snapshot(int profile, const std::string &dest_dir) const {
    const ProfileState *st = state(profile);
    if (!st || !st->loaded) {
        return make_error(ERR_NOT_FOUND, "profile is not loaded");
    }
    if (dest_dir.empty()) return make_error(ERR_INVALID_ARGUMENT, "empty export directory");
    if (dest_dir == root_ || (dest_dir.size() > root_.size() &&
        dest_dir.compare(0, root_.size(), root_) == 0 && dest_dir[root_.size()] == '/')) {
        return make_error(ERR_INVALID_ARGUMENT, "export destination must be outside device root");
    }
    bool exists = false;
    bool is_dir = false;
    Error e = fs_->stat(dest_dir, &exists, &is_dir);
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
    if (st->led_exists || st->led_session.dirty()) {
        files.push_back(FileChange(led_rel_path(profile), st->led_session.current()));
    }
    files.push_back(FileChange(settings_rel_path(), settings_session_.current()));

    std::string manifest = "version=1\nprofile=" + decimal_string(profile) + "\n";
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
    if (manifest.find("version=1") != 0) {
        return make_error(ERR_UNSUPPORTED, "unsupported snapshot manifest version");
    }
    ProfileState *st = state(profile);
    bool imported_any = false;
    const std::string layout_src = join_path(src_dir, layout_rel_path(profile));
    e = fs_->stat(layout_src, &exists, &is_dir);
    if (e.ok() && exists && !is_dir) {
        std::string bytes;
        e = fs_->read_file(layout_src, &bytes);
        if (!e.ok()) return e;
        Adv360Layout tmp = Adv360Layout::parse(bytes);
        e = st->layout_session.apply(tmp.serialize());
        if (!e.ok()) return e;
        st->layout = tmp;
        imported_any = true;
    }
    const std::string led_src = join_path(src_dir, led_rel_path(profile));
    e = fs_->stat(led_src, &exists, &is_dir);
    if (e.ok() && exists && !is_dir) {
        std::string bytes;
        e = fs_->read_file(led_src, &bytes);
        if (!e.ok()) return e;
        Adv360LedFile tmp = Adv360LedFile::parse(bytes);
        e = st->led_session.apply(tmp.serialize());
        if (!e.ok()) return e;
        st->led = tmp;
        st->led_exists = true;
        imported_any = true;
    }
    const std::string settings_src = join_path(src_dir, settings_rel_path());
    e = fs_->stat(settings_src, &exists, &is_dir);
    if (adv360_smartset_descriptor().settings_writable_by_user && e.ok() && exists && !is_dir) {
        std::string bytes;
        e = fs_->read_file(settings_src, &bytes);
        if (!e.ok()) return e;
        Adv360Settings tmp = Adv360Settings::parse(bytes);
        e = settings_session_.apply(tmp.serialize());
        if (!e.ok()) return e;
        settings_ = tmp;
        imported_any = true;
    }
    if (!imported_any) return make_error(ERR_NOT_FOUND, "snapshot has no files for this profile");
    revalidate(st);
    return Error();
}

Error Adv360Workspace::patch_setting(const std::string &key, const std::string &value) {
    if (!adv360_smartset_descriptor().settings_writable_by_user) {
        return make_error(ERR_UNSUPPORTED,
                          "settings.txt is read-only (official app never writes it); use the "
                          "keyboard: SmartSet + 1-9 profile, SmartSet + Right Ctrl + L lock",
                          0, key);
    }
    Adv360Settings edited = Adv360Settings::parse(settings_session_.current());
    Error e = edited.patch_user_setting(key, value);
    if (!e.ok()) return e;
    e = settings_session_.apply(edited.serialize());
    if (!e.ok()) return e;
    settings_ = edited;
    return Error();
}

bool Adv360Workspace::profile_dirty(int profile) const {
    const ProfileState *st = state(profile);
    if (!st || !st->loaded) return false;
    return st->layout_session.dirty() || st->led_session.dirty();
}

bool Adv360Workspace::any_dirty(int profile) const {
    return profile_dirty(profile) || settings_session_.dirty();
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
            changes.push_back(FileChange(layout_rel_path(profile), st->layout_session.current()));
        }
        if (st->led_session.dirty()) {
            changes.push_back(FileChange(led_rel_path(profile), st->led_session.current()));
        }
    }
    if (settings_session_.dirty()) {
        changes.push_back(FileChange(settings_rel_path(), settings_session_.current()));
    }
    return changes;
}

std::vector<FileDiffPreview> Adv360Workspace::preview(int profile) const {
    std::vector<FileDiffPreview> out;
    const ProfileState *st = state(profile);
    if (st && st->loaded) {
        if (st->layout_session.dirty()) {
            FileDiffPreview p;
            p.rel_path = layout_rel_path(profile);
            p.rows = diff_lines(st->layout_session.base(), st->layout_session.current());
            p.changed_lines = kinesis::changed_line_count(st->layout_session.base(),
                                                          st->layout_session.current());
            out.push_back(p);
        }
        if (st->led_session.dirty()) {
            FileDiffPreview p;
            p.rel_path = led_rel_path(profile);
            p.rows = diff_lines(st->led_session.base(), st->led_session.current());
            p.changed_lines = kinesis::changed_line_count(st->led_session.base(),
                                                          st->led_session.current());
            out.push_back(p);
        }
    }
    if (settings_session_.dirty()) {
        FileDiffPreview p;
        p.rel_path = settings_rel_path();
        p.rows = diff_lines(settings_session_.base(), settings_session_.current());
        p.changed_lines = kinesis::changed_line_count(settings_session_.base(),
                                                      settings_session_.current());
        out.push_back(p);
    }
    return out;
}

int Adv360Workspace::changed_line_count(int profile) const {
    int n = 0;
    const ProfileState *st = state(profile);
    if (st && st->loaded) {
        if (st->layout_session.dirty()) n += st->layout_session.changed_line_count();
        if (st->led_session.dirty()) n += st->led_session.changed_line_count();
    }
    if (settings_session_.dirty()) n += settings_session_.changed_line_count();
    return n;
}

Error Adv360Workspace::check_conflicts(int profile) const {
    if (profile < 0 || profile > ADV360_PROFILE_COUNT) {
        return make_error(ERR_INVALID_ARGUMENT, "profile must be 0 or 1..9");
    }
    const ProfileState *st = state(profile);
    if (st && st->loaded && st->layout_session.dirty()) {
        std::string disk;
        Error e = fs_->read_file(join_path(root_, layout_rel_path(profile)), &disk);
        if (!e.ok()) return e;
        if (disk != st->layout_session.base()) {
            return make_error(ERR_CONFLICT, "layout file changed on disk", 0,
                              layout_rel_path(profile));
        }
    }
    if (st && st->loaded && st->led_session.dirty()) {
        std::string disk;
        Error e = fs_->read_file(join_path(root_, led_rel_path(profile)), &disk);
        if (!e.ok()) return e;
        if (disk != st->led_session.base()) {
            return make_error(ERR_CONFLICT, "lighting file changed on disk", 0,
                              led_rel_path(profile));
        }
    }
    if (settings_session_.dirty()) {
        std::string disk;
        Error e = fs_->read_file(join_path(root_, settings_rel_path()), &disk);
        if (!e.ok()) return e;
        if (disk != settings_session_.base()) {
            return make_error(ERR_CONFLICT, "settings file changed on disk", 0,
                              settings_rel_path());
        }
    }
    return Error();
}

Error Adv360Workspace::apply(int profile, const std::string &timestamp,
                             TransactionResult *result, ProgressObserver *observer) {
    if (profile < 0 || profile > ADV360_PROFILE_COUNT) {
        return make_error(ERR_INVALID_ARGUMENT, "profile must be 0 (settings only) or 1..9");
    }
    if (profile > 0) {
        Error e = load_profile(profile);
        if (!e.ok()) return e;
    }
    Error e = check_conflicts(profile);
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
    req.profile = (profile == 0) ? std::string("settings")
                                 : ("profile-" + decimal_string(profile));
    req.timestamp = timestamp;
    req.changes = changes;
    TransactionEngine engine(fs_);
    TransactionResult exec_result;
    e = engine.execute(req, &exec_result, observer);
    if (!e.ok()) return e;

    // Refresh sessions and parsed models from the new in-memory content (disk was verified).
    ProfileState *st = state(profile);
    for (size_t i = 0; i < changes.size(); ++i) {
        if (profile > 0 && changes[i].rel_path == layout_rel_path(profile)) {
            st->layout_session.load(changes[i].new_bytes);
            st->layout = Adv360Layout::parse(changes[i].new_bytes);
        } else if (profile > 0 && changes[i].rel_path == led_rel_path(profile)) {
            st->led_session.load(changes[i].new_bytes);
            st->led = Adv360LedFile::parse(changes[i].new_bytes);
            st->led_exists = true;
        } else if (changes[i].rel_path == settings_rel_path()) {
            settings_session_.load(changes[i].new_bytes);
            settings_ = Adv360Settings::parse(changes[i].new_bytes);
        }
    }
    if (st) revalidate(st);
    if (result) *result = exec_result;
    return Error();
}

} // namespace kinesis
