// SPDX-License-Identifier: GPL-3.0-or-later
#ifndef KINESIS_TUI_MODEL_H
#define KINESIS_TUI_MODEL_H

#include <string>
#include <vector>

#include "adv360_catalog.h"
#include "platform/volume.h"
#include "workspace.h"

namespace kinesis {

struct TuiKey {
    enum Kind {
        CHAR = 0,
        UP,
        DOWN,
        LEFT,
        RIGHT,
        ENTER,
        ESC,
        BACKSPACE,
        TAB
    };
    Kind kind;
    char ch;

    TuiKey() : kind(CHAR), ch(0) {}
    static TuiKey character(char c) {
        TuiKey k;
        k.kind = CHAR;
        k.ch = c;
        return k;
    }
    static TuiKey special(Kind kind) {
        TuiKey k;
        k.kind = kind;
        k.ch = 0;
        return k;
    }
};

enum TuiMode {
    TUI_BROWSE = 0,
    TUI_PICKER,
    TUI_CONFIRM_WRITE,
    TUI_ISSUES,
    TUI_HELP,
    TUI_PROMPT,
    TUI_PRESET,
    TUI_BACKUP,
    TUI_CONFIRM_RELOAD,
    TUI_CONFIRM_UNLOCK,
    TUI_CONFIRM_QUIT
};

enum TuiPromptKind {
    TUI_PROMPT_JUMP = 0,
    TUI_PROMPT_TAPHOLD,
    TUI_PROMPT_MACRO,
    TUI_PROMPT_LED,
    TUI_PROMPT_SETTING,
    TUI_PROMPT_EXPORT,
    TUI_PROMPT_IMPORT
};

// Pure, headless-testable TUI state machine. Terminal wiring lives in app/tui_main*.cpp.
class TuiModel {
public:
    TuiModel(Adv360Workspace *ws, int initial_profile);

    Error init();
    void handle_key(const TuiKey &key, const std::string &timestamp);
    std::vector<std::string> render_lines(int rows, int cols) const;

    bool quit() const { return quit_; }
    int profile() const { return profile_; }
    int layer() const { return layer_; }
    int selected() const { return selected_; }
    TuiMode mode() const { return mode_; }
    TuiPromptKind prompt_kind() const { return prompt_kind_; }
    const std::string &prompt_input() const { return prompt_input_; }
    const std::string &status() const { return status_; }
    std::string selected_position() const;
    bool profile_readonly() const { return profile_ == 0; }
    Adv360Workspace *workspace() const { return ws_; }

private:
    Adv360Workspace *ws_;
    int profile_;
    int layer_;
    int selected_;
    mutable int scroll_;
    TuiMode mode_;
    bool quit_;
    std::string status_;
    std::vector<std::string> positions_;
    std::vector<const Adv360ActionDef *> picker_results_;
    std::string query_;
    int picker_selected_;
    mutable int picker_scroll_;
    std::string backup_dir_;
    TuiPromptKind prompt_kind_;
    std::string prompt_input_;
    std::string prompt_title_;
    int preset_selected_;
    std::vector<std::string> backup_entries_;
    int backup_selected_;
    mutable int backup_scroll_;
    mutable int confirm_scroll_;
    std::vector<std::string> lock_info_;

    void build_positions();
    void set_status(const std::string &s) { status_ = s; }
    void set_error(const Error &e);
    bool switch_profile(int delta);
    void cycle_layer(int delta);
    void move_selection(int delta);
    void update_picker_results();
    void open_picker();
    void assign_picker_action();
    void start_write();
    void start_unlock();
    void confirm_write(const std::string &timestamp);
    void open_prompt(TuiPromptKind kind, const std::string &title);
    void submit_prompt();
    std::string entry_summary_at(int position_index) const;
    std::string default_summary_at(int position_index) const;
    std::vector<std::string> render_browse(int rows, int cols) const;
    std::vector<std::string> render_picker(int rows, int cols) const;
    std::vector<std::string> render_confirm(int rows, int cols) const;
    std::vector<std::string> render_issues(int rows, int cols) const;
    std::vector<std::string> render_help(int rows, int cols) const;
    std::vector<std::string> render_prompt(int rows, int cols) const;
    std::vector<std::string> render_preset(int rows, int cols) const;
    std::vector<std::string> render_backup(int rows, int cols) const;
    std::vector<std::string> render_question(const std::vector<std::string> &text, int rows,
                                             int cols) const;
};

// First volume that looks like an Advantage 360 v-Drive, ADV360-labelled ones first.
bool tui_find_source(FileSystem &fs, std::vector<VolumeInfo> volumes, std::string *source);

} // namespace kinesis

#endif
