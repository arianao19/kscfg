// SPDX-License-Identifier: GPL-3.0-or-later
#ifndef KINESIS_WORKSPACE_H
#define KINESIS_WORKSPACE_H

#include <string>
#include <vector>

#include "adv360_layout.h"
#include "adv360_led.h"
#include "adv360_settings.h"
#include "adv360_validate.h"
#include "diff.h"
#include "error.h"
#include "session.h"
#include "transaction.h"

namespace kinesis {

struct FileDiffPreview {
    std::string rel_path;
    int changed_lines;
    std::vector<DiffLine> rows;
    FileDiffPreview() : changed_lines(0) {}
};

// High-level Adv360 SmartSet editing workspace. CLI, TUI, and GUI are thin clients of this
// type: it owns loading, edit sessions, validation, diffs, and the write transaction.
class Adv360Workspace {
public:
    Adv360Workspace();

    static Error open(FileSystem *fs, const std::string &device_root,
                      const std::string &app_data_dir, Adv360Workspace *out);

    FileSystem *filesystem() const { return fs_; }
    const std::string &device_root() const { return root_; }
    const std::string &app_data_dir() const { return app_; }
    // Owner action after an interrupted write (see clear_write_lock in transaction.h).
    Error clear_write_lock() { return kinesis::clear_write_lock(fs_, app_); }

    const Adv360Settings &settings() const { return settings_; }
    const EditSession &settings_session() const { return settings_session_; }
    int active_profile() const { return settings_.active_profile(); }
    std::string firmware_right() const { return settings_.firmware_right(); }
    std::string model() const { return settings_.model(); }

    Error load_profile(int profile);
    const Adv360Layout &layout(int profile) const;
    const Adv360LedFile &led(int profile) const;
    bool layout_exists(int profile) const;
    bool led_exists(int profile) const;
    const EditSession &layout_session(int profile) const;
    const EditSession &led_session(int profile) const;

    // Edits operate on the pending session for the profile. Call load_profile first or let
    // these helpers load it. All inputs are validated by the core before mutation.
    Error set_remap(int profile, int layer, const std::string &position,
                    const std::string &action);
    Error set_taphold(int profile, int layer, const std::string &position,
                      const std::string &tap, int ms, const std::string &hold);
    Error set_macro(int profile, int layer, const std::string &trigger,
                    const std::string &cotrigger, const std::vector<std::string> &tokens);
    Error disable_binding(int profile, int layer, const std::string &position);
    Error disable_macro(int profile, int layer, const std::string &trigger,
                        const std::string &cotrigger);
    Error set_led(int profile, int indicator, const std::string &func, bool has_rgb,
                  int r, int g, int b);
    Error patch_setting(const std::string &key, const std::string &value);
    // One step per user action, layout and lighting together.
    Error undo(int profile);
    Error redo(int profile);
    Error apply_preset(int profile, const std::string &preset_id);
    Error reload_profile(int profile);
    Error reload_settings();
    std::vector<std::string> list_backups() const;
    Error restore_backup(int profile, const std::string &backup_name);
    Error export_snapshot(int profile, const std::string &dest_dir) const;
    Error import_snapshot(int profile, const std::string &src_dir);

    bool profile_dirty(int profile) const;
    bool settings_dirty() const { return settings_session_.dirty(); }
    bool any_dirty(int profile) const;
    bool has_unsaved() const; // any profile, or settings
    ValidationReport validation(int profile) const;
    std::vector<FileChange> plan(int profile) const;
    int changed_line_count(int profile) const;
    std::vector<FileDiffPreview> preview(int profile) const;

    // Checks disk vs loaded bases for every file that has pending changes.
    Error check_conflicts(int profile) const;
    Error apply(int profile, const std::string &timestamp, TransactionResult *result,
                ProgressObserver *observer = 0);

    std::string layout_rel_path(int profile) const;
    std::string led_rel_path(int profile) const;
    static std::string settings_rel_path() { return "settings/settings.txt"; }

private:
    struct UndoStep {
        bool layout;
        bool led;
        UndoStep() : layout(false), led(false) {}
    };
    struct ProfileState {
        bool loaded;
        bool layout_exists;
        bool led_on_disk;
        Adv360Layout layout;
        Adv360LedFile led;
        EditSession layout_session;
        EditSession led_session;
        std::vector<UndoStep> undo;
        std::vector<UndoStep> redo;
        ValidationReport layout_report;
        ValidationReport led_report;

        ProfileState() : loaded(false), layout_exists(false), led_on_disk(false) {}
    };

    FileSystem *fs_;
    std::string root_;
    std::string app_;
    Adv360Settings settings_;
    EditSession settings_session_;
    mutable std::vector<ProfileState> profiles_;

    ProfileState *state(int profile);
    const ProfileState *state(int profile) const;
    static bool has_led(const ProfileState &st);
    void revalidate(ProfileState *st);
    void reparse(ProfileState *st);
    void commit(ProfileState *st, const std::string &layout, const std::string &led);
    Error step_history(int profile, bool undo);
    Error load_draft_from(int profile, const std::string &dir);
};

} // namespace kinesis

#endif
