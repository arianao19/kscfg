// SPDX-License-Identifier: GPL-3.0-or-later
#ifndef KINESIS_TUI_MODEL_H
#define KINESIS_TUI_MODEL_H

#include <string>
#include <vector>

#include "tui_screen.h"
#include "workspace.h"

namespace kinesis {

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
    TUI_CONFIRM_EJECT,
    TUI_CONFIRM_QUIT
};

enum TuiPromptKind {
    TUI_PROMPT_JUMP = 0,
    TUI_PROMPT_TAPHOLD,
    TUI_PROMPT_MACRO,
    TUI_PROMPT_REMOVE_MACRO,
    TUI_PROMPT_LED,
    TUI_PROMPT_EXPORT,
    TUI_PROMPT_IMPORT
};

// Any SmartSet v-Drive. `adv` is the same workspace when it is an Advantage 360 (lighting, presets,
// snapshots and the factory profile 0 exist only there), else 0.
class TuiModel : public TuiScreen {
public:
    typedef Error (*EjectFn)(const std::string &path);
    TuiModel(SmartSetWorkspace *ws, Adv360Workspace *adv, EjectFn eject_fn, int initial_profile);

    Error init();
    void handle_key(const TuiKey &key, const std::string &timestamp);
    std::vector<std::string> render_lines(int rows, int cols) const;

    int profile() const { return profile_; }
    int layer() const { return layer_; }
    int selected() const { return selected_; }
    TuiMode mode() const { return mode_; }
    TuiPromptKind prompt_kind() const { return prompt_kind_; }
    const std::string &prompt_input() const { return prompt_input_; }
    std::string selected_position() const;
    bool profile_readonly() const { return profile_ == 0; }

private:
    SmartSetWorkspace *ws_;
    Adv360Workspace *adv_;
    EjectFn eject_;
    int profile_;
    int layer_;
    int selected_;
    mutable int scroll_;
    TuiMode mode_;
    std::vector<std::string> positions_;
    std::vector<ActionChoice> picker_results_;
    std::string query_;
    int picker_selected_;
    mutable int picker_scroll_;
    TuiPromptKind prompt_kind_;
    std::string prompt_input_;
    std::string prompt_title_;
    int preset_selected_;
    std::vector<std::string> backup_entries_;
    int backup_selected_;
    mutable int backup_scroll_;
    mutable int confirm_scroll_;
    std::vector<std::string> question_;

    void build_positions();
    bool switch_profile(int delta);
    void select_layer(int layer);
    void ask(TuiMode mode, const std::string &question);
    void eject();
    void browse_command(char c);
    void finish_edit(const Error &e, const std::string &done);
    void update_picker_results();
    void open_picker();
    void assign_picker_action();
    void start_write();
    void start_unlock();
    void confirm_write(const std::string &timestamp);
    void open_prompt(TuiPromptKind kind, const std::string &title);
    void submit_prompt();
    std::vector<std::string> render_browse(int rows, int cols) const;
    std::vector<std::string> render_picker(int rows, int cols) const;
    std::vector<std::string> render_confirm(int rows, int cols) const;
    std::vector<std::string> render_issues(int rows, int cols) const;
    std::vector<std::string> render_help(int rows, int cols) const;
    std::vector<std::string> render_prompt(int rows, int cols) const;
    std::vector<std::string> render_preset(int rows, int cols) const;
    std::vector<std::string> render_backup(int rows, int cols) const;
    std::vector<std::string> render_question(int rows, int cols) const;
};

} // namespace kinesis

#endif
