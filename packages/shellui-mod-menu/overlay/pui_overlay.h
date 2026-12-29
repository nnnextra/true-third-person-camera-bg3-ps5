// TTPC ShellUI overlay - PUI/Mono widget layer: full list menu with descriptions (Basic / Advanced pages).
// License: GPL-3.0-or-later (part of the TTPC-PS5 port; see upstream COPYING).
#pragma once

#include "overlay_model.h"

namespace ttpcov {

struct MonoApi {
    void* (*mono_get_root_domain)();
    void* (*mono_domain_assembly_open)(void* domain, const char* name);
    void* (*mono_assembly_get_image)(void* assembly);
    void* (*mono_class_from_name)(void* image, const char* ns, const char* name);
    void* (*mono_class_get_method_from_name)(void* klass, const char* name, int argc);
    void* (*mono_class_get_property_from_name)(void* klass, const char* name);
    void* (*mono_property_get_get_method)(void* prop);
    void* (*mono_property_get_set_method)(void* prop);
    void* (*mono_compile_method)(void* method);
    void* (*mono_runtime_invoke)(void* method, void* obj, void** params, void** exc);
    void (*mono_runtime_object_init)(void* obj);
    void* (*mono_object_new)(void* domain, void* klass);
    void* (*mono_object_unbox)(void* obj);
    void* (*mono_string_new)(void* domain, const char* text);
    void* (*mono_thread_attach)(void* domain);
};

struct StatusPopup {
    bool visible = false;
    std::string title, line1, line2;
    float alpha = 1.f;
};

class PuiOverlay {
public:
    bool init(MonoApi* api);
    // Finds the Game container scene and builds the widget set; returns false when the game scene
    // (or a required PUI class) is not available (fail-closed, caller keeps the overlay hidden).
    bool ensure_attached();
    void detach();
    bool attached() const { return root_ != nullptr; }
    // Pushes the model visual state to the PUI widgets. `now_ms` drives fades.
    void render(const Visual& v, const Timing& timing, const LayoutCfg& layout, long long now_ms);
    // Shows/hides the Square-hold camera status popup (bottom-centre, above the hint pill).
    void render_status(const StatusPopup& s, const LayoutCfg& layout);
    float screen_width() const { return screen_w_; }
    float screen_height() const { return screen_h_; }
    const char* last_error() const { return err_.c_str(); }

private:
    static const int kMaxRows = 32; /* v1.07 fix: Global tab has 24 entries (20 rows + 4 section headers); 20 clipped the last rows */
    MonoApi* api_ = nullptr;
    void* domain_ = nullptr;
    void* pui_img_ = nullptr;
    void* app_img_ = nullptr;
    void* cls_widget_ = nullptr;
    void* cls_panel_ = nullptr;
    void* cls_label_ = nullptr;
    void* cls_uicolor_ = nullptr;
    void* cls_uifont_ = nullptr;
    void* cls_scene_ = nullptr;
    void* cls_layer_mgr_ = nullptr;
    void* root_ = nullptr;
    void* last_scene_ = nullptr;
    std::string err_;
    float screen_w_ = 1920.f, screen_h_ = 1080.f;

    // menu panel + header/desc/footer + hint pill
    void* w_panel_ = nullptr;
    void* w_sel_ = nullptr;
    void* c_hdr_ = nullptr;  void* w_hdr_ = nullptr;
    void* c_tabs_ = nullptr; void* w_tabs_ = nullptr;
    void* c_desc_ = nullptr; void* w_desc_ = nullptr;
    void* c_foot_ = nullptr; void* w_foot_ = nullptr;
    void* w_hint_bg_ = nullptr;
    void* c_hint_ = nullptr; void* w_hint_ = nullptr;
    void* w_stat_bg_ = nullptr;
    void* c_stat_title_ = nullptr; void* w_stat_title_ = nullptr;
    void* c_stat_l1_ = nullptr; void* w_stat_l1_ = nullptr;
    void* c_stat_l2_ = nullptr; void* w_stat_l2_ = nullptr;

    // row widget pool (row cell / name label cell+label / value label cell+label)
    void* row_cell_[kMaxRows] = {nullptr};
    void* row_lcell_[kMaxRows] = {nullptr};
    void* row_vcell_[kMaxRows] = {nullptr};
    void* row_name_[kMaxRows] = {nullptr};
    void* row_val_[kMaxRows] = {nullptr};
    std::string last_name_[kMaxRows];
    std::string last_val_[kMaxRows];

    void* f_hdr_ = nullptr;
    void* f_tabs_ = nullptr;
    void* f_row_ = nullptr;
    void* f_row_val_ = nullptr;
    void* f_desc_ = nullptr;
    void* f_foot_ = nullptr;
    void* f_stat_title_ = nullptr;
    void* f_stat_l1_ = nullptr;
    void* f_stat_l2_ = nullptr;

    std::string last_hdr_, last_tabs_, last_foot_, last_desc_, last_alpha_key_;
    int last_sel_key_ = -9999;
    int last_rows_n_ = -1;
    bool last_visible_ = false;
    bool last_hint_ = false;
    bool last_stat_visible_ = false;
    std::string last_stat_title_, last_stat_l1_, last_stat_l2_, last_stat_alpha_;

    void* new_string(const std::string& s) const;
    void* new_color(float r, float g, float b, float a) const;
    void* new_font(int size, int style, int weight);
    void* make_widget(void* cls, const char* name);
    void apply_label_style(void* label);
    void apply_panel_style(void* panel);
    bool attach_children();
    void free_widgets();
    void set_f(void* cls, void* obj, const char* prop, float v);
    void set_i(void* cls, void* obj, const char* prop, int v);
    void set_b(void* cls, void* obj, const char* prop, bool v);
    void set_s(void* cls, void* obj, const char* prop, const std::string& v);
    void set_color(void* cls, void* obj, const char* prop, float r, float g, float b, float a);
    void set_font(void* cls, void* obj, const char* prop, void* font);
    void append_child(void* parent, void* child);
    void remove_child(void* child);
    void layout_panel(void* panel, float x, float y, float w, float h);
    void layout_label(void* label, void* cell, float x, float y, float w, float h,
                      float margin_left, float margin_top, int align);
    void resolve_screen_size();
};

} // namespace ttpcov
