// SPDX-License-Identifier: GPL-3.0-or-later
// Native FLTK GUI for Kinesis SmartSet v-Drives. Thin client of Adv360Workspace (Advantage 360)
// and LegacyWorkspace (Advantage2, Freestyle, TKO, Savant Elite2): no parsing, validation, or
// direct device writes live here. Keyboard artwork and key geometry come from the official
// SmartSet apps (data/ui, GPL-3.0) so the layout looks like the official editor.
#include <FL/Fl.H>
#include <FL/Fl_Browser.H>
#include <FL/Fl_Box.H>
#include <FL/Fl_Button.H>
#include <FL/Fl_Choice.H>
#include <FL/Fl_Hold_Browser.H>
#include <FL/Fl_Image.H>
#include <FL/Fl_Input.H>
#include <FL/Fl_JPEG_Image.H>
#include <FL/Fl_PNG_Image.H>
#include <FL/Fl_Output.H>
#include <FL/Fl_Widget.H>
#include <FL/Fl_Window.H>
#include <FL/fl_ask.H>
#include <FL/fl_draw.H>

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <sstream>
#include <algorithm>
#include <string>
#include <vector>

#include "adv360_catalog.h"
#include "descriptor.h"
#include "device_registry.h"
#include "family_catalog.h"
#include "legacy_workspace.h"
#include "platform/platform.h"
#include "presets.h"
#include "workspace.h"
#include "zmk_edit.h"
#include "zmk_studio.h"

using namespace kinesis;

namespace {

const char *kAppVersion = "0.2.0-m2";

struct GuiState;

struct FormDialog {
    Fl_Window *win;
    Fl_Input *inputs[4];
    int count;
    bool accepted;

    FormDialog(const char *title, int n, const char *const *labels,
               const std::vector<std::string> &initial)
        : win(0), count(n), accepted(false) {
        if (count > 4) count = 4;
        const int w = 460;
        const int h = 70 + count * 36 + 40;
        win = new Fl_Window(w, h, title);
        for (int i = 0; i < count; ++i) {
            inputs[i] = new Fl_Input(150, 20 + i * 36, 290, 26, labels[i]);
            if (i < static_cast<int>(initial.size())) inputs[i]->value(initial[static_cast<size_t>(i)].c_str());
        }
        Fl_Button *ok = new Fl_Button(w / 2 - 110, h - 42, 95, 28, "OK");
        ok->callback(ok_cb, this);
        Fl_Button *cancel = new Fl_Button(w / 2 + 15, h - 42, 95, 28, "Cancel");
        cancel->callback(cancel_cb, this);
        win->end();
        win->set_modal();
        win->callback(cancel_cb, this);
    }

    ~FormDialog() { delete win; }

    bool show(std::vector<std::string> *out) {
        accepted = false;
        win->show();
        while (win->shown()) Fl::wait();
        if (!accepted) return false;
        out->resize(static_cast<size_t>(count));
        for (int i = 0; i < count; ++i) {
            (*out)[static_cast<size_t>(i)] = inputs[i]->value() ? inputs[i]->value() : "";
        }
        return true;
    }

    static void ok_cb(Fl_Widget *, void *data) {
        FormDialog *d = static_cast<FormDialog *>(data);
        d->accepted = true;
        d->win->hide();
    }
    static void cancel_cb(Fl_Widget *, void *data) {
        FormDialog *d = static_cast<FormDialog *>(data);
        d->accepted = false;
        d->win->hide();
    }
};

struct GuiState {
    PlatformFileSystem fs;
    Adv360Workspace ws;
    LegacyWorkspace lws;
    bool legacy; // true when lws is the open workspace
    const FamilyDef *family;
    std::string ui_dir;
    std::string art_family;
    Fl_Image *art;
    Fl_Image *art_scaled;
    Fl_Image *pedal_art;
    Fl_Image *pedal_scaled;
    double art_scale;
    Fl_Choice *model_choice;
    bool opened;
    int profile;
    int layer;
    int selected;
    std::string app_data;
    std::vector<std::string> positions;
    std::vector<const Adv360ActionDef *> filtered_actions;
    std::vector<std::string> legacy_actions;

    Fl_Window *window;
    Fl_Input *source;
    Fl_Input *find_key;
    Fl_Choice *profile_choice;
    Fl_Choice *layer_choice;
    Fl_Browser *keys;
    Fl_Output *detail;
    Fl_Input *action_search;
    Fl_Browser *action_browser;
    Fl_Input *action;
    Fl_Output *status;
    Fl_Widget *canvas;

    GuiState() : legacy(false), family(find_family("adv360")), art(0), art_scaled(0),
                 pedal_art(0), pedal_scaled(0), art_scale(0.0), model_choice(0),
                 opened(false), profile(1), layer(0), selected(0), window(0),
                 source(0), find_key(0), profile_choice(0), layer_choice(0), keys(0),
                 detail(0), action_search(0), action_browser(0), action(0), status(0),
                 canvas(0) {}
};

std::string fmt_int(int v) {
    std::ostringstream oss;
    oss << v;
    return oss.str();
}

std::string entry_text(const Adv360Entry &e) {
    if (e.kind == ADV360_ENTRY_REMAP) {
        return "[" + e.position + "]>[" + e.action + "]";
    }
    if (e.kind == ADV360_ENTRY_TAPHOLD) {
        return "[" + e.taphold.position + "]>[" + e.taphold.tap + "][t&h" +
               fmt_int(e.taphold.ms) + "][" + e.taphold.hold + "]";
    }
    if (e.kind == ADV360_ENTRY_MACRO) {
        std::string out;
        if (e.macro.has_cotrigger) out += "{" + e.macro.cotrigger + "}";
        out += "{" + e.macro.trigger + "}>";
        for (size_t i = 0; i < e.macro.tokens.size(); ++i) out += "{" + e.macro.tokens[i] + "}";
        return out;
    }
    return "";
}

bool profile_readonly(const GuiState *g) { return !g->legacy && g->profile == 0; }

bool file_exists(GuiState *g, const std::string &path) {
    bool exists = false;
    bool is_dir = false;
    return g->fs.stat(path, &exists, &is_dir).ok() && exists && !is_dir;
}

std::string with_slash(const std::string &dir) {
    if (dir.empty() || dir[dir.size() - 1] == '/' || dir[dir.size() - 1] == '\\') return dir;
    return dir + "/";
}

// data/ui next to the executable (dev tree, Windows zip), in the macOS bundle Resources, or
// under share/kscfg (Unix install); KSCFG_DATA_DIR overrides.
std::string find_ui_dir(GuiState *g, const char *argv0) {
    std::vector<std::string> cands;
    const char *env = std::getenv("KSCFG_DATA_DIR");
    if (env && *env) cands.push_back(with_slash(env) + "ui/");
    std::string exe = argv0 ? argv0 : "";
    size_t cut = exe.find_last_of("/\\");
    const std::string dir = (cut == std::string::npos) ? std::string("./") : exe.substr(0, cut + 1);
    cands.push_back(dir + "data/ui/");
    cands.push_back(dir + "../data/ui/");
    cands.push_back(dir + "../Resources/data/ui/");
    cands.push_back(dir + "../share/kscfg/ui/");
    cands.push_back("data/ui/");
    cands.push_back("/usr/local/share/kscfg/ui/");
    cands.push_back("/usr/share/kscfg/ui/");
    for (size_t i = 0; i < cands.size(); ++i) {
        if (file_exists(g, cands[i] + "adv360/background.png")) return cands[i];
    }
    return std::string();
}

Fl_Image *load_art(const std::string &path) {
    Fl_Image *img = 0;
    const std::string low = ascii_lower(path);
    if (low.size() > 4 && low.compare(low.size() - 4, 4, ".png") == 0) {
        img = new Fl_PNG_Image(path.c_str());
    } else {
        img = new Fl_JPEG_Image(path.c_str());
    }
    if (img->w() <= 0 || img->h() <= 0 || img->d() == 0) {
        delete img;
        return 0;
    }
    return img;
}

void drop_art(GuiState *g) {
    delete g->art_scaled;
    delete g->art;
    delete g->pedal_scaled;
    delete g->pedal_art;
    g->art_scaled = g->art = g->pedal_scaled = g->pedal_art = 0;
    g->art_scale = 0.0;
    g->art_family.clear();
}

void ensure_art(GuiState *g) {
    if (!g->family || g->art_family == g->family->id) return;
    drop_art(g);
    g->art_family = g->family->id;
    if (g->ui_dir.empty() || g->family->image[0] == '\0') return;
    const std::string base = g->ui_dir + g->family->id + "/";
    g->art = load_art(base + g->family->image);
    if (std::string(g->family->id) == "adv360") g->pedal_art = load_art(base + "pedal.png");
}

int fam_layer(const GuiState *g) { return g->legacy ? g->lws.family_layer(g->layer) : g->layer; }

void set_status(GuiState *g, const std::string &text) {
    if (g->status) g->status->value(text.c_str());
}

void show_error(GuiState *g, const Error &e) {
    std::ostringstream msg;
    msg << e.message;
    if (!e.detail.empty()) msg << " (" << e.detail << ")";
    if (e.line > 0) msg << " at line " << e.line;
    msg << "\n\nFailed step: " << (e.detail.empty() ? "request" : e.detail);
    if (g && !g->app_data.empty()) {
        msg << "\nBackup location: " << g->app_data << "/backups/<timestamp>";
    }
    msg << "\nRecovery: keep the device connected; do not unplug mid-write. "
           "Inspect Backups or the write journal, retry, or restore a verified backup.";
    set_status(g, "error: " + e.message);
    fl_alert("%s", msg.str().c_str());
}

class GuiWriteProgress : public ProgressObserver {
public:
    GuiWriteProgress()
        : win_(0), label_(0), cancel_(0), canceled_(false) {
        win_ = new Fl_Window(440, 128, "Writing (verified transaction)");
        label_ = new Fl_Box(20, 22, 400, 48, "Planning...");
        label_->align(FL_ALIGN_WRAP | FL_ALIGN_INSIDE);
        cancel_ = new Fl_Button(170, 84, 100, 28, "Cancel");
        cancel_->callback(cancel_cb, this);
        win_->callback(cancel_cb, this); // closing it must not unlock the main window mid-write
        win_->end();
        win_->set_modal();
        win_->show();
        Fl::check();
    }

