// TTPC ShellUI overlay - PUI/Mono widget layer: full list menu with descriptions (Basic / Advanced pages).
// License: GPL-3.0-or-later.
#include "pui_overlay.h"

#include <cmath>
#include <cstdio>
#include <cstring>

namespace ttpcov {
namespace {
constexpr float kOff = -4096.0f;

void* get_set_method(MonoApi* api, void* cls, const char* prop) {
    if (!api || !cls) return nullptr;
    void* p = api->mono_class_get_property_from_name(cls, prop);
    return p ? api->mono_property_get_set_method(p) : nullptr;
}
void* get_get_method(MonoApi* api, void* cls, const char* prop) {
    if (!api || !cls) return nullptr;
    void* p = api->mono_class_get_property_from_name(cls, prop);
    return p ? api->mono_property_get_get_method(p) : nullptr;
}
void invoke_set_obj(MonoApi* api, void* set_method, void* obj, void* value) {
    if (!api || !set_method || !obj) return;
    void* args[1] = { value };
    api->mono_runtime_invoke(set_method, obj, args, nullptr);
}
} // namespace

void* PuiOverlay::new_string(const std::string& s) const {
    return (api_ && domain_) ? api_->mono_string_new(domain_, s.c_str()) : nullptr;
}
void* PuiOverlay::new_color(float r, float g, float b, float a) const {
    if (!api_ || !cls_uicolor_ || !domain_) return nullptr;
    /* UIColor is a value type: object_new -> object_unbox -> compiled .ctor(unboxed, args). */
    void* obj = api_->mono_object_new(domain_, cls_uicolor_);
    if (!obj) return nullptr;
    void* real = api_->mono_object_unbox ? api_->mono_object_unbox(obj) : obj;
    if (!real) return nullptr;
    void* ctor = api_->mono_class_get_method_from_name(cls_uicolor_, ".ctor", 4);
    if (!ctor) return nullptr;
    void* fn = api_->mono_compile_method(ctor);
    if (!fn) return nullptr;
    ((void (*)(void*, float, float, float, float))fn)(real, r, g, b, a);
    return real;
}
void* PuiOverlay::new_font(int size, int style, int weight) {
    if (!api_ || !cls_uifont_ || !domain_) return nullptr;
    void* obj = api_->mono_object_new(domain_, cls_uifont_);
    if (!obj) return nullptr;
    void* real = api_->mono_object_unbox ? api_->mono_object_unbox(obj) : obj;
    if (!real) return nullptr;
    void* ctor = api_->mono_class_get_method_from_name(cls_uifont_, ".ctor", 3);
    if (!ctor) return nullptr;
    void* fn = api_->mono_compile_method(ctor);
    if (!fn) return nullptr;
    ((void (*)(void*, int, int, int))fn)(real, size, style, weight);
    return real;
}
void* PuiOverlay::make_widget(void* cls, const char* name) {
    if (!api_ || !cls || !domain_) return nullptr;
    void* obj = api_->mono_object_new(domain_, cls);
    if (!obj) return nullptr;
    api_->mono_runtime_object_init(obj);
    set_s(cls, obj, "Name", name);
    return obj;
}
void PuiOverlay::set_f(void* cls, void* obj, const char* prop, float v) {
    void* m = get_set_method(api_, cls, prop);
    if (!m) return;
    void* fn = api_->mono_compile_method(m);
    if (!fn) return;
    ((void (*)(void*, float))fn)(obj, v);
}
void PuiOverlay::set_i(void* cls, void* obj, const char* prop, int v) {
    void* m = get_set_method(api_, cls, prop);
    if (!m) return;
    void* fn = api_->mono_compile_method(m);
    if (!fn) return;
    ((void (*)(void*, int))fn)(obj, v);
}
void PuiOverlay::set_b(void* cls, void* obj, const char* prop, bool v) {
    void* m = get_set_method(api_, cls, prop);
    if (!m) return;
    void* fn = api_->mono_compile_method(m);
    if (!fn) return;
    ((void (*)(void*, bool))fn)(obj, v);
}
void PuiOverlay::set_s(void* cls, void* obj, const char* prop, const std::string& v) {
    void* m = get_set_method(api_, cls, prop);
    if (m) invoke_set_obj(api_, m, obj, new_string(v));
}
void PuiOverlay::set_color(void* cls, void* obj, const char* prop, float r, float g, float b, float a) {
    void* c = new_color(r, g, b, a);
    if (!c) return;
    void* m = get_set_method(api_, cls, prop);
    if (m) invoke_set_obj(api_, m, obj, c);
}
void PuiOverlay::set_font(void* cls, void* obj, const char* prop, void* font) {
    if (!font) return;
    void* m = get_set_method(api_, cls, prop);
    if (m) invoke_set_obj(api_, m, obj, font);
}
void PuiOverlay::append_child(void* parent, void* child) {
    if (!api_ || !cls_widget_ || !parent || !child) return;
    void* m = api_->mono_class_get_method_from_name(cls_widget_, "AppendChild", 1);
    if (!m) return;
    void* fn = api_->mono_compile_method(m);
    if (!fn) return;
    ((void (*)(void*, void*))fn)(parent, child);
}
void PuiOverlay::remove_child(void* child) {
    if (!api_ || !cls_widget_ || !child) return;
    void* m = api_->mono_class_get_method_from_name(cls_widget_, "RemoveFromParent", 0);
    if (m) api_->mono_runtime_invoke(m, child, nullptr, nullptr);
}
void PuiOverlay::layout_panel(void* panel, float x, float y, float w, float h) {
    if (!panel) return;
    set_f(cls_panel_, panel, "X", x);
    set_f(cls_panel_, panel, "Y", y);
    set_f(cls_panel_, panel, "Width", w);
    set_f(cls_panel_, panel, "Height", h);
}
void PuiOverlay::layout_label(void* label, void* cell, float x, float y, float w, float h,
                              float margin_left, float margin_top, int align) {
    if (cell) {
        set_f(cls_panel_, cell, "X", x);
        set_f(cls_panel_, cell, "Y", y);
        set_f(cls_panel_, cell, "Width", w);
        set_f(cls_panel_, cell, "Height", h);
    }
    if (!label) return;
    set_i(cls_label_, label, "PositionType", 1);
    set_f(cls_label_, label, "MarginLeft", margin_left);
    set_f(cls_label_, label, "MarginTop", margin_top);
    set_f(cls_label_, label, "Width", w);
    set_i(cls_label_, label, "HorizontalAlignment", align);
    set_i(cls_label_, label, "VerticalAlignment", 0);
}
void PuiOverlay::apply_label_style(void* label) {
    if (!label) return;
    set_i(cls_label_, label, "FitWidthToText", 0);
    set_i(cls_label_, label, "FitHeightToText", 0);
    set_i(cls_label_, label, "NumberOfLines", 1);
    set_b(cls_label_, label, "EnableThemedTextShadow", true);
    set_i(cls_label_, label, "HorizontalAlignment", 0);
    set_i(cls_label_, label, "VerticalAlignment", 0);
}
void PuiOverlay::apply_panel_style(void* panel) {
    if (!panel) return;
    set_b(cls_panel_, panel, "BackgroundVisibility", true);
    set_f(cls_panel_, panel, "BackgroundOpacity", 1.0f);
    set_i(cls_panel_, panel, "BackgroundStyle", 1);
}

bool PuiOverlay::init(MonoApi* api) {
    if (!api || !api->mono_get_root_domain || !api->mono_class_from_name) return false;
    api_ = api;
    domain_ = api_->mono_get_root_domain();
    if (!domain_) return false;
    void* asm_pui = api_->mono_domain_assembly_open(domain_, "/system_ex/common_ex/lib/Sce.PlayStation.PUI.dll");
    if (!asm_pui) asm_pui = api_->mono_domain_assembly_open(domain_, "Sce.PlayStation.PUI.dll");
    if (!asm_pui) asm_pui = api_->mono_domain_assembly_open(domain_, "Sce.PlayStation.PUI");
    pui_img_ = asm_pui ? api_->mono_assembly_get_image(asm_pui) : nullptr;
    void* asm_app = api_->mono_domain_assembly_open(domain_, "/system_ex/common_ex/lib/Sce.Vsh.ShellUI.AppSystem.dll");
    if (!asm_app) asm_app = api_->mono_domain_assembly_open(domain_, "Sce.Vsh.ShellUI.AppSystem.dll");
    if (!asm_app) asm_app = api_->mono_domain_assembly_open(domain_, "Sce.Vsh.ShellUI.AppSystem");
    app_img_ = asm_app ? api_->mono_assembly_get_image(asm_app) : nullptr;
    if (!pui_img_ || !app_img_) return false;
    cls_widget_ = api_->mono_class_from_name(pui_img_, "Sce.PlayStation.PUI.UI2", "Widget");
    cls_panel_ = api_->mono_class_from_name(pui_img_, "Sce.PlayStation.PUI.UI2", "Panel");
    cls_label_ = api_->mono_class_from_name(pui_img_, "Sce.PlayStation.PUI.UI2", "Label");
    cls_scene_ = api_->mono_class_from_name(pui_img_, "Sce.PlayStation.PUI.UI2", "Scene");
    cls_uicolor_ = api_->mono_class_from_name(pui_img_, "Sce.PlayStation.PUI", "UIColor");
    cls_uifont_ = api_->mono_class_from_name(pui_img_, "Sce.PlayStation.PUI.UI2", "UIFont");
    cls_layer_mgr_ = api_->mono_class_from_name(app_img_, "Sce.Vsh.ShellUI.AppSystem", "LayerManager");
    return cls_widget_ && cls_panel_ && cls_label_ && cls_scene_ && cls_uicolor_ && cls_uifont_ && cls_layer_mgr_;
}

void PuiOverlay::resolve_screen_size() {
    screen_w_ = 1920.f; screen_h_ = 1080.f;
    if (!root_ || !cls_widget_) return;
    void* gm = get_get_method(api_, cls_widget_, "Width");
    void* gh = get_get_method(api_, cls_widget_, "Height");
    if (!gm || !gh) return;
    void* fm = api_->mono_compile_method(gm);
    void* fh = api_->mono_compile_method(gh);
    if (!fm || !fh) return;
    float w = ((float (*)(void*))fm)(root_);
    float h = ((float (*)(void*))fh)(root_);
    if (w > 100.f && h > 100.f && w < 16384.f && h < 16384.f) { screen_w_ = w; screen_h_ = h; }
}

bool PuiOverlay::attach_children() {
    if (!root_) return false;
    f_hdr_ = new_font(24, 1, 700);
    f_tabs_ = new_font(17, 1, 700);
    f_row_ = new_font(20, 1, 500);
    f_row_val_ = new_font(20, 1, 700);
    f_desc_ = new_font(17, 1, 400);
    f_foot_ = new_font(15, 1, 500);
    f_stat_title_ = new_font(22, 1, 700);
    f_stat_l1_ = new_font(18, 1, 500);
    f_stat_l2_ = new_font(16, 1, 500);

    w_panel_ = make_widget(cls_panel_, "ttc_menu_panel");
    w_sel_ = make_widget(cls_panel_, "ttc_menu_sel");
    c_hdr_ = make_widget(cls_panel_, "ttc_hdr_cell"); w_hdr_ = make_widget(cls_label_, "ttc_hdr");
    c_tabs_ = make_widget(cls_panel_, "ttc_tabs_cell"); w_tabs_ = make_widget(cls_label_, "ttc_tabs");
    c_desc_ = make_widget(cls_panel_, "ttc_desc_cell"); w_desc_ = make_widget(cls_label_, "ttc_desc");
    c_foot_ = make_widget(cls_panel_, "ttc_foot_cell"); w_foot_ = make_widget(cls_label_, "ttc_foot");
    w_hint_bg_ = make_widget(cls_panel_, "ttc_hint_bg");
    c_hint_ = make_widget(cls_panel_, "ttc_hint_cell"); w_hint_ = make_widget(cls_label_, "ttc_hint");
    w_stat_bg_ = make_widget(cls_panel_, "ttc_stat_bg");
    c_stat_title_ = make_widget(cls_panel_, "ttc_stat_t_cell"); w_stat_title_ = make_widget(cls_label_, "ttc_stat_t");
    c_stat_l1_ = make_widget(cls_panel_, "ttc_stat_1_cell"); w_stat_l1_ = make_widget(cls_label_, "ttc_stat_1");
    c_stat_l2_ = make_widget(cls_panel_, "ttc_stat_2_cell"); w_stat_l2_ = make_widget(cls_label_, "ttc_stat_2");
    if (!w_panel_ || !w_sel_ || !c_hdr_ || !w_hdr_ || !c_tabs_ || !w_tabs_ || !c_desc_ || !w_desc_ || !c_foot_ || !w_foot_ ||
        !w_hint_bg_ || !c_hint_ || !w_hint_ || !w_stat_bg_ || !c_stat_title_ || !w_stat_title_ ||
        !c_stat_l1_ || !w_stat_l1_ || !c_stat_l2_ || !w_stat_l2_) return false;

    apply_panel_style(w_panel_);
    apply_panel_style(w_sel_);
    apply_panel_style(w_hint_bg_);
    apply_panel_style(w_stat_bg_);
    void* trans[] = {c_hdr_, c_tabs_, c_desc_, c_foot_, c_hint_, c_stat_title_, c_stat_l1_, c_stat_l2_};
    for (void* c : trans) set_b(cls_panel_, c, "BackgroundVisibility", false);
    void* labels[] = {w_hdr_, w_tabs_, w_desc_, w_foot_, w_hint_, w_stat_title_, w_stat_l1_, w_stat_l2_};
    for (void* l : labels) apply_label_style(l);
    set_font(cls_label_, w_hdr_, "Font", f_hdr_);
    set_font(cls_label_, w_tabs_, "Font", f_tabs_);
    set_color(cls_label_, w_tabs_, "TextColor", 0.62f, 0.84f, 1.0f, 1.0f);
    set_font(cls_label_, w_desc_, "Font", f_desc_);
    set_font(cls_label_, w_foot_, "Font", f_foot_);
    set_font(cls_label_, w_hint_, "Font", f_desc_);
    set_font(cls_label_, w_stat_title_, "Font", f_stat_title_);
    set_font(cls_label_, w_stat_l1_, "Font", f_stat_l1_);
    set_font(cls_label_, w_stat_l2_, "Font", f_stat_l2_);
    set_color(cls_label_, w_stat_title_, "TextColor", 1.f, 1.f, 1.f, 0.97f);
    set_color(cls_label_, w_stat_l1_, "TextColor", 0.90f, 0.94f, 1.f, 0.92f);
    set_color(cls_label_, w_stat_l2_, "TextColor", 0.58f, 0.82f, 1.f, 0.96f);

    for (int i = 0; i < kMaxRows; ++i) {
        char nm[32];
        std::snprintf(nm, sizeof(nm), "ttc_rl_cell%d", i); row_lcell_[i] = make_widget(cls_panel_, nm);
        std::snprintf(nm, sizeof(nm), "ttc_rv_cell%d", i); row_vcell_[i] = make_widget(cls_panel_, nm);
        std::snprintf(nm, sizeof(nm), "ttc_rn%d", i); row_name_[i] = make_widget(cls_label_, nm);
        std::snprintf(nm, sizeof(nm), "ttc_rv%d", i); row_val_[i] = make_widget(cls_label_, nm);
        if (!row_lcell_[i] || !row_vcell_[i] || !row_name_[i] || !row_val_[i]) return false;
        set_b(cls_panel_, row_lcell_[i], "BackgroundVisibility", false);
        set_b(cls_panel_, row_vcell_[i], "BackgroundVisibility", false);
        apply_label_style(row_name_[i]);
        apply_label_style(row_val_[i]);
        set_font(cls_label_, row_name_[i], "Font", f_row_);
        set_font(cls_label_, row_val_[i], "Font", f_row_val_);
        last_name_[i].clear(); last_val_[i].clear();
    }

    append_child(root_, w_panel_);
    append_child(root_, w_sel_);
    append_child(root_, c_hdr_); append_child(c_hdr_, w_hdr_);
    append_child(root_, c_tabs_); append_child(c_tabs_, w_tabs_);
    append_child(root_, c_desc_); append_child(c_desc_, w_desc_);
    append_child(root_, c_foot_); append_child(c_foot_, w_foot_);
    for (int i = 0; i < kMaxRows; ++i) {
        append_child(root_, row_lcell_[i]); append_child(row_lcell_[i], row_name_[i]);
        append_child(root_, row_vcell_[i]); append_child(row_vcell_[i], row_val_[i]);
    }
    append_child(root_, w_hint_bg_);
    append_child(root_, c_hint_); append_child(c_hint_, w_hint_);
    append_child(root_, w_stat_bg_);
    append_child(root_, c_stat_title_); append_child(c_stat_title_, w_stat_title_);
    append_child(root_, c_stat_l1_); append_child(c_stat_l1_, w_stat_l1_);
    append_child(root_, c_stat_l2_); append_child(c_stat_l2_, w_stat_l2_);

    /* start hidden */
    layout_panel(w_panel_, kOff, 0, 0, 0);
    layout_panel(w_sel_, kOff, 0, 0, 0);
    layout_panel(w_hint_bg_, kOff, 0, 0, 0);
    layout_label(w_hdr_, c_hdr_, kOff, 0, 0, 0, 0, 0, 0);
    layout_label(w_tabs_, c_tabs_, kOff, 0, 0, 0, 0, 0, 0);
    layout_label(w_desc_, c_desc_, kOff, 0, 0, 0, 0, 0, 0);
    layout_label(w_foot_, c_foot_, kOff, 0, 0, 0, 0, 0, 0);
    layout_label(w_hint_, c_hint_, kOff, 0, 0, 0, 0, 0, 0);
    layout_panel(w_stat_bg_, kOff, 0, 0, 0);
    layout_label(w_stat_title_, c_stat_title_, kOff, 0, 0, 0, 0, 0, 0);
    layout_label(w_stat_l1_, c_stat_l1_, kOff, 0, 0, 0, 0, 0, 0);
    layout_label(w_stat_l2_, c_stat_l2_, kOff, 0, 0, 0, 0, 0, 0);
    for (int i = 0; i < kMaxRows; ++i) {
        layout_panel(row_lcell_[i], kOff, 0, 0, 0);
        layout_panel(row_vcell_[i], kOff, 0, 0, 0);
        layout_label(row_name_[i], nullptr, kOff, 0, 0, 0, 0, 0, 0);
        layout_label(row_val_[i], nullptr, kOff, 0, 0, 0, 0, 0, 0);
    }
    last_hdr_.clear(); last_tabs_.clear(); last_foot_.clear(); last_desc_.clear(); last_alpha_key_.clear();
    last_sel_key_ = -9999; last_rows_n_ = -1; last_visible_ = false; last_hint_ = false;
    last_stat_visible_ = false; last_stat_title_.clear(); last_stat_l1_.clear(); last_stat_l2_.clear(); last_stat_alpha_.clear();
    return true;
}

void PuiOverlay::free_widgets() {
    void* top[] = {w_panel_, w_sel_, c_hdr_, c_tabs_, c_desc_, c_foot_, w_hint_bg_, c_hint_,
                   w_stat_bg_, c_stat_title_, c_stat_l1_, c_stat_l2_};
    for (void* w : top) if (w) remove_child(w);
    for (int i = 0; i < kMaxRows; ++i) {
        if (row_lcell_[i]) remove_child(row_lcell_[i]);
        if (row_vcell_[i]) remove_child(row_vcell_[i]);
    }
    for (void*& w : top) w = nullptr;
    for (int i = 0; i < kMaxRows; ++i) {
        row_lcell_[i] = row_vcell_[i] = row_name_[i] = row_val_[i] = nullptr;
    }
    w_hdr_ = w_tabs_ = w_desc_ = w_foot_ = w_hint_ = nullptr;
    w_stat_title_ = w_stat_l1_ = w_stat_l2_ = nullptr;
    root_ = nullptr;
    last_visible_ = false; last_hint_ = false; last_rows_n_ = -1; last_sel_key_ = -9999;
    last_stat_visible_ = false; last_stat_alpha_.clear();
}

void PuiOverlay::detach() {
    if (root_) free_widgets();
    last_scene_ = nullptr;
    root_ = nullptr;
}

bool PuiOverlay::ensure_attached() {
    if (!api_ || !pui_img_) { err_ = "no api/pui image"; return false; }
    void* find_scene = api_->mono_class_get_method_from_name(cls_layer_mgr_, "FindContainerSceneByPath", 1);
    if (!find_scene) { err_ = "FindContainerSceneByPath missing"; return false; }
    void* arg = new_string("Game");
    if (!arg) { err_ = "mono_string_new returned null"; return false; }
    void* args[1] = { arg };
    void* exc = nullptr;
    void* scene = api_->mono_runtime_invoke(find_scene, nullptr, args, &exc);
    if (!scene) {
        err_ = exc ? "FindContainerSceneByPath threw" : "Game scene null";
        if (attached()) detach();
        return false;
    }
    if (attached() && scene == last_scene_) return true;
    if (attached()) free_widgets();
    void* get_root = get_get_method(api_, cls_scene_, "RootWidget");
    if (!get_root) { err_ = "RootWidget property getter missing"; return false; }
    void* fn = api_->mono_compile_method(get_root);
    if (!fn) { err_ = "RootWidget getter compile failed"; return false; }
    void* root = ((void* (*)(void*))fn)(scene);
    if (!root) { err_ = "RootWidget null"; return false; }
    root_ = root;
    last_scene_ = scene;
    resolve_screen_size();
    if (!attach_children()) { err_ = "attach_children failed"; detach(); return false; }
    err_.clear();
    return true;
}

void PuiOverlay::render(const Visual& v, const Timing& timing, const LayoutCfg& layout, long long now_ms) {
    (void)timing; (void)now_ms;
    if (!attached()) return;

    const bool hide_all = !v.visible || v.hint;
    if (hide_all) {
        if (v.hint && (!last_hint_ || last_visible_)) {
            const float s = screen_h_ / 1080.0f;
            const float hw = 230.f * s, hh = 34.f * s;
            const float hx = (screen_w_ - hw) * 0.5f;
            const float hy = screen_h_ - (layout.bottom_inset_px + 34.f) * s;
            layout_panel(w_panel_, kOff, 0, 0, 0);
            layout_panel(w_sel_, kOff, 0, 0, 0);
            layout_label(w_hdr_, c_hdr_, kOff, 0, 0, 0, 0, 0, 0);
            layout_label(w_tabs_, c_tabs_, kOff, 0, 0, 0, 0, 0, 0);
            layout_label(w_desc_, c_desc_, kOff, 0, 0, 0, 0, 0, 0);
            layout_label(w_foot_, c_foot_, kOff, 0, 0, 0, 0, 0, 0);
            for (int i = 0; i < kMaxRows; ++i) {
                layout_panel(row_lcell_[i], kOff, 0, 0, 0);
                layout_panel(row_vcell_[i], kOff, 0, 0, 0);
                layout_label(row_name_[i], nullptr, kOff, 0, 0, 0, 0, 0, 0);
                layout_label(row_val_[i], nullptr, kOff, 0, 0, 0, 0, 0, 0);
            }
            layout_panel(w_hint_bg_, hx, hy, hw, hh);
            set_color(cls_panel_, w_hint_bg_, "BackgroundColor", 0.f, 0.f, 0.f, v.panel_alpha);
            layout_label(w_hint_, c_hint_, hx, hy, hw, hh, 0.f, (hh - layout.desc_font_px * s) * 0.5f - 1.f, 1);
            if (last_desc_ != "L3+R3 camera") { last_desc_ = "L3+R3 camera"; set_s(cls_label_, w_hint_, "Text", "L3+R3 camera"); }
            set_color(cls_label_, w_hint_, "TextColor", 1.f, 1.f, 1.f, v.text_alpha);
            last_hint_ = true; last_visible_ = false; last_rows_n_ = -1; last_sel_key_ = -9999;
            last_alpha_key_.clear();
        } else if (!v.hint && last_visible_) {
            layout_panel(w_panel_, kOff, 0, 0, 0);
            layout_panel(w_sel_, kOff, 0, 0, 0);
            layout_panel(w_hint_bg_, kOff, 0, 0, 0);
            layout_label(w_hdr_, c_hdr_, kOff, 0, 0, 0, 0, 0, 0);
            layout_label(w_tabs_, c_tabs_, kOff, 0, 0, 0, 0, 0, 0);
            layout_label(w_desc_, c_desc_, kOff, 0, 0, 0, 0, 0, 0);
            layout_label(w_foot_, c_foot_, kOff, 0, 0, 0, 0, 0, 0);
            layout_label(w_hint_, c_hint_, kOff, 0, 0, 0, 0, 0, 0);
            for (int i = 0; i < kMaxRows; ++i) {
                layout_panel(row_lcell_[i], kOff, 0, 0, 0);
                layout_panel(row_vcell_[i], kOff, 0, 0, 0);
                layout_label(row_name_[i], nullptr, kOff, 0, 0, 0, 0, 0, 0);
                layout_label(row_val_[i], nullptr, kOff, 0, 0, 0, 0, 0, 0);
            }
            last_visible_ = false; last_hint_ = false; last_rows_n_ = -1; last_sel_key_ = -9999;
            last_alpha_key_.clear();
        }
        return;
    }

    /* full menu */
    const int n = (int)v.entries.size() > kMaxRows ? kMaxRows : (int)v.entries.size();
    const float s = screen_h_ / 1080.0f;
    const float w = layout.menu_width_px * s;
    const float pad = 16.f * s;
    const float hdr_h = 34.f * s;
    const float tab_h = 22.f * s;
    const float row_h = layout.row_height_px * s;
    const float desc_h = 58.f * s;
    const float foot_h = 24.f * s;
    const float panel_h = pad * 2 + hdr_h + tab_h + 6.f * s + row_h * (float)n + 6.f * s + desc_h + 4.f * s + foot_h;
    const float x = screen_w_ - w - 36.f * s;
    const float y = (screen_h_ - panel_h) * 0.5f < 16.f * s ? 16.f * s : (screen_h_ - panel_h) * 0.5f;
    const float x_rows = x + pad;
    const float row_w = w - pad * 2;
    const float name_w = row_w * 0.64f;
    const float val_w = row_w - name_w;
    const float y_hdr = y + pad;
    const float y_tabs = y_hdr + hdr_h;
    const float y_rows = y_tabs + tab_h + 6.f * s;
    const float y_desc = y_rows + row_h * (float)n + 6.f * s;
    const float y_foot = y + panel_h - pad - foot_h;
    int sel_idx = -1;
    for (int i = 0; i < n; ++i) if (v.entries[i].selected) { sel_idx = i; break; }
    int sel_key = v.tab_index * 100 + (sel_idx < 0 ? 0 : sel_idx) + 1;
    char akey[48];
    std::snprintf(akey, sizeof(akey), "%.3f/%.3f", (double)v.panel_alpha, (double)v.text_alpha);
    const bool alpha_changed = last_alpha_key_ != akey;
    if (alpha_changed) last_alpha_key_ = akey;
    const bool page_changed = last_hdr_ != v.page_title || last_tabs_ != v.tab_bar || last_rows_n_ != n || !last_visible_ || last_hint_;
    const bool sel_changed = last_sel_key_ != sel_key;
    const bool colors_dirty = alpha_changed || page_changed || sel_changed;

    if (page_changed) {
        layout_panel(w_hint_bg_, kOff, 0, 0, 0);
        layout_label(w_hint_, c_hint_, kOff, 0, 0, 0, 0, 0, 0);
        layout_panel(w_panel_, x, y, w, panel_h);
        std::string hdr_txt = std::string("TTPC  |  ") + v.page_title;
        if (last_hdr_ != v.page_title) { last_hdr_ = v.page_title; set_s(cls_label_, w_hdr_, "Text", hdr_txt); }
        layout_label(w_hdr_, c_hdr_, x + pad, y_hdr, row_w, hdr_h, 0.f, 2.f * s, 0);
        set_font(cls_label_, w_hdr_, "Font", f_hdr_);
        if (last_tabs_ != v.tab_bar) { last_tabs_ = v.tab_bar; set_s(cls_label_, w_tabs_, "Text", v.tab_bar); }
        layout_label(w_tabs_, c_tabs_, x + pad, y_tabs, row_w, tab_h, 0.f, 0.f, 0);
        if (last_foot_ != v.page_subtitle) { last_foot_ = v.page_subtitle; set_s(cls_label_, w_foot_, "Text", v.page_subtitle); }
        layout_label(w_foot_, c_foot_, x + pad, y_foot, row_w, foot_h, 0.f, 2.f * s, 0);
        layout_label(w_desc_, c_desc_, x + pad, y_desc, row_w, desc_h, 0.f, 4.f * s, 0);
        for (int i = 0; i < n; ++i) {
            const float yr = y_rows + row_h * (float)i + 2.f * s;
            layout_label(row_name_[i], row_lcell_[i], x_rows, yr, name_w, row_h - 4.f * s, 4.f * s, (row_h - layout.row_font_px * s) * 0.5f - 1.f, 0);
            layout_label(row_val_[i], row_vcell_[i], x_rows + name_w, yr, val_w, row_h - 4.f * s, 0.f, (row_h - layout.row_font_px * s) * 0.5f - 1.f, 2);
        }
        for (int i = n; i < kMaxRows; ++i) {
            layout_panel(row_lcell_[i], kOff, 0, 0, 0);
            layout_panel(row_vcell_[i], kOff, 0, 0, 0);
            layout_label(row_name_[i], nullptr, kOff, 0, 0, 0, 0, 0, 0);
            layout_label(row_val_[i], nullptr, kOff, 0, 0, 0, 0, 0, 0);
        }
        last_rows_n_ = n;
    }
    /* texts */
    for (int i = 0; i < n; ++i) {
        if (last_name_[i] != v.entries[i].label) { last_name_[i] = v.entries[i].label; set_s(cls_label_, row_name_[i], "Text", v.entries[i].label); }
        if (last_val_[i] != v.entries[i].value) { last_val_[i] = v.entries[i].value; set_s(cls_label_, row_val_[i], "Text", v.entries[i].value); }
    }
    if (last_desc_ != v.desc) { last_desc_ = v.desc; set_s(cls_label_, w_desc_, "Text", v.desc); }
    /* selection highlight position */
    if (sel_changed || page_changed) {
        if (n > 0 && sel_idx >= 0) {
            const float ys = y_rows + row_h * (float)sel_idx;
            layout_panel(w_sel_, x_rows, ys, row_w, row_h - 2.f * s);
        } else {
            layout_panel(w_sel_, kOff, 0, 0, 0);
        }
        last_sel_key_ = sel_key;
    }
    /* colors */
    if (colors_dirty) {
        set_color(cls_panel_, w_panel_, "BackgroundColor", 0.02f, 0.025f, 0.035f, v.panel_alpha);
        set_color(cls_panel_, w_sel_, "BackgroundColor", 0.20f, 0.45f, 0.90f, 0.42f * v.text_alpha);
        set_color(cls_label_, w_hdr_, "TextColor", 1.f, 1.f, 1.f, v.text_alpha);
        set_color(cls_label_, w_desc_, "TextColor", 0.95f, 0.97f, 1.f, 0.96f * v.text_alpha);
        set_color(cls_label_, w_foot_, "TextColor", 0.82f, 0.87f, 0.96f, 0.92f * v.text_alpha);
        for (int i = 0; i < n; ++i) {
            if (v.entries[i].kind == 3) {
                set_color(cls_label_, row_name_[i], "TextColor", 0.55f, 0.78f, 1.f, 0.92f * v.text_alpha);
                set_color(cls_label_, row_val_[i], "TextColor", 0.55f, 0.78f, 1.f, 0.92f * v.text_alpha);
                continue;
            }
            const bool sel = v.entries[i].selected;
            const float a = v.text_alpha * (sel ? 1.0f : 0.86f);
            if (sel) {
                set_color(cls_label_, row_name_[i], "TextColor", 1.f, 1.f, 1.f, a);
                set_color(cls_label_, row_val_[i], "TextColor", 0.70f, 0.88f, 1.f, a);
            } else {
                set_color(cls_label_, row_name_[i], "TextColor", 0.94f, 0.96f, 1.f, a);
                set_color(cls_label_, row_val_[i], "TextColor", 0.86f, 0.90f, 0.97f, a);
            }
        }
    }
    last_visible_ = true;
    last_hint_ = false;
}

void PuiOverlay::render_status(const StatusPopup& st, const LayoutCfg& layout) {
    if (!attached() || !w_stat_bg_) return;
    if (!st.visible) {
        if (last_stat_visible_) {
            layout_panel(w_stat_bg_, kOff, 0, 0, 0);
            layout_label(w_stat_title_, c_stat_title_, kOff, 0, 0, 0, 0, 0, 0);
            layout_label(w_stat_l1_, c_stat_l1_, kOff, 0, 0, 0, 0, 0, 0);
            layout_label(w_stat_l2_, c_stat_l2_, kOff, 0, 0, 0, 0, 0, 0);
            last_stat_visible_ = false;
            last_stat_alpha_.clear();
        }
        return;
    }
    const float s = screen_h_ / 1080.0f;
    const float w = 580.f * s, h = 104.f * s;
    const float x = (screen_w_ - w) * 0.5f;
    const float y = screen_h_ - (layout.bottom_inset_px + 34.f + 12.f + 104.f) * s;
    if (!last_stat_visible_) {
        layout_panel(w_stat_bg_, x, y, w, h);
        const float padx = 20.f * s;
        layout_label(w_stat_title_, c_stat_title_, x + padx, y + 10.f * s, w - padx * 2.f, 28.f * s, 0.f, 0.f, 0);
        layout_label(w_stat_l1_, c_stat_l1_, x + padx, y + 40.f * s, w - padx * 2.f, 24.f * s, 0.f, 0.f, 0);
        layout_label(w_stat_l2_, c_stat_l2_, x + padx, y + 68.f * s, w - padx * 2.f, 22.f * s, 0.f, 0.f, 0);
        last_stat_visible_ = true;
    }
    if (last_stat_title_ != st.title) { last_stat_title_ = st.title; set_s(cls_label_, w_stat_title_, "Text", st.title); }
    if (last_stat_l1_ != st.line1) { last_stat_l1_ = st.line1; set_s(cls_label_, w_stat_l1_, "Text", st.line1); }
    if (last_stat_l2_ != st.line2) { last_stat_l2_ = st.line2; set_s(cls_label_, w_stat_l2_, "Text", st.line2); }
    char akey[32];
    std::snprintf(akey, sizeof(akey), "%.3f", (double)st.alpha);
    if (last_stat_alpha_ != akey) {
        last_stat_alpha_ = akey;
        const float a = st.alpha;
        set_color(cls_panel_, w_stat_bg_, "BackgroundColor", 0.02f, 0.025f, 0.035f, 0.88f * a);
        set_color(cls_label_, w_stat_title_, "TextColor", 1.f, 1.f, 1.f, 0.97f * a);
        set_color(cls_label_, w_stat_l1_, "TextColor", 0.90f, 0.94f, 1.f, 0.92f * a);
        set_color(cls_label_, w_stat_l2_, "TextColor", 0.58f, 0.82f, 1.f, 0.96f * a);
    }
}

} // namespace ttpcov
