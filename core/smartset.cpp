// SPDX-License-Identifier: GPL-3.0-or-later
#include "smartset.h"

#include <algorithm>

#include "adv360_catalog.h"
#include "device_registry.h"

namespace kinesis {

std::vector<std::string> SmartSetWorkspace::list_backups() const {
    std::vector<std::string> out;
    if (!fs_->list_dir(join_path(app_, "backups"), &out).ok()) out.clear();
    std::sort(out.begin(), out.end());
    return out;
}

std::vector<ActionChoice> SmartSetWorkspace::find_actions(const std::string &query) const {
    const std::vector<ActionChoice> all = actions();
    const std::string want = ascii_lower(ascii_trim(query));
    std::vector<ActionChoice> out;
    for (size_t i = 0; i < all.size(); ++i) {
        const std::string text = all[i].token + "\n" + all[i].label + "\n" + all[i].group;
        if (ascii_lower(text).find(want) != std::string::npos) out.push_back(all[i]);
    }
    return out;
}

bool SmartSetWorkspace::has_unsaved() const {
    for (int p = first_profile(); p <= last_profile(); ++p) if (profile_dirty(p)) return true;
    return false;
}

std::string SmartSetWorkspace::write_note() const {
    if (descriptor().dialect == "adv360") return std::string();
    return "note: not yet tested on a real " + descriptor().display_name +
           "; keep the backup until you have checked the keys";
}

std::vector<FileDiffPreview> SmartSetWorkspace::preview(int profile) const {
    const std::vector<FileChange> changes = plan(profile);
    std::vector<FileDiffPreview> out;
    for (size_t i = 0; i < changes.size(); ++i) {
        FileDiffPreview p;
        p.rel_path = changes[i].rel_path;
        p.rows = diff_lines(changes[i].base_bytes, changes[i].new_bytes);
        p.changed_lines = kinesis::changed_line_count(changes[i].base_bytes, changes[i].new_bytes);
        out.push_back(p);
    }
    return out;
}

int SmartSetWorkspace::changed_line_count(int profile) const {
    const std::vector<FileChange> changes = plan(profile);
    int n = 0;
    for (size_t i = 0; i < changes.size(); ++i) {
        n += kinesis::changed_line_count(changes[i].base_bytes, changes[i].new_bytes);
    }
    return n;
}

namespace {

bool has_file(FileSystem *fs, const std::string &path) {
    bool exists = false;
    bool is_dir = false;
    return fs->stat(path, &exists, &is_dir).ok() && exists && !is_dir;
}

bool has_dir(FileSystem *fs, const std::string &path) {
    bool exists = false;
    bool is_dir = false;
    return fs->stat(path, &exists, &is_dir).ok() && exists && is_dir;
}

bool is_slash(char c) { return c == '/' || c == '\\'; }

bool labelled_kinesis(const VolumeInfo &v) { return find_descriptor_by_label(v.label) != 0; }
bool labelled_adv360(const VolumeInfo &v) {
    const DeviceDescriptor *d = find_descriptor_by_label(v.label);
    return d != 0 && d->dialect == "adv360";
}

} // namespace

Error identify_smartset(FileSystem *fs, const std::string &path, const DeviceDescriptor **out) {
    std::string root = path;
    while (root.size() > 1 && is_slash(root[root.size() - 1])) root.erase(root.size() - 1);
    const size_t cut = root.find_last_of("/\\");
    *out = find_descriptor_by_label(cut == std::string::npos ? root : root.substr(cut + 1));
    if (*out) return Error();
    const char *id = 0;
    if (has_file(fs, join_path(root, "settings/settings.txt"))) id = "adv360-smartset";
    else if (has_file(fs, join_path(root, "active/pedals.txt"))) id = "savant-elite2";
    else if (has_file(fs, join_path(root, "active/state.txt"))) id = "advantage2";
    else if (has_file(fs, join_path(root, "settings/kbd_settings.txt"))) {
        return make_error(ERR_INVALID_ARGUMENT, "this looks like a Freestyle Pro/Edge/Edge RGB or TKO "
                          "v-Drive; the files do not say which, so choose the model", 0, path);
    } else {
        return make_error(ERR_NOT_FOUND, "no SmartSet v-Drive files in this folder", 0, path);
    }
    *out = find_descriptor_by_id(id);
    return Error();
}

bool find_smartset_volume(FileSystem *fs, std::vector<VolumeInfo> volumes, std::string *path,
                          const DeviceDescriptor **out) {
    std::stable_partition(volumes.begin(), volumes.end(), labelled_kinesis);
    std::stable_partition(volumes.begin(), volumes.end(), labelled_adv360);
    for (size_t i = 0; i < volumes.size(); ++i) {
        std::string base = volumes[i].path;
        if (!base.empty() && !is_slash(base[base.size() - 1])) base += "/";
        const DeviceDescriptor *d = find_descriptor_by_label(volumes[i].label);
        if (!d) d = find_descriptor_by_id("adv360-smartset");
        if (!has_file(fs, base + d->settings_folder + "/" + d->settings_file)) continue;
        if (d->dialect == "adv360" && !has_dir(fs, base + "layouts")) continue;
        *path = base;
        *out = d;
        return true;
    }
    return false;
}

} // namespace kinesis