    ~GuiWriteProgress() {
        if (win_) {
            win_->hide();
            Fl::flush();
            delete win_;
        }
    }

    virtual void on_phase(const std::string &phase, const std::string &detail) {
        if (!label_) return;
        std::string text = phase;
        if (!detail.empty()) text += ": " + detail;
        text += canceled_ ? " (cancelling before device write...)" : "";
        label_->copy_label(text.c_str());
        Fl::check();
    }

    virtual bool cancelled() { return canceled_; }

private:
    Fl_Window *win_;
    Fl_Box *label_;
    Fl_Button *cancel_;
    bool canceled_;

    static void cancel_cb(Fl_Widget *, void *data) {
        GuiWriteProgress *p = static_cast<GuiWriteProgress *>(data);
        p->canceled_ = true;
        if (p->cancel_) {
            p->cancel_->deactivate();
            if (p->label_) p->label_->copy_label("Cancelling before device write...");
        }
        Fl::check();
    }
};

void refresh_list(GuiState *g);

void close_cb(Fl_Widget *w, void *data) {
    *static_cast<bool *>(data) = false;
    if (w && w->window()) w->window()->hide();
}

void reload_cb(Fl_Widget *w, void *data) {
    *static_cast<bool *>(data) = true;
    if (w && w->window()) w->window()->hide();
}

bool show_post_write_verified(GuiState *g, const std::vector<FileChange> &plan,
                              const TransactionResult &res) {
    std::ostringstream msg;
    msg << "Verified: " << res.written.size() << " file(s) written, read back and byte-checked.\n";
    for (size_t i = 0; i < res.written.size(); ++i) msg << "  - " << res.written[i] << "\n";
    if (res.written.empty()) {
        for (size_t i = 0; i < plan.size(); ++i) msg << "  - " << plan[i].rel_path << "\n";
    }
    msg << "Backup: " << res.backup_dir << "\n"
        << (g && g->legacy ? g->lws.descriptor().reload_instruction
                           : adv360_smartset_descriptor().reload_instruction) << "\n"
        << "Safe eject: close files, eject/unmount the v-Drive, then press the device reload hotkey. "
           "Use Reload to re-read disk and verify.";

    Fl_Window *win = new Fl_Window(600, 270, "Post-write verification");
    Fl_Box *box = new Fl_Box(20, 18, 560, 176);
    box->align(FL_ALIGN_WRAP | FL_ALIGN_LEFT | FL_ALIGN_INSIDE);
    box->copy_label(msg.str().c_str());
    bool reload = false;
    Fl_Button *reload_btn = new Fl_Button(320, 218, 130, 30, "Reload from disk");
    reload_btn->callback(reload_cb, &reload);
    Fl_Button *close_btn = new Fl_Button(460, 218, 110, 30, "Close");
    close_btn->callback(close_cb, &reload);
    win->end();
    win->set_modal();
    win->show();
    while (win->shown()) Fl::wait();
    delete win;
    if (reload && g) {
        Error re = g->legacy ? g->lws.reload_profile(g->profile) : g->ws.reload_profile(g->profile);
        if (re.ok() && !g->legacy) re = g->ws.reload_settings();
        if (!re.ok()) show_error(g, re);
        else {
            refresh_list(g);
            set_status(g, "reloaded from disk after verified write");
        }
    }
    return reload;
}

std::string default_or_uncertain(int layer, const std::string &pos) {
    std::string def;
    if (adv360_default_action(layer, pos, &def)) return def;
    return "(uncertain)";
}

// Label shown on a key: the current custom binding, else the official/documented default.
std::string key_label(GuiState *g, const FamilyKeyDef &k, bool *custom, bool *editable) {
    *custom = false;
    const int fl = fam_layer(g);
    *editable = (k.editable_mask & (1u << fl)) != 0 && k.position[fl][0] != '\0';
    if (g->legacy) return g->lws.describe_key(g->profile, g->layer, k, custom);
    const std::string pos = k.position[fl];
    if (!adv360_is_programmable_position(pos)) *editable = false;
    if (!profile_readonly(g)) {
        const Adv360Layout &layout = g->ws.layout(g->profile);
        size_t idx = 0;
        if (layout.find_effective_binding(g->layer, pos, &idx)) {
            *custom = true;
            const Adv360Entry &e = layout.line(idx).entry;
            return e.kind == ADV360_ENTRY_TAPHOLD ? e.taphold.tap + " / " + e.taphold.hold
                                                  : e.action;
        }
    }
    std::string def;
    if (adv360_default_action(g->layer, pos, &def)) return def;
    return k.default_action[fl];
}

void rebuild_positions(GuiState *g) {
    g->positions.clear();
    if (!g->legacy) {
        size_t count = 0;
        const Adv360PositionDef *defs = adv360_positions(&count);
        for (size_t i = 0; i < count; ++i) {
            if (defs[i].programmable) g->positions.push_back(defs[i].token);
        }
        return;
    }
    const int fl = fam_layer(g);
    for (int i = 0; i < g->family->key_count; ++i) {
        const FamilyKeyDef &k = g->family->keys[i];
        if ((k.editable_mask & (1u << fl)) && k.position[fl][0] != '\0') {
            g->positions.push_back(k.position[fl]);
        }
    }
}

// Text after the position name in the key list and the detail line.
std::string key_text(GuiState *g, const std::string &pos, bool *custom) {
    *custom = false;
    if (g->legacy) {
        const FamilyKeyDef *k = family_find_key(*g->family, fam_layer(g), pos);
        return k ? g->lws.describe_key(g->profile, g->layer, *k, custom) : "";
    }
    if (profile_readonly(g)) return default_or_uncertain(g->layer, pos);
    const Adv360Layout &layout = g->ws.layout(g->profile);
    size_t idx = 0;
    if (!layout.find_effective_binding(g->layer, pos, &idx)) return default_or_uncertain(g->layer, pos);
    *custom = true;
    return entry_text(layout.line(idx).entry);
}

// Selected key position, or 0 when nothing valid is selected.
const std::string *selected_pos(const GuiState *g) {
    if (g->selected < 0 || g->selected >= static_cast<int>(g->positions.size())) return 0;
    return &g->positions[static_cast<size_t>(g->selected)];
}

// Shared precondition of every edit action; tells the user why when it fails.
bool can_edit(GuiState *g, bool need_key) {
    if (!g->opened) {
        set_status(g, "open a v-Drive first");
        return false;
    }
    if (profile_readonly(g)) {
        set_status(g, "profile 0 is factory read-only; select profile 1..9");
        return false;
    }
    if (need_key && !selected_pos(g)) {
        set_status(g, "select a key first");
        return false;
    }
    return true;
}

class KeyboardCanvas : public Fl_Widget {
public:
    GuiState *state;
    KeyboardCanvas(int x, int y, int w, int h) : Fl_Widget(x, y, w, h), state(0) {}
    void draw();
    int handle(int event);
};

void select_position(GuiState *g, int index);

void refresh_detail(GuiState *g) {
    const std::string *pos = selected_pos(g);
    if (!g->opened || !pos) {
        g->detail->value("");
        return;
    }
    std::string line = "position " + *pos + "  layer " +
                       (g->legacy ? g->lws.layer_label(g->layer)
                                  : std::string(adv360_layer_token(g->layer))) + "  ";
    bool custom = false;
    const std::string text = key_text(g, *pos, &custom);
    if (custom) line += "custom " + text;
    else if (profile_readonly(g)) line += "factory default " + text + " (read-only)";
    else line += "default " + (text.empty() ? "(not documented)" : text);
    g->detail->value(line.c_str());
}

void refresh_list(GuiState *g) {
    g->keys->clear();
    if (!g->opened) return;
    for (size_t i = 0; i < g->positions.size(); ++i) {
        const std::string &pos = g->positions[i];
        std::string line = pos;
        while (line.size() < 8) line += ' ';
        bool custom = false;
        const std::string text = key_text(g, pos, &custom);
        line += (custom ? "  custom  " : "  default ") + text;
        g->keys->add(line.c_str());
    }
    if (!g->positions.empty()) {
        if (g->selected < 0) g->selected = 0;
        if (g->selected >= static_cast<int>(g->positions.size())) {
            g->selected = static_cast<int>(g->positions.size()) - 1;
        }
        g->keys->select(g->selected + 1);
    }
    refresh_detail(g);
    if (g->canvas) g->canvas->redraw();
}

void select_position(GuiState *g, int index) {
    if (index < 0 || index >= static_cast<int>(g->positions.size())) return;
    g->selected = index;
    g->keys->select(index + 1);
    refresh_detail(g);
    if (g->canvas) g->canvas->redraw();
}

void refresh_actions(GuiState *g) {
    g->action_browser->clear();
    g->filtered_actions.clear();
    g->legacy_actions.clear();
    const std::string query = ascii_lower(ascii_trim(g->action_search->value() ? g->action_search->value() : ""));
    if (g->legacy) {
        for (int i = 0; i < g->family->action_count; ++i) {
            const FamilyActionDef &a = g->family->actions[i];
            if ((a.flags & FAMILY_ACTION_WRITABLE) == 0 || (a.flags & FAMILY_ACTION_HIDDEN)) continue;
            const std::string hay = ascii_lower(std::string(a.token) + " " + a.label + " " + a.group);
            if (!query.empty() && hay.find(query) == std::string::npos) continue;
            g->legacy_actions.push_back(a.token);
            std::string line = a.token;
            while (line.size() < 9) line += ' ';
            line += "  ";
            line += a.label;
            g->action_browser->add(line.c_str());
        }
        if (!g->legacy_actions.empty()) g->action_browser->select(1);
        return;
    }
    size_t count = 0;
    const Adv360ActionDef *actions = adv360_actions(&count);
    for (size_t i = 0; i < count; ++i) {
        const Adv360ActionDef &a = actions[i];
        const std::string hay = ascii_lower(std::string(a.token) + " " + a.description + " " + a.group);
        if (!query.empty() && hay.find(query) == std::string::npos) continue;
        g->filtered_actions.push_back(&a);
        std::string line = a.token;
        while (line.size() < 9) line += ' ';
        line += "  ";
        line += a.description;
        g->action_browser->add(line.c_str());
    }
    if (!g->filtered_actions.empty()) g->action_browser->select(1);
}

void load_current_profile(GuiState *g) {
    if (!g->opened) return;
    if (g->profile > 0) {
        Error e = g->legacy ? g->lws.load_profile(g->profile) : g->ws.load_profile(g->profile);
        if (!e.ok()) {
            show_error(g, e);
            return;
        }
    }
    refresh_list(g);
    set_status(g, "loaded profile " + fmt_int(g->profile) + " layer " +
                     (g->legacy ? g->lws.layer_label(g->layer)
                                : std::string(adv360_layer_token(g->layer))));
}

// Model choice entries: 0 = Auto, then device_descriptors() order.
const DeviceDescriptor *chosen_model(GuiState *g) {
    const int v = g->model_choice ? g->model_choice->value() : 0;
    if (v <= 0) return 0;
    size_t count = 0;
    const DeviceDescriptor *all = device_descriptors(&count);
    return (static_cast<size_t>(v - 1) < count) ? &all[v - 1] : 0;
}

// Folder layout alone cannot tell Freestyle Pro/Edge/Edge RGB/TKO apart, so the volume label
// (as the official apps use it) or the Model choice decides; otherwise ask.
const DeviceDescriptor *detect_model(GuiState *g, const std::string &path, std::string *why) {
    const DeviceDescriptor *d = chosen_model(g);
    if (d) return d;
    std::string trimmed = path;
    while (trimmed.size() > 1 && (trimmed[trimmed.size() - 1] == '/' || trimmed[trimmed.size() - 1] == '\\')) {
        trimmed.erase(trimmed.size() - 1);
    }
    const size_t cut = trimmed.find_last_of("/\\");
    d = find_descriptor_by_label(cut == std::string::npos ? trimmed : trimmed.substr(cut + 1));
    if (d) return d;
    const std::string base = with_slash(path);
    if (file_exists(g, base + "settings/settings.txt")) return find_descriptor_by_id("adv360-smartset");
    if (file_exists(g, base + "active/pedals.txt")) return find_descriptor_by_id("savant-elite2");
    if (file_exists(g, base + "active/state.txt")) return find_descriptor_by_id("advantage2");
    if (file_exists(g, base + "settings/kbd_settings.txt")) {
        *why = "This looks like a Freestyle Pro/Edge/Edge RGB or TKO v-Drive. Choose the model "
               "in the Model list, then Open again.";
    } else {
        *why = "No SmartSet v-Drive files found in this folder.";
    }
    return 0;
}

void setup_mode_controls(GuiState *g) {
    g->profile_choice->clear();
    g->layer_choice->clear();
    if (g->legacy) {
        for (int p = g->lws.first_profile(); p <= g->lws.last_profile(); ++p) {
            g->profile_choice->add(fmt_int(p).c_str());
        }
        for (int l = 0; l < g->lws.layer_count(); ++l) {
            // '/' would make an FLTK submenu
            std::string label = g->lws.layer_label(l);
            for (size_t i = 0; i < label.size(); ++i) if (label[i] == '/') label[i] = '-';
            g->layer_choice->add(label.c_str());
        }
    } else {
        g->profile_choice->add("0 factory (read-only)");
        for (int i = 1; i <= 9; ++i) g->profile_choice->add(fmt_int(i).c_str());
        g->layer_choice->add("base");
        g->layer_choice->add("keypad");
        g->layer_choice->add("function1");
        g->layer_choice->add("function2");
        g->layer_choice->add("function3");
    }
}

int profile_choice_index(const GuiState *g, int profile) {
    return g->legacy ? profile - g->lws.first_profile() : profile;
}

// True when no draft would be lost, or the user agrees to lose it.
bool may_discard_drafts(GuiState *g, const char *action) {
    if (!g->opened || !(g->legacy ? g->lws.has_unsaved() : g->ws.has_unsaved())) return true;
    return fl_choice("Some edits are not written to the keyboard yet. %s and lose them?",
                     "Keep editing", "Discard edits", 0, action) == 1;
}

// `known` is the model when the caller already identified it (Scan, by volume label).
void gui_open(GuiState *g, const std::string &path, const DeviceDescriptor *known) {
    if (!may_discard_drafts(g, "Open")) return;
    std::string why;
    const DeviceDescriptor *d = known ? known : detect_model(g, path, &why);
    if (!d) {
        set_status(g, why);
        fl_message("%s", why.c_str());
        return;
    }
    if (d->dialect == "adv360") {
        Adv360Workspace ws;
        Error e = Adv360Workspace::open(&g->fs, path, g->app_data, &ws);
        if (!e.ok()) {
            show_error(g, e);
            return;
        }
        g->ws = ws;
        g->legacy = false;
        g->family = find_family("adv360");
        const int active = g->ws.active_profile();
        g->profile = (active >= 1 && active <= 9) ? active : 1;
    } else {
        LegacyWorkspace lws;
        Error e = LegacyWorkspace::open(&g->fs, path, g->app_data, d->id, &lws);
        if (!e.ok()) {
            show_error(g, e);
            return;
        }
        g->lws = lws;
        g->legacy = true;
        g->family = &g->lws.family();
        g->profile = g->lws.active_profile();
        if (g->profile < g->lws.first_profile() || g->profile > g->lws.last_profile()) {
            g->profile = g->lws.first_profile();
        }
    }
    g->opened = true;
    setup_mode_controls(g);
    g->profile_choice->value(profile_choice_index(g, g->profile));
    g->layer = 0;
    g->layer_choice->value(0);
    g->selected = 0;
    rebuild_positions(g);
    ensure_art(g);
    if (g->window) {
        const std::string title = std::string("kscfg (community) - ") + d->display_name;
        g->window->copy_label(title.c_str());
    }
    load_current_profile(g);
    refresh_actions(g);
    if (g->legacy) set_status(g, d->display_name + ": " + g->lws.read_only_note());
}

void cb_open(Fl_Widget *, void *data) {
    GuiState *g = static_cast<GuiState *>(data);
    const std::string path = g->source->value() ? g->source->value() : "";
    gui_open(g, path, 0);
}

// Official app finds the v-Drive by its ADV360 label; prefer those, keep the folder fallback.
static bool volume_labelled_adv360(const VolumeInfo &v) {
    const DeviceDescriptor *d = find_descriptor_by_label(v.label);
    return d != 0 && d->id == "adv360-smartset";
}

static bool volume_labelled_kinesis(const VolumeInfo &v) {
    return find_descriptor_by_label(v.label) != 0;
}

void cb_scan(Fl_Widget *, void *data) {
    GuiState *g = static_cast<GuiState *>(data);
    std::vector<VolumeInfo> volumes;
    Error e = platform_list_volumes(&volumes);
    if (!e.ok()) {
        show_error(g, e);
        return;
    }
    // Known SmartSet labels first (Advantage 360 before the others), then unlabelled folders.
    std::stable_partition(volumes.begin(), volumes.end(), volume_labelled_kinesis);
    std::stable_partition(volumes.begin(), volumes.end(), volume_labelled_adv360);
    for (size_t i = 0; i < volumes.size(); ++i) {
        const std::string base = with_slash(volumes[i].path);
        const DeviceDescriptor *d = find_descriptor_by_label(volumes[i].label);
        bool ok = false;
        if (d && d->dialect != "adv360") {
            ok = file_exists(g, base + d->settings_folder + "/" + d->settings_file);
        } else {
            bool exists = false;
            bool is_dir = false;
            ok = file_exists(g, base + "settings/settings.txt") &&
                 g->fs.stat(base + "layouts", &exists, &is_dir).ok() && exists && is_dir;
        }
        if (!ok) continue;
        g->source->value(base.c_str());
        if (d && g->model_choice) g->model_choice->value(0); // the label decides, not an old choice
        gui_open(g, base, d);
        return;
    }
    const std::string msg = "No SmartSet v-Drive detected. " +
                            adv360_smartset_descriptor().open_vdrive_instruction +
                            " Other models: see their manual's v-Drive shortcut.";
    set_status(g, msg);
    fl_message("%s", msg.c_str());
}

void cb_about(Fl_Widget *, void *data) {
    GuiState *g = static_cast<GuiState *>(data);
    std::string msg = "kscfg ";
    msg += kAppVersion;
    msg += "\n\nUnofficial community tool; not affiliated with Kinesis Corporation.\n"
           "Scope: supported Kinesis SmartSet/v-Drive and ZMK Studio devices only,\n"
           "not all ergonomic or split keyboards.\n"
           "License: GPL-3.0-or-later\n"
           "Source: https://github.com/arianao19/kscfg\n"
           "GUI: FLTK (LGPL with static-link exception)\n"
           "Keyboard images and key data: KinesisCorporation/SmartSetApps (GPL-3.0).\n"
           "Reference data: MileniumTick/advantage360-manager and bengous/adv360 (MIT).\n"
           "No network, no telemetry, no firmware flashing.\n\n"
           "Keyboard shortcuts: Ctrl+O open, Ctrl+R scan, Ctrl+F find key, Ctrl+Z undo,\n"
           "Ctrl+Y redo, Ctrl+S write review, F5 validate, F1 help/about.\n"
           "Keyboard-only: Tab/Shift+Tab move focus; Enter/Space activate; Esc closes dialogs.\n\n"
           "Registered device descriptors:\n";
    size_t dcount = 0;
    const DeviceDescriptor *descs = device_descriptors(&dcount);
    for (size_t i = 0; i < dcount; ++i) {
        msg += "  - ";
        msg += descs[i].display_name;
        msg += " (";
        msg += descs[i].id;
        msg += ")\n";
    }
    set_status(g, "About: unofficial community tool");
    fl_message("%s", msg.c_str());
}


// Shows one ZMK Studio keyboard and changes one key at a time. The link stays open while it is shown.
struct ZmkEditor {
    ZmkRpc *rpc;
    ZmkKeymap keymap;
    std::vector<ZmkBehavior> behaviors;
    Fl_Window *win;
    Fl_Choice *layer;
    Fl_Hold_Browser *keys;
    Fl_Choice *behavior;
    Fl_Input *param1;
    Fl_Input *param2;
    Fl_Box *help;
    std::string help_text;

