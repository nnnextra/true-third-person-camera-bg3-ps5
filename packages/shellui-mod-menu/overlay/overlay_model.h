// TTPC compact ShellUI overlay - platform-neutral data model (host-testable).
// License: GPL-3.0-or-later (part of the TTPC-PS5 port; see upstream COPYING).
#pragma once

#include <map>
#include <string>
#include <vector>

namespace ttpcov {

struct Row {
    std::string id, section, label, key, format;
    std::string tab = "Global";      // Global / Close Camera / Combat Camera / Far Camera
    std::string desc;                // tooltip / help text shown under the list
    enum class Type { Float, Int, Toggle, Preset, Info } type = Type::Float;
    double minv = 0.0, maxv = 1.0, step = 0.05, def_num = 0.0;
    bool def_bool = false;
    std::string def_str;
};

struct Timing {
    int idle_fade_ms = 4000;
    int fade_ms = 300;
    int repeat_delay_ms = 450;
    int repeat_every_ms = 90;
    int close_after_idle_ms = 0;
    int wake_fade_ms = 120;
    int combo_hold_ms = 600;
};

struct LayoutCfg {
    std::string anchor = "bottom-center";
    float bottom_inset_px = 64.f;
    float strip_width_px = 560.f;
    float strip_height_px = 64.f;
    float font_px = 28.f;
    float hint_font_px = 18.f;
    float panel_alpha = 0.78f;
    float hint_alpha = 0.50f;
    float menu_width_px = 760.f;
    float row_height_px = 36.f;
    float row_font_px = 22.f;
    float desc_font_px = 18.f;
};

struct ConfigPaths {
    std::string rows = "/user/data/ttpc/overlay/rows.json";
    std::string settings = "/user/data/ttpc/settings.json";
    std::string active_preset = "/user/data/ttpc/active_preset.txt";
    std::string presets_dir = "/user/data/ttpc/presets";
    std::string overlay_state = "/user/data/ttpc/overlay_state.json";
};

struct SettingVal {
    enum class Kind { Num, Bool, Str } kind = Kind::Num;
    double num = 0.0;
    bool b = false;
    std::string s;
    static SettingVal N(double v) { SettingVal x; x.kind = Kind::Num; x.num = v; return x; }
    static SettingVal B(bool v) { SettingVal x; x.kind = Kind::Bool; x.b = v; return x; }
    static SettingVal S(const std::string& v) { SettingVal x; x.kind = Kind::Str; x.s = v; return x; }
};
using SettingsMap = std::map<std::string, SettingVal>;

struct Preset {
    std::string id;                 // file stem
    std::string name;               // display name (file "name" or id)
    std::vector<std::pair<std::string, SettingVal>> fields;
};

struct MenuEntry {
    int row_index = -1;              // index into rows_, -1 for section header rows
    int kind = 0;                    // 0 = setting/info row, 3 = non-selectable section header
    bool selected = false;
    std::string label, value, desc;
    bool show_slider = false;
    float slider_fraction = 0.f;
    bool left_enabled = true, right_enabled = true;
};

struct Visual {
    bool visible = false;
    bool hint = false;
    bool advanced = false;
    int tab_index = 0;
    int tab_count = 4;
    int row_index = 0;
    int row_count = 0;
    std::string name, value, section, toast;
    std::string page_title, page_subtitle, desc, tab_bar;
    bool show_slider = false;
    float slider_fraction = 0.f;
    bool left_enabled = true, right_enabled = true;
    float panel_alpha = 0.f;
    float text_alpha = 0.f;
    std::vector<MenuEntry> entries;
};

// ---- file helpers (POSIX, used on host and PS5) ----
std::string read_file(const std::string& path, bool* ok = nullptr);
bool write_file_atomic(const std::string& path, const std::string& content);
long long file_mtime(const std::string& path); // -1 if missing
bool load_rows(const std::string& path, std::vector<Row>& rows, Timing& timing, LayoutCfg& layout, ConfigPaths& paths, std::string* err);
bool load_settings(const std::string& path, SettingsMap& out);
bool write_settings_atomic(const std::string& path, const SettingsMap& m);
bool load_presets(const std::string& dir, std::vector<Preset>& out);

class OverlayModel {
public:
    // Loads rows.json (falls back to built-in defaults if unreadable) and settings/presets.
    bool init(const ConfigPaths& paths, std::string* err = nullptr);
    void reload_if_changed();

