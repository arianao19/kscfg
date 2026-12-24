// SPDX-License-Identifier: GPL-3.0-or-later
// What the CLI, GUI and TUI can do with any SmartSet v-Drive, whatever its file dialect. One name
// means one thing on every model: reset_* returns to the default, disable_key makes a key dead.
#ifndef KINESIS_SMARTSET_H
#define KINESIS_SMARTSET_H

#include <string>
#include <vector>

#include "adv360_validate.h"
#include "descriptor.h"
#include "diff.h"
#include "error.h"
#include "transaction.h"
#include "volume.h"

namespace kinesis {

struct FileDiffPreview {
    std::string rel_path;
    int changed_lines;
    std::vector<DiffLine> rows;
    FileDiffPreview() : changed_lines(0) {}
};

struct ActionChoice {
    std::string token;
    std::string label;
    std::string group;
};

class SmartSetWorkspace {
public:
    SmartSetWorkspace() : fs_(0) {}
    virtual ~SmartSetWorkspace() {}

    FileSystem *filesystem() const { return fs_; }
    const std::string &device_root() const { return root_; }
    const std::string &app_data_dir() const { return app_; }
    // Owner action after an interrupted write (see clear_write_lock in transaction.h).
    Error clear_write_lock() { return kinesis::clear_write_lock(fs_, app_); }
    std::vector<std::string> list_backups() const; // oldest first
    // Actions a key can get whose token, label or group contains `query` (any case).
    std::vector<ActionChoice> find_actions(const std::string &query) const;
    bool has_unsaved() const; // any profile
    std::string write_note() const; // shown before a write; "" when tested on the real keyboard

    virtual const DeviceDescriptor &descriptor() const = 0;
    virtual bool is_pedal_device() const { return false; }
    virtual int first_profile() const = 0;
    virtual int last_profile() const = 0;
    virtual int active_profile() const = 0;
    virtual int layer_count() const = 0;
    virtual std::string layer_label(int layer) const = 0;
    virtual std::vector<std::string> positions(int layer) const = 0; // keys that can be changed
    // What a key does. `custom` is false for the default; profile 0 is the factory layout.
    virtual std::string describe(int profile, int layer, const std::string &position,
                                 bool *custom) const = 0;

    // Edits go to a draft of the profile; only apply() writes.
    virtual Error load_profile(int profile) = 0;
    virtual Error reload_profile(int profile) = 0;
    virtual Error set_remap(int profile, int layer, const std::string &position,
                            const std::string &action) = 0;
    virtual Error set_taphold(int profile, int layer, const std::string &position,
                              const std::string &tap, int ms, const std::string &hold) = 0;
    virtual Error set_macro(int profile, int layer, const std::string &trigger,
                            const std::string &cotrigger, const std::vector<std::string> &tokens) = 0;
    // The official "no action" token. A pedal has no default, so there both mean unassigned.
    virtual Error disable_key(int profile, int layer, const std::string &position) {
        return set_remap(profile, layer, position, "null");
    }
    virtual Error reset_binding(int profile, int layer, const std::string &position) = 0;
    virtual Error reset_macro(int profile, int layer, const std::string &trigger,
                              const std::string &cotrigger) = 0;
    virtual Error undo(int profile) = 0;
    virtual Error redo(int profile) = 0;
    virtual Error restore_backup(int profile, const std::string &backup_name) = 0;

    virtual bool profile_dirty(int profile) const = 0;
    virtual ValidationReport validation(int profile) const = 0;
    virtual std::vector<FileChange> plan(int profile) const = 0;
    std::vector<FileDiffPreview> preview(int profile) const;
    int changed_line_count(int profile) const;
    virtual Error apply(int profile, const std::string &timestamp, TransactionResult *result,
                        ProgressObserver *observer = 0) = 0;

protected:
    FileSystem *fs_;
    std::string root_;
    std::string app_;

    virtual std::vector<ActionChoice> actions() const = 0;
};

// The model of the v-Drive at `path`, by folder name as the official apps do, else by its files.
Error identify_smartset(FileSystem *fs, const std::string &path, const DeviceDescriptor **out);

// First SmartSet v-Drive: Advantage 360 labels, then other known labels, then unlabelled
// volumes with Advantage 360 files. `path` gets a trailing slash.
bool find_smartset_volume(FileSystem *fs, std::vector<VolumeInfo> volumes, std::string *path,
                          const DeviceDescriptor **out);

} // namespace kinesis

#endif
