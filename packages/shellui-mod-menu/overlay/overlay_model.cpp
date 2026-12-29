// TTPC compact ShellUI overlay - platform-neutral data model implementation.
// License: GPL-3.0-or-later.
#include "overlay_model.h"

#include <dirent.h>
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>

namespace ttpcov {

// ---------------------------------------------------------------------------------------------
// minimal JSON (objects/arrays/strings/numbers/bools/null) - enough for rows.json, presets and
// flat MCM settings.json; no external dependencies (works on host and ps5-payload-sdk libc++)
// ---------------------------------------------------------------------------------------------
struct JVal {
    enum class T { Null, Bool, Num, Str, Arr, Obj } t = T::Null;
    bool b = false;
    double n = 0.0;
    std::string s;
    std::vector<JVal> arr;
    std::vector<std::pair<std::string, JVal>> obj;
    const JVal* find(const char* k) const {
        for (const auto& kv : obj) if (kv.first == k) return &kv.second;
        return nullptr;
    }
};

namespace {
struct JParser {
    const std::string& s;
    size_t i = 0;
    explicit JParser(const std::string& src) : s(src) {}
    void ws() { while (i < s.size() && (s[i] == ' ' || s[i] == '\t' || s[i] == '\r' || s[i] == '\n')) ++i; }
    bool parse(JVal& out) {
        ws();
        if (i >= s.size()) return false;
        char c = s[i];
        if (c == '{') return parse_obj(out);
        if (c == '[') return parse_arr(out);
        if (c == '"') { out.t = JVal::T::Str; return parse_str(out.s); }
        if (c == 't' && s.compare(i, 4, "true") == 0) { i += 4; out.t = JVal::T::Bool; out.b = true; return true; }
        if (c == 'f' && s.compare(i, 5, "false") == 0) { i += 5; out.t = JVal::T::Bool; out.b = false; return true; }
        if (c == 'n' && s.compare(i, 4, "null") == 0) { i += 4; out.t = JVal::T::Null; return true; }
        char* end = nullptr;
        const char* start = s.c_str() + i;
        double v = strtod(start, &end);
        if (end == start) return false;
        i = (size_t)(end - s.c_str());
        out.t = JVal::T::Num; out.n = v;
        return true;
    }
    bool parse_str(std::string& out) {
        if (s[i] != '"') return false;
        ++i;
        out.clear();
        while (i < s.size()) {
            char c = s[i++];
            if (c == '"') return true;
            if (c == '\\' && i < s.size()) {
                char e = s[i++];
                switch (e) {
                    case 'n': out.push_back('\n'); break;
                    case 't': out.push_back('\t'); break;
                    case 'r': out.push_back('\r'); break;
                    case 'u': {
                        if (i + 4 <= s.size()) {
                            unsigned cp = (unsigned)strtoul(s.substr(i, 4).c_str(), nullptr, 16);
                            i += 4;
                            if (cp < 0x80) out.push_back((char)cp);
                            else if (cp < 0x800) { out.push_back((char)(0xC0 | (cp >> 6))); out.push_back((char)(0x80 | (cp & 0x3F))); }
                            else { out.push_back((char)(0xE0 | (cp >> 12))); out.push_back((char)(0x80 | ((cp >> 6) & 0x3F))); out.push_back((char)(0x80 | (cp & 0x3F))); }
                        }
                        break;
                    }
                    default: out.push_back(e); break;
                }
            } else out.push_back(c);
        }
        return false;
    }
    bool parse_obj(JVal& out) {
        out.t = JVal::T::Obj; ++i; ws();
        if (i < s.size() && s[i] == '}') { ++i; return true; }
        while (i < s.size()) {
            ws();
            std::string k;
            if (!parse_str(k)) return false;
            ws();
            if (i >= s.size() || s[i] != ':') return false;
            ++i;
            JVal v;
            if (!parse(v)) return false;
            out.obj.emplace_back(std::move(k), std::move(v));
            ws();
            if (i < s.size() && s[i] == ',') { ++i; continue; }
            if (i < s.size() && s[i] == '}') { ++i; return true; }
            return false;
        }
        return false;
    }
    bool parse_arr(JVal& out) {
        out.t = JVal::T::Arr; ++i; ws();
        if (i < s.size() && s[i] == ']') { ++i; return true; }
        while (i < s.size()) {
            JVal v;
            if (!parse(v)) return false;
            out.arr.push_back(std::move(v));
            ws();
            if (i < s.size() && s[i] == ',') { ++i; continue; }
            if (i < s.size() && s[i] == ']') { ++i; return true; }
            return false;
        }
        return false;
    }
};

std::string jesc(const std::string& in) {
    std::string o;
    for (char c : in) {
        switch (c) { case '"': o += "\\\""; break; case '\\': o += "\\\\"; break; case '\n': o += "\\n"; break; default: o.push_back(c); }
    }
    return o;
}
std::string jnum(double v) {
    char b[64];
    if (std::fabs(v - std::round(v)) < 1e-9 && std::fabs(v) < 1e15) std::snprintf(b, sizeof(b), "%.0f", v);
    else std::snprintf(b, sizeof(b), "%.10g", v);
    return b;
}
bool get_num(const JVal& o, const char* k, double& out) {
    const JVal* v = o.find(k);
    if (!v || v->t != JVal::T::Num) return false;
    out = v->n; return true;
}
std::string get_str(const JVal& o, const char* k, const std::string& def = "") {
    const JVal* v = o.find(k);
    return (v && v->t == JVal::T::Str) ? v->s : def;
}

double snap_step(double v, double mn, double mx, double step) {
    if (step <= 0.0) return std::min(std::max(v, mn), mx);
    double k = std::round((v - mn) / step);
    double out = mn + k * step;
    if (out < mn) out = mn;
    if (out > mx) out = mx;
    return out;
}
} // namespace

// ---------------------------------------------------------------------------------------------
// file helpers
// ---------------------------------------------------------------------------------------------
std::string read_file(const std::string& path, bool* ok) {
    if (ok) *ok = false;
    int fd = open(path.c_str(), O_RDONLY);
    if (fd < 0) return {};
    std::string out;
    char buf[4096];
    for (;;) {
        ssize_t n = read(fd, buf, sizeof(buf));
        if (n <= 0) break;
        out.append(buf, (size_t)n);
    }
    close(fd);
    if (ok) *ok = true;
    return out;
}

bool write_file_atomic(const std::string& path, const std::string& content) {
    const std::string tmp = path + ".tmp";
    int fd = open(tmp.c_str(), O_WRONLY | O_CREAT | O_TRUNC, 0666);
    if (fd < 0) return false;
    size_t off = 0;
    while (off < content.size()) {
        ssize_t n = write(fd, content.data() + off, content.size() - off);
        if (n <= 0) { close(fd); unlink(tmp.c_str()); return false; }
        off += (size_t)n;
    }
    fsync(fd);
    close(fd);
    return rename(tmp.c_str(), path.c_str()) == 0;
}

long long file_mtime(const std::string& path) {
    struct stat st;
    if (stat(path.c_str(), &st) != 0) return -1;
    return (long long)st.st_mtime;
}

// ---------------------------------------------------------------------------------------------
// loaders
// ---------------------------------------------------------------------------------------------
bool load_settings(const std::string& path, SettingsMap& out) {
    bool ok = false;
    std::string raw = read_file(path, &ok);
    if (!ok) return false;
    JVal root;
    JParser p(raw);
    if (!p.parse(root) || root.t != JVal::T::Obj) return false;
    for (const auto& kv : root.obj) {
        const JVal& v = kv.second;
        if (v.t == JVal::T::Num) out[kv.first] = SettingVal::N(v.n);
        else if (v.t == JVal::T::Bool) out[kv.first] = SettingVal::B(v.b);
        else if (v.t == JVal::T::Str) out[kv.first] = SettingVal::S(v.s);
    }
    return true;
}

bool write_settings_atomic(const std::string& path, const SettingsMap& m) {
    std::string s = "{\n";
    for (const auto& kv : m) {
        s += "  \"" + jesc(kv.first) + "\": ";
        const SettingVal& v = kv.second;
        if (v.kind == SettingVal::Kind::Num) s += jnum(v.num);
        else if (v.kind == SettingVal::Kind::Bool) s += v.b ? "true" : "false";
        else s += "\"" + jesc(v.s) + "\"";
        s += ",\n";
    }
    if (s.size() > 2) s.erase(s.size() - 2, 1); // drop trailing comma, keep newline
    s += "}\n";
    return write_file_atomic(path, s);
}

bool load_rows(const std::string& path, std::vector<Row>& rows, Timing& timing, LayoutCfg& layout, ConfigPaths& paths, std::string* err) {
    bool ok = false;
    std::string raw = read_file(path, &ok);
    if (!ok) { if (err) *err = "rows.json missing"; return false; }
    // tolerate // and # comments and trailing commas for hand-edited files
    std::string clean;
    for (size_t i = 0; i < raw.size(); ++i) {
        if (raw[i] == '/' && i + 1 < raw.size() && raw[i + 1] == '/') { while (i < raw.size() && raw[i] != '\n') ++i; }
        else if (raw[i] == '#') { while (i < raw.size() && raw[i] != '\n') ++i; }
        else clean.push_back(raw[i]);
    }
    JVal root;
    JParser p(clean);
    if (!p.parse(root) || root.t != JVal::T::Obj) { if (err) *err = "rows.json parse error"; return false; }
    /* rows.json may name paths, but non-empty caller paths win (keeps host tests / custom layouts possible) */
    if (const JVal* v = root.find("settings_path")) if (v->t == JVal::T::Str && paths.settings.empty()) paths.settings = v->s;
    if (const JVal* v = root.find("active_preset_path")) if (v->t == JVal::T::Str && paths.active_preset.empty()) paths.active_preset = v->s;
    if (const JVal* v = root.find("presets_dir")) if (v->t == JVal::T::Str && paths.presets_dir.empty()) paths.presets_dir = v->s;
    if (const JVal* v = root.find("overlay_state_path")) if (v->t == JVal::T::Str && paths.overlay_state.empty()) paths.overlay_state = v->s;
    double d;
    if (const JVal* c = root.find("combo")) if (get_num(*c, "hold_ms", d)) timing.combo_hold_ms = (int)d;
    if (const JVal* t = root.find("timing")) {
        if (get_num(*t, "idle_fade_ms", d)) timing.idle_fade_ms = (int)d;
        if (get_num(*t, "fade_ms", d)) timing.fade_ms = (int)d;
        if (get_num(*t, "repeat_delay_ms", d)) timing.repeat_delay_ms = (int)d;
        if (get_num(*t, "repeat_every_ms", d)) timing.repeat_every_ms = (int)d;
        if (get_num(*t, "close_after_idle_ms", d)) timing.close_after_idle_ms = (int)d;
        if (get_num(*t, "wake_fade_ms", d)) timing.wake_fade_ms = (int)d;
    }
    if (const JVal* l = root.find("layout")) {
        layout.anchor = get_str(*l, "anchor", layout.anchor);
        if (get_num(*l, "bottom_inset_px", d)) layout.bottom_inset_px = (float)d;
        if (get_num(*l, "strip_width_px", d)) layout.strip_width_px = (float)d;
        if (get_num(*l, "strip_height_px", d)) layout.strip_height_px = (float)d;
        if (get_num(*l, "font_px", d)) layout.font_px = (float)d;
        if (get_num(*l, "hint_font_px", d)) layout.hint_font_px = (float)d;
        if (get_num(*l, "panel_alpha", d)) layout.panel_alpha = (float)d;
        if (get_num(*l, "hint_alpha", d)) layout.hint_alpha = (float)d;
        if (get_num(*l, "menu_width_px", d)) layout.menu_width_px = (float)d;
        if (get_num(*l, "row_height_px", d)) layout.row_height_px = (float)d;
        if (get_num(*l, "row_font_px", d)) layout.row_font_px = (float)d;
        if (get_num(*l, "desc_font_px", d)) layout.desc_font_px = (float)d;
    }
    const JVal* arr = root.find("rows");
    if (!arr || arr->t != JVal::T::Arr) { if (err) *err = "rows.json has no rows[]"; return false; }
    rows.clear();
    for (const JVal& o : arr->arr) {
        if (o.t != JVal::T::Obj) continue;
        Row r;
        r.id = get_str(o, "id");
        r.section = get_str(o, "section");
        r.label = get_str(o, "label");
        r.key = get_str(o, "key");
        r.format = get_str(o, "format", "%.2f");
        r.tab = get_str(o, "tab", "Global");
        r.desc = get_str(o, "desc");
        const std::string ty = get_str(o, "type");
        if (r.id.empty() || r.label.empty()) continue;
        if (ty == "float") r.type = Row::Type::Float;
        else if (ty == "int") r.type = Row::Type::Int;
        else if (ty == "toggle") r.type = Row::Type::Toggle;
        else if (ty == "preset") r.type = Row::Type::Preset;
        else if (ty == "info") r.type = Row::Type::Info;
        else continue;
        if (r.type != Row::Type::Preset && r.type != Row::Type::Info && r.key.empty()) continue;
        if (get_num(o, "min", d)) r.minv = d;
        if (get_num(o, "max", d)) r.maxv = d;
        if (get_num(o, "step", d)) r.step = d;
        if (r.type == Row::Type::Toggle) {
            if (const JVal* v = o.find("default")) r.def_bool = (v->t == JVal::T::Bool) ? v->b : (v->t == JVal::T::Num && v->n != 0.0);
        } else if (r.type == Row::Type::Preset) {
            r.def_str = get_str(o, "default", "relysia_default");
        } else if (r.type == Row::Type::Info) {
            r.def_str = get_str(o, "value", "");
        } else {
            if (get_num(o, "default", d)) r.def_num = d;
        }
        rows.push_back(r);
    }
    if (rows.empty()) { if (err) *err = "rows.json has no valid rows"; return false; }
    return true;
}

bool load_presets(const std::string& dir, std::vector<Preset>& out) {
    DIR* d = opendir(dir.c_str());
    if (!d) return false;
    out.clear();
    while (struct dirent* e = readdir(d)) {
        std::string fn = e->d_name;
        if (fn.size() < 6 || fn.substr(fn.size() - 5) != ".json") continue;
        if (fn == "_manifest.json") continue;
        bool ok = false;
        std::string raw = read_file(dir + "/" + fn, &ok);
        if (!ok) continue;
        JVal root;
        JParser p(raw);
        if (!p.parse(root) || root.t != JVal::T::Obj) continue;
        Preset pr;
        pr.id = fn.substr(0, fn.size() - 5);
        pr.name = get_str(root, "name", pr.id);
        if (pr.name.empty() || pr.name == pr.id) {
            /* shipped preset files use the id as their "name"; show the upstream MCM display name instead */
            if (pr.id == "relysia_default") pr.name = "Relysia Default Preset";
            else if (pr.id == "rdr2") pr.name = "Red Dead Redemption 2";
            else if (pr.id == "witcher3") pr.name = "Witcher 3";
            else if (pr.id == "elden_ring") pr.name = "Elden Ring";
            else if (pr.id == "arkham_knight") pr.name = "Batman: Arkham Knight";
            else if (pr.id == "avatar") pr.name = "Avatar: Frontiers of Pandora";
            else if (pr.id == "split_screen") pr.name = "Split Screen";
            else if (pr.id == "wide_angle") pr.name = "Wide Angle";
            else if (pr.id == "hellblade") pr.name = "Hellblade";
            else {
                std::string pretty;
                bool upper = true;
                for (char c : pr.id) {
                    if (c == '_' || c == '-') { pretty += ' '; upper = true; }
                    else { pretty += upper ? (char)toupper((unsigned char)c) : c; upper = false; }
                }
                if (!pretty.empty()) pr.name = pretty;
            }
        }
        const JVal* po = root.find("preset");
        if (!po || po->t != JVal::T::Obj) po = &root;
        for (const auto& kv : po->obj) {
            const JVal& v = kv.second;
            if (v.t == JVal::T::Num) pr.fields.emplace_back(kv.first, SettingVal::N(v.n));
            else if (v.t == JVal::T::Bool) pr.fields.emplace_back(kv.first, SettingVal::B(v.b));
        }
        if (!pr.fields.empty()) out.push_back(std::move(pr));
    }
    closedir(d);
    std::sort(out.begin(), out.end(), [](const Preset& a, const Preset& b) {
        if (a.id == "relysia_default") return true;
        if (b.id == "relysia_default") return false;
        std::string an = a.name, bn = b.name;
        std::transform(an.begin(), an.end(), an.begin(), [](unsigned char c) { return (char)tolower(c); });
        std::transform(bn.begin(), bn.end(), bn.begin(), [](unsigned char c) { return (char)tolower(c); });
        return an < bn;
    });
    return !out.empty();
}

// ---------------------------------------------------------------------------------------------
// OverlayModel
// ---------------------------------------------------------------------------------------------
bool OverlayModel::init(const ConfigPaths& paths, std::string* err) {
    paths_ = paths;
    timing_ = Timing{};
    layout_ = LayoutCfg{};
    if (!load_rows(paths_.rows, rows_, timing_, layout_, paths_, err)) {
        // built-in minimal fallback (the full set lives in rows.json next to this module)
        rows_.clear();
        Row a; a.id = "close_zoom"; a.section = "Close camera"; a.type = Row::Type::Float; a.key = "ZoomToggleCloseValue"; a.label = "Close Zoom";
        a.minv = 0.5; a.maxv = 10.0; a.step = 0.05; a.format = "%.2f"; a.def_num = 2.5;
        rows_.push_back(a);
        Row b; b.id = "preset"; b.section = "Presets"; b.type = Row::Type::Preset; b.label = "Preset"; b.def_str = "relysia_default";
        rows_.push_back(b);
    }
    settings_.clear();
    have_settings_file_ = load_settings(paths_.settings, settings_);
    settings_mtime_ = file_mtime(paths_.settings);
    presets_.clear();
    load_presets(paths_.presets_dir, presets_);
    presets_mtime_ = file_mtime(paths_.presets_dir);
    load_overlay_state();
    // match current preset from active_preset.txt / overlay_state.json
    const std::string active = read_active_preset_name();
    preset_idx_ = -1;
    for (size_t i = 0; i < presets_.size(); ++i) if (presets_[i].id == active) preset_idx_ = (int)i;
    if (preset_idx_ < 0 && !presets_.empty()) preset_idx_ = 0;
    tab_ = 0;
    for (int t = 0; t < kTabs; ++t) sel_[t] = 0;
    /* normalize selections: first slot in a tab is always a section header, so advance to the first real row */
    for (int pass = 0; pass < 2; ++pass) {
        for (int t = 0; t < kTabs; ++t) {
            const int slots = tab_slot_count(t);
            if (slots <= 0) { sel_[t] = 0; continue; }
            int guard = 0;
            while (guard++ < slots && !entry_row(t, sel_[t])) sel_[t] = (sel_[t] + 1) % slots;
        }
    }
    return true;
}

void OverlayModel::reload_if_changed() {
    const long long sm = file_mtime(paths_.settings);
    if (sm != settings_mtime_) {
        settings_mtime_ = sm;
        SettingsMap ns;
        if (load_settings(paths_.settings, ns)) { settings_ = ns; have_settings_file_ = true; }
    }
    const long long pm = file_mtime(paths_.presets_dir);
    if (pm != presets_mtime_) {
        presets_mtime_ = pm;
        std::vector<Preset> np;
        if (load_presets(paths_.presets_dir, np)) presets_ = np;
    }
}

std::string OverlayModel::read_active_preset_name() const {
    bool ok = false;
    std::string s = read_file(paths_.active_preset, &ok);
    if (!ok) return {};
    size_t a = 0, b = s.size();
    while (a < b && (s[a] == ' ' || s[a] == '\t' || s[a] == '\r' || s[a] == '\n')) ++a;
    while (b > a && (s[b - 1] == ' ' || s[b - 1] == '\t' || s[b - 1] == '\r' || s[b - 1] == '\n')) --b;
    return s.substr(a, b - a);
}
bool OverlayModel::write_active_preset(const std::string& v) const {
    return write_file_atomic(paths_.active_preset, v);
}
void OverlayModel::load_overlay_state() {
    bool ok = false;
    std::string raw = read_file(paths_.overlay_state, &ok);
    if (!ok) return;
    JVal root;
    JParser p(raw);
    if (!p.parse(root) || root.t != JVal::T::Obj) return;
    const std::string lp = get_str(root, "last_preset");
    if (!lp.empty()) {
        for (size_t i = 0; i < presets_.size(); ++i) if (presets_[i].id == lp) { preset_idx_ = (int)i; break; }
    }
    double d;
    if (get_num(root, "tab", d)) tab_ = std::max(0, std::min(kTabs - 1, (int)d));
    if (get_num(root, "sel0", d)) sel_[0] = (int)d;
    if (get_num(root, "sel1", d)) sel_[1] = (int)d;
    if (get_num(root, "sel2", d)) sel_[2] = (int)d;
    if (get_num(root, "sel3", d)) sel_[3] = (int)d;
}
void OverlayModel::save_overlay_state() {
    std::string s = "{\n";
    s += "  \"last_preset\": \"" + jesc(preset_idx_ >= 0 && preset_idx_ < (int)presets_.size() ? presets_[preset_idx_].id : "") + "\",\n";
    s += "  \"tab\": " + std::to_string(tab_) + ",\n";
    s += "  \"sel0\": " + std::to_string(sel_[0]) + ",\n";
    s += "  \"sel1\": " + std::to_string(sel_[1]) + ",\n";
    s += "  \"sel2\": " + std::to_string(sel_[2]) + ",\n";
    s += "  \"sel3\": " + std::to_string(sel_[3]) + "\n}\n";
    write_file_atomic(paths_.overlay_state, s);
}

double OverlayModel::value_of(const Row& r) const {
    auto it = settings_.find(r.key);
    if (it != settings_.end()) {
        if (it->second.kind == SettingVal::Kind::Num) return it->second.num;
        if (it->second.kind == SettingVal::Kind::Bool) return it->second.b ? 1.0 : 0.0;
    }
    return r.def_num;
}
bool OverlayModel::bool_of(const Row& r) const {
    auto it = settings_.find(r.key);
    if (it != settings_.end()) {
        if (it->second.kind == SettingVal::Kind::Bool) return it->second.b;
        if (it->second.kind == SettingVal::Kind::Num) return it->second.num != 0.0;
    }
    return r.def_bool;
}

bool OverlayModel::persist_edit() {
    // ensure fallback defaults exist for keys missing from the file (so the plugin has a full map)
    for (const Row& r : rows_) {
        if (r.type == Row::Type::Preset || r.type == Row::Type::Info || r.key.empty()) continue;
        if (settings_.find(r.key) == settings_.end()) {
            if (r.type == Row::Type::Toggle) settings_[r.key] = SettingVal::B(r.def_bool);
            else settings_[r.key] = SettingVal::N(r.def_num);
        }
    }
    if (!write_settings_atomic(paths_.settings, settings_)) return false;
    settings_mtime_ = file_mtime(paths_.settings);
    have_settings_file_ = true;
    write_active_preset("default"); // label reset: settings.json is now the live source
    preset_idx_ = -1;
    save_overlay_state();
    return true;
}

bool OverlayModel::set_numeric(double v) {
    const Row* r = current_row();
    if (!r || (r->type != Row::Type::Float && r->type != Row::Type::Int)) return false;
    double nv = snap_step(v, r->minv, r->maxv, r->step);
    if (r->type == Row::Type::Int) nv = std::round(nv);
    const double old = value_of(*r);
    settings_[r->key] = SettingVal::N(nv);
    if (std::fabs(nv - old) < 1e-9) return false;
    return persist_edit();
}
bool OverlayModel::set_bool(bool b) {
    const Row* r = current_row();
    if (!r || r->type != Row::Type::Toggle) return false;
    const bool old = bool_of(*r);
    if (old == b) return false;
    settings_[r->key] = SettingVal::B(b);
    return persist_edit();
}
bool OverlayModel::apply_preset(int idx, long long now_ms) {
    if (presets_.empty()) return false;
    if (idx < 0) idx = (int)presets_.size() - 1;
    if (idx >= (int)presets_.size()) idx = 0;
    const Preset& pr = presets_[idx];
    for (const auto& kv : pr.fields) settings_[kv.first] = kv.second;
    if (!write_settings_atomic(paths_.settings, settings_)) { set_toast("Save failed", now_ms); return false; }
    settings_mtime_ = file_mtime(paths_.settings);
    have_settings_file_ = true;
    write_active_preset(pr.id);
    preset_idx_ = idx;
    save_overlay_state();
    set_toast("Preset: " + pr.name, now_ms);
    return true;
}
bool OverlayModel::cycle_preset(int dir, long long now_ms) {
    if (presets_.empty()) { set_toast("No presets found", now_ms); return false; }
    int n = (int)presets_.size();
    int cur = preset_idx_ >= 0 ? preset_idx_ : (dir > 0 ? -1 : 0);
    int nxt = ((cur + dir) % n + n) % n;
    return apply_preset(nxt, now_ms);
}

void OverlayModel::open(long long now_ms) {
    reload_if_changed();
    state_ = State::OpenFull;
    last_input_t_ = now_ms;
    fade_start_t_ = now_ms;
    wake_t_ = -1;
    toast_.clear();
    toast_until_t_ = 0;
}
void OverlayModel::close() { state_ = State::Closed; toast_.clear(); wake_t_ = -1; picker_open_ = false; }

void OverlayModel::tick(long long now_ms) {
    if (state_ == State::OpenFull && timing_.idle_fade_ms > 0 && now_ms - last_input_t_ >= timing_.idle_fade_ms) {
        state_ = State::OpenHint;
        fade_start_t_ = now_ms;
    }
    if (state_ != State::Closed && timing_.close_after_idle_ms > 0 && now_ms - last_input_t_ >= timing_.close_after_idle_ms) {
        close();
    }
}

std::string OverlayModel::row_value_text(const Row& r) const {
    char buf[96];
    switch (r.type) {
        case Row::Type::Float:
            std::snprintf(buf, sizeof(buf), r.format.c_str(), value_of(r));
            return buf;
        case Row::Type::Int:
            std::snprintf(buf, sizeof(buf), "%d", (int)std::llround(value_of(r)));
            return buf;
        case Row::Type::Toggle:
            return bool_of(r) ? "ON" : "OFF";
        case Row::Type::Preset:
            return preset_display();
        case Row::Type::Info:
            return r.def_str;
    }
    return {};
}
std::string OverlayModel::tab_name(int idx) {
    switch (idx) {
        case 0: return "Global Settings";
        case 1: return "Close Camera Settings";
        case 2: return "Combat Camera Settings";
        default: return "Far Camera Settings";
    }
}
int OverlayModel::tab_index_of(const std::string& name) {
    if (name == "Close Camera" || name == "Close Camera Settings") return 1;
    if (name == "Combat Camera" || name == "Combat Camera Settings") return 2;
    if (name == "Far Camera" || name == "Far Camera Settings") return 3;
    return 0;
}
const Row* OverlayModel::entry_row(int tab, int sel) const {
    if (sel < 0) return nullptr;
    int entry = 0;
    std::string last_section;
    bool first = true;
    for (const Row& r : rows_) {
        if (tab_index_of(r.tab) != tab) continue;
        const std::string& sec = r.section.empty() ? std::string("General") : r.section;
        if (first || sec != last_section) {
            if (entry == sel) return nullptr;
            ++entry;
            last_section = sec;
            first = false;
        }
        if (entry == sel) return &r;
        ++entry;
    }
    return nullptr;
}
int OverlayModel::tab_slot_count(int tab) const {
    int slots = 0;
    std::string last_section;
    bool first = true;
    for (const Row& r : rows_) {
        if (tab_index_of(r.tab) != tab) continue;
        const std::string& sec = r.section.empty() ? std::string("General") : r.section;
        if (first || sec != last_section) { ++slots; last_section = sec; first = false; }
        ++slots;
    }
    return slots;
}

bool OverlayModel::updown(int dir, long long now_ms) {
    if (state_ == State::Closed || rows_.empty()) return false;
    if (state_ == State::OpenHint) { state_ = State::OpenFull; fade_start_t_ = now_ms; wake_t_ = now_ms; }
    last_input_t_ = now_ms;
    if (picker_open_) {
        const int np = (int)presets_.size();
        if (np <= 0) return false;
        picker_sel_ = ((picker_sel_ + dir) % np + np) % np;
        return true;
    }
    const int slots = tab_slot_count(tab_);
    if (slots <= 0) return false;
    int cur = sel_[tab_];
    if (cur < 0 || cur >= slots) cur = 0;
    for (int guard = 0; guard < slots; ++guard) {
        cur = ((cur + dir) % slots + slots) % slots;
        if (entry_row(tab_, cur)) { sel_[tab_] = cur; return true; }
    }
    return false;
}

bool OverlayModel::tab(int dir, long long now_ms) {
    if (state_ == State::Closed || rows_.empty()) return false;
    if (state_ == State::OpenHint) { state_ = State::OpenFull; fade_start_t_ = now_ms; wake_t_ = now_ms; }
    last_input_t_ = now_ms;
    if (picker_open_) return false;
    toast_.clear(); toast_until_t_ = 0;
    tab_ = ((tab_ + dir) % kTabs + kTabs) % kTabs;
    const int slots = tab_slot_count(tab_);
    if (sel_[tab_] < 0 || sel_[tab_] >= slots) sel_[tab_] = 0;
    int guard = 0;
    while (guard++ < slots && !entry_row(tab_, sel_[tab_])) sel_[tab_] = (sel_[tab_] + 1) % (slots > 0 ? slots : 1);
    return true;
}

bool OverlayModel::dpad(int dir, long long now_ms) {
    if (state_ == State::Closed || rows_.empty()) return false;
    if (state_ == State::OpenHint) { state_ = State::OpenFull; fade_start_t_ = now_ms; wake_t_ = now_ms; }
    last_input_t_ = now_ms;
    if (picker_open_) return false;
    const Row* r = current_row();
    if (!r) return false;
    if (r->type == Row::Type::Info) { set_toast("Controller binding (info only)", now_ms, 800); return false; }
    if (r->type == Row::Type::Preset) return cycle_preset(dir, now_ms);
    if (r->type == Row::Type::Toggle) return set_bool(dir > 0);
    const double old = value_of(*r);
    const double nv = old + (double)dir * r->step;
    const bool ch = set_numeric(nv);
    if (std::fabs(snap_step(old + (double)dir * r->step, r->minv, r->maxv, r->step) - old) < 1e-9) set_toast("Limit", now_ms, 700);
    return ch;
}

bool OverlayModel::cross(long long now_ms) {
    if (state_ == State::Closed || rows_.empty()) return false;
    if (state_ == State::OpenHint) { state_ = State::OpenFull; fade_start_t_ = now_ms; wake_t_ = now_ms; }
    last_input_t_ = now_ms;
    if (picker_open_) {
        const int idx = picker_sel_;
        picker_open_ = false;
        if (!presets_.empty()) apply_preset(idx, now_ms);
        save_overlay_state();
        return true;
    }
    const Row* r = current_row();
    if (!r) return false;
    if (r->type == Row::Type::Toggle) return set_bool(!bool_of(*r));
    if (r->type == Row::Type::Preset) {
        if (presets_.empty()) { set_toast("No presets found", now_ms, 1000); return false; }
        picker_open_ = true;
        picker_sel_ = preset_idx_ >= 0 && preset_idx_ < (int)presets_.size() ? preset_idx_ : 0;
        toast_.clear(); toast_until_t_ = 0;
        return true;
    }
    if (r->type == Row::Type::Info) { set_toast("Controller binding (info only)", now_ms, 800); return false; }
    set_toast("Use Left / Right to adjust", now_ms, 900);
    return false;
}

bool OverlayModel::circle(long long now_ms) {
    if (state_ == State::Closed) return false;
    last_input_t_ = now_ms;
    if (picker_open_) {
        picker_open_ = false;
        toast_.clear(); toast_until_t_ = 0;
        return false;
    }
    close();
    return true;
}

void OverlayModel::set_toast(const std::string& text, long long now_ms, int ms) {
    toast_ = text;
    toast_until_t_ = now_ms + ms;
}

const Row* OverlayModel::current_row() const {
    if (rows_.empty() || picker_open_) return nullptr;
    return entry_row(tab_, sel_[tab_]);
}
std::string OverlayModel::preset_display() const {
    if (preset_idx_ >= 0 && preset_idx_ < (int)presets_.size()) return presets_[preset_idx_].name;
    const std::string active = read_active_preset_name();
    for (const Preset& p : presets_) if (p.id == active) return p.name;
    return "(custom)";
}
std::string OverlayModel::current_value_text() const {
    const Row* r = current_row();
    return r ? row_value_text(*r) : std::string();
}
double OverlayModel::current_numeric() const { const Row* r = current_row(); return r ? value_of(*r) : 0.0; }
bool OverlayModel::current_bool() const { const Row* r = current_row(); return r ? bool_of(*r) : false; }
bool OverlayModel::current_is_preset() const { const Row* r = current_row(); return r && r->type == Row::Type::Preset; }

Visual OverlayModel::visual(long long now_ms) const {
    Visual v;
    if (state_ == State::Closed || rows_.empty()) return v;
    v.visible = true;
    v.hint = (state_ == State::OpenHint);
    v.tab_index = tab_;
    v.tab_count = kTabs;
    v.page_title = tab_name(tab_);
    v.page_subtitle = "L1 / R1: switch tab    D-pad: select / adjust    Cross: toggle    Circle: close";
    {
        std::string bar;
        for (int t = 0; t < kTabs; ++t) {
            if (t) bar += "   ";
            std::string nm = tab_name(t);
            const std::string suffix = " Settings";
            if (nm.size() > suffix.size() && nm.compare(nm.size() - suffix.size(), suffix.size(), suffix) == 0)
                nm.erase(nm.size() - suffix.size());
            bar += (t == tab_) ? ("[" + nm + "]") : nm;
        }
        v.tab_bar = bar;
    }
    v.toast = (now_ms < toast_until_t_ && !toast_.empty()) ? toast_ : std::string();
    v.entries.clear();
    if (picker_open_) {
        v.page_title = "Preset Picker";
        v.page_subtitle = "D-pad Up / Down: choose    Cross: apply    Circle: cancel";
        v.tab_bar = "Close Camera presets (built-in + custom)";
        if (presets_.empty()) {
            MenuEntry e; e.kind = 0; e.row_index = -1; e.label = "No presets found"; e.value = ""; e.desc = "Add preset JSON files to /data/ttpc/presets.";
            v.entries.push_back(std::move(e));
        } else {
            const int pick_sel = (picker_sel_ < 0 || picker_sel_ >= (int)presets_.size()) ? 0 : picker_sel_;
            for (int i = 0; i < (int)presets_.size(); ++i) {
                MenuEntry e;
                e.kind = 4;
                e.row_index = -1;
                e.label = presets_[i].name;
                e.value = (i == preset_idx_) ? "ACTIVE" : "";
                e.selected = (i == pick_sel);
                e.desc = "Apply \"" + presets_[i].name + "\" to Close Camera settings.";
                if (e.selected) {
                    v.row_index = -1; v.name = e.label; v.value = e.value; v.desc = e.desc;
                    v.left_enabled = false; v.right_enabled = false;
                }
                v.entries.push_back(std::move(e));
            }
        }
        v.row_count = (int)v.entries.size();
        if (state_ == State::OpenFull) {
            float a = 1.f;
            if (wake_t_ >= 0 && timing_.wake_fade_ms > 0 && now_ms - wake_t_ < timing_.wake_fade_ms) {
                float t = (float)(now_ms - wake_t_) / (float)timing_.wake_fade_ms;
                if (t < 0.f) t = 0.f; if (t > 1.f) t = 1.f;
                a = layout_.hint_alpha / (layout_.panel_alpha > 0.01f ? layout_.panel_alpha : 1.f);
                a = a + (1.f - a) * t;
            }
            v.panel_alpha = layout_.panel_alpha * a;
            v.text_alpha = 0.95f * (0.74f + 0.26f * a);
        } else {
            float t = timing_.fade_ms > 0 ? (float)(now_ms - fade_start_t_) / (float)timing_.fade_ms : 1.f;
            if (t < 0.f) t = 0.f; if (t > 1.f) t = 1.f;
            v.panel_alpha = layout_.panel_alpha + (layout_.hint_alpha - layout_.panel_alpha) * t;
            v.text_alpha = 0.95f + (0.70f - 0.95f) * t;
        }
        return v;
    }
    std::string last_section;
    bool first = true;
    int slot = 0;
    for (size_t k = 0; k < rows_.size(); ++k) {
        const Row& r = rows_[k];
        if (tab_index_of(r.tab) != tab_) continue;
        const std::string& sec = r.section.empty() ? std::string("General") : r.section;
        if (first || sec != last_section) {
            MenuEntry h; h.kind = 3; h.row_index = -1; h.label = sec; h.selected = false;
            v.entries.push_back(std::move(h));
            ++slot; last_section = sec; first = false;
        }
        MenuEntry e;
        e.row_index = (int)k; e.kind = 0; e.selected = (slot == sel_[tab_]);
        e.label = r.label; e.desc = r.desc;
        if (r.type == Row::Type::Info) {
            e.value = r.def_str; e.left_enabled = false; e.right_enabled = false;
        } else {
            e.value = row_value_text(r);
            if (r.type == Row::Type::Float || r.type == Row::Type::Int) {
                e.show_slider = true;
                const double span = r.maxv - r.minv;
                e.slider_fraction = span > 1e-9 ? (float)std::min(1.0, std::max(0.0, (value_of(r) - r.minv) / span)) : 0.f;
                e.left_enabled = value_of(r) > r.minv + 1e-9; e.right_enabled = value_of(r) < r.maxv - 1e-9;
            } else if (r.type == Row::Type::Preset) {
                e.left_enabled = presets_.size() > 1; e.right_enabled = presets_.size() > 1;
            }
        }
        if (e.selected) {
            v.row_index = e.row_index; v.name = e.label; v.value = e.value; v.desc = e.desc;
            v.show_slider = e.show_slider; v.slider_fraction = e.slider_fraction;
            v.left_enabled = e.left_enabled; v.right_enabled = e.right_enabled;
        }
        v.entries.push_back(std::move(e));
        ++slot;
    }
    v.row_count = (int)v.entries.size();
    if (!v.toast.empty()) v.desc = v.toast;
    if (state_ == State::OpenFull) {
        float a = 1.f;
        if (wake_t_ >= 0 && timing_.wake_fade_ms > 0 && now_ms - wake_t_ < timing_.wake_fade_ms) {
            float t = (float)(now_ms - wake_t_) / (float)timing_.wake_fade_ms;
            if (t < 0.f) t = 0.f; if (t > 1.f) t = 1.f;
            a = layout_.hint_alpha / (layout_.panel_alpha > 0.01f ? layout_.panel_alpha : 1.f);
            a = a + (1.f - a) * t;
        }
        v.panel_alpha = layout_.panel_alpha * a;
        v.text_alpha = 0.95f * (0.74f + 0.26f * a);
    } else {
        float t = timing_.fade_ms > 0 ? (float)(now_ms - fade_start_t_) / (float)timing_.fade_ms : 1.f;
        if (t < 0.f) t = 0.f; if (t > 1.f) t = 1.f;
        v.panel_alpha = layout_.panel_alpha + (layout_.hint_alpha - layout_.panel_alpha) * t;
        v.text_alpha = 0.95f + (0.70f - 0.95f) * t;
    }
    return v;
}

} // namespace ttpcov
