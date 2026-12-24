// SPDX-License-Identifier: GPL-3.0-or-later
#ifndef KINESIS_TUI_ZMK_H
#define KINESIS_TUI_ZMK_H

#include <string>
#include <vector>

#include "tui_screen.h"
#include "zmk_edit.h"

namespace kinesis {

// A ZMK Studio keyboard. There are no drafts: each change is confirmed, saved in the keyboard and
// read back at once, as in the CLI and GUI.
class ZmkTui : public TuiScreen {
public:
    explicit ZmkTui(ZmkRpc *rpc);
    Error init();
    void handle_key(const TuiKey &key, const std::string &timestamp);
    std::vector<std::string> render_lines(int rows, int cols) const;

private:
    enum Mode { BROWSE, JUMP, FUNCTION, PARAM1, PARAM2, CONFIRM };
    ZmkRpc *rpc_;
    ZmkDeviceInfo info_;
    ZmkKeymap keymap_;
    std::vector<ZmkBehavior> behaviors_;
    Mode mode_;
    int layer_;
    int key_;
    mutable int key_scroll_;
    std::string input_; // search text, jump target or parameter
    std::string param1_;
    std::vector<size_t> found_; // behaviors that match the search
    int choice_;
    mutable int choice_scroll_;
    ZmkBinding wanted_;
    bool unsaved_;

    const ZmkLayer &layer() const { return keymap_.layers[static_cast<size_t>(layer_)]; }
    const ZmkBehavior &chosen() const { return behaviors_[found_[static_cast<size_t>(choice_)]]; }
    void select_layer(int next);
    void browse(const TuiKey &key);
    void search();
    void enter(Mode mode);
    void next_step(); // Enter pressed in a text or list mode
    void prepare(const std::string &param2);
    void write();
};

} // namespace kinesis

#endif