    explicit ZmkEditor(ZmkRpc *r) : rpc(r), win(0) {}
    ~ZmkEditor() { delete win; }

    static void alert(const Error &e) {
        fl_alert("%s%s%s", e.message.c_str(), e.detail.empty() ? "" : "\n\n", e.detail.c_str());
    }

    Error load() {
        Error e = rpc->get_keymap(&keymap);
        if (e.ok()) e = rpc->get_behaviors(&behaviors);
        if (e.ok() && keymap.layers.empty()) e = make_error(ERR_PARSE, "keyboard reports no layers");
        return e;
    }

    // Menu text goes in with replace(), because add() gives '/' a meaning.
    static void add_item(Fl_Choice *choice, const std::string &text) {
        choice->replace(choice->add("-"), text.c_str());
    }

    void show(const std::string &title) {
        win = new Fl_Window(640, 520, "ZMK Studio");
        win->copy_label(title.c_str());
        layer = new Fl_Choice(70, 12, 200, 26, "Layer:");
        for (size_t i = 0; i < keymap.layers.size(); ++i) {
            const std::string name = printable(keymap.layers[i].name);
            add_item(layer, name.empty() ? format_uint(static_cast<int>(keymap.layers[i].id)) : name);
        }
        layer->value(0);
        layer->callback(layer_cb, this);
        keys = new Fl_Hold_Browser(12, 46, 300, 462);
        keys->format_char(0);
        keys->callback(key_cb, this);
        behavior = new Fl_Choice(410, 46, 218, 26, "Function:");
        for (size_t i = 0; i < behaviors.size(); ++i) add_item(behavior, printable(behaviors[i].name));
        behavior->callback(behavior_cb, this);
        param1 = new Fl_Input(410, 80, 218, 26, "param1:");
        param2 = new Fl_Input(410, 114, 218, 26, "param2:");
        help = new Fl_Box(324, 148, 304, 270);
        help->align(FL_ALIGN_TOP_LEFT | FL_ALIGN_INSIDE | FL_ALIGN_WRAP);
        Fl_Button *save = new Fl_Button(410, 430, 218, 30, "Change key...");
        save->callback(save_cb, this);
        Fl_Button *close = new Fl_Button(410, 470, 218, 30, "Close");
        close->callback(close_cb, this);
        win->end();
        win->set_modal();
        fill_keys();
        win->show();
        while (win->shown()) Fl::wait();
    }