    // state / input (all times in milliseconds, monotonic; caller supplies)
    void open(long long now_ms);
    void close();
    bool is_open() const { return state_ != State::Closed; }
    bool is_hint() const { return state_ == State::OpenHint; }
    void tick(long long now_ms);
    bool updown(int dir, long long now_ms); // -1 = up, +1 = down
    bool dpad(int dir, long long now_ms);   // -1 = left, +1 = right
    bool tab(int dir, long long now_ms);    // -1 = L1 previous tab, +1 = R1 next tab
    bool cross(long long now_ms);
    bool circle(long long now_ms);          // returns true when it closed the overlay

    Visual visual(long long now_ms) const;
    void set_toast(const std::string& text, long long now_ms, int ms = 1600);

    // accessors used by the PUI renderer / tests
    const std::vector<Row>& rows() const { return rows_; }
    const Timing& timing() const { return timing_; }
    const LayoutCfg& layout() const { return layout_; }
    const ConfigPaths& paths() const { return paths_; }
    const SettingsMap& settings() const { return settings_; }
    const std::vector<Preset>& presets() const { return presets_; }
    int preset_index() const { return preset_idx_; }
    std::string preset_display() const;
    int row_index() const {
        const Row* r = current_row();
        if (!r) return -1;
        for (size_t i = 0; i < rows_.size(); ++i) if (&rows_[i] == r) return (int)i;
        return -1;
    }
    const Row* current_row() const;
    std::string current_value_text() const;
    double current_numeric() const;
    bool current_bool() const;
    bool current_is_preset() const;
    bool picker_open() const { return picker_open_; }
    int picker_count() const { return (int)presets_.size(); }
    // direct edits (also used by tests)
    bool set_numeric(double v);
    bool set_bool(bool b);
    bool cycle_preset(int dir, long long now_ms);
    bool apply_preset(int idx, long long now_ms);
    void inject_settings(const SettingsMap& m) { settings_ = m; }

private:
    enum class State { Closed, OpenFull, OpenHint };
    static const int kTabs = 4;
    ConfigPaths paths_;
    std::vector<Row> rows_;
    Timing timing_;
    LayoutCfg layout_;
    SettingsMap settings_;
    std::vector<Preset> presets_;
    int preset_idx_ = -1;
    int sel_[kTabs] = {0, 0, 0, 0};  // selected entry per tab (includes section header slots)
    int tab_ = 0;
    bool picker_open_ = false;       // preset picker modal (MCM OpenPresetPicker event button)
    int picker_sel_ = 0;
    State state_ = State::Closed;
    long long last_input_t_ = 0;
    long long fade_start_t_ = 0;
    long long wake_t_ = -1;
    long long toast_until_t_ = 0;
    std::string toast_;
    long long settings_mtime_ = -2, presets_mtime_ = -2;
    bool have_settings_file_ = false;

    static std::string tab_name(int idx);
    static int tab_index_of(const std::string& name);
    const Row* entry_row(int tab, int sel) const;
    int tab_slot_count(int tab) const;
    std::string row_value_text(const Row& r) const;
    double value_of(const Row& r) const;
    bool bool_of(const Row& r) const;
    bool edit_begin(long long now_ms); // persists settings + resets active_preset label
    bool persist_edit();
    void load_overlay_state();
    void save_overlay_state();
    std::string read_active_preset_name() const;
    bool write_active_preset(const std::string& v) const;
};

} // namespace ttpcov
