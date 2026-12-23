// SPDX-License-Identifier: GPL-3.0-or-later
// Editing session for Advantage2, Freestyle Pro/Edge/Edge RGB, TKO and Savant Elite2 v-Drives.
// Mirrors the official SmartSet apps: only layout (or pedal) files are written; settings,
// lighting and firmware files are read-only. Writes go through TransactionEngine (backup,
// in-place write, read-back) exactly like Adv360Workspace.
#ifndef KINESIS_LEGACY_WORKSPACE_H
#define KINESIS_LEGACY_WORKSPACE_H

#include <string>
#include <vector>

#include "descriptor.h"
#include "error.h"
#include "family_catalog.h"
#include "legacy_format.h"
#include "session.h"
#include "transaction.h"
#include "workspace.h"

namespace kinesis {

class LegacyWorkspace {
public:
    LegacyWorkspace();

    // descriptor_id: advantage2, freestyle-pro, freestyle-edge, freestyle-edge-rgb, tko,
    // savant-elite2 (the folder layout alone cannot tell the Freestyle/TKO models apart).
    static Error open(FileSystem *fs, const std::string &device_root,
                      const std::string &app_data_dir, const std::string &descriptor_id,
                      LegacyWorkspace *out);

    const DeviceDescriptor &descriptor() const { return *desc_; }
    const FamilyDef &family() const { return *family_; }
    const std::string &device_root() const { return root_; }
    const std::string &app_data_dir() const { return app_; }
    Error clear_write_lock() { return kinesis::clear_write_lock(fs_, app_); }

    bool is_pedal_device() const;
    int first_profile() const;
    int last_profile() const;
    int active_profile() const { return active_profile_; }
    int layer_count() const;             // layers in one file (1 or 2)
    int family_layer(int layer) const;   // index into FamilyDef layers (Adv2 Dvorak offset)
    std::string layer_label(int layer) const;
    std::string layout_rel_path(int profile) const;
    std::string read_only_note() const;  // what the official app also keeps read-only

    Error load_profile(int profile);
    bool layout_exists(int profile) const;
    const LegacyLayout &layout(int profile) const;
    const Se2PedalsFile &pedals() const;
    const EditSession &layout_session(int profile) const;

    // Effective action on a key: custom binding text, else official default, else "".
    std::string describe_key(int profile, int layer, const FamilyKeyDef &key,
                             bool *custom) const;

    Error set_remap(int profile, int layer, const std::string &position, const std::string &action);
    Error set_taphold(int profile, int layer, const std::string &position, const std::string &tap,
                      int ms, const std::string &hold);
    Error set_macro(int profile, int layer, const std::string &trigger,
                    const std::vector<std::string> &tokens);
    // Remove the key's remap/tap-and-hold lines, or its macro without co-triggers, so the key
    // falls back to its default. To disable a key, set_remap(..., "null") as the official app.
    Error reset_binding(int profile, int layer, const std::string &position);
    Error reset_macro(int profile, int layer, const std::string &trigger);
    Error set_pedal(const std::string &pedal, const std::vector<std::string> &tokens);
    Error undo(int profile);
    Error redo(int profile);
    Error reload_profile(int profile);

    std::vector<std::string> list_backups() const;
    Error restore_backup(int profile, const std::string &backup_name);

    bool profile_dirty(int profile) const;
    bool has_unsaved() const; // any profile
    ValidationReport validation(int profile) const;
    std::vector<FileChange> plan(int profile) const;
    std::vector<FileDiffPreview> preview(int profile) const;
    int changed_line_count(int profile) const;
    Error check_conflicts(int profile) const;
    Error apply(int profile, const std::string &timestamp, TransactionResult *result,
                ProgressObserver *observer = 0);

private:
    struct ProfileState {
        bool loaded;
        bool exists;
        LegacyLayout layout;
        Se2PedalsFile pedals;
        EditSession session;
        ProfileState() : loaded(false), exists(false) {}
    };
    FileSystem *fs_;
    const DeviceDescriptor *desc_;
    const FamilyDef *family_;
    std::string root_;
    std::string app_;
    std::string adv2_file_; // active/<startup_file> for Advantage2
    bool dvorak_;
    int active_profile_;
    std::vector<ProfileState> profiles_;

    ProfileState *state(int profile);
    const ProfileState *state(int profile) const;
    void reparse(ProfileState *st, const std::string &bytes) const;
    Error apply_text(int profile, const std::string &bytes);
};

} // namespace kinesis

#endif