    const ZmkLayer &current() const { return keymap.layers[static_cast<size_t>(layer->value())]; }

    void fill_keys() {
        const int line = keys->value();
        const int top = keys->topline();
        keys->clear();
        const std::vector<ZmkBinding> &b = current().bindings;
        for (size_t i = 0; i < b.size(); ++i) {
            keys->add((format_uint(static_cast<int>(i)) + "   " + zmk_describe_binding(b[i], behaviors, keymap)).c_str());
        }
        if (keys->size() > 0) keys->value(line >= 1 && line <= keys->size() ? line : 1);
        keys->topline(top > 0 ? top : 1);
        pick_behavior();
    }

    void pick_behavior() {
        const int line = keys->value();
        if (line < 1) return;
        const int32_t id = current().bindings[static_cast<size_t>(line - 1)].behavior_id;
        for (size_t i = 0; i < behaviors.size(); ++i) {
            if (behaviors[i].id == static_cast<uint32_t>(id)) behavior->value(static_cast<int>(i));
        }
        param1->value("");
        param2->value("");
        show_help();
    }

    void show_help() {
        help_text.clear();
        if (behavior->value() >= 0) {
            const std::vector<std::string> lines =
                zmk_describe_parameters(behaviors[static_cast<size_t>(behavior->value())]);
            for (size_t i = 0; i < lines.size(); ++i) help_text += lines[i] + "\n\n";
            if (lines.empty()) help_text = "This function takes no values.";
            else help_text += "KEY is a token such as a, lshf+a, spc or vol+, or a ZMK code like 0x70004.";
        }
        help->label(help_text.c_str());
        win->redraw();
    }

    void save() {
        const int line = keys->value();
        if (line < 1 || behavior->value() < 0) return;
        const ZmkLayer &at = current();
        const ZmkBinding old = at.bindings[static_cast<size_t>(line - 1)];
        ZmkBinding wanted;
        const std::string id = format_uint(static_cast<int>(behaviors[static_cast<size_t>(behavior->value())].id));
        Error e = zmk_make_binding(behaviors, keymap, id, ascii_trim(param1->value()), ascii_trim(param2->value()),
                                   &wanted);
        bool unsaved = false;
        if (e.ok()) e = rpc->check_unsaved_changes(&unsaved);
        if (!e.ok()) { alert(e); return; }
        if (zmk_same_binding(old, wanted)) { fl_message("%s", "The key already does this."); return; }
        const std::string plan = "Key " + format_uint(line - 1) + " on layer " + layer->text() + "\n\n- " +
                                 zmk_describe_binding(old, behaviors, keymap) + "\n+ " +
                                 zmk_describe_binding(wanted, behaviors, keymap) +
                                 (unsaved ? std::string("\n\nNote: ") + kZmkUnsavedNote : std::string());
        if (fl_choice("%s", "Cancel", "Save in keyboard", 0, plan.c_str()) != 1) return;
        e = zmk_write_binding(rpc, at.id, line - 1, old, wanted);
        if (!e.ok()) alert(e);
        e = rpc->get_keymap(&keymap);
        if (e.ok() && static_cast<size_t>(layer->value()) < keymap.layers.size()) {
            fill_keys();
            return;
        }
        // Without a fresh keymap the list would show guesses.
        if (!e.ok()) alert(e);
        win->hide();
    }

