// SPDX-License-Identifier: GPL-3.0-or-later
// Editing session for Advantage2, Freestyle Pro/Edge/Edge RGB, TKO and Savant Elite2 v-Drives.
// Mirrors the official SmartSet apps: only layout (or pedal) files are written; settings,
// lighting and firmware files are read-only. Writes go through TransactionEngine (backup,
// in-place write, read-back) exactly like Adv360Workspace.
#ifndef KINESIS_LEGACY_WORKSPACE_H
#define KINESIS_LEGACY_WORKSPACE_H

#include <string>
#include <vector>

#include "family_catalog.h"
#include "legacy_format.h"
#include "session.h"
#include "smartset.h"

namespace kinesis {

class LegacyWorkspace : public SmartSetWorkspace {
public:
    LegacyWorkspace();

    // descriptor_id: advantage2, freestyle-pro, freestyle-edge, freestyle-edge-rgb, tko,
    // savant-elite2 (the folder layout alone cannot tell the Freestyle/TKO models apart).
    static Error open(FileSystem *fs, const std::string &device_root,
                      const std::string &app_data_dir, const std::string &descriptor_id,
                      LegacyWorkspace *out);

    const DeviceDescriptor &descriptor() const { return *desc_; }
    const FamilyDef &family() const { return *family_; }

    bool is_pedal_device() const;
    int first_profile() const;
    int last_profile() const;
    int active_profile() const { return active_profile_; }
    int layer_count() const;             // layers in one file (1 or 2)
    int family_layer(int layer) const;   // index into FamilyDef layers (Adv2 Dvorak offset)
    std::string layer_label(int layer) const;
    std::vector<std::string> positions(int layer) const;
    std::string describe(int profile, int layer, const std::string &position, bool *custom) const;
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
    // Macros with co-triggers are kept when loaded, but not created or removed here yet.
    Error set_macro(int profile, int layer, const std::string &trigger,
                    const std::string &cotrigger, const std::vector<std::string> &tokens);
    Error disable_key(int profile, int layer, const std::string &position);
    // The lines go away, as in the official apps.
    Error reset_binding(int profile, int layer, const std::string &position);
    Error reset_macro(int profile, int layer, const std::string &trigger,
                      const std::string &cotrigger);
    // On a pedal device the calls above lead here: one action, several, or none (unassigned).
    Error set_pedal(const std::string &pedal, const std::vector<std::string> &tokens);
    Error undo(int profile);
    Error redo(int profile);
    Error reload_profile(int profile);

    Error restore_backup(int profile, const std::string &backup_name);

    bool profile_dirty(int profile) const;
    ValidationReport validation(int profile) const;
    std::vector<FileChange> plan(int profile) const;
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
    const DeviceDescriptor *desc_;
    const FamilyDef *family_;
    std::string adv2_file_; // active/<startup_file> for Advantage2
    bool dvorak_;
    int active_profile_;
    std::vector<ProfileState> profiles_;

    std::vector<ActionChoice> actions() const;
    ProfileState *state(int profile);
    const ProfileState *state(int profile) const;
    void reparse(ProfileState *st, const std::string &bytes) const;
    Error apply_text(int profile, const std::string &bytes);
};

} // namespace kinesis

#endif
