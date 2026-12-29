// Host unit test for the platform-neutral overlay model (MCM-style tabbed menu + preset picker).
// Build: make -C shellui_overlay host-test
#include "overlay_model.h"
#include <cassert>
#include <cstdio>
#include <cstdlib>
#include <cmath>
#include <sys/stat.h>
#include <unistd.h>

using namespace ttpcov;

static void write_file(const std::string& p, const std::string& s) {
    FILE* f = fopen(p.c_str(), "wb"); assert(f); fwrite(s.data(), 1, s.size(), f); fclose(f);
}
static bool near(double a, double b) { return std::fabs(a - b) < 1e-6; }

int main() {
    char tmpl[] = "/tmp/ttpcov_test_XXXXXX";
    char* dir = mkdtemp(tmpl); assert(dir);
    std::string root = dir;
    mkdir((root + "/presets").c_str(), 0777);
    write_file(root + "/presets/relysia_default.json",
        "{\"name\":\"Relysia Default Preset\",\"preset\":{\"ZoomToggleCloseValue\":2.5,\"ZoomToggleCloseFOV\":40.0,\"ZoomToggleCloseHorizontalOffset\":0.5,\"ZoomToggleSelectorCloseValue\":2.9}}");
    write_file(root + "/presets/hellblade.json",
        "{\"name\":\"Hellblade\",\"preset\":{\"ZoomToggleCloseValue\":2.2,\"ZoomToggleCloseFOV\":38.0,\"ZoomToggleCloseHorizontalOffset\":0.56}}");
    write_file(root + "/settings.json", "{\"ZoomToggleCloseValue\": 2.5, \"ZoomToggleFarValue\": 10.0}");

    ConfigPaths paths;
    paths.rows = "rows.json";
    paths.settings = root + "/settings.json";
    paths.active_preset = root + "/active_preset.txt";
    paths.presets_dir = root + "/presets";
    paths.overlay_state = root + "/overlay_state.json";

    OverlayModel m;
    std::string err;
    assert(m.init(paths, &err));
    printf("rows=%zu presets=%zu preset0=%s\n", m.rows().size(), m.presets().size(), m.preset_display().c_str());
    assert(m.rows().size() == 40);
    assert(m.presets().size() == 2);
    assert(m.presets()[0].id == "relysia_default");
    assert(!m.is_open());

    // closed: input ignored
    assert(!m.dpad(+1, 1000));
    assert(!m.visual(1000).visible);

    // open: Global Settings tab, first selectable row (Preset) selected; section header is slot 0
    m.open(1000);
    Visual v = m.visual(1000);
    assert(v.visible && !v.hint);
    assert(v.tab_index == 0 && v.tab_count == 4);
    assert(v.page_title == "Global Settings");
    assert(v.tab_bar.find("[Global]") != std::string::npos);
    assert(v.tab_bar.find("Close Camera") != std::string::npos && v.tab_bar.find("Combat Camera") != std::string::npos && v.tab_bar.find("Far Camera") != std::string::npos);
    assert(v.entries.size() == 24);
    assert(v.entries[0].kind == 3 && v.entries[0].label == "General" && !v.entries[0].selected);
    assert(v.entries[1].selected && v.entries[1].label == "Preset");
    assert(v.entries[1].value == "Relysia Default Preset");
    assert(v.name == "Preset" && !v.desc.empty());

    // R1 -> Close Camera tab, Normal Zoom selected
    assert(m.tab(+1, 1050));
    v = m.visual(1050);
    assert(v.tab_index == 1 && v.page_title == "Close Camera Settings");
    assert(v.entries.size() == 14);
    assert(v.entries[0].kind == 3 && v.entries[0].label == "Close Camera");
    assert(v.entries[1].selected && v.entries[1].label == "Normal Zoom" && v.entries[1].value == "2.50");
    assert(v.entries[6].kind == 3 && v.entries[6].label == "Spell / Attack Cast Camera");
    assert(v.entries[8].kind == 3 && v.entries[8].label == "Advanced");

    // adjust right by 0.05 -> 2.55, persisted atomically, active_preset reset
    assert(m.dpad(+1, 1100));
    assert(m.current_value_text() == "2.55");
    SettingsMap sm;
    assert(load_settings(paths.settings, sm));
    assert(near(sm["ZoomToggleCloseValue"].num, 2.55));
    assert(near(sm["ZoomToggleFarValue"].num, 10.0));
    assert(read_file(paths.active_preset) == "default");

    // clamp at max
    for (int i = 0; i < 500; ++i) m.dpad(+1, 1200 + i);
    assert(m.current_value_text() == "10.00");
    assert(!m.visual(2000).right_enabled);
    m.inject_settings({{"ZoomToggleCloseValue", SettingVal::N(2.5)}});

    // Down from Normal Zoom: 5 more Close rows, then skips section header -> Running Zoom (6 steps)
    for (int i = 0; i < 6; ++i) assert(m.updown(+1, 2100 + i));
    assert(m.current_row() && m.current_row()->id == "run_zoom");
    // immersive toggle is last: 4 more downs (slots 10..13)
    for (int i = 0; i < 4; ++i) assert(m.updown(+1, 2200 + i));
    assert(m.current_row() && m.current_row()->id == "immersive" && m.current_row()->type == Row::Type::Toggle);
    assert(m.current_value_text() == "ON");
    assert(m.cross(2300));
    assert(m.current_value_text() == "OFF");
    assert(m.cross(2350));
    assert(m.current_value_text() == "ON");
    // wrap down -> Normal Zoom (skip final section header handled by circular search)
    assert(m.updown(+1, 2400));
    assert(m.current_row() && m.current_row()->id == "close_zoom");

    // Combat tab: 8 entries (3 sections + 5 settings)
    assert(m.tab(+1, 2500));
    v = m.visual(2500);
    assert(v.tab_index == 2 && v.page_title == "Combat Camera Settings");
    assert(v.entries.size() == 8);
    assert(v.entries[1].selected && v.entries[1].label == "Combat Zoom");
    assert(v.entries[3].kind == 3 && v.entries[3].label == "Combat Camera (Aiming)");
    assert(v.entries[6].kind == 3 && v.entries[6].label == "Combat Entry");
    assert(m.updown(+1, 2550) && m.current_row()->id == "combat_fov");
    assert(m.updown(+1, 2560) && m.current_row()->id == "action_zoom");
    assert(m.updown(+1, 2565) && m.current_row()->id == "action_fov");
    assert(m.updown(+1, 2566) && m.current_row()->id == "combat_intro_hold");
    assert(m.current_value_text() == "OFF");
    assert(m.cross(2567));
    assert(m.current_value_text() == "ON");
    assert(load_settings(paths.settings, sm) && sm["CombatIntroHold"].kind == SettingVal::Kind::Bool && sm["CombatIntroHold"].b);
    assert(m.cross(2568));
    assert(m.current_value_text() == "OFF");

    // Far tab: 5 entries, toggle row works
    assert(m.tab(+1, 2600));
    v = m.visual(2600);
    assert(v.tab_index == 3 && v.page_title == "Far Camera Settings");
    assert(v.entries.size() == 5);
    assert(v.entries[1].selected && v.entries[1].label == "Use Vanilla Camera in Far View");
    assert(m.cross(2650));
    assert(m.current_value_text() == "ON");
    assert(m.cross(2660));
    assert(m.current_value_text() == "OFF");

    // wrap R1 back to Global; L1 wraps to Far
    assert(m.tab(+1, 2700));
    assert(m.visual(2700).tab_index == 0);
    assert(m.tab(-1, 2710));
    assert(m.visual(2710).tab_index == 3);
    assert(m.tab(+1, 2720));
    assert(m.visual(2720).tab_index == 0);
    assert(m.updown(+1, 2730)); // Preset -> Camera View Toggle info
    assert(m.current_row() && m.current_row()->type == Row::Type::Info && m.current_row()->id == "toggle_info");
    assert(m.current_row()->def_str.find("Square") != std::string::npos);
    assert(!m.dpad(+1, 2740));
    assert(!m.cross(2750));
    assert(m.visual(2750).toast.find("info only") != std::string::npos);
    // down -> Shoulder Swap info, down -> Character Switch Transition Duration slider
    assert(m.updown(+1, 2760) && m.current_row()->id == "flip_info");
    assert(m.current_row()->def_str.find("Triangle") != std::string::npos);
    assert(m.updown(+1, 2770) && m.current_row()->id == "switch_glide");
    assert(m.dpad(+1, 2780));
    assert(m.current_value_text() == "0.8s");
    assert(load_settings(paths.settings, sm) && near(sm["ZoomToggleCharacterSwitchTransitionDuration"].num, 0.8));
    // down -> Invert Camera Pitch toggle
    assert(m.updown(+1, 2790) && m.current_row()->id == "invert_pitch");
    const bool inv_before = m.current_bool();
    assert(m.cross(2800));
    assert(m.current_bool() == !inv_before);
    assert(m.current_value_text() == (inv_before ? "OFF" : "ON"));
    // down skips Mouse header to first mouse slider
    assert(m.updown(+1, 2810) && m.current_row()->id == "mouse_look");

    // go to Preset row (wrap up twice: mouse_look -> ... easier switch tabs twice to reset and use tab 0 sel)
    assert(m.tab(+1, 2820)); assert(m.tab(+1, 2830)); assert(m.tab(+1, 2840)); assert(m.tab(+1, 2845)); // wrap to Global
    // selection in Global is still mouse_look slot 7; 5 ups (skipping Mouse header) reaches slot 1 Preset
    for (int i = 0; i < 5; ++i) assert(m.updown(-1, 2850 + i));
    assert(m.current_row() && m.current_row()->id == "preset");

    // Cross opens the Preset Picker modal (MCM OpenPresetPicker equivalent)
    assert(m.cross(2900));
    assert(m.picker_open());
    v = m.visual(2900);
    assert(v.page_title == "Preset Picker");
    assert(v.entries.size() == 2);
    // settings were hand-edited above, so the active preset is "(custom)" and nothing is marked ACTIVE
    assert(m.preset_display() == "(custom)");
    assert(v.entries[0].selected && v.entries[0].label == "Relysia Default Preset" && v.entries[0].value.empty());
    assert(v.entries[1].label == "Hellblade" && v.entries[1].value.empty());
    assert(v.desc.find("Relysia Default Preset") != std::string::npos);
    // picker captures navigation: tab + dpad ignored, up/down selects
    assert(!m.tab(+1, 2910));
    assert(!m.dpad(+1, 2915));
    assert(m.updown(+1, 2920));
    v = m.visual(2920);
    assert(v.entries[1].selected && v.entries[0].value.empty());
    // Cross applies the highlighted preset and closes the picker
    assert(m.cross(2930));
    assert(!m.picker_open());
    assert(m.preset_display() == "Hellblade");
    assert(load_settings(paths.settings, sm));
    assert(near(sm["ZoomToggleCloseValue"].num, 2.2));
    assert(near(sm["ZoomToggleCloseFOV"].num, 38.0));
    assert(read_file(paths.active_preset) == "hellblade");
    assert(m.visual(2930).toast.find("Hellblade") != std::string::npos);
    v = m.visual(2940);
    assert(v.page_title == "Global Settings" && v.entries[1].selected && v.entries[1].value == "Hellblade");

    // Circle inside picker cancels without closing the overlay; active preset now shows as ACTIVE
    assert(m.cross(2950));
    assert(m.picker_open());
    v = m.visual(2955);
    assert(v.entries[1].selected && v.entries[1].value == "ACTIVE" && v.entries[0].value.empty());
    assert(m.updown(-1, 2960)); // highlight Relysia, but do not apply
    assert(!m.circle(2970));
    assert(m.is_open() && !m.picker_open());
    assert(m.preset_display() == "Hellblade");
    assert(m.visual(2970).page_title == "Global Settings");
    // Left/Right still cycles preset directly as the quick controller shortcut
    assert(m.dpad(+1, 2980));
    assert(m.preset_display() == "Relysia Default Preset");
    assert(read_file(paths.active_preset) == "relysia_default");

    // v1.05: idle_fade_ms = 0 by default -> the open menu no longer fades into the "L3+R3 camera" hint when idle
    long long t0 = 100000;
    m.open(t0);
    m.tick(t0 + 1000);
    assert(!m.is_hint());
    m.tick(t0 + 6100);
    assert(!m.is_hint() && m.is_open());
    v = m.visual(t0 + 6100 + 400);
    assert(v.visible && !v.hint && v.panel_alpha > 0.65f);
    assert(m.updown(+1, t0 + 7000));
    assert(!m.is_hint());

    // circle closes when no picker
    assert(m.circle(t0 + 7300));
    assert(!m.is_open());
    assert(!m.visual(t0 + 7400).visible);

    // v0.97: port-only options in the in-game overlay (Global -> Camera & Input section)
    {
        OverlayModel m2;
        assert(m2.init(paths, &err));
        m2.open(200000);
        Visual g = m2.visual(200000);
        assert(g.entries.size() == 24);
        assert(g.entries[0].label == "General");
        assert(g.entries[14].kind == 3 && g.entries[14].label == "Camera & Input");
        assert(g.entries[15].label == "Position Lock" && g.entries[16].label == "Zoom Lock" && g.entries[17].label == "Pitch Unlock");
        assert(g.entries[18].label == "L2/R2 Pitch Remap" && g.entries[19].label == "Close Pitch (deg)");
        assert(g.entries[20].label == "Far / Aim Pitch (deg)" && g.entries[21].label == "FPS Panel");
        assert(g.entries[22].label == "Close Up-Look Limit (deg)" && g.entries[22].value == "-45");
        assert(g.entries[23].label == "View Mode Popup" && g.entries[23].value == "OFF");
        // wrap up from Preset to the last row (View Mode Popup, default OFF), toggle -> settings.json StatusPopup
        assert(m2.updown(-1, 200100) && m2.current_row() && m2.current_row()->id == "status_popup");
        assert(m2.current_value_text() == "OFF");
        assert(m2.cross(200102) && m2.current_value_text() == "ON");
        { SettingsMap sp; assert(load_settings(paths.settings, sp) && sp["StatusPopup"].kind == SettingVal::Kind::Bool && sp["StatusPopup"].b); }
        assert(m2.cross(200104) && m2.current_value_text() == "OFF");
        // step up to Close Up-Look Limit, then up to FPS Panel
        assert(m2.updown(-1, 200110) && m2.current_row()->id == "close_pitch_min");
        assert(m2.current_value_text() == "-45");
        assert(m2.updown(-1, 200115) && m2.current_row()->id == "fps_panel");
        assert(m2.current_value_text() == "ON");
        assert(m2.cross(200200));
        assert(m2.current_value_text() == "OFF");
        SettingsMap s2;
        assert(load_settings(paths.settings, s2) && s2["FpsPanel"].kind == SettingVal::Kind::Bool && !s2["FpsPanel"].b);
        assert(m2.cross(200300));
        assert(m2.current_value_text() == "ON");
        // other new rows parse their keys
        m2.inject_settings({{"PositionLock", SettingVal::B(false)}, {"ZoomLock", SettingVal::B(false)},
                            {"PitchCenterDeg", SettingVal::N(12.0)}, {"PitchFarDeg", SettingVal::N(45.0)},
                            {"TriggerPitch", SettingVal::B(true)}, {"PitchUnlock", SettingVal::B(true)},
                            {"ClosePitchMinDeg", SettingVal::N(-50.0)}});
        assert(m2.visual(200400).entries[15].value == "OFF");
        assert(m2.visual(200400).entries[16].value == "OFF");
        assert(m2.visual(200400).entries[17].value == "ON");
        assert(m2.visual(200400).entries[18].value == "ON");
        assert(m2.visual(200400).entries[19].value == "12");
        assert(m2.visual(200400).entries[20].value == "45");
        assert(m2.visual(200400).entries[22].value == "-50");
        // Close Up-Look Limit slider adjusts via dpad and persists as ClosePitchMinDeg
        assert(m2.updown(+1, 200500) && m2.current_row()->id == "close_pitch_min");
        assert(m2.current_value_text() == "-50");
        assert(m2.dpad(+1, 200510));
        assert(m2.current_value_text() == "-49");
        assert(m2.dpad(-1, 200520) && m2.dpad(-1, 200530));
        assert(m2.current_value_text() == "-51");
        SettingsMap s3;
        assert(load_settings(paths.settings, s3) && near(s3["ClosePitchMinDeg"].num, -51.0));
    }

    printf("overlay_model host tests PASSED (rows=%zu, 4 tabs + preset picker)\n", m.rows().size());
    return 0;
}