    static void layer_cb(Fl_Widget *, void *data) { static_cast<ZmkEditor *>(data)->fill_keys(); }
    static void key_cb(Fl_Widget *, void *data) { static_cast<ZmkEditor *>(data)->pick_behavior(); }
    static void behavior_cb(Fl_Widget *, void *data) { static_cast<ZmkEditor *>(data)->show_help(); }
    static void save_cb(Fl_Widget *, void *data) { static_cast<ZmkEditor *>(data)->save(); }
    static void close_cb(Fl_Widget *, void *data) { static_cast<ZmkEditor *>(data)->win->hide(); }
};

void cb_zmk(Fl_Widget *, void *data) {
    GuiState *g = static_cast<GuiState *>(data);
    std::vector<std::string> ports = platform_list_serial_ports();
    std::string default_path = ports.empty() ? std::string() : ports[0];
    std::vector<BleDevice> keyboards;
    const Error ble_error = platform_list_ble_devices(&keyboards);
    if (!keyboards.empty()) default_path = "ble:" + keyboards[0].id;
    const char *labels[] = {"USB port or ble:ID:"};
    std::vector<std::string> init;
    init.push_back(default_path);
    FormDialog dlg("ZMK Studio (Advantage 360 Professional)", 1, labels, init);
    std::vector<std::string> vals;
    if (!dlg.show(&vals)) return;
    const std::string path = ascii_trim(vals[0]);
    if (path.empty()) {
        std::string msg = "Enter a USB CDC serial device path (e.g. /dev/cu.usbmodem... or COM3).\n\nBluetooth: ";
        msg += ble_error.ok() ? "no connected keyboard with ZMK Studio found; pair it in the system settings."
                              : ble_error.message;
        fl_alert("%s", msg.c_str());
        return;
    }
    const bool use_ble = path.compare(0, 4, "ble:") == 0;
    PlatformSerialTransport serial;
    BleTransport ble;
    Error e = use_ble ? ble.open(path.substr(4)) : serial.open(path);
    if (!e.ok()) { ZmkEditor::alert(e); return; }
    ZmkRpc rpc(use_ble ? static_cast<ZmkTransport *>(&ble) : &serial);
    ZmkDeviceInfo info;
    e = rpc.get_device_info(&info);
    if (!e.ok()) {
        std::string msg = e.message;
        if (!e.detail.empty()) msg += " (" + e.detail + ")";
        msg += "\n\nThe device may not run ZMK Studio-compatible firmware. "
               "Use the official Kinesis Clique / ZMK Studio upgrade path. "
               "No changes were written and no firmware was touched.";
        set_status(g, "ZMK Studio query failed: incompatible firmware or no response");
        fl_alert("%s", msg.c_str());
        return;
    }
    ZmkEditor editor(&rpc);
    e = editor.load();
    if (!e.ok()) { ZmkEditor::alert(e); return; }
    set_status(g, "ZMK Studio keyboard open");
    editor.show("ZMK Studio: " + printable(info.name));
    set_status(g, "ZMK Studio keyboard closed");
}

void cb_profile(Fl_Widget *, void *data) {
    GuiState *g = static_cast<GuiState *>(data);
    if (!g->opened) return;
    if (g->legacy) {
        const int next = g->profile_choice->value() + g->lws.first_profile();
        if (next == g->profile) return;
        Error e = g->lws.load_profile(next);
        if (!e.ok()) {
            show_error(g, e);
            g->profile_choice->value(profile_choice_index(g, g->profile));
            return;
        }
        g->profile = next;
        refresh_list(g);
        set_status(g, "profile " + fmt_int(g->profile) +
                         (g->lws.layout_exists(next) ? "" : " (empty; file is created on Write)"));
        return;
    }
    const int next = g->profile_choice->value(); // 0 => factory read-only; 1..9 profiles
    if (next == g->profile) return;
    if (next == 0) {
        g->profile = 0;
        refresh_list(g);
        set_status(g, "profile 0 is factory read-only");
        return;
    }
    Error e = g->ws.load_profile(next);
    if (!e.ok()) {
        show_error(g, e);
        g->profile_choice->value(g->profile);
        return;
    }
    g->profile = next;
    refresh_list(g);
    set_status(g, "profile " + fmt_int(g->profile));
}

void cb_layer(Fl_Widget *, void *data) {
    GuiState *g = static_cast<GuiState *>(data);
    g->layer = g->layer_choice->value();
    if (g->legacy) {
        // Freestyle/TKO/Adv2 keys carry their own token on each layer.
        rebuild_positions(g);
        g->selected = 0;
    }
    refresh_list(g);
    set_status(g, "layer " + (g->legacy ? g->lws.layer_label(g->layer)
                                        : std::string(adv360_layer_token(g->layer))));
}

void cb_select_key(Fl_Widget *, void *data) {
    GuiState *g = static_cast<GuiState *>(data);
    const int idx = g->keys->value() - 1;
    if (idx >= 0 && idx < static_cast<int>(g->positions.size())) select_position(g, idx);
}

void cb_find_key(Fl_Widget *, void *data) {
    GuiState *g = static_cast<GuiState *>(data);
    const std::string want = ascii_lower(ascii_trim(g->find_key->value() ? g->find_key->value() : ""));
    if (want.empty()) return;
    for (size_t i = 0; i < g->positions.size(); ++i) {
        if (ascii_lower(g->positions[i]) == want) {
            select_position(g, static_cast<int>(i));
            set_status(g, "found position " + want);
            return;
        }
    }
    set_status(g, "position not found: " + want);
}

void cb_action_search(Fl_Widget *, void *data) {
    GuiState *g = static_cast<GuiState *>(data);
    refresh_actions(g);
}

void cb_action_select(Fl_Widget *, void *data) {
    GuiState *g = static_cast<GuiState *>(data);
    const int idx = g->action_browser->value() - 1;
    if (g->legacy) {
        if (idx >= 0 && idx < static_cast<int>(g->legacy_actions.size())) {
            g->action->value(g->legacy_actions[static_cast<size_t>(idx)].c_str());
        }
        return;
    }
    if (idx >= 0 && idx < static_cast<int>(g->filtered_actions.size())) {
        g->action->value(g->filtered_actions[static_cast<size_t>(idx)]->token);
    }
}

void cb_assign(Fl_Widget *, void *data) {
    GuiState *g = static_cast<GuiState *>(data);
    if (!can_edit(g, true)) return;
    const std::string token = ascii_trim(g->action->value() ? g->action->value() : "");
    const std::string &pos = *selected_pos(g);
    Error e;
    if (g->legacy && g->lws.is_pedal_device()) {
        e = g->lws.set_pedal(pos, std::vector<std::string>(1, token));
    } else if (g->legacy) {
        e = g->lws.set_remap(g->profile, g->layer, pos, token);
    } else {
        e = g->ws.set_remap(g->profile, g->layer, pos, token);
    }
    if (!e.ok()) {
        show_error(g, e);
        return;
    }
    g->action->value("");
    refresh_list(g);
    set_status(g, "assigned " + pos + " -> " + token);
}

void cb_disable(Fl_Widget *, void *data) {
    GuiState *g = static_cast<GuiState *>(data);
    if (!can_edit(g, true)) return;
    const std::string &pos = *selected_pos(g);
    Error e;
    if (g->legacy && g->lws.is_pedal_device()) {
        e = g->lws.set_pedal(pos, std::vector<std::string>()); // official: "[pedal]>" = unassigned
    } else if (g->legacy) {
        e = g->lws.reset_binding(g->profile, g->layer, pos);
        if (e.code == ERR_NOT_FOUND) e = g->lws.reset_macro(g->profile, g->layer, pos);
    } else {
        e = g->ws.disable_binding(g->profile, g->layer, pos);
    }
    if (!e.ok()) {
        show_error(g, e);
        return;
    }
    refresh_list(g);
    if (g->legacy && g->lws.is_pedal_device()) {
        set_status(g, "reset " + pos + " (pedal unassigned)");
    } else if (g->legacy) {
        set_status(g, "reset " + pos + " (its line removed, key back to default)");
    } else {
        set_status(g, "reset " + pos + " (custom line kept with '*', key back to default)");
    }
}

void cb_taphold(Fl_Widget *, void *data) {
    GuiState *g = static_cast<GuiState *>(data);
    if (!can_edit(g, true)) return;
    if (g->legacy && !g->lws.descriptor().has_taphold) {
        set_status(g, "tap-and-hold is not available on this model");
        return;
    }
    const char *labels[] = {"Tap action", "Hold action", "Threshold ms (1..999)"};
    std::vector<std::string> init;
    init.push_back(g->legacy ? *selected_pos(g) : "a");
    init.push_back(g->legacy ? "lctrl" : "lctr");
    init.push_back("250"); // Kinesis-recommended delay (Direct Programming Guide)
    FormDialog dlg("Tap-and-Hold", 3, labels, init);
    std::vector<std::string> vals;
    if (!dlg.show(&vals)) return;
    int ms = 0;
    if (!parse_uint(ascii_trim(vals[2]), &ms)) {
        fl_alert("threshold ms must be a number 1..999");
        return;
    }
    const std::string &pos = *selected_pos(g);
    Error e = g->legacy ? g->lws.set_taphold(g->profile, g->layer, pos, ascii_trim(vals[0]), ms,
                                             ascii_trim(vals[1]))
                        : g->ws.set_taphold(g->profile, g->layer, pos, ascii_trim(vals[0]), ms,
                                            ascii_trim(vals[1]));
    if (!e.ok()) { show_error(g, e); return; }
    const Adv360ActionDef *ta = g->legacy ? 0 : adv360_find_action(ascii_trim(vals[0]));
    const Adv360ActionDef *ha = g->legacy ? 0 : adv360_find_action(ascii_trim(vals[1]));
    const bool layer_token = (ta && (ascii_lower(ta->group) == "layer" || ascii_lower(ta->group) == "profile")) ||
                             (ha && (ascii_lower(ha->group) == "layer" || ascii_lower(ha->group) == "profile"));
    if (layer_token) {
        fl_message("%s", "Note: the official SmartSet app stopped offering layer/profile tokens in "
                         "tap-and-hold (2026-09). Existing lines still load. A layer-shift hold "
                         "(e.g. fn1s) is verified working on firmware 1.0.80; test other "
                         "combinations on the keyboard.");
    }
    refresh_list(g);
    set_status(g, "tap-and-hold set as draft");
}

void cb_macro(Fl_Widget *, void *data) {
    GuiState *g = static_cast<GuiState *>(data);
    const bool pedal = g->legacy && g->lws.is_pedal_device();
    if (!can_edit(g, pedal)) return;
    if (pedal) {
        // Savant Elite2: several actions / press-release strokes on one pedal (official
        // "multiple keys" mode), e.g. -lctrl,c,+lctrl.
        const char *plabels[] = {"Pedal actions (comma/space; -key press, +key release)"};
        std::vector<std::string> pinit(1, "-lctrl,c,+lctrl");
        FormDialog pdlg("Pedal actions", 1, plabels, pinit);
        std::vector<std::string> pvals;
        if (!pdlg.show(&pvals)) return;
        std::vector<std::string> ptokens;
        if (!split_tokens(pvals[0], &ptokens)) {
            fl_alert("enter at least one action");
            return;
        }
        Error pe = g->lws.set_pedal(*selected_pos(g), ptokens);
        if (!pe.ok()) { show_error(g, pe); return; }
        refresh_list(g);
        set_status(g, "pedal actions saved as draft");
        return;
    }
    const char *labels[] = {"Trigger", "Co-trigger (empty = none)", "Tokens (comma/space)"};
    std::vector<std::string> init;
    const std::string *sel = selected_pos(g);
    init.push_back(g->legacy ? (sel ? *sel : std::string()) : "hk4");
    init.push_back("");
    init.push_back("h,i");
    FormDialog dlg("Macro editor", 3, labels, init);
    std::vector<std::string> vals;
    if (!dlg.show(&vals)) return;
    std::vector<std::string> tokens;
    if (!split_tokens(vals[2], &tokens)) {
        fl_alert("macro needs at least one token");
        return;
    }
    Error e;
    if (g->legacy) {
        if (!ascii_trim(vals[1]).empty()) {
            fl_alert("co-triggers are kept when loaded but not created here for this model yet");
            return;
        }
        e = g->lws.set_macro(g->profile, g->layer, ascii_trim(vals[0]), tokens);
    } else {
        e = g->ws.set_macro(g->profile, g->layer, ascii_trim(vals[0]), ascii_trim(vals[1]), tokens);
    }
    if (!e.ok()) { show_error(g, e); return; }
    refresh_list(g);
    set_status(g, "macro saved as draft");
}

// Features that exist only for the Advantage 360 here; legacy files they would touch stay
// read-only (never written), so nothing can be damaged by trying.
bool adv360_only(GuiState *g, const char *what) {
    if (!g->legacy) return false;
    const std::string msg = std::string(what) + " is not available for " +
                            g->lws.descriptor().display_name + " in this version. " +
                            g->lws.read_only_note();
    set_status(g, msg);
    fl_message("%s", msg.c_str());
    return true;
}

void cb_led(Fl_Widget *, void *data) {
    GuiState *g = static_cast<GuiState *>(data);
    if (adv360_only(g, "Lighting editing")) return;
    if (!can_edit(g, false)) return;
    const char *labels[] = {"Indicator (1..6)", "Function (caps/prof/nkro/nmlk/sclk/batt/null/layd..lay3)", "RGB R,G,B (empty for batt/null)"};
    std::vector<std::string> init;
    init.push_back("1");
    init.push_back("caps");
    init.push_back("255,0,0");
    FormDialog dlg("LED editor", 3, labels, init);
    std::vector<std::string> vals;
    if (!dlg.show(&vals)) return;
    int ind = 0;
    if (!parse_uint(ascii_trim(vals[0]), &ind) || ind < 1 || ind > 6) {
        fl_alert("indicator must be 1..6");
        return;
    }
    const std::string func = ascii_lower(ascii_trim(vals[1]));
    bool has_rgb = false;
    int r = 0, g2 = 0, b = 0;
    if (!ascii_trim(vals[2]).empty()) {
        if (!parse_rgb(ascii_trim(vals[2]), &r, &g2, &b)) {
            fl_alert("RGB must be R,G,B in 0..255");
            return;
        }
        has_rgb = true;
    }
    Error e = g->ws.set_led(g->profile, ind - 1, func, has_rgb, r, g2, b);
    if (!e.ok()) { show_error(g, e); return; }
    refresh_list(g);
    set_status(g, "LED updated as draft");
}

void cb_settings(Fl_Widget *, void *data) {
    GuiState *g = static_cast<GuiState *>(data);
    if (!g->opened) return;
    if (adv360_only(g, "Settings")) return;
    std::vector<std::string> init;
    std::string v;
    if (g->ws.settings().get("profile", &v)) init.push_back(v); else init.push_back("1");
    if (g->ws.settings().get("status", &v)) init.push_back(v); else init.push_back("2");
    if (g->ws.settings().get("lock", &v)) init.push_back(v); else init.push_back("OFF");
    // Official 360 app never writes settings.txt; show values and the keyboard shortcuts.
    fl_message("settings.txt is read-only (same as the official SmartSet app).\n\n"
               "Active profile: %s\nStatus report speed: %s\nProgram lock: %s\n\n"
               "Change on the keyboard:\n  SmartSet + 1..9 = load profile\n"
               "  SmartSet + Right Ctrl + L = program lock on/off",
               init[0].c_str(), init[1].c_str(), init[2].c_str());
}

void cb_presets(Fl_Widget *, void *data) {
    GuiState *g = static_cast<GuiState *>(data);
    if (adv360_only(g, "Presets")) return;
    if (!can_edit(g, false)) return;
    const char *labels[] = {"Preset id (dvorak, colemak, workman, mac-thumbs, linux-thumbs)"};
    std::vector<std::string> init;
    init.push_back("dvorak");
    FormDialog dlg("Apply preset draft", 1, labels, init);
    std::vector<std::string> vals;
    if (!dlg.show(&vals)) return;
    Error e = g->ws.apply_preset(g->profile, ascii_lower(ascii_trim(vals[0])));
    if (!e.ok()) { show_error(g, e); return; }
    refresh_list(g);
    set_status(g, "preset applied as draft; review with Write");
}

void cb_backups(Fl_Widget *, void *data) {
    GuiState *g = static_cast<GuiState *>(data);
    if (!can_edit(g, false)) return;
    std::vector<std::string> backups = g->legacy ? g->lws.list_backups() : g->ws.list_backups();
    if (backups.empty()) {
        fl_message("No backups found.");
        return;
    }
    std::string list;
    for (size_t i = 0; i < backups.size(); ++i) {
        list += backups[i];
        list += "\n";
    }
    fl_message("Backups:\n%s", list.c_str());
    const char *labels[] = {"Backup timestamp (empty = latest)"};
    std::vector<std::string> init;
    init.push_back(backups[backups.size() - 1]);
    FormDialog dlg("Restore backup as draft", 1, labels, init);
    std::vector<std::string> vals;
    if (!dlg.show(&vals)) return;
    std::string name = ascii_trim(vals[0]);
    if (name.empty()) name = backups[backups.size() - 1];
    Error e = g->legacy ? g->lws.restore_backup(g->profile, name)
                        : g->ws.restore_backup(g->profile, name);
    if (!e.ok()) { show_error(g, e); return; }
    refresh_list(g);
    set_status(g, "backup restored as draft; review with Write");
}

void cb_export(Fl_Widget *, void *data) {
    GuiState *g = static_cast<GuiState *>(data);
    if (!g->opened) return;
    if (adv360_only(g, "Export")) return;
    const char *labels[] = {"Export directory"};
    std::vector<std::string> init;
    init.push_back("/tmp/kinesis-snapshot");
    FormDialog dlg("Export profile snapshot", 1, labels, init);
    std::vector<std::string> vals;
    if (!dlg.show(&vals)) return;
    Error e = g->ws.export_snapshot(g->profile, ascii_trim(vals[0]));
    if (!e.ok()) { show_error(g, e); return; }
    set_status(g, "exported profile to " + ascii_trim(vals[0]));
}

void cb_import(Fl_Widget *, void *data) {
    GuiState *g = static_cast<GuiState *>(data);
    if (adv360_only(g, "Import")) return;
    if (!can_edit(g, false)) return;
    const char *labels[] = {"Import directory (contains manifest.txt)"};
    std::vector<std::string> init;
    init.push_back("/tmp/kinesis-snapshot");
    FormDialog dlg("Import snapshot as draft", 1, labels, init);
    std::vector<std::string> vals;
    if (!dlg.show(&vals)) return;
    Error e = g->ws.import_snapshot(g->profile, ascii_trim(vals[0]));
    if (!e.ok()) { show_error(g, e); return; }
    refresh_list(g);
    set_status(g, "snapshot imported as draft");
}

void undo_or_redo(GuiState *g, bool undo) {
    if (!can_edit(g, false)) return;
    Error e;
    if (g->legacy) e = undo ? g->lws.undo(g->profile) : g->lws.redo(g->profile);
    else e = undo ? g->ws.undo(g->profile) : g->ws.redo(g->profile);
    if (!e.ok()) {
        set_status(g, e.message);
        return;
    }
    refresh_list(g);
    set_status(g, undo ? "undo" : "redo");
}

void cb_undo(Fl_Widget *, void *data) { undo_or_redo(static_cast<GuiState *>(data), true); }
void cb_redo(Fl_Widget *, void *data) { undo_or_redo(static_cast<GuiState *>(data), false); }

// "code line N: message", as the CLI prints it.
std::string issue_text(const ValidationIssue &is) {
    std::ostringstream oss;
    oss << is.code;
    if (is.line > 0) oss << " line " << is.line;
    oss << ": " << is.message;
    return oss.str();
}

void cb_validate(Fl_Widget *, void *data) {
    GuiState *g = static_cast<GuiState *>(data);
    if (!g->opened) return;
    ValidationReport r = g->legacy ? g->lws.validation(g->profile) : g->ws.validation(g->profile);
    std::ostringstream oss;
    oss << "profile " << g->profile << ": errors=" << r.count(SEV_ERROR)
        << " warnings=" << r.count(SEV_WARNING);
    for (size_t i = 0; i < r.issues.size(); ++i) {
        const ValidationIssue &is = r.issues[i];
        oss << "\n" << (is.severity == SEV_ERROR ? "ERROR " :
                        (is.severity == SEV_WARNING ? "WARN " : "INFO "))
            << issue_text(is);
    }
    set_status(g, oss.str());
    fl_message("%s", oss.str().c_str());
}

void cb_write(Fl_Widget *, void *data) {
    GuiState *g = static_cast<GuiState *>(data);
    if (!g->opened) return;
    if (profile_readonly(g)) {
        set_status(g, "profile 0 is factory read-only");
        return;
    }
    if (g->legacy ? !g->lws.profile_dirty(g->profile) : !g->ws.profile_dirty(g->profile)) {
        set_status(g, "no pending changes");
        fl_message("%s", "No pending changes. Edit a binding or LED, or restore/import first; nothing was written.");
        return;
    }
    ValidationReport r = g->legacy ? g->lws.validation(g->profile) : g->ws.validation(g->profile);
    if (r.has_errors()) {
        std::ostringstream oss;
        oss << "validation errors block write:";
        for (size_t i = 0; i < r.issues.size(); ++i) {
            if (r.issues[i].severity == SEV_ERROR) oss << "\nERROR " << issue_text(r.issues[i]);
        }
        set_status(g, oss.str());
        fl_alert("%s", oss.str().c_str());
        return;
    }
    std::vector<FileChange> plan = g->legacy ? g->lws.plan(g->profile) : g->ws.plan(g->profile);
    std::ostringstream msg;
    int changed = g->legacy ? g->lws.changed_line_count(g->profile)
                            : g->ws.changed_line_count(g->profile);
    msg << "Write " << plan.size() << " file(s), " << changed << " changed line(s)?\n";
    if (g->legacy) {
        msg << g->lws.descriptor().display_name
            << ": file format from the official SmartSet app; not yet tested on this "
               "hardware by the community. Keep the backup until you have checked the keys.\n";
    }
    std::vector<FileDiffPreview> previews = g->legacy ? g->lws.preview(g->profile)
                                                      : g->ws.preview(g->profile);
    for (size_t i = 0; i < previews.size(); ++i) {
        msg << "--- " << previews[i].rel_path << " (" << previews[i].changed_lines << " changed)\n";
        int shown = 0;
        for (size_t row = 0; row < previews[i].rows.size() && shown < 8; ++row) {
            const DiffLine &d = previews[i].rows[row];
            if (d.kind == DiffLine::DELETE_LINE) { msg << "- " << d.text << "\n"; ++shown; }
            else if (d.kind == DiffLine::INSERT_LINE) { msg << "+ " << d.text << "\n"; ++shown; }
        }
        if (previews[i].changed_lines > shown) {
            msg << "... " << (previews[i].changed_lines - shown) << " more changed line(s) not shown\n";
        }
    }
    int warnings = 0;
    for (size_t i = 0; i < r.issues.size(); ++i) {
        if (r.issues[i].severity != SEV_WARNING) continue;
        if (warnings++ == 0) msg << "Warnings (do not block):\n";
        if (warnings <= 5) msg << "  " << issue_text(r.issues[i]) << "\n";
    }
    if (warnings > 5) msg << "  ... " << (warnings - 5) << " more (Validate shows all)\n";
    const std::string timestamp = platform_timestamp_now();
    const std::string reload = g->legacy ? g->lws.descriptor().reload_instruction
                                         : adv360_smartset_descriptor().reload_instruction;
    msg << "Verified backup will be created first under:\n  "
        << g->app_data << "/backups/" << timestamp << "\n"
        << reload;
    if (fl_choice("%s", "Cancel", "Write", 0, msg.str().c_str()) != 1) return;
    TransactionResult res;
    Error e;
    {
        GuiWriteProgress progress;
        e = g->legacy ? g->lws.apply(g->profile, timestamp, &res, &progress)
                      : g->ws.apply(g->profile, timestamp, &res, &progress);
    }
    if (!e.ok()) {
        if (e.code == ERR_CANCELLED) {
            set_status(g, "write cancelled before device modification; no files changed");
            fl_message("%s", "Write cancelled before any device write. No device files were changed.");
            refresh_list(g);
            return;
        }
        if (e.code == ERR_CONFLICT) {
            int choice = fl_choice("%s", "Keep draft", "Reload from disk", 0,
                                   "File changed on disk. Reload from disk and discard pending edits?");
            if (choice == 1) {
                Error re = g->legacy ? g->lws.reload_profile(g->profile)
                                     : g->ws.reload_profile(g->profile);
                if (re.ok() && !g->legacy) re = g->ws.reload_settings();
                if (!re.ok()) show_error(g, re);
                else set_status(g, "reloaded from disk");
                refresh_list(g);
            } else {
                set_status(g, "conflict: keep draft; reload before writing");
            }
            return;
        }
        if (e.code == ERR_BUSY) {
            const std::string lock_msg = "A previous write did not finish (" + e.detail +
                                    ").\nCheck the keyboard files; restore that backup if one "
                                    "is incomplete.\n\nClear the write lock now?";
            if (fl_choice("%s", "Keep lock", "Clear lock", 0, lock_msg.c_str()) == 1) {
                Error ce = clear_write_lock(&g->fs, g->app_data);
                if (!ce.ok()) show_error(g, ce);
                else set_status(g, "write lock cleared; press Write again");
            }
            return;
        }
        show_error(g, e);
        return;
    }
    refresh_list(g);
    show_post_write_verified(g, plan, res);
    set_status(g, "written and verified; backup " + res.backup_dir + " - " + reload);
}

void cb_main_window(Fl_Widget *w, void *data) {
    // FLTK also calls this for Esc, which should only close dialogs.
    if (Fl::event() == FL_SHORTCUT && Fl::event_key() == FL_Escape) return;
    if (may_discard_drafts(static_cast<GuiState *>(data), "Quit")) w->hide();
}

void auto_close_cb(void *) {
#if defined(FLTK_MAJOR_VERSION) && (FLTK_MAJOR_VERSION > 1 || (FLTK_MAJOR_VERSION == 1 && FLTK_MINOR_VERSION >= 4))
    Fl::hide_all_windows();
#else
    while (Fl::first_window() != 0) Fl::first_window()->hide();
#endif
    Fl::flush();
    std::fflush(stdout);
    std::exit(0);
}

// Fits the official form's keyboard area into the widget, centred, never above 125%.
double canvas_scale(const GuiState *g, int w, int h, int *dx, int *dy) {
    const int vw = g->family ? g->family->view_w : 1;
    const int vh = g->family ? g->family->view_h : 1;
    double sc = static_cast<double>(w - 8) / vw;
    const double sy = static_cast<double>(h - 8) / vh;
    if (sy < sc) sc = sy;
    if (sc > 1.25) sc = 1.25;
    if (sc <= 0.05) sc = 0.05;
    *dx = static_cast<int>((w - vw * sc) / 2.0);
    *dy = static_cast<int>((h - vh * sc) / 2.0);
    return sc;
}

int scaled(int v, double sc) { return static_cast<int>(v * sc + 0.5); }

void KeyboardCanvas::draw() {
    fl_color(fl_rgb_color(24, 24, 24)); // the official editors use a dark backdrop
    fl_rectf(x(), y(), w(), h());
    if (!state || !state->opened) {
        fl_color(fl_rgb_color(210, 210, 210));
        fl_font(FL_HELVETICA, 14);
        fl_draw("Open or Scan a SmartSet v-Drive to show the keyboard", x() + 18, y() + 40);
        return;
    }
    GuiState *g = state;
    ensure_art(g);
    int dx = 0, dy = 0;
    const double sc = canvas_scale(g, w(), h(), &dx, &dy);
    const int ox = x() + dx;
    const int oy = y() + dy;
    const int vw = scaled(g->family->view_w, sc);
    const int vh = scaled(g->family->view_h, sc);
    fl_push_clip(ox, oy, vw, vh);
    if (g->art) {
        if (!g->art_scaled || g->art_scale != sc) {
            delete g->art_scaled;
            delete g->pedal_scaled;
            g->art_scaled = g->art->copy(scaled(g->art->w(), sc), scaled(g->art->h(), sc));
            g->pedal_scaled = g->pedal_art
                ? g->pedal_art->copy(scaled(g->pedal_art->w(), sc), scaled(g->pedal_art->h(), sc))
                : 0;
            g->art_scale = sc;
        }
        g->art_scaled->draw(ox, oy);
        // Advantage 360 pedal artwork sits at 454,340 in the official form (imgPedal).
        if (g->pedal_scaled) g->pedal_scaled->draw(ox + scaled(454, sc), oy + scaled(340, sc));
    }
    const bool pedal_device = g->legacy && g->lws.is_pedal_device();
    const int fl = fam_layer(g);
    const std::string sel = (g->selected >= 0 && g->selected < static_cast<int>(g->positions.size()))
                                ? ascii_lower(g->positions[static_cast<size_t>(g->selected)])
                                : std::string();
    fl_font(FL_HELVETICA, std::max(8, scaled(11, sc)));
    for (int i = 0; i < g->family->key_count; ++i) {
        const FamilyKeyDef &k = g->family->keys[i];
        const int rx = ox + scaled(k.x, sc);
        const int ry = oy + scaled(k.y, sc);
        const int rw = std::max(4, scaled(k.w, sc));
        const int rh = std::max(4, scaled(k.h, sc));
        bool custom = false;
        bool editable = false;
        std::string label = key_label(g, k, &custom, &editable);
        if (pedal_device) {
            fl_color(fl_rgb_color(225, 225, 225));
            fl_rectf(rx, ry, rw, rh);
            fl_color(fl_rgb_color(90, 90, 90));
            fl_rect(rx, ry, rw, rh);
            if (label.empty()) label = k.position[0];
            fl_color(custom ? fl_rgb_color(0, 110, 0) : FL_BLACK);
        } else {
            if (!g->art) { // Advantage2 app draws plain key panels (no bitmap)
                fl_color(fl_rgb_color(45, 45, 48));
                fl_rectf(rx + 1, ry + 1, rw - 2, rh - 2);
                fl_color(fl_rgb_color(85, 85, 90));
                fl_rect(rx + 1, ry + 1, rw - 2, rh - 2);
            }
            fl_color(!editable ? fl_rgb_color(120, 120, 120)
                               : (custom ? fl_rgb_color(120, 230, 120) : fl_rgb_color(225, 225, 225)));
        }
        fl_draw(label.c_str(), rx + 2, ry + 1, rw - 4, rh - 2,
                FL_ALIGN_CENTER | FL_ALIGN_WRAP | FL_ALIGN_CLIP, 0, 0);
        if (!sel.empty() && editable && ascii_lower(k.position[fl]) == sel) {
            fl_color(fl_rgb_color(0, 170, 255));
            fl_line_style(FL_SOLID, 2);
            fl_rect(rx, ry, rw, rh);
            fl_line_style(0);
        }
    }
    fl_pop_clip();
    if (g->legacy) return;
    // Advantage 360: 6 indicator LED colours of the loaded profile (lighting/ledN.txt).
    const int lx = x() + 44;
    const int ly = y() + 8;
    fl_font(FL_HELVETICA, 11);
    for (int i = 0; i < 6; ++i) {
        int rr = 70, gg = 70, bb = 70;
        if (!profile_readonly(g) && g->profile >= 1) {
            const Adv360LedFile &led = g->ws.led(g->profile);
            for (size_t n = 0; n < led.line_count(); ++n) {
                const Adv360LedEntry &e = led.line(n).entry;
                if (!e.disabled && e.kind == Adv360LedEntry::LED && e.indicator == i) {
                    if (e.has_rgb) { rr = e.r; gg = e.g; bb = e.b; }
                    else { rr = 255; gg = 255; bb = 255; }
                }
            }
        }
        fl_color(fl_rgb_color(static_cast<unsigned char>(rr), static_cast<unsigned char>(gg),
                              static_cast<unsigned char>(bb)));
        fl_rectf(lx + i * 26, ly, 20, 14);
        fl_color(fl_rgb_color(150, 150, 150));
        fl_rect(lx + i * 26, ly, 20, 14);
    }
    fl_color(fl_rgb_color(200, 200, 200));
    fl_draw("LEDs", x() + 8, ly + 12);
}

int KeyboardCanvas::handle(int event) {
    if (event != FL_PUSH || !state || !state->opened) return 0;
    GuiState *g = state;
    int dx = 0, dy = 0;
    const double sc = canvas_scale(g, w(), h(), &dx, &dy);
    const int mx = Fl::event_x() - x() - dx;
    const int my = Fl::event_y() - y() - dy;
    const int fl = fam_layer(g);
    for (int i = 0; i < g->family->key_count; ++i) {
        const FamilyKeyDef &k = g->family->keys[i];
        if (mx < scaled(k.x, sc) || mx > scaled(k.x + k.w, sc) || my < scaled(k.y, sc) ||
            my > scaled(k.y + k.h, sc)) {
            continue;
        }
        const std::string pos = ascii_lower(k.position[fl]);
        for (size_t n = 0; n < g->positions.size(); ++n) {
            if (ascii_lower(g->positions[n]) == pos) {
                select_position(g, static_cast<int>(n));
                return 1;
            }
        }
        set_status(g, "this key is not programmable on this layer");
        return 1;
    }
    return 1;
}

} // namespace

int main(int argc, char **argv) {
    GuiState g;
    g.app_data = platform_app_data_dir("kscfg");
    std::string initial_source;
    for (int i = 1; i < argc; ++i) {
        const std::string a(argv[i]);
        if (a == "--source" && i + 1 < argc) initial_source = argv[++i];
        else if (a == "--app-data" && i + 1 < argc) g.app_data = argv[++i];
        else if (a == "--help" || a == "-h") {
            std::printf("Usage: kscfg-gui [--source DIR] [--app-data DIR]\n");
            return 0;
        }
    }

    rebuild_positions(&g);
    g.ui_dir = find_ui_dir(&g, argc > 0 ? argv[0] : 0);
    if (g.ui_dir.empty()) {
        std::printf("note: keyboard artwork (data/ui) not found; drawing key outlines only\n");
    }

    g.window = new Fl_Window(1200, 800, "kscfg (community)");
    g.window->callback(cb_main_window, &g);
    g.window->begin();

    g.source = new Fl_Input(80, 10, 560, 26, "Source:");
    if (!initial_source.empty()) g.source->value(initial_source.c_str());
    Fl_Button *open_btn = new Fl_Button(646, 10, 64, 26, "Open");
    open_btn->callback(cb_open, &g);
    Fl_Button *scan_btn = new Fl_Button(716, 10, 90, 26, "Scan");
    scan_btn->callback(cb_scan, &g);
    Fl_Button *about_btn = new Fl_Button(812, 10, 90, 26, "About");
    about_btn->callback(cb_about, &g);
    Fl_Button *zmk_btn = new Fl_Button(910, 10, 110, 26, "ZMK Studio");
    zmk_btn->callback(cb_zmk, &g);

    g.model_choice = new Fl_Choice(80, 44, 170, 26, "Model:");
    g.model_choice->add("Auto");
    {
        size_t dcount = 0;
        const DeviceDescriptor *descs = device_descriptors(&dcount);
        for (size_t i = 0; i < dcount; ++i) g.model_choice->add(descs[i].display_name.c_str());
    }
    g.model_choice->value(0);
    g.model_choice->tooltip("Usually detected from the v-Drive label; pick one if asked");

    g.profile_choice = new Fl_Choice(310, 44, 130, 26, "Profile:");
    g.profile_choice->callback(cb_profile, &g);
    g.layer_choice = new Fl_Choice(490, 44, 160, 26, "Layer:");
    g.layer_choice->callback(cb_layer, &g);
    setup_mode_controls(&g);
    g.profile_choice->value(1);
    g.layer_choice->value(0);

    g.find_key = new Fl_Input(730, 44, 130, 26, "Find key:");
    g.find_key->when(FL_WHEN_ENTER_KEY);
    g.find_key->callback(cb_find_key, &g);

    KeyboardCanvas *canvas = new KeyboardCanvas(10, 80, 900, 450);
    canvas->state = &g;
    g.canvas = canvas;

    g.detail = new Fl_Output(10, 536, 900, 26);
    g.detail->value("Open a device folder to begin");

    g.keys = new Fl_Browser(10, 566, 900, 150);
    g.keys->type(FL_HOLD_BROWSER);
    g.keys->callback(cb_select_key, &g);
    g.keys->textsize(11);

    const int px = 920;
    g.action_search = new Fl_Input(px, 80, 270, 24, "");
    g.action_search->when(FL_WHEN_CHANGED);
    g.action_search->callback(cb_action_search, &g);
    g.action_search->tooltip("Search actions");
    g.action_browser = new Fl_Browser(px, 106, 270, 250);
    g.action_browser->type(FL_HOLD_BROWSER);
    g.action_browser->callback(cb_action_select, &g);
    g.action_browser->textsize(11);
    g.action = new Fl_Input(px, 360, 270, 24, "");
    g.action->value("");

    Fl_Button *assign_btn = new Fl_Button(px, 392, 132, 26, "Assign");
    assign_btn->callback(cb_assign, &g);
    Fl_Button *disable_btn = new Fl_Button(px + 138, 392, 132, 26, "Reset key");
    disable_btn->callback(cb_disable, &g);
    disable_btn->tooltip("Turn the custom line into a '*' comment; the key returns to its default");

    Fl_Button *tap_btn = new Fl_Button(px, 424, 132, 26, "Tap&&Hold");
    tap_btn->callback(cb_taphold, &g);
    Fl_Button *macro_btn = new Fl_Button(px + 138, 424, 132, 26, "Macro");
    macro_btn->callback(cb_macro, &g);
    Fl_Button *led_btn = new Fl_Button(px, 456, 132, 26, "LEDs");
    led_btn->callback(cb_led, &g);
    Fl_Button *set_btn = new Fl_Button(px + 138, 456, 132, 26, "Settings");
    set_btn->callback(cb_settings, &g);
    Fl_Button *pre_btn = new Fl_Button(px, 488, 132, 26, "Presets");
    pre_btn->callback(cb_presets, &g);
    Fl_Button *bak_btn = new Fl_Button(px + 138, 488, 132, 26, "Backups");
    bak_btn->callback(cb_backups, &g);
    Fl_Button *exp_btn = new Fl_Button(px, 520, 132, 26, "Export");
    exp_btn->callback(cb_export, &g);
    Fl_Button *imp_btn = new Fl_Button(px + 138, 520, 132, 26, "Import");
    imp_btn->callback(cb_import, &g);
    Fl_Button *undo_btn = new Fl_Button(px, 552, 132, 26, "Undo");
    undo_btn->callback(cb_undo, &g);
    Fl_Button *redo_btn = new Fl_Button(px + 138, 552, 132, 26, "Redo");
    redo_btn->callback(cb_redo, &g);
    Fl_Button *val_btn = new Fl_Button(px, 584, 132, 26, "Validate");
    val_btn->callback(cb_validate, &g);
    Fl_Button *write_btn = new Fl_Button(px + 138, 584, 132, 26, "Write (review)");
    write_btn->callback(cb_write, &g);
    write_btn->shortcut(FL_CTRL + 's');
    val_btn->shortcut(FL_F + 5);
    open_btn->shortcut(FL_CTRL + 'o');
    scan_btn->shortcut(FL_CTRL + 'r');
    about_btn->shortcut(FL_F + 1);
    g.find_key->shortcut(FL_CTRL + 'f');
    undo_btn->shortcut(FL_CTRL + 'z');
    redo_btn->shortcut(FL_CTRL + 'y');
    pre_btn->shortcut(FL_F + 2);
    bak_btn->shortcut(FL_F + 3);
    exp_btn->shortcut(FL_CTRL + 'e');
    imp_btn->shortcut(FL_CTRL + 'i');

    g.status = new Fl_Output(64, 724, 1126, 26, "Status:");
    g.status->value("ready");
    Fl_Box *hint = new Fl_Box(10, 754, 1180, 38,
                              "Unofficial community tool; not affiliated with Kinesis. "
                              "Writes are backed up, confirmed and read-back verified. "
                              "All edits stay as drafts until Write.");
    hint->align(FL_ALIGN_WRAP | FL_ALIGN_INSIDE);

    g.window->resizable(canvas);
    g.window->size_range(980, 700);
    g.window->end();
    g.window->show();
    refresh_actions(&g);

    if (!initial_source.empty()) {
        g.source->value(initial_source.c_str());
        gui_open(&g, initial_source, 0);
    }
    const char *autoclose = std::getenv("KINESIS_GUI_AUTOCLOSE_MS");
    if (autoclose != 0) {
        int ms = std::atoi(autoclose);
        if (ms > 0 && ms <= 10000) {
            Fl::add_timeout(static_cast<double>(ms) / 1000.0, auto_close_cb, 0);
        }
    }
    std::printf("kscfg-gui started\n");
    std::fflush(stdout);
    Fl::run();
    return 0;
}
