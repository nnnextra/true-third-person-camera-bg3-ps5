/*
 * True Third-Person Camera for PS5 (TTPC-PS5) - native ELF plugin, v0.1
 *
 * Ported from True Third-Person Camera v2.0 (GPL-3.0-or-later, by Relysia; based on Native Camera
 * Tweaks by Ershin). Upstream commit 2e7e7c1.
 *
 * v0.1 implements the close-view core natively:
 *   - close-view framing: overrides exploration/combat/alt CameraDefinition FOV + horizontal/vertical
 *     offset multipliers (fovClose_84, camHorizontalOffsetMult_64, camVerticalOffsetMult_68) with
 *     baseline capture/restore (upstream CloseViewFraming.cpp: CaptureOne/RestoreOne/ApplyZoomToggle...)
 *   - zoom toggle: on OFF->ON sets desiredZoom/currentZoom_160 to close_zoom; ON->OFF sets far_zoom;
 *     sanity fallback if the game produces insane zoom values (upstream CameraUpdateHook.cpp)
 *   - position lock: after UpdateCamera, One-Euro filters desiredCameraRootPos and writes it to
 *     cameraRootPos / unkCameraRootPosA / unkCameraRootPosB, zeroes pan deltas
 *     (upstream CameraUpdateHook.cpp kZoomToggleLockCameraToCharacter block)
 *   - settings read from /data/ttpc/config.txt (key=value), reloaded about once a second
 *   - live status log -> /data/ttpc/ttpc.log + klog "[ttpc]"
 *
 * Hooks (eboot VAs, verified in GATE1_FINDINGS.md):
 *   0x38b22d0 UpdateCamera(rdi, rsi, rdx, rcx=cameraContext)  [C wrapper: pre + original + post]
 *   0x38e1210 GetDefaultPitch(cameraObject, sil, dl) -> float [asm stub + relocated trampoline, spy only]
 *
 * IMPORTANT: trampolines live ~20 GB from the eboot, so no rel32 jumps inside them (only abs jmps).
 */
#include <dirent.h>
#include <fcntl.h>
#include <math.h>
#include <signal.h>
#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>
#include <ucontext.h>
#include <unistd.h>

#include <pthread.h>
#include <ps5/kernel.h>
#include <ps5/klog.h>

#include "../../core/camera_math.h"
#include "../../core/player_slots.h"
#include "../../core/script_bridge.h"
#include "../../core/preset_manifest.h"
#include "../../packages/ps5-mod-kit/include/ps5kit_mem.h"
#include "../../packages/ps5-mod-kit/include/ps5kit_hook.h"
#include "../../packages/bg3-ps5-camera/include/bg3ps5_camera.h"

/* v0.60: ShellUI overlay pad-capture lease (host_glue_ps5.cpp): overlay creates request file; plugin neutralises
 * the game pad while it exists and writes the ack file so the overlay only opens with a verified lease. */
#define OVERLAY_CAPTURE_REQ "/data/ttpc/overlay_capture.txt"
#define OVERLAY_CAPTURE_ACK "/data/ttpc/overlay_capture_ack.txt"
#define OVERLAY_READY_MARKER "/system_tmp/ttpc_overlay_ready" /* v0.69: ShellUI overlay thread alive -> guard L3+R3 */

/* PS5 eboot addresses used for the character probe (see logs/updatecamera_full.asm 0x38b2491..0x38b24e9):
 *   arg1(UpdateCamera)+0x100 -> player map: +0x134 count, +0x138 buckets; entry = {next@0, key u16@8, handle@0x10}
 *   0x8a6f0d0 -> registry pointer passed to 0x1218ab0(registry, handle) -> character/entity pointer
 *   character + 0xB8 -> status manager (sneak check: arrays at +0x1E0/+0x268/+0x278, vtable[1](obj) == 8)
 *   character + 0xD0 -> cloth visual (scaleY@0x28, minY@0x5C, maxY@0x68 -> height) */
#define OFF_CHAR_REG_SLOT 0x8A6F0D0ULL
#define OFF_RESOLVE_ENTITY 0x1218AB0ULL
#define OFF_EBOOT_END 0x8939480ULL
#define CH_STATUS_MGR 0xB8ULL
#define CH_CLOTH_VISUAL 0xD0ULL

/* --------------------------------------------------------------------------------------------- */
/* settings                                                                                       */
/* --------------------------------------------------------------------------------------------- */
typedef struct {
    int close_view;            /* 0/1: mod close-view mode active */
    float close_zoom;          /* upstream ZoomToggleCloseValue (2.5) */
    float far_zoom;            /* upstream ZoomToggleFarValue (10.0) */
    float close_fov;           /* upstream ZoomToggleCloseFOV (40.0) */
    float combat_fov;          /* upstream ZoomToggleCombatFOV (35.0) */
    float close_horiz;         /* upstream ZoomToggleCloseHorizontalOffset (0.50) */
    float close_vert;          /* upstream ZoomToggleCloseVerticalOffset (0.74) */
    int position_lock;         /* 0/1 One-Euro position lock while close view is on */
    float one_euro_min_cutoff; /* 2.0 */
    float one_euro_beta;       /* 0.4 */
    float one_euro_d_cutoff;   /* 1.0 */
    int log_period;            /* status log every N UpdateCamera calls (0 = only on change) */
    int clip_debug;            /* v1.05: log close floor-clip evaluation every 12 calls (diagnostic) */
    int pad_probe_seconds;     /* at plugin start: poll libScePad for N seconds and log changes */
    uint64_t pad_probe_user;   /* user id for scePadGetHandle/Open (default 0x1A5B96D7 = foreground) */
    int pad_verbose;           /* log pad state changes from the UpdateCamera hook */
    uint64_t toggle_button;    /* button mask to hold for close-view toggle (default 0x8000 = Square) */
    uint64_t flip_button;      /* button mask to hold for horizontal flip (default 0x1000 = Triangle) */
    int toggle_hold_ms;        /* hold time in ms (upstream 0.25 s) */
    int pitch_unlock;          /* upstream PitchControl.cpp: unlock pitch in exploration (-85..85) */
    int invert_pitch;
    float controller_cam_rot_mult; /* ControllerCameraRotationMult (2.0) */
    float controller_pitch_mult;   /* ControllerPitchMult (0.5) */
    float pitch_min_deg, pitch_max_deg;
    float close_pitch_min_deg;     /* v1.04: max close-view up-look (pitch floor, deg; -45 = stop 45 deg up, -85 = upstream unlimited) */
    float pitch_center_deg;        /* close-view transition target (8) */
    float pitch_far_deg;           /* far-view transition target (40) */
    float pitch_transition_speed;  /* 4.0 */
    float pitch_deadzone;          /* 0.15 */
    int trigger_pitch;             /* L2/R2 triggers pitch in exploration when unlocked (upstream zoom->pitch remap) */
    int zoom_lock;                 /* while close view is ON, keep desired/current zoom at close_zoom (upstream zoom suppression) */
    float running_fov_increase;    /* upstream ZoomToggleRunningFOVIncrease (5.0) */
    float running_zoom_increase;   /* upstream ZoomToggleRunningZoomIncrease (-0.1) */
    float running_horiz_increase;  /* 0.0 */
    float running_vert_increase;   /* 0.0 */
    float running_interp_speed;    /* 4.0 */
    float debug_speed_mps;         /* 0 = off; >0 overrides measured root speed (diagnostics for the running ramp) */
    /* stored for MCM-schema parity / later passes */
    float close_crouch_offset;     /* ZoomToggleCrouchVerticalOffset (-0.20) */
    float far_fov;                 /* ZoomToggleFarFOV (55) */
    float selector_close_value;    /* ZoomToggleSelectorCloseValue (4.0) */
    float cast_min_zoom;           /* ZoomToggleCastMinZoom (5.0) */
    float combat_action_fov;       /* ZoomToggleCombatActionFOV (50) */
    float combat_action_zoom;      /* ZoomToggleCombatActionZoom (5.0) */
    int immersive_mode;            /* ZoomToggleImmersiveMode (1) */
    int combat_intro_hold;         /* v0.89: 1 = modded camera stays on the player through the combat intro ("Commence
                                    * Battle!"), 0 = stock intro cameras play natively (resume glide on return) */
    int unlocked_pitch_clipping;   /* UnlockedPitchLimitClipping (1) */
    float char_switch_duration;    /* ZoomToggleCharacterSwitchTransitionDuration (0.7) */
    int char_probe;                /* 0=off, 1=dry lookup logging only, 2=full character probe (resolve+vtbl) */
    int persist_close_view;        /* save/restore close_view in /data/ttpc/camera_state.txt (upstream SaveCameraState) */
    float controller_zoom_mult;    /* upstream ControllerZoomMult (0.5) */
    float far_zoom_rate;           /* units/second for L3 + L2/R2 zoom in far view */
    int ftb_active;                /* upstream ZoomToggleFTBActive (0) */
    float debug_glide_interval;    /* 0=off; >0 forces a character-switch glide every N seconds (diagnostic) */
    int action_probe;              /* 0=off, 1=log inputController probe (character+0xA0) state changes */
    float close_transition_s;      /* upstream closeViewTransitionTimer set by ToggleCloseView (2.0 s) */
    float debug_close_transition_s;/* >0 overrides close_transition_s (diagnostic) */
    /* runtime flags (upstream state.json companion keys); overridden by /data/ttpc/state.json when present */
    int beast_form;
    int elemental_form;
    int unstable_bounds;
    float beast_zoom_push;         /* -1 = use ComputeBeastPush */
    float beast_vert_push;         /* -1 = use ComputeBeastPush */
    int planar_active;
    float planar_zoom_push;
    float planar_vert_push;
    float planar_horiz_push;
    int planar_elevate_on_fly;
    int vanilla_far_camera;        /* upstream VanillaFarCamera (0): far view behaves vanilla (no pitch/zoom remap) */
    int debug_native_player_id;    /* >0: pretend the game reported this native player id (split-screen slot test) */
    int fps_overlay;               /* 1: send periodic FPS toasts (v0.22 debug/overlay aid) */
    int frame_log;                 /* 1: write per-frame pacing CSV /data/ttpc/frames.csv */
    int script_bridge;             /* v0.63: native replacement for BootstrapClient.lua recenter/focus tracking (1=on) */
    int auto_ftb;                  /* v0.70: native ECS tag FTB detection (IsInFTB/IsInTurnBasedMode) */
    int auto_forms;                /* v0.71: native ECS RaceComponent GUID detection (beast / elemental) */
} ttpc_settings;

static ttpc_settings g_cfg;
static ttpc_settings g_defaults;
/* per-player camera state (upstream CameraController::PlayerData + CameraUpdateHook's PerPlayerUpdateState).
 * Two slots keyed by native player id (split-screen); the legacy g_* names below resolve to the active slot. */
typedef struct {
    int assigned;
    int native_player_id;
    uint64_t cam;
    int pad_buttons, pad_lx, pad_ly, pad_rx, pad_ry, pad_l2, pad_r2;
    int close_view;                /* upstream pd.closeViewMode (runtime per-player toggle state) */
    int active;                    /* close-view mode applied to the game */
    int view_applied;              /* close-view framing currently applied */
    uint64_t last_zoom_log_call;
    int char_changed_pending, in_glide;
    float glide_elapsed;
    float glide_start[3];
    double last_debug_glide_t;
    int flip_horiz;
    double toggle_hold_start, flip_hold_start;
    int toggle_hold_active, flip_hold_active;
    float pitch;
    int pitch_valid;
    float pitch_target;
    int pitch_has_target;
    int pitch_follow_vanilla; /* far view + VanillaFarCamera: track native zoom-dependent default pitch until stick input */
    double pitch_last_t;
    float pitch_dt, pitch_trans_speed, pitch_last_log;
    float run_fov, run_zoom, run_horiz, run_vert;
    float run_prev_root[3];
    int run_have_prev;
    double run_last_t;
    float run_dt;
    uint64_t ch;
    int sneaking;
    float char_raw_height, tracked_height, height_resample_timer;
    int height_resample_pending;
    float height_ratio;
    int height_ratio_init;
    float crouch_cur, elemental_idle;
    int was_beast, was_elemental;
    float eff_height_ratio;
    int action_suspend, selector_active, genuinely_targeting;
    float selector_cooldown, suspend_cooldown, genuinely_targeting_cooldown;
    int l3_selector_active, was_l3_pressed, l3_used_for_zoom, was_circle_pressed;
    int zoom_mode; /* v1.11: R3-tap far-view zoom mode - right stick up/down adjusts zoom instead of pitch */
    float close_transition_timer;
    int prev_active_close_view;
    int prev_exploration_selector_mode, exploration_selector_pitch_init;
    int selector_mode, selector_reliable;
    int native_selector; /* v0.30: inputController+0x20 (game cursor / selector mode active) */
    int cpos_zero_n;     /* v0.32: consecutive frames with camera position fields == 0 (native cursor mode) */
    float cpos_hold_root[3]; /* v0.74: last good close-view root held while game zeroes cam+0xC4/C8/CC on wildshape */
    int cpos_hold_valid, cpos_hold_resume;
    float floor_lift;    /* v0.37: vertical root lift keeping the close-view camera above the floor when looking up */
    float cast_blend;
    int prev_immersive_combat_close_view, prev_genuinely_targeting_pitch;
    float combat_selector_entry_delay_timer;
    int delayed_targeting_for_combat;
    ttpc::OneEuroFilter euro_x, euro_y, euro_z;
    float zoom_pre_desired, zoom_pre_current;
    int zoom_pre_valid;
    /* upstream AfterUpdateCameraZoom anchor/floor-clip state (CameraZoomHook.cpp) */
    float floor_clip_eased_zoom;
    int close_enter_zoom_active; /* far->close toggle: ease zoom in from the previous far zoom instead of snapping */
    float close_enter_blend;     /* 0..1 shoulder/framing blend during the far->close zoom-in (eases horizontal/vertical offsets) */
    float last_locked_anchor[3], eased_anchor[3], idle_pin_anchor[3], cursor_activation_ramp;
    int has_last_locked_anchor, has_eased_anchor, was_cursor_active;
    uint64_t last_cam;
    int have_time;
    double last_time;
    float smoothed_dt;
    /* v0.59: upstream PlayerData::inputPlayerIndex (pad index captured from the last input event; -1 = default) */
    int input_pad_index;
    /* v0.53: upstream ApplyZoomToggleCameraOverrides nativeCombatOrTB transition + median-of-5 dt smoothing */
    int prev_native_cb_init, prev_native_combat_or_tb;
    float dt_hist[5];
    int dt_hist_count, dt_hist_idx;
    /* v0.63: targeted ScriptExtender bridge (BootstrapClient.lua recenter/focus state, per player slot) */
    double sb_sel_until;
    int sb_sel_logged;
    int sb_prev_action_phase, sb_prev_ic_active;
    int sb_action_active, sb_action_saw_lock, sb_action_logged;
    double sb_action_started;
    int sb_focus_initialized, sb_focus_pref; /* reserved */
    double sb_focus_last_log_t;
    int sb_trigerr_last_log_n;
    /* v0.82: camera ownership + anchor reset across non-player (enemy action) cameras */
    uint64_t player_handle;      /* EntityHandle of controlled character (Trigger of player camera) */
    int anchor_reset_pending;    /* re-seed anchor from native desired root after returning from foreign camera */
    /* v0.85: soft hand-off back from an intro/action camera (replaces the hard cut with a short root glide) */
    int resume_glide_active;
    float resume_glide_elapsed;
    float resume_glide_start[3];
    /* v0.88: also blend camera rotation direction during the resume glide */
    int resume_rot_valid;
    float resume_rot_start[3];
} SlotState;

static SlotState g_slots[2];
static SlotState g_dummy_slot;
static SlotState *g_cur = &g_slots[0];
static int g_foreign_cam_active = 0; /* v0.82: current camera is not owned by a player (enemy/action camera) */
static float g_foreign_last_root[3] = {0.f, 0.f, 0.f}; /* v0.85: last root/pitch of the foreign (intro/action) camera */
static float g_foreign_last_pitch = 0.f;
static float g_foreign_last_rot[3] = {0.f, 0.f, -1.f}; /* v0.88: last rot vector (0x70..0x78) + zoom of foreign camera */
static float g_foreign_last_zoom = 0.f;
static int g_foreign_pose_valid = 0;
/* v0.88: combat-intro camera hold. The game's "Commence Battle!" intro cuts between several enemy cameras for ~8 s;
 * while inside the intro window we keep the camera on the player's close-view pose instead of letting those cuts
 * through, then hand over seamlessly when the game's player camera returns. */
static float g_player_hold_root[3] = {0.f, 0.f, 0.f};
static float g_player_yaw = 0.f;
static int g_player_pose_valid = 0;
static double g_combat_intro_until = 0.0;
static int g_hold_active = 0;
static uint64_t g_hold_cam = 0;
static void *g_hold_slot = 0;
static int g_persisted_close_view = 0;
static ttpc::PlayerSlotMap g_slot_map;

#define g_active (g_cur->active)
#define g_view_applied (g_cur->view_applied)
#define g_pad_buttons (g_cur->pad_buttons)
#define g_pad_lx (g_cur->pad_lx)
#define g_pad_ly (g_cur->pad_ly)
#define g_pad_rx (g_cur->pad_rx)
#define g_pad_ry (g_cur->pad_ry)
#define g_pad_l2 (g_cur->pad_l2)
#define g_pad_r2 (g_cur->pad_r2)
#define g_last_zoom_log_call (g_cur->last_zoom_log_call)
#define g_char_changed_pending (g_cur->char_changed_pending)
#define g_in_glide (g_cur->in_glide)
#define g_glide_elapsed (g_cur->glide_elapsed)
#define g_glide_start (g_cur->glide_start)
#define g_last_debug_glide_t (g_cur->last_debug_glide_t)
#define g_flip_horiz (g_cur->flip_horiz)
#define g_toggle_hold_start (g_cur->toggle_hold_start)
#define g_flip_hold_start (g_cur->flip_hold_start)
#define g_toggle_hold_active (g_cur->toggle_hold_active)
#define g_flip_hold_active (g_cur->flip_hold_active)
#define g_pitch (g_cur->pitch)
#define g_pitch_valid (g_cur->pitch_valid)
#define g_pitch_target (g_cur->pitch_target)
#define g_pitch_has_target (g_cur->pitch_has_target)
#define g_pitch_follow_vanilla (g_cur->pitch_follow_vanilla)
#define g_pitch_last_t (g_cur->pitch_last_t)
#define g_pitch_dt (g_cur->pitch_dt)
#define g_pitch_trans_speed (g_cur->pitch_trans_speed)
#define g_pitch_last_log (g_cur->pitch_last_log)
#define g_run_fov (g_cur->run_fov)
#define g_run_zoom (g_cur->run_zoom)
#define g_run_horiz (g_cur->run_horiz)
#define g_run_vert (g_cur->run_vert)
#define g_run_prev_root (g_cur->run_prev_root)
#define g_run_have_prev (g_cur->run_have_prev)
#define g_run_last_t (g_cur->run_last_t)
#define g_run_dt (g_cur->run_dt)
#define g_char (g_cur->ch)
#define g_sneaking (g_cur->sneaking)
#define g_char_raw_height (g_cur->char_raw_height)
#define g_tracked_height (g_cur->tracked_height)
#define g_height_resample_timer (g_cur->height_resample_timer)
#define g_height_resample_pending (g_cur->height_resample_pending)
#define g_height_ratio (g_cur->height_ratio)
#define g_height_ratio_init (g_cur->height_ratio_init)
#define g_crouch_cur (g_cur->crouch_cur)
#define g_elemental_idle (g_cur->elemental_idle)
#define g_was_beast (g_cur->was_beast)
#define g_was_elemental (g_cur->was_elemental)
#define g_eff_height_ratio (g_cur->eff_height_ratio)
#define g_native_player_id (g_cur->native_player_id)
#define g_action_suspend (g_cur->action_suspend)
#define g_selector_active (g_cur->selector_active)
#define g_genuinely_targeting (g_cur->genuinely_targeting)
#define g_selector_cooldown (g_cur->selector_cooldown)
#define g_suspend_cooldown (g_cur->suspend_cooldown)
#define g_genuinely_targeting_cooldown (g_cur->genuinely_targeting_cooldown)
#define g_l3_selector_active (g_cur->l3_selector_active)
#define g_was_l3_pressed (g_cur->was_l3_pressed)
#define g_l3_used_for_zoom (g_cur->l3_used_for_zoom)
#define g_was_circle_pressed (g_cur->was_circle_pressed)
#define g_close_transition_timer (g_cur->close_transition_timer)
#define g_prev_active_close_view (g_cur->prev_active_close_view)
#define g_prev_exploration_selector_mode (g_cur->prev_exploration_selector_mode)
#define g_exploration_selector_pitch_init (g_cur->exploration_selector_pitch_init)
#define g_selector_mode (g_cur->selector_mode)
#define g_selector_reliable (g_cur->selector_reliable)
#define g_native_selector (g_cur->native_selector)
static int g_pitch_passthrough = 0; /* v0.30: cursor/selector mode -> leave pitch to vanilla */
#define g_cast_blend (g_cur->cast_blend)
#define g_prev_immersive_combat_close_view (g_cur->prev_immersive_combat_close_view)
#define g_prev_genuinely_targeting_pitch (g_cur->prev_genuinely_targeting_pitch)
#define g_combat_selector_entry_delay_timer (g_cur->combat_selector_entry_delay_timer)
#define g_delayed_targeting_for_combat (g_cur->delayed_targeting_for_combat)
#define g_last_cam (g_cur->last_cam)
#define g_have_time (g_cur->have_time)
#define g_last_time (g_cur->last_time)
#define g_smoothed_dt (g_cur->smoothed_dt)
#define g_euro_x (g_cur->euro_x)
#define g_euro_y (g_cur->euro_y)
#define g_euro_z (g_cur->euro_z)

/* external state files (upstream ScriptExtender companion parity): /data/ttpc/state.json + client_state.json */
typedef struct {
    int loaded;
    int ftb;
    int beast, elemental, unstable;
    float beast_zoom_push, beast_vert_push;
    int planar_active;
    float planar_zoom_push, planar_vert_push, planar_horiz_push;
    int planar_elevate_on_fly;
} ttpc_state_file;
typedef struct {
    int valid;
    int user_id;
    int select_mode;
    int input_active;
    int enemy_turn;
} client_snap_t;
static ttpc_state_file g_state;
static client_snap_t g_snaps[2] = {{0, -1, 0, 1, 0}, {0, -1, 0, 1, 0}};
static volatile unsigned long long g_live_cam = 0; /* v0.62: current camera object == ecl::GameCameraBehavior component */
static volatile int g_live_ftb = 0; /* v0.70: native auto FTB (IsInFTB / IsInTurnBasedMode tag on controlled character) */
static int g_auto_ftb_probe_log = 0;
static volatile int g_live_beast = 0, g_live_elemental = 0; /* v0.71: RaceComponent GUID auto-detection */
static volatile int g_live_wild = 0, g_live_unstable = 0; /* v0.73: wildshape status / unstable bounds auto-detection */
static volatile float g_live_wild_zoom = 0.f, g_live_wild_vert = 0.f;
/* v0.87: planar ally detection (upstream ServerCharacter.Template.Name -> PLANAR_ALLY_OFFSET_PUSH; client-side we
 * read ecl::Character.Template (ch+0x58) -> GameObjectTemplate FixedString id/name). */
static volatile int g_live_planar_active = 0, g_live_planar_elevate = 0;
static volatile float g_live_planar_zoom = 0.f, g_live_planar_vert = 0.f, g_live_planar_horiz = 0.f;
static int g_auto_form_probe_log = 0;
static int g_auto_status_probe_log = 0;
/* v0.72: last component-lookup diagnostics (stage 0 = not run, 99 = success) */
static int g_cdbg_stage = 0;
static int32_t g_cdbg_hcount = 0, g_cdbg_ent0 = 0, g_cdbg_dense = -1, g_cdbg_tcount = 0, g_cdbg_te = -1;
static uint32_t g_cdbg_packed = 0;
static uint64_t g_cdbg_storage = 0, g_cdbg_hbuckets = 0, g_cdbg_hhandles = 0, g_cdbg_hpacked = 0, g_cdbg_tbuckets = 0, g_cdbg_tkeys = 0, g_cdbg_pools = 0, g_cdbg_pool = 0, g_cdbg_base = 0;
static uint16_t g_cdbg_low = 0, g_cdbg_high = 0;
static uint8_t g_cdbg_block = 0;
static long g_state_mtime = -2, g_client_mtime = -2;
static int g_eff_ftb = 0, g_eff_beast = 0, g_eff_elemental = 0, g_eff_unstable = 0;
static int g_eff_planar_active = 0, g_eff_planar_elevate = 0;
static float g_eff_bz = -1.f, g_eff_bv = -1.f, g_eff_pz = 0.f, g_eff_pv = 0.f, g_eff_ph = 0.f;

static double g_pre_last_t = 0.0;
static float g_pre_dt = 1.f / 60.f;
static float g_run_speed_lp = 0.f;
/* v0.22/v0.23: frame pacing telemetry (FPS = UpdateCamera call rate, one call per rendered frame).
 * Per 1 s window: frame-time histogram + max, and our own wrapper cost (pre / vanilla UpdateCamera / post).
 * Writes /data/ttpc/fps.txt (live readout for the local web UI) and optional per-frame CSV /data/ttpc/frames.csv. */
static double g_fps_t0 = 0.0;
static int g_fps_frames = 0;
static float g_fps = 0.f;
static float g_fps_ms = 0.f;
static float g_fps_max_ms = 0.f;
static unsigned g_fps_hist[5] = {0, 0, 0, 0, 0}; /* <14, <19, <25, <34, >=34 ms */
static double g_fps_last_toast = 0.0;
static double g_frame_last_t = 0.0;
static float g_frame_dt_ms = 0.f;
static float g_wrap_pre_us = 0.f, g_wrap_upd_us = 0.f, g_wrap_post_us = 0.f;
static float g_wrap_pre_avg = 0.f, g_wrap_upd_avg = 0.f, g_wrap_post_avg = 0.f;
static int g_wrap_hist_n = 0;
static float g_wrap_pre_acc = 0.f, g_wrap_upd_acc = 0.f, g_wrap_post_acc = 0.f;
static int g_fps_csv_fd = -1;
static int g_fps_csv_enabled = -1;
static int g_menu_active = 0;
static double monotonic_us(void);

/* v0.17 upstream UpdateCameraPitch hook parity: while pitch is unlocked, raise the camera definition
 * pitch adjust speeds (pitchAdjustSpeedA_48 / B_F0 / C_F4) to 100000 during UpdateCamera so the game's
 * smoothed pitch (0x38b926d: current += clamp(target - current, dt * pitchAdjustSpeed)) follows our
 * CalculateCameraPitch return value instantly instead of lagging behind. Originals restored in post_update. */
static const uint64_t g_pspeed_defs[4] = {DEF_EXP, DEF_COMBAT, DEF_ALT, DEF_B3};
static const uint64_t g_pspeed_flds[3] = {DEF_PITCH_SPEED_A, DEF_PITCH_SPEED_B, DEF_PITCH_SPEED_C};
static int g_pspeed_overridden = 0;
static float g_pspeed_saved[4][3];

/* --------------------------------------------------------------------------------------------- */
/* camera definition baseline (upstream CameraController::CameraDefinitionBaseline)               */
/* --------------------------------------------------------------------------------------------- */
typedef struct {
    float fovClose, fovFar, fovCloseAlt, fovFarAlt, tacticalFov;
    float horizOffsetMult, vertOffsetMult;
    float minZoom, maxZoom, tactMinZoom, tactMaxZoom, altMinZoom, altMaxZoom;
    float pitchAdjustSpeedA, pitchAdjustSpeedB, pitchAdjustSpeedC;
} def_baseline;

typedef struct {
    int captured;
    def_baseline exp, combat, alt;
    def_baseline b3;
} baselines_t;
static baselines_t g_base_defs;

/* camera singleton + per-frame state */
static uint64_t g_base = 0;
static uint64_t g_singleton_slot = 0;
static uint64_t g_calls = 0;

/* hooks / trampolines */
static int g_fd = -1;
typedef void (*updatecam_fn)(uint64_t, uint64_t, uint64_t, void *);
static uint64_t g_tramp_update_addr = 0;
static uint64_t g_tramp_pitch_addr = 0;
static unsigned char g_tramp_update[64] __attribute__((aligned(64)));
static unsigned char g_tramp_pitch[64] __attribute__((aligned(64)));
static uint64_t g_tramp_zdef_addr = 0;
static unsigned char g_tramp_zdef[64] __attribute__((aligned(64)));
static unsigned char g_tramp_query[64] __attribute__((aligned(64)));
static unsigned char g_stub_pitch[256] __attribute__((aligned(64)));
static volatile uint64_t g_pitch_calls = 0;

/* --------------------------------------------------------------------------------------------- */
/* libScePad direct access (read the physical controller from inside the game process)           */
/* --------------------------------------------------------------------------------------------- */
static void tlog(const char *fmt, ...);

typedef int (*pad_init_fn)(void);
typedef int (*pad_open_fn)(int user_id, int type, int index, const void *param);
typedef int (*pad_gethandle_fn)(int user_id, int type, int index);
typedef int (*pad_readstate_fn)(int handle, void *data);
typedef int (*pad_close_fn)(int handle);

struct pad_state_s {
    uint32_t buttons;
    uint8_t lx, ly, rx, ry;
    uint8_t l2, r2;
    uint8_t pad[2];
    uint8_t rest[240];
};

static pad_readstate_fn g_pad_readstate = 0;
static pad_close_fn g_pad_close = 0;
static volatile int g_overlay_capture = 0; /* v0.60: ShellUI overlay holds the pad (request file present) */
static volatile int g_overlay_guard = 0; /* v0.69: overlay ready -> swallow L3+R3 (overlay combo, not BG3 photo mode) */
static volatile int g_overlay_release_mask = 0; /* v0.60: after lease release, mask held inputs until the pad is neutral */
/* v1.11: gameplay camera-active flag (camera mode13c==1) for pad hook filters; L3 zoom-modifier state */
static volatile int g_cam_gameplay = 0;
static int g_l3_filter_prev = 0, g_l3_filter_trig = 0;
static double g_l3_filter_replay_until = 0.0;
static int g_pad_handles[12];
static int g_pad_nhandles = 0;
static uint32_t g_pad_last_buttons[12];
static uint8_t g_pad_last_axes[12][6];
static int g_pad_last_rc[12];
typedef struct { int buttons, lx, ly, rx, ry, l2, r2; } pad_vals_t;
static pad_vals_t g_pads[4] = { {0, 128, 128, 128, 128, 0, 0}, {0, 128, 128, 128, 128, 0, 0}, {0, 128, 128, 128, 128, 0, 0}, {0, 128, 128, 128, 128, 0, 0} };

/* ---- v0.16: controller yaw deadzone/multiplier remap (upstream HandleCameraInput RotateLeft/Right) ----
 * On PS5 the camera input dispatch is inlined in UpdateCamera; the event-load site 0x38bd3ae is patched
 * to jump here. We re-run the original three loads (xmm2 = event+0x14, xmm1 = event+0x18, eax = event+0x1c)
 * and, for controller RotateLeft/RotateRight events (ids 0x6b/0x6c), map valueA from the vanilla
 * [0.65..1] deadzone scale to upstream's 0.15 deadzone * ControllerCameraRotationMult:
 *   out = ((x - dz) / (1 - dz) * mult) * 0.35 + 0.65   (0 when x <= dz; same as upstream AdjustInputValueForDeadzone)
 * Jump back via g_cave_back (RIP-relative, no registers clobbered except the original eax + scratch ecx/xmm0/xmm1/xmm2). */
extern "C" {
volatile unsigned char g_yaw_remap_on = 0;
volatile unsigned char g_zero_zoom_on = 0;
volatile unsigned int g_cave_yaw_hits = 0;
volatile unsigned int g_cave_zoomzero_hits = 0;
volatile int g_cave_last_id = -1;      /* v0.56 diagnostic: last camera input event id dispatched in UpdateCamera */
volatile unsigned int g_cave_event_count = 0;
volatile unsigned char g_cave_force_center = 0; /* v0.58 test hook: rewrite L1 event id -> 0x61 CameraCenter while marker file exists */
volatile int g_cave_last_pad = -1;   /* v0.59 upstream NotifyPadIndexForPlayer: event+0x06 pad index from last camera event */
volatile int g_cave_last_pid = -1;   /* native player id of that event's owner (-0xc8(%rbp) player + 0x38) */
volatile float g_cave_yaw_vin = 0.f;
volatile float g_cave_yaw_vout = 0.f;
volatile float g_cave_zoom_vin = 0.f;
volatile float g_yaw_dz = 0.15f;
volatile float g_yaw_inv = 1.1764706f;   /* 1 / (1 - 0.15) */
volatile float g_yaw_mult = 2.0f;
volatile float g_yaw_range = 0.35f;      /* 1 - VANILLA_DEADZONE(0.65) */
volatile float g_yaw_floor = 0.65f;      /* VANILLA_DEADZONE */
unsigned long long g_cave_back = 0;
/* v0.27: upstream HandleToggleInputMode skip-toggle parity. Armed in the camera-input cave when a native
 * ZoomIn/ZoomOut event arrives with L3 held and raw value > 0.65 while we own zoom/pitch (L3+triggers = zoom);
 * the following ToggleInputMode (action 0xC0) event is consumed once at the input dispatcher entry (0xf2e430). */
volatile unsigned char g_cave_l3_down = 0;
volatile unsigned char g_skip_toggle_on = 0;
volatile unsigned int g_toggle_arm_hits = 0;
volatile unsigned int g_toggle_skip_hits = 0;
volatile unsigned int g_toggle_c0_seen = 0;
volatile int g_toggle_c0_pressed = -1;
volatile unsigned int g_toggle_calls = 0;
volatile int g_toggle_last_id = -1;
unsigned long long g_toggle_slot_ptr = 0;
unsigned long long g_toggle_back = 0;
/* v0.33/v1.14: modal fallback menu - while the menu is open (and until menu buttons are released after close)
 * ALL game input events are swallowed at the dispatcher entry 0xf2e430 and camera input values are zeroed
 * in the UpdateCamera input cave, so D-pad / Circle navigation only drives the TTPC fallback menu. */
volatile unsigned char g_menu_block_asm = 0;
volatile unsigned int g_menu_blocked_events = 0;
/* v0.38: while our trigger->pitch / L3+trigger far-zoom remap owns L2/R2 in gameplay, the game's pad reads get
 * L2/R2 analog + digital bits cleared (no native trigger zoom, no native hold-R2 radial wheel). Timestamped so
 * it auto-releases when UpdateCamera stops running (pause/UI menus). */
volatile unsigned char g_block_triggers_asm = 0;
volatile unsigned long long g_block_triggers_ts = 0;
}
extern "C" void ttpc_input_cave(void);
extern "C" void ttpc_toggle_cave(void);
extern "C" void ttpc_after_zoom_cave(void);
extern "C" void ttpc_after_zoom_update(unsigned long long cam);
unsigned long long g_after_zoom_back = 0;
__asm__(
    ".text\n"
    ".globl ttpc_input_cave\n"
    ".type ttpc_input_cave,@function\n"
    "ttpc_input_cave:\n"
    "  vmovss 0x14(%rax), %xmm2\n"
    "  vmovss 0x18(%rax), %xmm1\n"
    "  cmpb $0, g_menu_block_asm(%rip)\n"
    "  je 5f\n"
    "  vxorps %xmm1, %xmm1, %xmm1\n"
    "  vxorps %xmm2, %xmm2, %xmm2\n"
    "  jmp 1f\n"
    "5:\n"
    "  cmpb $0, g_yaw_remap_on(%rip)\n"
    "  je 1f\n"
    "  movl %edx, %r11d\n"
    "  subl $0x68, %r11d\n"
    "  cmpl $1, %r11d\n"
    "  ja 3f\n"
    "  cmpb $0, g_zero_zoom_on(%rip)\n"
    "  je 1f\n"
    "  incl g_cave_zoomzero_hits(%rip)\n"
    "  vmovss %xmm1, g_cave_zoom_vin(%rip)\n"
    "  cmpb $0, g_cave_l3_down(%rip)\n"
    "  je 4f\n"
    "  vmovss g_yaw_floor(%rip), %xmm0\n"
    "  vucomiss %xmm0, %xmm1\n"
    "  jbe 4f\n"
    "  movb $1, g_skip_toggle_on(%rip)\n"
    "  incl g_toggle_arm_hits(%rip)\n"
    "4:\n"
    "  vxorps %xmm1, %xmm1, %xmm1\n"
    "  jmp 1f\n"
    "3:\n"
    "  movl %edx, %r11d\n"
    "  subl $0x6b, %r11d\n"
    "  cmpl $1, %r11d\n"
    "  ja 1f\n"
    "  incl g_cave_yaw_hits(%rip)\n"
    "  vmovss %xmm1, g_cave_yaw_vin(%rip)\n"
    "  vmovss g_yaw_dz(%rip), %xmm0\n"
    "  vsubss %xmm0, %xmm1, %xmm1\n"
    "  vxorps %xmm0, %xmm0, %xmm0\n"
    "  vucomiss %xmm0, %xmm1\n"
    "  jbe 2f\n"
    "  vmulss g_yaw_inv(%rip), %xmm1, %xmm1\n"
    "  vmulss g_yaw_mult(%rip), %xmm1, %xmm1\n"
    "  vmulss g_yaw_range(%rip), %xmm1, %xmm1\n"
    "  vaddss g_yaw_floor(%rip), %xmm1, %xmm1\n"
    "  vmovss %xmm1, g_cave_yaw_vout(%rip)\n"
    "  jmp 1f\n"
    "2:\n"
    "  vxorps %xmm1, %xmm1, %xmm1\n"
    "  vmovss %xmm1, g_cave_yaw_vout(%rip)\n"
    "1:\n"
    "  cmpb $0, g_cave_force_center(%rip)\n"
    "  je 6f\n"
    "  cmpl $0x98, %edx\n"      /* L1 event id -> CameraCenter (0x61) for the SetDefaultZoom live test */
    "  jne 6f\n"
    "  movl $0x61, %edx\n"
    "6:\n"
    "  movzbl 0x6(%rax), %r11d\n"          /* inputEvent+0x06 pad index (upstream deviceId@+0x04, padIndex@+0x06) */
    "  movl %r11d, g_cave_last_pad(%rip)\n"
    "  mov -0xc8(%rbp), %r11\n"             /* UpdateCamera current player pointer */
    "  movzwl 0x38(%r11), %r11d\n"         /* Player::playerId_38 */
    "  movl %r11d, g_cave_last_pid(%rip)\n"
    "  movl %edx, g_cave_last_id(%rip)\n"
    "  incl g_cave_event_count(%rip)\n"
    "  movzbl 0x1c(%rax), %eax\n"
    "  jmp *g_cave_back(%rip)\n"
    ".previous\n"
);

/* v0.27: entry hook for 0xf2e430 (input event dispatcher): replays the 14-byte prologue
 * (push rbp; mov rbp,rsp; push r14; push rbx; mov rax,[0x8a6e668]) then jumps back to 0xf2e43e.
 * While skip flag is armed, swallow the next ToggleInputMode (0xC0) event by returning 1 ("handled"). */
__asm__(
    ".text\n"
    ".globl ttpc_toggle_cave\n"
    ".type ttpc_toggle_cave,@function\n"
    "ttpc_toggle_cave:\n"
    "  test %rsi, %rsi\n"
    "  je 8f\n"
    "  cmpb $0, g_menu_block_asm(%rip)\n"
    "  je 7f\n"
    "  incl g_menu_blocked_events(%rip)\n"
    "  movl $0x101, %eax\n"
    "  ret\n"
    "7:\n"
    "  movl (%rsi), %eax\n"
    "  movl %eax, g_toggle_last_id(%rip)\n"
    "  incl g_toggle_calls(%rip)\n"
    "  cmpl $0xC0, %eax\n"
    "  jne 8f\n"
    "  movzbl 0x1c(%rsi), %eax\n"
    "  movl %eax, g_toggle_c0_pressed(%rip)\n"
    "  incl g_toggle_c0_seen(%rip)\n"
    "  cmpb $0, g_skip_toggle_on(%rip)\n"
    "  je 8f\n"
    "  movb $0, g_skip_toggle_on(%rip)\n"
    "  incl g_toggle_skip_hits(%rip)\n"
    "  movl $0x101, %eax\n"   /* same value 0x392bbf0 returns on its handled/pressed path */
    "  ret\n"
    "8:\n"
    "  push %rbp\n"
    "  mov %rsp, %rbp\n"
    "  push %r14\n"
    "  push %rbx\n"
    "  mov g_toggle_slot_ptr(%rip), %rax\n"
    "  mov (%rax), %rax\n"
    "  jmp *g_toggle_back(%rip)\n"
    ".previous\n"
);


/* v0.52: upstream Hook_AfterUpdateCameraZoom parity. On PC the hook runs inside UpdateCamera right after the
 * zoom update and before the camera position is computed (position uses cam+0x54 currentZoomA). On the PS5
 * binary the zoom update is inlined into UpdateCamera (0x38ba767..0x38ba952) and the equivalent point is
 * 0x38ba9c1, which we replace with a 19-byte abs jump to this cave. The cave saves all live state, calls
 * ttpc_after_zoom_update(cam) which (in close view / selector mode) eases cam+0x54/0x58 toward desiredZoom
 * exactly like upstream, then replays the 19 overwritten bytes (droot -> root copy) and jumps back to 0x38ba9d4. */
__asm__(
    ".text\n"
    ".globl ttpc_after_zoom_cave\n"
    ".type ttpc_after_zoom_cave,@function\n"
    "ttpc_after_zoom_cave:\n"
    "  pushfq\n"
    "  push %rax\n"
    "  push %rcx\n"
    "  push %rdx\n"
    "  push %rsi\n"
    "  push %rdi\n"
    "  push %r8\n"
    "  push %r9\n"
    "  push %r10\n"
    "  push %r11\n"
    "  sub $128, %rsp\n"
    "  movups %xmm0, 0(%rsp)\n"
    "  movups %xmm1, 16(%rsp)\n"
    "  movups %xmm2, 32(%rsp)\n"
    "  movups %xmm3, 48(%rsp)\n"
    "  movups %xmm4, 64(%rsp)\n"
    "  movups %xmm5, 80(%rsp)\n"
    "  movups %xmm6, 96(%rsp)\n"
    "  movups %xmm7, 112(%rsp)\n"
    "  mov 0xe0(%rsp), %rdi\n"   /* original rsp+0x10: 10 pushes (80) + 128 = 208 = 0xd0; +0x10 = 0xe0 */
    "  call ttpc_after_zoom_update\n"
    "  movups 0(%rsp), %xmm0\n"
    "  movups 16(%rsp), %xmm1\n"
    "  movups 32(%rsp), %xmm2\n"
    "  movups 48(%rsp), %xmm3\n"
    "  movups 64(%rsp), %xmm4\n"
    "  movups 80(%rsp), %xmm5\n"
    "  movups 96(%rsp), %xmm6\n"
    "  movups 112(%rsp), %xmm7\n"
    "  add $128, %rsp\n"
    "  pop %r11\n"
    "  pop %r10\n"
    "  pop %r9\n"
    "  pop %r8\n"
    "  pop %rdi\n"
    "  pop %rsi\n"
    "  pop %rdx\n"
    "  pop %rcx\n"
    "  pop %rax\n"
    "  popfq\n"
    /* replay the 19 overwritten bytes at 0x38ba9c1 */
    "  mov 0x10(%rsp), %rcx\n"
    "  mov 0x2c(%rcx), %eax\n"
    "  mov %eax, 0x20(%rcx)\n"
    "  mov 0x24(%rcx), %rax\n"
    "  mov %rax, 0x18(%rcx)\n"
    "  jmp *g_after_zoom_back(%rip)\n"
    ".previous\n"
);

/* v0.34: modal fallback menu input isolation, part 2: the game's own pad reads go through its eboot GOT slots for
 * libScePad scePadReadState/scePadRead. We redirect those GOT slots to wrappers that neutralize the returned
 * pad state while the TTPC fallback menu is open (our own pad_poll calls the original function addresses directly). */
static pad_readstate_fn g_pad_readstate_orig = 0;
typedef int (*pad_read_fn)(int, void *, int);
static pad_read_fn g_pad_read_orig = 0;
static int g_pad_got_patched = 0;

static void pad_neutralize(void *data)
{
    if (!data) return;
    struct pad_state_s *d = (struct pad_state_s *)data;
    d->buttons = 0;
    d->lx = 128; d->ly = 128; d->rx = 128; d->ry = 128;
    d->l2 = 0; d->r2 = 0;
}
static void pad_neutralize_triggers(void *data)
{
    if (!data) return;
    struct pad_state_s *d = (struct pad_state_s *)data;
    d->l2 = 0; d->r2 = 0;
    d->buttons &= ~(0x100u | 0x200u); /* L2/R2 digital bits (R2=0x200 observed in pad logs) */
}
static int triggers_blocked_now(void)
{
    if (!g_block_triggers_asm) return 0;
    const double now = monotonic_us();
    const double ts = (double)g_block_triggers_ts;
    return (ts > 0.0 && now >= ts && (now - ts) < 500000.0) ? 1 : 0; /* fresh within 0.5 s */
}
static void pad_suppress_overlay_combo(void *data)
{
    struct pad_state_s *d = (struct pad_state_s *)data;
    if (d && (d->buttons & 0x6u) == 0x6u) d->buttons &= ~0x6u; /* swallow L3+R3 so BG3 photo mode does not open */
}

/* v1.11: L3 + L2/R2 zoom chord cleanup. While the player holds L3 (as the zoom modifier) the game must not see:
 *   - the L3 press itself -> otherwise native cursor mode (ToggleInputMode) opens and suspends close framing;
 *   - L2/R2 -> otherwise the Manage Party / Shortcut radial menus open while zooming.
 * Raw input is read by the plugin directly (pad_poll), so masking these from the game's pad reads does not affect
 * our zoom. A short L3 tap (no trigger) replays a brief synthetic L3 press on release, so the native cursor-mode
 * toggle still works on a tap. L3+R3 (overlay menu combo) is swallowed by the overlay guard path instead. */
static void pad_reset_l3_filter(void)
{
    g_l3_filter_prev = 0;
    g_l3_filter_trig = 0;
    g_l3_filter_replay_until = 0.0;
}
static void pad_filter_l3_zoom_modifier(struct pad_state_s *d, int overlay_combo)
{
    if (overlay_combo) {
        g_l3_filter_prev = 1;
        g_l3_filter_trig = 1;
        g_l3_filter_replay_until = 0.0;
        d->buttons &= ~0x2u;
        return;
    }
    if (!g_cam_gameplay) {
        pad_reset_l3_filter();
        return;
    }
    if (!g_overlay_guard && (d->buttons & 0x6u) == 0x6u) {
        /* No overlay running: L3+R3 is the game's own Photo Mode chord - leave it untouched. */
        g_l3_filter_prev = 1;
        g_l3_filter_trig = 1;
        g_l3_filter_replay_until = 0.0;
        return;
    }
    const int raw_l3 = (d->buttons & 0x2u) != 0;
    const int chord_dpad_up = raw_l3 && (d->buttons & 0x10u) != 0; /* v1.14: fallback menu chord L3 + D-pad Up */
    const double now = monotonic_us();
    if (raw_l3) {
        if (!g_l3_filter_prev) g_l3_filter_trig = 0;
        if (d->l2 > 24 || d->r2 > 24 || (d->buttons & (0x100u | 0x200u)) != 0 || chord_dpad_up) g_l3_filter_trig = 1;
        d->buttons &= ~0x2u; /* hide L3 from the game while it is held as a modifier */
        if (chord_dpad_up) d->buttons &= ~0x10u; /* hide D-pad Up jump/examine during the fallback-menu chord */
        d->l2 = 0; d->r2 = 0;
        d->buttons &= ~(0x100u | 0x200u); /* hide L2/R2 so native radial/side menus stay closed */
        g_l3_filter_replay_until = 0.0;
    } else {
        if (g_l3_filter_prev && !g_l3_filter_trig) g_l3_filter_replay_until = now + 80000.0; /* 80 ms synthetic tap */
        if (now < g_l3_filter_replay_until) d->buttons |= 0x2u;
        g_skip_toggle_on = 0; /* no stale cave skip: the replay tap must reach the game's ToggleInputMode */
    }
    g_l3_filter_prev = raw_l3;
}
static void pad_apply_zoom_filter(struct pad_state_s *data)
{
    struct pad_state_s *d = (struct pad_state_s *)data;
    const int overlay_combo = (g_overlay_guard && (d->buttons & 0x6u) == 0x6u) ? 1 : 0;
    if (g_overlay_guard) pad_suppress_overlay_combo(data);
    if (triggers_blocked_now()) pad_neutralize_triggers(data);
    pad_filter_l3_zoom_modifier(d, overlay_combo);
}
static int hook_pad_readstate(int handle, void *data)
{
    int rc = ((pad_readstate_fn)g_pad_readstate_orig)(handle, data);
    if (rc == 0) {
        if (g_menu_block_asm || g_overlay_capture) { pad_neutralize(data); pad_reset_l3_filter(); }
        else pad_apply_zoom_filter((struct pad_state_s *)data);
    }
    return rc;
}
static int hook_pad_read(int handle, void *data, int num)
{
    int rc = ((pad_read_fn)g_pad_read_orig)(handle, data, num);
    if (rc >= 0 && num > 0) {
        if (g_menu_block_asm || g_overlay_capture) { pad_neutralize(data); pad_reset_l3_filter(); }
        else pad_apply_zoom_filter((struct pad_state_s *)data);
    }
    return rc;
}
static void pad_install_got_hooks(int pid, uint32_t h)
{
    uint64_t fns[2] = {0, 0};
    void *hooks[2] = {(void *)&hook_pad_readstate, (void *)&hook_pad_read};
    int want[2] = {0, 0};
    g_pad_readstate_orig = g_pad_readstate;
    if (g_pad_readstate_orig) { fns[0] = (uint64_t)g_pad_readstate_orig; want[0] = 1; }
    g_pad_read_orig = (pad_read_fn)kernel_dynlib_dlsym(pid, h, "scePadRead");
    if (g_pad_read_orig) { fns[1] = (uint64_t)g_pad_read_orig; want[1] = 1; }
    tlog("pad: GOT scan targets readState=%p read=%p base=%#llx", (void *)fns[0], (void *)fns[1], (unsigned long long)g_base);
    /* data/RELRO/GOT segments only: [0x85ec000, 0x8bf5000) - the last ELF load (0x8bf5480+, dynstr/rela) is
     * unmapped/PROT_NONE after relocation (v0.34 crashed reading it). */
    const uint64_t start = g_base + 0x85EC000ULL, end = g_base + 0x8BF5000ULL;
    int matches[2] = {0, 0}, patched[2] = {0, 0};
    for (uint64_t va = start; va + 8 <= end; va += 8) {
        uint64_t v = 0;
        memcpy(&v, (const void *)va, 8);
        for (int k = 0; k < 2; ++k) {
            if (!want[k] || v != fns[k]) continue;
            matches[k]++;
            if (matches[k] <= 12) tlog("pad: GOT match[%d] slot=%#llx off=%#llx", k, (unsigned long long)va, (unsigned long long)(va - g_base));
            const uint64_t page = va & ~0xFFFULL;
            int pr = kernel_get_vmem_protection(pid, (intptr_t)page, 0x1000);
            if (pr != 7) kernel_set_vmem_protection(pid, (intptr_t)page, 0x1000, 7);
            memcpy((void *)va, &hooks[k], 8);
            patched[k]++;
        }
    }
    g_pad_got_patched = patched[0] + patched[1];
    tlog("pad: GOT scan done: readState match=%d patched=%d | read match=%d patched=%d (total %d)", matches[0], patched[0], matches[1], patched[1], g_pad_got_patched);
}

static void pad_init(void)
{
    const int pid = (int)getpid();
    const char *modnames[] = {"libScePad", "libScePad.prx", "libScePad.sprx", "libScePad.elf"};
    uint32_t h = 0; const char *mod = 0;
    for (int i = 0; i < 4; ++i) {
        uint32_t hh = 0;
        int rc = kernel_dynlib_handle(pid, modnames[i], &hh);
        if (rc == 0 && hh) { h = hh; mod = modnames[i]; break; }
    }
    if (!h) { tlog("pad: libScePad module handle not found"); return; }
    pad_init_fn p_init = (pad_init_fn)kernel_dynlib_dlsym(pid, h, "scePadInit");
    pad_open_fn p_open = (pad_open_fn)kernel_dynlib_dlsym(pid, h, "scePadOpen");
    pad_gethandle_fn p_gethandle = (pad_gethandle_fn)kernel_dynlib_dlsym(pid, h, "scePadGetHandle");
    g_pad_readstate = (pad_readstate_fn)kernel_dynlib_dlsym(pid, h, "scePadReadState");
    g_pad_close = (pad_close_fn)kernel_dynlib_dlsym(pid, h, "scePadClose");
    tlog("pad: module=%s handle=%#x init=%p open=%p getHandle=%p readState=%p close=%p", mod, h,
         (void *)p_init, (void *)p_open, (void *)p_gethandle, (void *)g_pad_readstate, (void *)g_pad_close);
    pad_install_got_hooks(pid, h);
    if (!g_pad_readstate) return;
    if (p_init) { int rc = p_init(); tlog("pad: scePadInit rc=%d", rc); }
    const uint64_t uid = g_cfg.pad_probe_user;
    int users[4] = {(int)uid, 0, 1, (int)0x10000000};
    int nh = 0;
    if (p_gethandle) {
        for (int u = 0; u < 4; ++u) {
            for (int idx = 0; idx < 2; ++idx) {
                int hh = p_gethandle(users[u], 0, idx);
                if (hh >= 0) {
                    int dup = 0; for (int j = 0; j < nh; ++j) if (g_pad_handles[j] == hh) dup = 1;
                    if (!dup && nh < 12) { g_pad_handles[nh++] = hh; tlog("pad: getHandle(user=%#x, idx=%d)=%d", users[u], idx, hh); }
                }
            }
        }
    }
    if (p_open && nh == 0) {
        int uid_list[3] = {(int)uid, 0, (int)0x10000000};
        for (int u = 0; u < 3; ++u) {
            int hh = p_open(uid_list[u], 0, 0, 0);
            tlog("pad: scePadOpen(user=%#x, type=0, idx=0, NULL)=%d", uid_list[u], hh);
            if (hh >= 0 && nh < 12) { g_pad_handles[nh++] = hh; break; }
        }
    }
    g_pad_nhandles = nh;
    for (int i = 0; i < nh; ++i) { g_pad_last_buttons[i] = 0xFFFFFFFFu; g_pad_last_rc[i] = -999; memset(g_pad_last_axes[i], 0xFF, 6); }
    tlog("pad: %d handle(s) usable", nh);
}

/* read all pads into g_pads[handle index] (slot 1 uses pad 0, slot 2 uses pad 1; upstream GetPadIndexForPlayer) */
static uint32_t pad_poll(int log_changes)
{
    uint32_t any = 0;
    for (int i = 0; i < g_pad_nhandles && i < 4; ++i) {
        struct pad_state_s d;
        memset(&d, 0, sizeof(d));
        int rc = g_pad_readstate(g_pad_handles[i], &d);
        if (log_changes && rc != g_pad_last_rc[i]) {
            g_pad_last_rc[i] = rc;
            tlog("pad: h=%d readState rc=%d", g_pad_handles[i], rc);
        }
        if (rc != 0) continue;
        any |= d.buttons;
        g_pads[i].buttons = (int)d.buttons;
        g_pads[i].lx = d.lx; g_pads[i].ly = d.ly; g_pads[i].rx = d.rx; g_pads[i].ry = d.ry; g_pads[i].l2 = d.l2; g_pads[i].r2 = d.r2;
        uint8_t ax[6] = {d.lx, d.ly, d.rx, d.ry, d.l2, d.r2};
        if (log_changes && (d.buttons != g_pad_last_buttons[i] || memcmp(ax, g_pad_last_axes[i], 6) != 0)) {
            tlog("pad: h=%d buttons=%#x lx=%d ly=%d rx=%d ry=%d l2=%d r2=%d", g_pad_handles[i], d.buttons, d.lx, d.ly, d.rx, d.ry, d.l2, d.r2);
            g_pad_last_buttons[i] = d.buttons;
            memcpy(g_pad_last_axes[i], ax, 6);
        }
    }
    return any;
}

/* --------------------------------------------------------------------------------------------- */
/* logging                                                                                        */
/* --------------------------------------------------------------------------------------------- */
/* ---- v0.24 async I/O: the game thread only formats + enqueues; a background thread writes
 * ttpc.log / fps.txt / frames.csv. Direct write()/klog_printf from UpdateCamera cost 12-20 ms per call
 * (measured in v0.23 frames.csv: post_us ~20 ms every status log, pre_us ~12-20 ms every frame-stats
 * line -> periodic 24 ms frame hitches / lowered fps). */
static char g_ring[65536];
static volatile int g_ring_lock = 0;
static volatile unsigned g_ring_head = 0, g_ring_tail = 0;
static char g_fps_txt_buf[256];
static volatile int g_fps_txt_lock = 0;
static volatile int g_fps_txt_dirty = 0;
static char g_fps_csv_buf[32768];
static volatile int g_csv_lock = 0;
static int g_fps_csv_len = 0;
static volatile int g_fps_csv_dirty = 0;
static char g_menu_mirror_buf[2048];
static volatile int g_menu_mirror_lock = 0;
static volatile int g_menu_mirror_dirty = 0;
static int g_async_io_started = 0;

static void spin_lock(volatile int *l) { while (__sync_lock_test_and_set(l, 1)) { } }
static void spin_unlock(volatile int *l) { __sync_lock_release(l); }

static void *async_io_thread(void *arg)
{
    (void)arg;
    char buf[4096];
    char cbuf[8192];
    for (;;) {
        usleep(8000);
        for (;;) {
            spin_lock(&g_ring_lock);
            const unsigned used = g_ring_head - g_ring_tail;
            if (used == 0) { spin_unlock(&g_ring_lock); break; }
            unsigned take = used < sizeof(buf) ? used : (unsigned)sizeof(buf);
            const unsigned t = g_ring_tail;
            const unsigned off = t & (unsigned)(sizeof(g_ring) - 1);
            unsigned first = (unsigned)sizeof(g_ring) - off;
            if (first > take) first = take;
            memcpy(buf, g_ring + off, first);
            if (take > first) memcpy(buf + first, g_ring, take - first);
            g_ring_tail = t + take;
            spin_unlock(&g_ring_lock);
            if (g_fd >= 0) { ssize_t w = write(g_fd, buf, take); (void)w; }
        }
        if (g_fps_txt_dirty) {
            char snap[256];
            spin_lock(&g_fps_txt_lock);
            memcpy(snap, g_fps_txt_buf, sizeof(snap));
            g_fps_txt_dirty = 0;
            spin_unlock(&g_fps_txt_lock);
            int ffd = open("/data/ttpc/fps.txt", O_WRONLY | O_CREAT | O_TRUNC, 0666);
            if (ffd >= 0) { ssize_t w = write(ffd, snap, strlen(snap)); (void)w; close(ffd); }
        }
        if (g_fps_csv_dirty) {
            spin_lock(&g_csv_lock);
            int fd = g_fps_csv_fd;
            int n = g_fps_csv_len;
            if (n > (int)sizeof(cbuf)) n = (int)sizeof(cbuf);
            if (n > 0) {
                memcpy(cbuf, g_fps_csv_buf, (size_t)n);
                memmove(g_fps_csv_buf, g_fps_csv_buf + n, (size_t)(g_fps_csv_len - n));
                g_fps_csv_len -= n;
            }
            if (g_fps_csv_len == 0) g_fps_csv_dirty = 0;
            spin_unlock(&g_csv_lock);
            if (n > 0 && fd >= 0) { ssize_t w = write(fd, cbuf, (size_t)n); (void)w; }
        }
        if (g_menu_mirror_dirty) {
            char msnap[2048];
            spin_lock(&g_menu_mirror_lock);
            memcpy(msnap, g_menu_mirror_buf, sizeof(msnap));
            g_menu_mirror_dirty = 0;
            spin_unlock(&g_menu_mirror_lock);
            int mfd = open("/data/ttpc/menu.txt", O_WRONLY | O_CREAT | O_TRUNC, 0666);
            if (mfd >= 0) { ssize_t w = write(mfd, msnap, strlen(msnap)); (void)w; close(mfd); }
        }
    }
    return 0;
}

static void async_io_start(void)
{
    if (g_async_io_started) return;
    g_async_io_started = 1;
    pthread_t th;
    if (pthread_create(&th, 0, async_io_thread, 0) == 0) pthread_detach(th);
}

static void tlog(const char *fmt, ...)
{
    char line[768];
    va_list ap;
    va_start(ap, fmt);
    int n = vsnprintf(line, sizeof(line) - 1, fmt, ap);
    va_end(ap);
    if (n <= 0) return;
    if (n > 760) n = 760;
    line[n++] = '\n';
    spin_lock(&g_ring_lock);
    const unsigned used = g_ring_head - g_ring_tail;
    if (used + (unsigned)n <= (unsigned)sizeof(g_ring)) {
        const unsigned h = g_ring_head;
        const unsigned off = h & (unsigned)(sizeof(g_ring) - 1);
        unsigned first = (unsigned)sizeof(g_ring) - off;
        if (first > (unsigned)n) first = (unsigned)n;
        memcpy(g_ring + off, line, first);
        if ((unsigned)n > first) memcpy(g_ring, line + first, (unsigned)n - first);
        g_ring_head = h + (unsigned)n;
    }
    spin_unlock(&g_ring_lock);
    if (!g_async_io_started) {
        /* very early startup (before main opens the log): fall back to direct write */
        if (g_fd >= 0) { ssize_t w = write(g_fd, line, (size_t)n); (void)w; }
    }
}

/* --------------------------------------------------------------------------------------------- */
/* small helpers                                                                                  */
/* --------------------------------------------------------------------------------------------- */

static void settings_defaults(ttpc_settings *s)
{
    memset(s, 0, sizeof(*s));
    s->close_view = 0;
    s->close_zoom = 2.5f;
    s->far_zoom = 10.0f;
    s->close_fov = 40.0f;
    s->combat_fov = 35.0f;
    s->close_horiz = 0.50f;
    s->close_vert = 0.74f;
    s->position_lock = 1;
    s->one_euro_min_cutoff = 2.0f;
    s->one_euro_beta = 0.4f;
    s->one_euro_d_cutoff = 1.0f;
    s->log_period = 0; /* v1.04: no periodic status spam by default (0 = off; event logs + frame stats remain) */
    s->clip_debug = 0;
    s->pad_probe_seconds = 0;
    s->pad_probe_user = 0x1A5B96D7ULL; /* placeholder; overwritten by config pad_probe_user */
    s->pad_verbose = 0;
    s->toggle_button = 0x8000ULL;  /* Square (PS5 ScePadData buttons bit 15) */
    s->flip_button = 0x1000ULL;    /* Triangle (bit 12) */
    s->toggle_hold_ms = 250;
    s->pitch_unlock = 1;
    s->invert_pitch = 0;
    s->controller_cam_rot_mult = 2.0f;
    s->controller_pitch_mult = 0.5f;
    s->pitch_min_deg = -85.0f;
    s->pitch_max_deg = 85.0f;
    s->close_pitch_min_deg = -45.0f;
    s->pitch_center_deg = 8.0f;
    s->pitch_far_deg = 40.0f;
    s->pitch_transition_speed = 4.0f;
    s->pitch_deadzone = 0.15f;
    s->trigger_pitch = 0; /* v0.42: right stick pitches; triggers stay native (R2 hold = radial wheel) */
    s->zoom_lock = 1;
    s->running_fov_increase = 5.0f;
    s->running_zoom_increase = -0.1f;
    s->running_horiz_increase = 0.0f;
    s->running_vert_increase = 0.0f;
    s->running_interp_speed = 4.0f;
    s->debug_speed_mps = 0.0f;
    s->close_crouch_offset = -0.20f;
    s->far_fov = 55.0f;
    s->selector_close_value = 4.0f;
    s->cast_min_zoom = 5.0f;
    s->combat_action_fov = 50.0f;
    s->combat_action_zoom = 5.0f;
    s->immersive_mode = 1;
    s->combat_intro_hold = 0; /* v0.91: stock intro + continuous glide by default (hold writes to the intro camera
                                * fields do not affect the rendered cinematic); opt-in via CombatIntroHold/config */
    s->unlocked_pitch_clipping = 1;
    s->char_switch_duration = 0.7f;
    s->char_probe = 1; /* 0=off, 1=on (resolve/height/sneak/glide, no verbose logs), 2=on + verbose logs */
    s->persist_close_view = 1;
    s->controller_zoom_mult = 0.5f;
    s->far_zoom_rate = 8.0f;
    s->ftb_active = 0;
    s->debug_glide_interval = 0.0f;
    s->action_probe = 0;
    s->close_transition_s = 2.0f;
    s->debug_close_transition_s = 0.0f;
    s->beast_form = 0;
    s->elemental_form = 0;
    s->unstable_bounds = 0;
    s->beast_zoom_push = -1.0f;
    s->beast_vert_push = -1.0f;
    s->planar_active = 0;
    s->planar_zoom_push = 0.0f;
    s->planar_vert_push = 0.0f;
    s->planar_horiz_push = 0.0f;
    s->planar_elevate_on_fly = 0;
    s->vanilla_far_camera = 0;
    s->debug_native_player_id = 0;
    s->fps_overlay = 0;
    s->frame_log = 0;
    s->script_bridge = 1;
    s->auto_ftb = 1;
    s->auto_forms = 1;
}

static int key_is(const char *line, size_t klen, const char *key)
{
    return klen == strlen(key) && strncmp(line, key, klen) == 0;
}

static int read_text_file(const char *path, char *buf, int cap)
{
    int fd = open(path, O_RDONLY);
    if (fd < 0) return -1;
    ssize_t n = read(fd, buf, cap - 1);
    close(fd);
    if (n < 0) return -1;
    buf[n] = 0;
    return (int)n;
}

/* native key=value config (/data/ttpc/config.txt) */
static void load_kv_config(ttpc_settings *s, char *buf)
{
    char *p = buf;
    while (*p) {
        char *nl = strchr(p, '\n');
        if (nl) *nl = 0;
        size_t len = strlen(p);
        while (len > 0 && (p[len - 1] == '\r' || p[len - 1] == ' ' || p[len - 1] == '\t')) p[--len] = 0;
        char *eq = strchr(p, '=');
        if (eq && *p != '#') {
            *eq = 0;
            const char *k = p;
            size_t klen = strlen(k);
            const char *v = eq + 1;
            double d = strtod(v, NULL);
            int b = atoi(v);
            if (key_is(k, klen, "close_view")) s->close_view = b ? 1 : 0;
            else if (key_is(k, klen, "immersive_mode")) s->immersive_mode = b ? 1 : 0;
            else if (key_is(k, klen, "combat_intro_hold")) s->combat_intro_hold = b ? 1 : 0;
            else if (key_is(k, klen, "close_zoom")) s->close_zoom = (float)d;
            else if (key_is(k, klen, "far_zoom")) s->far_zoom = (float)d;
            else if (key_is(k, klen, "close_fov")) s->close_fov = (float)d;
            else if (key_is(k, klen, "combat_fov")) s->combat_fov = (float)d;
            else if (key_is(k, klen, "close_horiz")) s->close_horiz = (float)d;
            else if (key_is(k, klen, "close_vert")) s->close_vert = (float)d;
            else if (key_is(k, klen, "position_lock")) s->position_lock = b ? 1 : 0;
            else if (key_is(k, klen, "one_euro_min_cutoff")) s->one_euro_min_cutoff = (float)d;
            else if (key_is(k, klen, "one_euro_beta")) s->one_euro_beta = (float)d;
            else if (key_is(k, klen, "one_euro_d_cutoff")) s->one_euro_d_cutoff = (float)d;
            else if (key_is(k, klen, "log_period")) s->log_period = b;
            else if (key_is(k, klen, "clip_debug")) s->clip_debug = b;
            else if (key_is(k, klen, "pad_probe_seconds")) s->pad_probe_seconds = b;
            else if (key_is(k, klen, "pad_probe_user")) s->pad_probe_user = (uint64_t)strtoull(v, NULL, 0);
            else if (key_is(k, klen, "pad_verbose")) s->pad_verbose = b ? 1 : 0;
            else if (key_is(k, klen, "toggle_button")) s->toggle_button = (uint64_t)strtoull(v, NULL, 0);
            else if (key_is(k, klen, "flip_button")) s->flip_button = (uint64_t)strtoull(v, NULL, 0);
            else if (key_is(k, klen, "toggle_hold_ms")) s->toggle_hold_ms = b;
            else if (key_is(k, klen, "pitch_unlock")) s->pitch_unlock = b ? 1 : 0;
            else if (key_is(k, klen, "invert_pitch")) s->invert_pitch = b ? 1 : 0;
            else if (key_is(k, klen, "controller_cam_rot_mult")) s->controller_cam_rot_mult = (float)d;
            else if (key_is(k, klen, "controller_pitch_mult")) s->controller_pitch_mult = (float)d;
            else if (key_is(k, klen, "pitch_min_deg")) s->pitch_min_deg = (float)d;
            else if (key_is(k, klen, "pitch_max_deg")) s->pitch_max_deg = (float)d;
            else if (key_is(k, klen, "close_pitch_min_deg")) s->close_pitch_min_deg = (float)d;
            else if (key_is(k, klen, "pitch_center_deg")) s->pitch_center_deg = (float)d;
            else if (key_is(k, klen, "pitch_far_deg")) s->pitch_far_deg = (float)d;
            else if (key_is(k, klen, "pitch_transition_speed")) s->pitch_transition_speed = (float)d;
            else if (key_is(k, klen, "pitch_deadzone")) s->pitch_deadzone = (float)d;
            else if (key_is(k, klen, "trigger_pitch")) s->trigger_pitch = b ? 1 : 0;
            else if (key_is(k, klen, "zoom_lock")) s->zoom_lock = b ? 1 : 0;
            else if (key_is(k, klen, "running_fov_increase")) s->running_fov_increase = (float)d;
            else if (key_is(k, klen, "running_zoom_increase")) s->running_zoom_increase = (float)d;
            else if (key_is(k, klen, "running_horiz_increase")) s->running_horiz_increase = (float)d;
            else if (key_is(k, klen, "running_vert_increase")) s->running_vert_increase = (float)d;
            else if (key_is(k, klen, "running_interp_speed")) s->running_interp_speed = (float)d;
            else if (key_is(k, klen, "debug_speed_mps")) s->debug_speed_mps = (float)d;
            else if (key_is(k, klen, "char_probe")) s->char_probe = b;
            else if (key_is(k, klen, "persist_close_view")) s->persist_close_view = b ? 1 : 0;
            else if (key_is(k, klen, "controller_zoom_mult")) s->controller_zoom_mult = (float)d;
            else if (key_is(k, klen, "far_zoom_rate")) s->far_zoom_rate = (float)d;
            else if (key_is(k, klen, "ftb_active")) s->ftb_active = b ? 1 : 0;
            else if (key_is(k, klen, "debug_glide_interval")) s->debug_glide_interval = (float)d;
            else if (key_is(k, klen, "action_probe")) s->action_probe = b;
            else if (key_is(k, klen, "close_transition_s")) s->close_transition_s = (float)d;
            else if (key_is(k, klen, "debug_close_transition_s")) s->debug_close_transition_s = (float)d;
            else if (key_is(k, klen, "beast_form")) s->beast_form = b ? 1 : 0;
            else if (key_is(k, klen, "elemental_form")) s->elemental_form = b ? 1 : 0;
            else if (key_is(k, klen, "unstable_bounds")) s->unstable_bounds = b ? 1 : 0;
            else if (key_is(k, klen, "beast_zoom_push")) s->beast_zoom_push = (float)d;
            else if (key_is(k, klen, "beast_vert_push")) s->beast_vert_push = (float)d;
            else if (key_is(k, klen, "planar_active")) s->planar_active = b ? 1 : 0;
            else if (key_is(k, klen, "planar_zoom_push")) s->planar_zoom_push = (float)d;
            else if (key_is(k, klen, "planar_vert_push")) s->planar_vert_push = (float)d;
            else if (key_is(k, klen, "planar_horiz_push")) s->planar_horiz_push = (float)d;
            else if (key_is(k, klen, "planar_elevate_on_fly")) s->planar_elevate_on_fly = b ? 1 : 0;
            else if (key_is(k, klen, "vanilla_far_camera")) s->vanilla_far_camera = b ? 1 : 0;
            else if (key_is(k, klen, "debug_native_player_id")) s->debug_native_player_id = b;
            else if (key_is(k, klen, "fps_overlay")) s->fps_overlay = b ? 1 : 0;
            else if (key_is(k, klen, "frame_log")) s->frame_log = b ? 1 : 0;
            else if (key_is(k, klen, "script_bridge")) s->script_bridge = b ? 1 : 0;
            else if (key_is(k, klen, "auto_ftb")) s->auto_ftb = b ? 1 : 0;
            else if (key_is(k, klen, "auto_forms")) s->auto_forms = b ? 1 : 0;
        }
        if (!nl) break;
        p = nl + 1;
    }
}

/* tiny JSON scalar reader for upstream MCM settings.json / presets: finds "Key": <number|true|false> */
static int json_num(const char *js, const char *key, double *out)
{
    char pat[96];
    snprintf(pat, sizeof(pat), "\"%s\"", key);
    const char *p = strstr(js, pat);
    if (!p) return 0;
    p += strlen(pat);
    while (*p == ' ' || *p == '\t' || *p == '\n' || *p == '\r') p++;
    if (*p != ':') return 0;
    p++;
    while (*p == ' ' || *p == '\t' || *p == '\n' || *p == '\r') p++;
    if (strncmp(p, "true", 4) == 0) { *out = 1.0; return 1; }
    if (strncmp(p, "false", 5) == 0) { *out = 0.0; return 1; }
    char *end = NULL;
    double v = strtod(p, &end);
    if (end == p) return 0;
    *out = v;
    return 1;
}

/* upstream MCM settings.json / preset schema (section nesting is irrelevant; keys are unique) */
static void apply_mcm_json(ttpc_settings *s, const char *js)
{
    double v;
    if (json_num(js, "InvertPitch", &v)) s->invert_pitch = v != 0.0;
    if (json_num(js, "ControllerCameraRotationMult", &v)) s->controller_cam_rot_mult = (float)v;
    if (json_num(js, "ControllerPitchMult", &v)) s->controller_pitch_mult = (float)v;
    if (json_num(js, "ZoomToggleCloseValue", &v)) s->close_zoom = (float)v;
    if (json_num(js, "ZoomToggleCloseFOV", &v)) s->close_fov = (float)v;
    if (json_num(js, "ZoomToggleCloseHorizontalOffset", &v)) s->close_horiz = (float)v;
    if (json_num(js, "ZoomToggleCloseVerticalOffset", &v)) s->close_vert = (float)v;
    if (json_num(js, "ZoomToggleCrouchVerticalOffset", &v)) s->close_crouch_offset = (float)v;
    if (json_num(js, "ZoomToggleRunningFOVIncrease", &v)) s->running_fov_increase = (float)v;
    if (json_num(js, "ZoomToggleRunningZoomIncrease", &v)) s->running_zoom_increase = (float)v;
    if (json_num(js, "ZoomToggleRunningHorizontalOffsetIncrease", &v)) s->running_horiz_increase = (float)v;
    if (json_num(js, "ZoomToggleRunningVerticalOffsetIncrease", &v)) s->running_vert_increase = (float)v;
    if (json_num(js, "ZoomToggleCombatFOV", &v)) s->combat_fov = (float)v;
    if (json_num(js, "ZoomToggleFarValue", &v)) s->far_zoom = (float)v;
    if (json_num(js, "ZoomToggleFarFOV", &v)) s->far_fov = (float)v;
    if (json_num(js, "ZoomToggleSelectorCloseValue", &v)) s->selector_close_value = (float)v;
    if (json_num(js, "ZoomToggleCastMinZoom", &v)) s->cast_min_zoom = (float)v;
    if (json_num(js, "ZoomToggleCombatActionFOV", &v)) s->combat_action_fov = (float)v;
    if (json_num(js, "ZoomToggleCombatActionZoom", &v)) s->combat_action_zoom = (float)v;
    if (json_num(js, "ZoomToggleImmersiveMode", &v)) s->immersive_mode = v != 0.0;
    if (json_num(js, "CombatIntroHold", &v)) s->combat_intro_hold = v != 0.0;
    if (json_num(js, "UnlockedPitchLimitClipping", &v)) s->unlocked_pitch_clipping = v != 0.0;
    if (json_num(js, "ZoomToggleCharacterSwitchTransitionDuration", &v)) s->char_switch_duration = (float)v;
    if (json_num(js, "VanillaFarCamera", &v)) s->vanilla_far_camera = v != 0.0;
    /* pitch_unlock mirrors the upstream constant (exploration always unlocked); allow JSON override too */
    if (json_num(js, "PitchUnlock", &v)) s->pitch_unlock = v != 0.0;
    /* v0.97: port-only options moved into the in-game ShellUI overlay rows (settings.json keys) so the R3
     * kernel-toast menu is only a fallback: position/zoom lock, pitch targets, L2/R2 pitch remap, FPS panel. */
    if (json_num(js, "PositionLock", &v)) s->position_lock = v != 0.0;
    if (json_num(js, "ZoomLock", &v)) s->zoom_lock = v != 0.0;
    if (json_num(js, "PitchCenterDeg", &v)) s->pitch_center_deg = (float)v;
    if (json_num(js, "PitchFarDeg", &v)) s->pitch_far_deg = (float)v;
    if (json_num(js, "TriggerPitch", &v)) s->trigger_pitch = v != 0.0;
    if (json_num(js, "FpsPanel", &v)) s->fps_overlay = v != 0.0;
    /* v1.04: close-view up-look cap (port-side, beyond upstream) */
    if (json_num(js, "ClosePitchMinDeg", &v)) s->close_pitch_min_deg = (float)v;
}

static char g_preset_name[64] = "";
static int g_preset_loaded = 0;

/* load defaults <- config.txt <- (settings.json | active preset, newest wins)
 * v0.53: last-writer-wins between settings.json (live MCM values: overlay / web UI / PC-made settings) and the
 * active preset file (fallback menu / web preset picker write active_preset.txt). The ShellUI overlay spec writes
 * settings.json atomically and resets active_preset.txt to "default"; a preset applied later in the fallback menu
 * gets a newer preset-file mtime and wins until settings.json is edited again.
 * apply_close_view: only when config.txt itself changed (preset/settings.json switches keep the runtime
 * close_view state toggled by the Square button) */
static int reload_all(ttpc_settings *s, int apply_close_view)
{
    ttpc_settings ns = g_defaults;
    char buf[4096];
    if (read_text_file("/data/ttpc/config.txt", buf, sizeof(buf)) > 0) load_kv_config(&ns, buf);
    g_preset_name[0] = 0;
    g_preset_loaded = 0;
    int have_json = 0;
    struct stat st_s, st_a, st_p;
    const int have_settings = stat("/data/ttpc/settings.json", &st_s) == 0;
    const long settings_mtime = have_settings ? (long)st_s.st_mtime : -1;
    if (have_settings && read_text_file("/data/ttpc/settings.json", buf, sizeof(buf)) > 0) {
        apply_mcm_json(&ns, buf);
        have_json = 1;
    }
    char pbuf[128];
    if (read_text_file("/data/ttpc/active_preset.txt", pbuf, sizeof(pbuf)) > 0) {
        const int have_active = stat("/data/ttpc/active_preset.txt", &st_a) == 0;
        const long active_mtime = have_active ? (long)st_a.st_mtime : -1;
        char *b = pbuf;
        while (*b == ' ' || *b == '\t' || *b == '\r' || *b == '\n') b++;
        char *e = b + strlen(b);
        while (e > b && (e[-1] == ' ' || e[-1] == '\t' || e[-1] == '\r' || e[-1] == '\n')) *--e = 0;
        if (*b && strcmp(b, "default") != 0 && !strchr(b, '/') && !strchr(b, '.')) {
            char path[256];
            snprintf(path, sizeof(path), "/data/ttpc/presets/%s.json", b);
            const int have_preset = stat(path, &st_p) == 0;
            /* v0.54: the active_preset.txt marker is what the fallback menu / web UI / overlay write on a preset
             * selection (the preset file itself is static/shipped, so its mtime must not be compared). Preset wins
             * if the marker is newer than settings.json; overlay manual edits rewrite settings.json AND set the
             * marker to "default" (skipped above), so the newest writer always wins. */
            if (have_preset && (!have_settings || active_mtime >= settings_mtime)) {
                if (read_text_file(path, buf, sizeof(buf)) > 0) {
                    apply_mcm_json(&ns, buf);
                    snprintf(g_preset_name, sizeof(g_preset_name), "%s", b);
                    g_preset_loaded = 1;
                    have_json = 1;
                }
            }
        }
    }
    if (!apply_close_view) ns.close_view = s->close_view;
    int changed = memcmp(s, &ns, sizeof(ns)) != 0;
    *s = ns;
    return changed;
}

/* watch config.txt, settings.json, active_preset.txt and the active preset file by mtime.
 * returns a bitmask of changed sources: 1=config.txt 2=settings.json 4=active_preset.txt 8=preset file */
static long g_cfg_sig[4] = {-2, -2, -2, -2};
static int config_files_changed(void)
{
    struct stat st;
    long sig[4] = {-1, -1, -1, -1};
    if (stat("/data/ttpc/config.txt", &st) == 0) sig[0] = (long)st.st_mtime;
    if (stat("/data/ttpc/settings.json", &st) == 0) sig[1] = (long)st.st_mtime;
    if (stat("/data/ttpc/active_preset.txt", &st) == 0) sig[2] = (long)st.st_mtime;
    if (g_preset_name[0]) {
        char path[256];
        snprintf(path, sizeof(path), "/data/ttpc/presets/%s.json", g_preset_name);
        if (stat(path, &st) == 0) sig[3] = (long)st.st_mtime;
    }
    int mask = 0;
    for (int i = 0; i < 4; ++i) if (sig[i] != g_cfg_sig[i]) mask |= (1 << i);
    if (mask) memcpy(g_cfg_sig, sig, sizeof(sig));
    return mask;
}

static int raw_combat_or_tb(uint32_t flags); /* forward */

/* upstream Settings::Main::SaveCameraState: camera_state.json (upstream schema) + camera_state.txt (key=value) */
static void save_camera_state(void)
{
    if (!g_cfg.persist_close_view) return;
    const int cv = g_cur->close_view ? 1 : 0;
    g_persisted_close_view = cv;
    const uint32_t fl = MAX_PLAUSIBLE_PTR(g_cur->cam) ? rdu32(g_cur->cam + CAM_FLAGS) : 0;
    const int raw_c = raw_combat_or_tb(fl);
    const int combat_focus = cv && g_cfg.immersive_mode && (raw_c || g_eff_unstable);
    const int combat_action_phase = (cv && g_cfg.immersive_mode && raw_c && !g_cur->delayed_targeting_for_combat) ? 1 : 0;
    {
        char jb[224];
        int n = snprintf(jb, sizeof(jb), "{\n\t\"CloseViewMode\": %s,\n\t\"CombatFocusTrackingEnabled\": %s,\n\t\"CombatActionPhase\": %s\n}\n",
                         cv ? "true" : "false", combat_focus ? "true" : "false", combat_action_phase ? "true" : "false");
        int fd = open("/data/ttpc/camera_state.json", O_WRONLY | O_CREAT | O_TRUNC, 0666);
        if (fd >= 0) { if (n > 0) { ssize_t w = write(fd, jb, (size_t)n); (void)w; } close(fd); }
    }
    {
        int fd = open("/data/ttpc/camera_state.txt", O_WRONLY | O_CREAT | O_TRUNC, 0666);
        if (fd < 0) return;
        char b[48];
        int n = snprintf(b, sizeof(b), "close_view=%d\n", cv);
        if (n > 0) { ssize_t w = write(fd, b, (size_t)n); (void)w; }
        close(fd);
    }
}

static int load_camera_state(void)
{
    if (!g_cfg.persist_close_view) return 0;
    char b[160];
    if (read_text_file("/data/ttpc/camera_state.txt", b, sizeof(b)) > 0) {
        const char *p = strstr(b, "close_view=");
        if (p) return atoi(p + 11) ? 1 : 0;
    }
    if (read_text_file("/data/ttpc/camera_state.json", b, sizeof(b)) > 0) {
        double v;
        if (json_num(b, "CloseViewMode", &v)) return v != 0.0;
    }
    return 0;
}

/* upstream GetCurrentCameraDefinition: cameraBool (singleton+0x13d2) -> alt def, else flags combat -> combat def, else exploration */
static uint64_t current_def_for(uint64_t singleton, uint32_t flags)
{
    if (!MAX_PLAUSIBLE_PTR(singleton)) return 0;
    if (rd64(singleton + 0x13D2ULL) & 0xFFULL) return singleton + DEF_ALT; /* 13d2 is a bool byte; read via rdu32 low byte */
    return (flags & 1u) ? (singleton + DEF_COMBAT) : (singleton + DEF_EXP);
}

static void load_state_file(void)
{
    ttpc_state_file st;
    memset(&st, 0, sizeof(st));
    st.beast_zoom_push = -1.f;
    st.beast_vert_push = -1.f;
    char buf[2048];
    if (read_text_file("/data/ttpc/state.json", buf, sizeof(buf)) > 0) {
        double v;
        if (json_num(buf, "ZoomToggleFTBActive", &v)) st.ftb = v != 0.0;
        if (json_num(buf, "IsControllingBeastForm", &v)) st.beast = v != 0.0;
        if (json_num(buf, "IsControllingElementalForm", &v)) st.elemental = v != 0.0;
        if (json_num(buf, "HasUnstableBoundsStatus", &v)) st.unstable = v != 0.0;
        if (json_num(buf, "BeastZoomPushOverride", &v)) st.beast_zoom_push = (float)v;
        if (json_num(buf, "BeastVerticalPushOverride", &v)) st.beast_vert_push = (float)v;
        if (json_num(buf, "PlanarAllyActive", &v)) st.planar_active = v != 0.0;
        if (json_num(buf, "PlanarAllyZoomPush", &v)) st.planar_zoom_push = (float)v;
        if (json_num(buf, "PlanarAllyVerticalPush", &v)) st.planar_vert_push = (float)v;
        if (json_num(buf, "PlanarAllyHorizontalPush", &v)) st.planar_horiz_push = (float)v;
        if (json_num(buf, "PlanarAllyElevateOnFly", &v)) st.planar_elevate_on_fly = v != 0.0;
        st.loaded = 1;
    }
    g_state = st;
}

static void load_client_state_file(void)
{
    for (int i = 0; i < 2; ++i) { memset(&g_snaps[i], 0, sizeof(g_snaps[i])); g_snaps[i].user_id = -1; g_snaps[i].input_active = 1; }
    char buf[2048];
    if (read_text_file("/data/ttpc/client_state.json", buf, sizeof(buf)) <= 0) return;
    const char *p = strstr(buf, "\"Cameras\"");
    if (!p) return;
    p = strchr(p, '[');
    if (!p) return;
    for (int i = 0; i < 2; ++i) {
        const char *ob = strchr(p, '{');
        if (!ob) break;
        const char *cb = strchr(ob, '}');
        if (!cb) break;
        char chunk[512];
        size_t n = (size_t)(cb - ob + 1);
        if (n >= sizeof(chunk)) n = sizeof(chunk) - 1;
        memcpy(chunk, ob, n); chunk[n] = 0;
        double v;
        client_snap_t sn; memset(&sn, 0, sizeof(sn)); sn.user_id = -1; sn.input_active = 1;
        if (json_num(chunk, "UserID", &v)) sn.user_id = (int)v;
        if (json_num(chunk, "SelectMode", &v)) sn.select_mode = v != 0.0;
        if (json_num(chunk, "InputControllerActive", &v)) sn.input_active = v != 0.0;
        if (json_num(chunk, "EnemyTurnActive", &v)) sn.enemy_turn = v != 0.0;
        sn.valid = sn.user_id >= 0 && sn.user_id <= 255;
        g_snaps[i] = sn;
        p = cb + 1;
    }
}

/* reload state.json / client_state.json when their mtimes change (upstream WatchDirectory) */
static void refresh_state_files(void)
{
    struct stat st;
    long sm = -1, cm = -1;
    if (stat("/data/ttpc/state.json", &st) == 0) sm = (long)st.st_mtime;
    if (sm != g_state_mtime) {
        g_state_mtime = sm;
        load_state_file();
        tlog("state.json reloaded: loaded=%d ftb=%d beast=%d elemental=%d unstable=%d bz=%.2f bv=%.2f planar=%d pz=%.2f pv=%.2f ph=%.2f elevate=%d",
             g_state.loaded, g_state.ftb, g_state.beast, g_state.elemental, g_state.unstable, g_state.beast_zoom_push, g_state.beast_vert_push,
             g_state.planar_active, g_state.planar_zoom_push, g_state.planar_vert_push, g_state.planar_horiz_push, g_state.planar_elevate_on_fly);
    }
    if (stat("/data/ttpc/client_state.json", &st) == 0) cm = (long)st.st_mtime;
    if (cm != g_client_mtime) {
        g_client_mtime = cm;
        load_client_state_file();
        tlog("client_state.json reloaded: cam0(valid=%d uid=%d select=%d input=%d enemy=%d) cam1(valid=%d uid=%d select=%d input=%d enemy=%d) native_pid=%d",
             g_snaps[0].valid, g_snaps[0].user_id, g_snaps[0].select_mode, g_snaps[0].input_active, g_snaps[0].enemy_turn,
             g_snaps[1].valid, g_snaps[1].user_id, g_snaps[1].select_mode, g_snaps[1].input_active, g_snaps[1].enemy_turn, g_native_player_id);
    }
}

static void compute_effective_state(void)
{
    g_eff_ftb = g_cfg.ftb_active || (g_state.loaded && g_state.ftb);
    if (g_state.loaded) {
        g_eff_beast = g_state.beast; g_eff_elemental = g_state.elemental; g_eff_unstable = g_state.unstable;
        g_eff_bz = g_state.beast_zoom_push; g_eff_bv = g_state.beast_vert_push;
        g_eff_planar_active = g_state.planar_active;
        g_eff_pz = g_state.planar_zoom_push; g_eff_pv = g_state.planar_vert_push; g_eff_ph = g_state.planar_horiz_push;
        g_eff_planar_elevate = g_state.planar_elevate_on_fly;
    } else {
        g_eff_beast = g_cfg.beast_form; g_eff_elemental = g_cfg.elemental_form; g_eff_unstable = g_cfg.unstable_bounds;
        g_eff_bz = g_cfg.beast_zoom_push; g_eff_bv = g_cfg.beast_vert_push;
        g_eff_planar_active = g_cfg.planar_active;
        g_eff_pz = g_cfg.planar_zoom_push; g_eff_pv = g_cfg.planar_vert_push; g_eff_ph = g_cfg.planar_horiz_push;
        g_eff_planar_elevate = g_cfg.planar_elevate_on_fly;
    }
}

static uint64_t char_input_controller(uint64_t ch);

/* v0.61: native replacement for the ScriptExtender client-state bridge (BootstrapClient.lua
 * "SelectMode/InputControllerActive/EnemyTurnActive"). InputControllerActive comes straight from
 * ecl::InputController::Active at inputController+0x18 (validated against the PS5 actionprobe telemetry:
 * +0x18=1 in exploration, matching the bg3se InputController layout after vtable+Owner). SelectMode
 * (GameCameraBehavior.SelectMode) and EnemyTurnActive (GameCameraBehavior.Target) still need the native
 * GameCameraBehavior component address; a client_state.json snapshot (if present) still wins. */
static int live_input_controller_active(int *out)
{
    if (!out) return 0;
    const uint64_t ch = (g_cfg.char_probe > 0) ? g_char : 0;
    if (!MAX_PLAUSIBLE_PTR(ch)) return 0;
    const uint64_t ic = char_input_controller(ch);
    if (!ic) return 0;
    *out = (rdu32(ic + 0x18ULL) & 0xFF) != 0 ? 1 : 0;
    return 1;
}

static int find_snapshot_for_player(int *select_mode, int *input_active, int *enemy_turn)
{
    if (g_native_player_id == 0) return 0;
    for (int i = 0; i < 2; ++i) {
        if (g_snaps[i].valid && g_snaps[i].user_id == g_native_player_id) {
            if (select_mode) *select_mode = g_snaps[i].select_mode;
            if (input_active) *input_active = g_snaps[i].input_active;
            if (enemy_turn) *enemy_turn = g_snaps[i].enemy_turn;
            return 1;
        }
    }
    int live_ia = 1;
    const int have_ia = live_input_controller_active(&live_ia);
    const uint64_t cam = g_live_cam;
    if (have_ia || MAX_PLAUSIBLE_PTR(cam)) {
        /* v0.62: the PS5 camera object at ctx+0x30 is the ecl::GameCameraBehavior component itself
         * (0x258-byte ECS component, static type word 0x89b3b80; UpdateCamera 0x38b2513/0x38b2535 writes
         * SelectMode/WasInSelectMode at +0x14C/+0x14D). Target EntityHandle is at +0x08 (bg3se layout:
         * Trigger +0x00, Target +0x08). SelectMode/EnemyTurnActive mirror BootstrapClient.lua. */
        if (select_mode) *select_mode = MAX_PLAUSIBLE_PTR(cam) ? ((rdu32(cam + 0x14CULL) & 0xFF) != 0 ? 1 : 0) : 0;
        if (input_active) *input_active = have_ia ? live_ia : 1;
        if (enemy_turn) *enemy_turn = MAX_PLAUSIBLE_PTR(cam) ? (valid_entity_handle(rd64(cam + 0x08ULL)) ? 1 : 0) : 0;
        return 1;
    }
    return 0;
}

static int raw_combat_or_tb(uint32_t flags) { return ((flags & 1u) != 0) || g_eff_ftb; }
static int is_combat_tb_tactical(uint32_t flags)
{
    if ((flags & 4u) != 0) return 1;
    if (g_cfg.immersive_mode) return 0;
    if ((flags & (1u | 2u)) != 0) return 1;
    if (g_eff_ftb) return 1;
    return 0;
}
static int should_apply_close_view_framing(uint32_t flags)
{
    if (!g_active) return 0;
    if (g_action_suspend && !g_cfg.immersive_mode) return 0;
    if (is_combat_tb_tactical(flags)) return 0;
    return 1;
}
static int should_release_position_lock(uint32_t flags)
{
    if (g_action_suspend) return 1;
    if (!g_cfg.immersive_mode) return 0;
    return raw_combat_or_tb(flags);
}
static float compute_beast_push(int is_beast, float height_ratio, float scale)
{
    if (!is_beast) return 0.f;
    return ttpc::Max(0.f, height_ratio - 0.85f) * scale;
}
static float eff_beast_zoom_push(float height_ratio)
{
    return (g_eff_bz >= 0.f) ? g_eff_bz : compute_beast_push(g_eff_beast, height_ratio, 4.4f);
}
static float eff_beast_vert_push(float height_ratio)
{
    return (g_eff_bv >= 0.f) ? g_eff_bv : compute_beast_push(g_eff_beast, height_ratio, 0.88f);
}
static float close_transition_seconds(void)
{
    return g_cfg.debug_close_transition_s > 0.f ? g_cfg.debug_close_transition_s : g_cfg.close_transition_s;
}

/* --------------------------------------------------------------------------------------------- */
/* character probes (upstream CharacterStateProbes.cpp)                                           */
/* --------------------------------------------------------------------------------------------- */
static int g_cp_log[8] = {0, 0, 0, 0, 0, 0, 0, 0}; /* per-category log counters: 0 lookup, 1 resolved, 2 cloth, 3 sneak arrs, 4 sneak objs, 5 sneak ids */
/* v0.75/76: auto height resample when raw visual height changes (wildshape cat/bear/etc.) */
static double now_sec(void);
static int g_height_raw_diff_frames = 0;
static float g_height_raw_candidate = 0.f;
static double g_height_auto_cooldown_until = 0.0;
static volatile float g_height_force_target = 0.f; /* status-driven immediate target (cat etc.) */
static double g_height_boost_until = 0.0; /* v0.81: faster height-ratio interpolation right after a form change */
static uint64_t g_last_char_handle = 0; /* v0.83: entity handle of the character resolved for the current ctx player */
static uint64_t get_current_character(uint64_t a1, void *ctx, int dry)
{
    if (!MAX_PLAUSIBLE_PTR(a1) || !ctx) return 0;
    uint64_t player = 0;
    memcpy(&player, (const char *)ctx + 0x10, 8);
    if (!MAX_PLAUSIBLE_PTR(player)) return 0;
    int16_t pid = 0;
    memcpy(&pid, (const void *)(player + 0x38), 2);
    if (g_cfg.debug_native_player_id <= 0) g_native_player_id = (int)pid; /* keep debug slot override */

    uint64_t mgr = rd64(a1 + 0x100);
    if (!MAX_PLAUSIBLE_PTR(mgr)) return 0;
    const uint32_t count = rdu32(mgr + 0x134);
    if (count == 0 || count > 0x10000u) return 0;
    const uint64_t buckets = rd64(mgr + 0x138);
    if (!MAX_PLAUSIBLE_PTR(buckets)) return 0;
    const uint32_t idx = (uint32_t)((uint64_t)((int64_t)(int32_t)pid) % (uint64_t)count);
    uint64_t e = rd64(buckets + (uint64_t)idx * 8);
    for (int guard = 0; guard < 64 && MAX_PLAUSIBLE_PTR(e); ++guard) {
        uint16_t key = 0;
        memcpy(&key, (const void *)(e + 8), 2);
        if (key == (uint16_t)pid) {
            const uint64_t handle = rd64(e + 0x10);
            const uint64_t slot = rd64(g_base + OFF_CHAR_REG_SLOT);
            const uint64_t reg = MAX_PLAUSIBLE_PTR(slot) ? rd64(slot) : 0;
            if (g_cfg.char_probe >= 2 && g_cp_log[0] < 4) {
                ++g_cp_log[0];
                tlog("charprobe: a1=%#llx player=%#llx pid=%d mgr=%#llx count=%u buckets=%#llx idx=%u entry=%#llx key=%u handle=%#llx slot=%#llx reg=%#llx dry=%d",
                     (unsigned long long)a1, (unsigned long long)player, (int)pid, (unsigned long long)mgr, count,
                     (unsigned long long)buckets, idx, (unsigned long long)e, (unsigned)key,
                     (unsigned long long)handle, (unsigned long long)slot, (unsigned long long)reg, dry);
            }
            if (dry || !MAX_PLAUSIBLE_PTR(reg)) return 0;
            typedef uint64_t (*resolve_fn)(uint64_t, uint64_t);
            const uint64_t ch = ((resolve_fn)(g_base + OFF_RESOLVE_ENTITY))(reg, handle);
            /* v0.83: remember the controlled character's entity handle (for the current ctx player) so
             * player-owned camera objects can be told apart from enemy action cameras. */
            if (MAX_PLAUSIBLE_PTR(ch) && valid_entity_handle(handle)) g_last_char_handle = handle;
            if (g_cfg.char_probe >= 2 && g_cp_log[1] < 4) {
                ++g_cp_log[1];
                tlog("charprobe: resolved ch=%#llx ch[0xB8]=%#llx ch[0xD0]=%#llx", (unsigned long long)ch,
                     MAX_PLAUSIBLE_PTR(ch) ? (unsigned long long)rd64(ch + CH_STATUS_MGR) : 0ULL,
                     MAX_PLAUSIBLE_PTR(ch) ? (unsigned long long)rd64(ch + CH_CLOTH_VISUAL) : 0ULL);
            }
            return MAX_PLAUSIBLE_PTR(ch) ? ch : 0;
        }
        e = rd64(e);
    }
    if (g_cfg.char_probe >= 2 && g_cp_log[0] < 4) { ++g_cp_log[0]; tlog("charprobe: no entry for pid=%d (count=%u buckets=%#llx)", (int)pid, count, (unsigned long long)buckets); }
    return 0;
}

static int check_sneaking(uint64_t ch)
{
    if (!MAX_PLAUSIBLE_PTR(ch)) return 0;
    const uint64_t sm = rd64(ch + CH_STATUS_MGR);
    if (!MAX_PLAUSIBLE_PTR(sm)) return 0;
    const uint64_t offs[3] = {0x1E0ULL, 0x268ULL, 0x278ULL};
    for (int a = 0; a < 3; ++a) {
        const uint64_t arr = sm + offs[a];
        const uint64_t buf = rd64(arr);
        const uint32_t cap = rdu32(arr + 8);
        const uint32_t sz = rdu32(arr + 12);
        if (g_cfg.char_probe >= 2 && g_cp_log[3] < 12) { ++g_cp_log[3]; tlog("charprobe: sneak arr%d@%#llx buf=%#llx cap=%u sz=%u", a, (unsigned long long)arr, (unsigned long long)buf, cap, sz); }
        if (!MAX_PLAUSIBLE_PTR(buf) || sz == 0 || sz > 64 || cap < sz) continue;
        const uint32_t lim = sz < 32 ? sz : 32;
        for (uint32_t i = 0; i < lim; ++i) {
            const uint64_t obj = rd64(buf + (uint64_t)i * 8);
            if (!MAX_PLAUSIBLE_PTR(obj)) continue;
            const uint64_t vtbl = rd64(obj);
            if (vtbl < g_base + 0x6e54000ULL || vtbl >= g_base + OFF_EBOOT_END) continue; /* RELRO vtables only */
            /* PS5 status vtable: [0]=?, [1]=void method, [2]=constant status-type getter (mov eax, imm; ret) */
            const uint64_t fn = rd64(vtbl + 16);
            if (g_cfg.char_probe >= 2 && g_cp_log[4] < 24) { ++g_cp_log[4]; tlog("charprobe: status arr%d[%u] obj=%#llx vtbl=%#llx fn2=%#llx", a, i, (unsigned long long)obj, (unsigned long long)vtbl, (unsigned long long)fn); }
            if (fn < g_base || fn >= g_base + 0x6e52f3cULL) continue; /* text only */
            typedef uint32_t (*getid_fn)(uint64_t);
            const uint32_t id = ((getid_fn)fn)(obj);
            if (g_cfg.char_probe >= 2 && g_cp_log[5] < 24) { ++g_cp_log[5]; tlog("charprobe: status arr%d[%u] id=%u", a, i, id); }
            if (id == 8) return 1; /* StatusType::SNEAKING */
        }
    }
    return 0;
}

static float get_char_height(uint64_t ch, float *out_raw)
{
    if (out_raw) *out_raw = 0.f;
    if (!MAX_PLAUSIBLE_PTR(ch)) return 1.0f;
    const uint64_t cloth = rd64(ch + CH_CLOTH_VISUAL);
    if (!MAX_PLAUSIBLE_PTR(cloth)) return 1.0f;
    const float scaleY = rdf(cloth + 0x28);
    const float minY = rdf(cloth + 0x5C);
    const float maxY = rdf(cloth + 0x68);
    const float height = (maxY - minY) * (scaleY > 0.01f ? scaleY : 1.0f);
    if (g_cfg.char_probe >= 2 && g_cp_log[2] < 3) { ++g_cp_log[2]; tlog("charprobe: cloth=%#llx scaleY=%.4f minY=%.4f maxY=%.4f height=%.3f", (unsigned long long)cloth, scaleY, minY, maxY, height); }
    if (out_raw) *out_raw = height;
    return ttpc::RawHeightToRatio(height, ttpc::kBaselineHeightMeters);
}

/* upstream CloseViewFraming.cpp: sneak vertical offset + height-ratio curve (resample = min over 1 s) */
static void update_character_state(uint64_t a1, void *ctx, float dt)
{
    if (g_cfg.char_probe <= 0) { g_sneaking = 0; g_char = 0; return; }
    const uint64_t ch = get_current_character(a1, ctx, 0);
    if (!ch) { g_sneaking = 0; return; }
    if (ch != g_char) {
        if (g_char != 0) g_char_changed_pending = 1; /* real controlled-character switch (not first acquisition) */
        g_char = ch;
        g_height_resample_pending = 1;
        g_height_ratio_init = 0;
        g_height_raw_diff_frames = 0;
        g_height_raw_candidate = 0.f;
    }
    if (g_eff_beast != g_was_beast) { g_was_beast = g_eff_beast; g_height_resample_pending = 1; }
    if (g_eff_elemental != g_was_elemental) { g_was_elemental = g_eff_elemental; g_height_resample_pending = 1; }
    g_sneaking = check_sneaking(g_char);
    const float target_crouch = g_sneaking ? g_cfg.close_crouch_offset : 0.f;
    g_crouch_cur = ttpc::InterpTo(g_crouch_cur, target_crouch, dt, 4.0f);

    if (g_height_resample_pending && !g_eff_unstable) {
        g_height_resample_pending = 0;
        g_height_resample_timer = 1.0f;
        g_tracked_height = 0.f;
    } else if (g_height_resample_pending && g_tracked_height <= 0.f) {
        g_tracked_height = ttpc::kBaselineHeightMeters;
    }
    float raw = 0.f;
    (void)get_char_height(g_char, &raw);
    g_char_raw_height = raw;
    /* v0.76: consume status-driven immediate height target (e.g. WILDSHAPE_CAT_PLAYER) */
    if (g_height_force_target > 0.1f) {
        const float ft = g_height_force_target;
        g_height_force_target = 0.f;
        tlog("height: status target %.2f -> tracked %.2f (immediate form)", (double)g_tracked_height, (double)ft);
        g_tracked_height = ft;
        g_height_resample_timer = 0.f;
        g_height_resample_pending = 0;
        g_height_raw_diff_frames = 0;
        g_height_boost_until = now_sec() + 0.50;
        g_height_auto_cooldown_until = now_sec() + 1.5;
    }
    /* v0.76: raw cloth height changes on wildshape (2.10 -> 0.89 cat, -> 4.13 bear) without a character switch or
     * beast flag change. Use a stable-8-frames candidate + 1.2 s cooldown and set tracked height directly (smooth
     * InterpTo handles the transition) instead of the min-over-1s resample, which bounced during transform-out. */
    {
        const double hnow = now_sec();
        if (raw > 0.05f && g_tracked_height > 0.30f && hnow >= g_height_auto_cooldown_until &&
            (raw < g_tracked_height * 0.75f || raw > g_tracked_height * 1.25f) && fabsf(raw - g_tracked_height) > 0.30f) {
            if (g_height_raw_diff_frames > 0 && fabsf(raw - g_height_raw_candidate) < 0.15f) ++g_height_raw_diff_frames;
            else { g_height_raw_candidate = raw; g_height_raw_diff_frames = 1; }
            if (g_height_raw_diff_frames >= 8) {
                tlog("height: raw %.2f vs tracked %.2f -> smooth target (auto form change)", (double)raw, (double)g_tracked_height);
                g_tracked_height = raw;
                g_height_resample_timer = 0.f;
                g_height_resample_pending = 0;
                g_height_raw_diff_frames = 0;
                g_height_auto_cooldown_until = hnow + 1.2;
            }
        } else {
            g_height_raw_diff_frames = 0;
        }
    }
    if (g_height_resample_timer > 0.f && !g_eff_unstable) {
        g_height_resample_timer -= dt;
        if (raw > 0.f && (g_tracked_height <= 0.f || raw < g_tracked_height)) g_tracked_height = raw;
    }
    const float target_ratio = ttpc::ApplyHeightRatioCurve(ttpc::RawHeightToRatio(g_tracked_height, ttpc::kBaselineHeightMeters));
    if (!g_height_ratio_init) {
        g_height_ratio = target_ratio;
        g_height_ratio_init = 1;
    } else {
        const float hspeed = (now_sec() < g_height_boost_until) ? 12.0f : 4.0f;
        g_height_ratio = ttpc::InterpTo(g_height_ratio, target_ratio, dt, hspeed);
    }
}

/* --------------------------------------------------------------------------------------------- */
/* camera definitions: capture / restore / apply close-view framing                               */
/* --------------------------------------------------------------------------------------------- */
static void def_capture(uint64_t def, def_baseline *out)
{
    out->fovClose = rdf(def + DEF_FOV_CLOSE);
    out->fovFar = rdf(def + DEF_FOV_FAR);
    out->fovCloseAlt = rdf(def + DEF_FOV_CLOSE_ALT);
    out->fovFarAlt = rdf(def + DEF_FOV_FAR_ALT);
    out->tacticalFov = rdf(def + DEF_TACTICAL_FOV);
    out->horizOffsetMult = rdf(def + DEF_HORIZ_MULT);
    out->vertOffsetMult = rdf(def + DEF_VERT_MULT);
    out->minZoom = rdf(def + DEF_MIN_ZOOM);
    out->maxZoom = rdf(def + DEF_MAX_ZOOM);
    out->tactMinZoom = rdf(def + DEF_TACT_MIN_ZOOM);
    out->tactMaxZoom = rdf(def + DEF_TACT_MAX_ZOOM);
    out->altMinZoom = rdf(def + DEF_ALT_MIN_ZOOM);
    out->altMaxZoom = rdf(def + DEF_ALT_MAX_ZOOM);
    out->pitchAdjustSpeedA = rdf(def + DEF_PITCH_SPEED_A);
    out->pitchAdjustSpeedB = rdf(def + DEF_PITCH_SPEED_B);
    out->pitchAdjustSpeedC = rdf(def + DEF_PITCH_SPEED_C);
}

static void def_restore(uint64_t def, const def_baseline *in)
{
    wrf(def + DEF_FOV_CLOSE, in->fovClose);
    wrf(def + DEF_FOV_FAR, in->fovFar);
    wrf(def + DEF_FOV_CLOSE_ALT, in->fovCloseAlt);
    wrf(def + DEF_FOV_FAR_ALT, in->fovFarAlt);
    wrf(def + DEF_TACTICAL_FOV, in->tacticalFov);
    wrf(def + DEF_HORIZ_MULT, in->horizOffsetMult);
    wrf(def + DEF_VERT_MULT, in->vertOffsetMult);
    wrf(def + DEF_MIN_ZOOM, in->minZoom);
    wrf(def + DEF_MAX_ZOOM, in->maxZoom);
    wrf(def + DEF_TACT_MIN_ZOOM, in->tactMinZoom);
    wrf(def + DEF_TACT_MAX_ZOOM, in->tactMaxZoom);
    wrf(def + DEF_ALT_MIN_ZOOM, in->altMinZoom);
    wrf(def + DEF_ALT_MAX_ZOOM, in->altMaxZoom);
    wrf(def + DEF_PITCH_SPEED_A, in->pitchAdjustSpeedA);
    wrf(def + DEF_PITCH_SPEED_B, in->pitchAdjustSpeedB);
    wrf(def + DEF_PITCH_SPEED_C, in->pitchAdjustSpeedC);
}

static void capture_baselines(uint64_t singleton)
{
    if (g_base_defs.captured || !MAX_PLAUSIBLE_PTR(singleton)) return;
    def_capture(singleton + DEF_EXP, &g_base_defs.exp);
    def_capture(singleton + DEF_COMBAT, &g_base_defs.combat);
    def_capture(singleton + DEF_ALT, &g_base_defs.alt);
    def_capture(singleton + DEF_B3, &g_base_defs.b3);
    g_base_defs.captured = 1;
    tlog("baseline captured: exp fovClose=%.2f h=%.3f v=%.3f | combat fovClose=%.2f | alt fovClose=%.2f h=%.3f v=%.3f",
         g_base_defs.exp.fovClose, g_base_defs.exp.horizOffsetMult, g_base_defs.exp.vertOffsetMult,
         g_base_defs.combat.fovClose, g_base_defs.alt.fovClose, g_base_defs.alt.horizOffsetMult, g_base_defs.alt.vertOffsetMult);
}

static void restore_baselines(uint64_t singleton)
{
    if (!g_base_defs.captured || !MAX_PLAUSIBLE_PTR(singleton)) return;
    def_restore(singleton + DEF_EXP, &g_base_defs.exp);
    def_restore(singleton + DEF_COMBAT, &g_base_defs.combat);
    def_restore(singleton + DEF_ALT, &g_base_defs.alt);
    def_restore(singleton + DEF_B3, &g_base_defs.b3);
}

/* v0.53: upstream CameraSettingsApply.cpp zoom limit overrides (applied whenever the mod's settings are active,
 * i.e. also in far view like upstream SetCameraSettings; only restored while VanillaFarCamera is active).
 * Without these the native UpdateCamera clamps desiredZoom to exploration minZoom 3.50, so close_zoom 2.50
 * never took effect (camera sat 1 m farther than PC: clipZ/zA 3.50). Exploration/alt/b3: min 0.5, max 20,
 * tactical 10..50, alt controller 10..40. Combat: 1..15 with immersive mode (upstream kCombatOverrideZoom ||
 * ZoomToggleImmersiveMode; otherwise combat def stays at baseline). */
static void apply_zoom_limits(uint64_t singleton)
{
    if (!MAX_PLAUSIBLE_PTR(singleton)) return;
    const uint64_t exp_defs[3] = {singleton + DEF_EXP, singleton + DEF_ALT, singleton + DEF_B3};
    for (int i = 0; i < 3; ++i) {
        wrf(exp_defs[i] + DEF_MIN_ZOOM, 0.5f);
        wrf(exp_defs[i] + DEF_MAX_ZOOM, 20.f);
        wrf(exp_defs[i] + DEF_TACT_MIN_ZOOM, 10.f);
        wrf(exp_defs[i] + DEF_TACT_MAX_ZOOM, 50.f);
        wrf(exp_defs[i] + DEF_ALT_MIN_ZOOM, 10.f);
        wrf(exp_defs[i] + DEF_ALT_MAX_ZOOM, 40.f);
    }
    if (g_cfg.immersive_mode) {
        wrf(singleton + DEF_COMBAT + DEF_MIN_ZOOM, 1.f);
        wrf(singleton + DEF_COMBAT + DEF_MAX_ZOOM, 15.f);
        wrf(singleton + DEF_COMBAT + DEF_TACT_MIN_ZOOM, 10.f);
        wrf(singleton + DEF_COMBAT + DEF_TACT_MAX_ZOOM, 50.f);
        wrf(singleton + DEF_COMBAT + DEF_ALT_MIN_ZOOM, 10.f);
        wrf(singleton + DEF_COMBAT + DEF_ALT_MAX_ZOOM, 40.f);
    } else if (g_base_defs.captured) {
        wrf(singleton + DEF_COMBAT + DEF_MIN_ZOOM, g_base_defs.combat.minZoom);
        wrf(singleton + DEF_COMBAT + DEF_MAX_ZOOM, g_base_defs.combat.maxZoom);
    }
}

static void apply_close_view_defs(uint64_t singleton, uint32_t cam_flags)
{
    /* upstream CloseViewFraming.cpp lines 392-419 */
    const float base_fov = raw_combat_or_tb(cam_flags) ? g_cfg.combat_fov : g_cfg.close_fov;
    const float fov = base_fov + g_run_fov;
    const float planar_h = g_eff_planar_active ? g_eff_ph : 0.f;
    const float planar_v = g_eff_planar_active ? g_eff_pv : 0.f;
    const float beast_v = eff_beast_vert_push(g_eff_height_ratio);
    const float horiz = (g_cfg.close_horiz + g_run_horiz + planar_h) * (g_flip_horiz ? -1.f : 1.f);
    const float vert = (g_cfg.close_vert + g_crouch_cur + g_run_vert) * g_eff_height_ratio + beast_v + g_elemental_idle + planar_v;
    /* Far -> close: ease the shoulder/vertical framing offsets in with the zoom so the camera slides sideways to the
     * shoulder instead of snapping there on the first frame. Normal close view (and after the transition) uses 1. */
    const float enter_blend = g_cur->close_enter_zoom_active ? ttpc::Clamp(g_cur->close_enter_blend, 0.f, 1.f) : 1.f;
    uint64_t defs[4] = {singleton + DEF_EXP, singleton + DEF_COMBAT, singleton + DEF_ALT, singleton + DEF_B3};
    const def_baseline *far_bs[4] = {&g_base_defs.exp, &g_base_defs.combat, &g_base_defs.alt, &g_base_defs.b3};
    for (int i = 0; i < 4; ++i) {
        const float far_h = far_bs[i]->horizOffsetMult;
        const float far_v = far_bs[i]->vertOffsetMult;
        wrf(defs[i] + DEF_FOV_CLOSE, fov);
        wrf(defs[i] + DEF_HORIZ_MULT, far_h + (horiz - far_h) * enter_blend);
        wrf(defs[i] + DEF_VERT_MULT, far_v + (vert - far_v) * enter_blend);
    }
    apply_zoom_limits(singleton);
}

/* v0.53: upstream CloseViewFraming.cpp lines 420-447 (ApplyZoomToggleCameraOverrides non-close branch).
 * Restores the far-view camera definition defaults every frame (exploration fovClose 55 / horiz 0 / vert 0.8,
 * combat fovClose ZoomToggleCombatFOV), applies ZoomToggleFarFOV (55) to fovFar_88 (was loaded but never
 * written) and keeps the upstream zoom limits active outside close view. Running this every frame also gives
 * the far-view cast blend a clean baseline to interpolate from, like upstream. */
static void apply_far_view_defs(uint64_t singleton)
{
    if (!g_base_defs.captured || !MAX_PLAUSIBLE_PTR(singleton)) return;
    uint64_t defs[4] = {singleton + DEF_EXP, singleton + DEF_COMBAT, singleton + DEF_ALT, singleton + DEF_B3};
    const def_baseline *bs[4] = {&g_base_defs.exp, &g_base_defs.combat, &g_base_defs.alt, &g_base_defs.b3};
    for (int i = 0; i < 4; ++i) {
        wrf(defs[i] + DEF_FOV_CLOSE, i == 1 ? g_cfg.combat_fov : 55.f);
        wrf(defs[i] + DEF_FOV_FAR, g_cfg.far_fov);
        wrf(defs[i] + DEF_FOV_CLOSE_ALT, bs[i]->fovCloseAlt);
        wrf(defs[i] + DEF_FOV_FAR_ALT, bs[i]->fovFarAlt);
        wrf(defs[i] + DEF_TACTICAL_FOV, bs[i]->tacticalFov);
        wrf(defs[i] + DEF_HORIZ_MULT, bs[i]->horizOffsetMult);
        wrf(defs[i] + DEF_VERT_MULT, bs[i]->vertOffsetMult);
        wrf(defs[i] + DEF_MIN_ZOOM, bs[i]->minZoom);
        wrf(defs[i] + DEF_MAX_ZOOM, bs[i]->maxZoom);
        wrf(defs[i] + DEF_TACT_MIN_ZOOM, bs[i]->tactMinZoom);
        wrf(defs[i] + DEF_TACT_MAX_ZOOM, bs[i]->tactMaxZoom);
        wrf(defs[i] + DEF_ALT_MIN_ZOOM, bs[i]->altMinZoom);
        wrf(defs[i] + DEF_ALT_MAX_ZOOM, bs[i]->altMaxZoom);
    }
    apply_zoom_limits(singleton);
}

/* --------------------------------------------------------------------------------------------- */
/* UpdateCamera wrapper: pre -> original -> post                                                  */
/* --------------------------------------------------------------------------------------------- */
static void reset_filters(void)
{
    g_euro_x.Reset();
    g_euro_y.Reset();
    g_euro_z.Reset();
    g_have_time = 0;
    g_in_glide = 0;
    g_char_changed_pending = 0;
    g_last_debug_glide_t = 0.0;
}

static double now_sec(void)
{
    struct timespec ts;
    if (clock_gettime(CLOCK_MONOTONIC, &ts) != 0) return 0.0;
    return (double)ts.tv_sec + (double)ts.tv_nsec * 1e-9;
}

static float pre_dt_update(void)
{
    const double now = now_sec();
    if (g_pre_last_t > 0.0 && now > g_pre_last_t) {
        const double raw = now - g_pre_last_t;
        if (raw > 0.0005 && raw < 0.2) g_pre_dt = (float)raw;
        else g_pre_dt = 1.f / 60.f;
    }
    g_pre_last_t = now;
    return g_pre_dt;
}

static void set_pitch_target_t(float target, float speed)
{
    g_pitch_target = target;
    g_pitch_has_target = 1;
    g_pitch_trans_speed = speed;
}

/* upstream ActionModeSuspend.cpp / CharacterStateProbes.cpp: input controller + task checks */
static uint64_t valid_deref(uint64_t p)
{
    if (p < 0x10000000ULL || p > 0x7FFF00000000ULL || (p & 7)) return 0;
    return p;
}
static uint64_t char_input_controller(uint64_t ch)
{
    if (!MAX_PLAUSIBLE_PTR(ch)) return 0;
    return valid_deref(rd64(ch + 0xA0));
}
static int task_targeting(uint64_t t)
{
    if (!valid_deref(t)) return 0;
    const uint32_t ti = rdu32(t + 0x4C), tt = rdu32(t + 0x80);
    return tt == 4 || tt == 5 || tt == 6 || ti == 4 || ti == 5 || ti == 6;
}
static int task_move_order(uint64_t t)
{
    if (!valid_deref(t)) return 0;
    const uint32_t ti = rdu32(t + 0x4C), tt = rdu32(t + 0x80);
    return tt == 0 || tt == 3 || ti == 0 || ti == 3;
}
static int task_item_hover(uint64_t t)
{
    if (!valid_deref(t)) return 0;
    const uint32_t ti = rdu32(t + 0x4C), tt = rdu32(t + 0x80);
    return tt == 7 || tt == 20 || ti == 7 || ti == 20;
}
static int task_has(uint64_t t)
{
    if (!valid_deref(t)) return 0;
    volatile uint32_t probe = rdu32(t + 0x80);
    (void)probe;
    return 1;
}

static void set_action_suspend(uint64_t cam, uint32_t flags, int suspend)
{
    if (g_action_suspend == suspend) return;
    g_action_suspend = suspend;
    tlog("actionModeSuspend -> %d (flags=%#x selector=%d l3sel=%d)", suspend, flags, g_selector_active, g_l3_selector_active);
    if (g_cfg.immersive_mode) return;
    const int in_native = is_combat_tb_tactical(flags);
    if (g_active && MAX_PLAUSIBLE_PTR(cam) && !in_native) {
        wrf(cam + CAM_DESIRED_ZOOM, suspend ? 7.0f : g_cfg.close_zoom); /* kZoomToggleActionZoomValue = 7.0 */
    }
}

static void action_probe(uint64_t cam, uint32_t flags, uint64_t ch, uint64_t ic, int action, int gt)
{
    (void)cam;
    static int last_state = -1;
    if (!ic) {
        if (last_state != 0) {
            last_state = 0;
            const uint64_t raw = MAX_PLAUSIBLE_PTR(ch) ? rd64(ch + 0xA0) : 0;
            tlog("actionprobe: ch=%#llx ch[0xA0]=%#llx (not a valid inputController pointer)", (unsigned long long)ch, (unsigned long long)raw);
        }
        return;
    }
    const uint64_t t50 = rd64(ic + 0x50), t58 = rd64(ic + 0x58);
    const uint32_t t50_4c = valid_deref(t50) ? rdu32(t50 + 0x4C) : 0, t50_80 = valid_deref(t50) ? rdu32(t50 + 0x80) : 0;
    const uint32_t t58_4c = valid_deref(t58) ? rdu32(t58 + 0x4C) : 0, t58_80 = valid_deref(t58) ? rdu32(t58 + 0x80) : 0;
    const uint32_t b0 = rdu32(ic), b4 = rdu32(ic + 4), b8 = rdu32(ic + 8), b18 = rdu32(ic + 0x18), b1c = rdu32(ic + 0x1C), b20 = rdu32(ic + 0x20), b24 = rdu32(ic + 0x24);
    const int st = (int)(b20 & 0xFF) | (action << 8) | (gt << 9) | ((int)(t58_80 & 0xFF) << 10) | ((int)(t50_80 & 0xFF) << 18);
    if (st != last_state || (g_calls % 600) == 0) {
        last_state = st;
        tlog("actionprobe: ic=%#llx +00=%#x +04=%#x +08=%#x +18=%#x +1c=%#x +20=%#x +24=%#x t50=%#llx(4c=%u 80=%u) t58=%#llx(4c=%u 80=%u) action=%d gt=%d flags=%#x",
             (unsigned long long)ic, b0, b4, b8, b18, b1c, b20, b24,
             (unsigned long long)t50, t50_4c, t50_80, (unsigned long long)t58, t58_4c, t58_80, action, gt, flags);
    }
}

/* upstream CameraController::UpdateActionModeSuspend */
static void update_action_mode(uint64_t cam, int cam_ok, uint32_t flags, float dt)
{
    if (!g_active || !cam_ok) {
        g_selector_active = 0; g_selector_cooldown = 0.f; g_suspend_cooldown = 0.f;
        g_genuinely_targeting = 0; g_genuinely_targeting_cooldown = 0.f;
        if (g_action_suspend) { g_action_suspend = 0; tlog("actionModeSuspend cleared (close view off)"); }
        g_prev_exploration_selector_mode = 0; g_exploration_selector_pitch_init = 0;
        g_selector_mode = 0; g_selector_reliable = 0;
        g_native_selector = 0;
        return;
    }
    g_native_selector = 0;
    const int raw_combat = (flags & 1u) != 0;
    const int tactical = (flags & 4u) != 0;
    const int ftb = g_eff_ftb;
    const uint64_t ch = (g_cfg.char_probe > 0) ? g_char : 0;
    const uint64_t ic = char_input_controller(ch);
    const uint64_t preview = ic ? valid_deref(rd64(ic + 0x58)) : 0;
    int action = 0;
    if (tactical) action = 1;
    else if (ic) {
        const int selector_bool = (rdu32(ic + 0x20) & 0xFF) != 0;
        g_native_selector = selector_bool;
        if (selector_bool) action = 1;
        int found = task_targeting(preview);
        if (found && !raw_combat) { int sm = 0, ia = 1, et = 0; found = find_snapshot_for_player(&sm, &ia, &et) && sm; }
        if (!found && (raw_combat || ftb) && task_has(preview)) found = 1;
        if (found) action = 1;
    }
    {
        const uint64_t singleton = g_singleton_slot ? rd64(g_singleton_slot) : 0;
        if (MAX_PLAUSIBLE_PTR(singleton) && (rdu32(singleton + 0x13D2ULL) & 0xFF) != 0) action = 1; /* cameraBool */
    }
    {
        const int l3 = (g_pad_buttons & 0x2) != 0;
        const int circle = (g_pad_buttons & 0x2000) != 0;
        const float trig = ((float)g_pad_l2 - (float)g_pad_r2) / 255.f;
        if (l3) {
            if (!g_was_l3_pressed) g_l3_used_for_zoom = 0;
            else if (fabsf(trig) > 0.3f) g_l3_used_for_zoom = 1;
        }
        if (!l3 && g_was_l3_pressed && !g_l3_used_for_zoom) {
            g_l3_selector_active = !g_l3_selector_active;
            tlog("L3 tap: l3SelectorActive -> %d", g_l3_selector_active);
        }
        g_was_l3_pressed = l3;
        if (circle && !g_was_circle_pressed && g_l3_selector_active) {
            g_l3_selector_active = 0;
            tlog("circle: l3SelectorActive -> 0");
        }
        g_was_circle_pressed = circle;
        if (g_l3_selector_active) action = 1;
    }
    if (action) { g_selector_cooldown = 0.15f; g_selector_active = 1; }
    else if (g_selector_cooldown > 0.f) { g_selector_cooldown -= dt; g_selector_active = 1; }
    else g_selector_active = 0;

    int gt = 0;
    if (tactical) gt = 1;
    else if (ic) {
        int hit = task_targeting(preview);
        const int raw_c = raw_combat || ftb;
        if (hit && !raw_combat) { int sm = 0, ia = 1, et = 0; hit = find_snapshot_for_player(&sm, &ia, &et) && sm; }
        const int move_hit = raw_c && task_move_order(preview);
        const int item_hit = raw_c && task_item_hover(preview);
        gt = hit || move_hit || item_hit;
        if (raw_c && !gt) { int sm = 0, ia = 1, et = 0; find_snapshot_for_player(&sm, &ia, &et); gt = ia; }
    }
    if (gt) { g_genuinely_targeting_cooldown = 0.5f; g_genuinely_targeting = 1; }
    else if (g_genuinely_targeting_cooldown > 0.f) { g_genuinely_targeting_cooldown -= dt; g_genuinely_targeting = 1; }
    else g_genuinely_targeting = 0;

    if (g_cfg.action_probe > 0) action_probe(cam, flags, ch, ic, action, gt);

    if (!ch) { set_action_suspend(cam, flags, 0); g_genuinely_targeting = 0; return; }

    if (action) { g_suspend_cooldown = 0.15f; set_action_suspend(cam, flags, 1); }
    else if (g_suspend_cooldown > 0.f) { g_suspend_cooldown -= dt; set_action_suspend(cam, flags, 1); }
    else set_action_suspend(cam, flags, 0);
}

/* --------------------------------------------------------------------------------------------- */
/* v0.63: targeted ScriptExtender bridge - Stage 2 (BootstrapClient.lua recenter/focus tracking)  */
/*                                                                                               */
/* The PS5 camera object (ctx+0x30) is the ecl::GameCameraBehavior ECS component (0x258 bytes):  */
/*   +0x00 Trigger EntityHandle, +0x08 Target EntityHandle, +0x24 TargetDestination,             */
/*   +0x48 TargetCurrent, +0x130 Array<EntityHandle> Targets (ptr/cap@0x138/count@0x13C),        */
/*   +0x144 PlayerInControl, +0x14C SelectMode, +0x14D WasInSelectMode.                          */
/* EntityWorld = [EoCClient]+0x1A0, EoCClient = [0x899b418]; TransformComponent = static type     */
/* word 0x89b4050, fetched via storage [EntityWorld+0x2e8] and 0x6c05450(storage, handle, type).  */
/* Its Transform.Translate is at component+0x10 (bg3se Transform = quat16 + vec3 translate + vec3).*/
/* Mirrors BootstrapClient.lua: recenter on SelectMode exit (500 ms), combat action-phase/input-  */
/* lock recenter windows (500 ms/3 s), TargetHasDrifted (0.3 m), DoRecenter (Trigger pos + 0.75 m,*/
/* PlayerInControl=false), focus tracking Targets[1] = Target or Trigger while SelectMode/focus.   */
/* --------------------------------------------------------------------------------------------- */
static uint64_t bridge_entity_world(void)
{
    if (!g_base) return 0;
    /* same world the character resolver 0x1218ab0 uses: [g_base+0x8a6f0d0] -> world pointer */
    const uint64_t slot = rd64(g_base + OFF_CHAR_REG_SLOT);
    if (MAX_PLAUSIBLE_PTR(slot)) {
        const uint64_t w = rd64(slot);
        if (MAX_PLAUSIBLE_PTR(w)) return w;
    }
    const uint64_t eoc = rd64(g_base + 0x899B418ULL);
    if (!MAX_PLAUSIBLE_PTR(eoc)) return 0;
    const uint64_t w = rd64(eoc + 0x1A0ULL);
    return MAX_PLAUSIBLE_PTR(w) ? w : 0;
}

static uint64_t bridge_other_world(void)
{
    if (!g_base) return 0;
    const uint64_t eoc = rd64(g_base + 0x899B418ULL);
    if (!MAX_PLAUSIBLE_PTR(eoc)) return 0;
    const uint64_t w = rd64(eoc + 0x1A0ULL);
    return MAX_PLAUSIBLE_PTR(w) ? w : 0;
}
/* v0.70: committed component-slot presence on an entity. Resolves the EntityStorageData for the handle
 * (same table as 0x1218ab0) and tests the ComponentsInClass bitset (EntityStorageData+0 = 0x880 bits). */
static uint64_t bridge_entity_storage(uint64_t handle)
{
    if (!valid_entity_handle(handle) || !g_base) return 0;
    const uint64_t world = bridge_entity_world();
    if (!world) return 0;
    const uint64_t table = rd64(world + 0x210ULL);
    if (!MAX_PLAUSIBLE_PTR(table)) return 0;
    const uint32_t hi = (uint32_t)(handle >> 0x36);
    if (hi > 0x40) return 0;
    const uint64_t ent = table + (uint64_t)hi * 16ULL;
    const int32_t count = (int32_t)rdu32(ent + 0x5CULL);
    if (count <= (int32_t)(uint32_t)handle) return 0;
    const uint8_t shift = rd8(ent + 0x58ULL);
    if (shift >= 32) return 0;
    const uint64_t pages = rd64(ent + 0x50ULL);
    if (!MAX_PLAUSIBLE_PTR(pages)) return 0;
    const uint32_t low = (uint32_t)handle;
    const uint64_t page = rd64(pages + (uint64_t)(low >> shift) * 8ULL);
    if (!MAX_PLAUSIBLE_PTR(page)) return 0;
    const uint32_t slot = low & ((1u << shift) - 1u);
    const uint64_t rec = page + (uint64_t)slot * 8ULL;
    const uint32_t tag = (uint32_t)((handle >> 32) & 0x3FFFFFULL);
    if (rdu32(rec) != tag) return 0;
    const uint16_t sidx = rdu16(rec + 4ULL);
    const uint64_t arr = rd64(table);
    if (!MAX_PLAUSIBLE_PTR(arr)) return 0;
    const uint64_t storage = rd64(arr + (uint64_t)sidx * 8ULL);
    return MAX_PLAUSIBLE_PTR(storage) ? storage : 0;
}

static int bridge_entity_has_component(uint64_t handle, uint32_t type_word)
{
    const uint32_t t = type_word & 0x7FFFu;
    if (t == 0 || t == 0x7FFFu) return 0;
    const uint64_t storage = bridge_entity_storage(handle);
    if (!storage) return 0;
    const uint64_t word = rd64(storage + (uint64_t)(t >> 6) * 8ULL);
    return (int)((word >> (t & 63u)) & 1ULL);
}

/* v0.71: read a committed component by type word. Mirrors the native template getter at 0x6c01380:
 *   1) resolve the entity's dense index from storage+0x1c0 (handle hash: buckets/next/handles/packed at +0x1c0..+0x1f0)
 *      -> packed component index = dword[storage+0x1f0 + dense_index*4] (low16 = pool slot, high16 = element in chunk)
 *   2) resolve type_word in the component hash at storage+0x180 (buckets/next/keys(u16)/block-byte at +0x180..+0x1b0)
 *   3) pool = [storage+0x138 + low16*8]; block record = pool + block_byte*16; data = [record] + high16*comp_size
 * Returns 0 when absent/invalid (same committed-only semantics as the native getter without the immediate cache). */
static uint64_t bridge_entity_component_ptr(uint64_t handle, uint32_t type_word, uint32_t comp_size)
{
    const uint32_t t = type_word & 0x7FFFu;
    g_cdbg_stage = 1; g_cdbg_storage = 0; g_cdbg_hcount = 0; g_cdbg_ent0 = -1; g_cdbg_dense = -1; g_cdbg_packed = 0;
    g_cdbg_low = 0; g_cdbg_high = 0; g_cdbg_tcount = 0; g_cdbg_te = -1; g_cdbg_block = 0;
    g_cdbg_hbuckets = 0; g_cdbg_hhandles = 0; g_cdbg_hpacked = 0; g_cdbg_tbuckets = 0; g_cdbg_tkeys = 0; g_cdbg_pools = 0; g_cdbg_pool = 0; g_cdbg_base = 0;
    if (t == 0 || t == 0x7FFFu || comp_size == 0) return 0;
    if (!valid_entity_handle(handle) || !g_base) return 0;
    const uint64_t storage = bridge_entity_storage(handle);
    g_cdbg_storage = storage;
    if (!storage) return 0;
    g_cdbg_stage = 2;
    /* entity handle -> dense index */
    const int32_t hcount = (int32_t)rdu32(storage + 0x1C8ULL);
    g_cdbg_hcount = hcount;
    if (hcount <= 0 || hcount > 0x100000) return 0;
    const uint64_t hbuckets = rd64(storage + 0x1C0ULL);
    g_cdbg_hbuckets = hbuckets;
    if (!MAX_PLAUSIBLE_PTR(hbuckets)) return 0;
    g_cdbg_stage = 3;
    int32_t ent = (int32_t)rdu32(hbuckets + (handle % (uint64_t)hcount) * 4ULL);
    g_cdbg_ent0 = ent;
    if (ent < 0) return 0;
    const uint64_t hnext = rd64(storage + 0x1D0ULL);
    const uint64_t hhandles = rd64(storage + 0x1E0ULL);
    const uint64_t hpacked = rd64(storage + 0x1F0ULL);
    g_cdbg_hhandles = hhandles; g_cdbg_hpacked = hpacked;
    if (!MAX_PLAUSIBLE_PTR(hnext) || !MAX_PLAUSIBLE_PTR(hhandles) || !MAX_PLAUSIBLE_PTR(hpacked)) return 0;
    g_cdbg_stage = 4;
    int32_t dense = -1;
    for (int guard = 0; guard < 0x100000; ++guard) {
        if (rd64(hhandles + (uint64_t)ent * 8ULL) == handle) { dense = ent; break; }
        ent = (int32_t)rdu32(hnext + (uint64_t)ent * 4ULL);
        if (ent < 0) break;
    }
    g_cdbg_dense = dense;
    if (dense < 0) return 0;
    g_cdbg_stage = 5;
    const uint32_t packed = rdu32(hpacked + (uint64_t)dense * 4ULL);
    g_cdbg_packed = packed;
    const uint16_t low = (uint16_t)(packed & 0xFFFFu);
    const uint16_t high = (uint16_t)(packed >> 16);
    g_cdbg_low = low; g_cdbg_high = high;
    /* component type word -> sparse entry */
    const int32_t tcount = (int32_t)rdu32(storage + 0x188ULL);
    g_cdbg_tcount = tcount;
    if (tcount <= 0 || tcount > 0x100000) return 0;
    const uint64_t tbuckets = rd64(storage + 0x180ULL);
    g_cdbg_tbuckets = tbuckets;
    if (!MAX_PLAUSIBLE_PTR(tbuckets)) return 0;
    g_cdbg_stage = 6;
    const uint32_t hash = (t << 16) | t;
    int32_t te = (int32_t)rdu32(tbuckets + (uint64_t)(hash % (uint32_t)tcount) * 4ULL);
    g_cdbg_te = te;
    if (te < 0) return 0;
    const uint64_t tnext = rd64(storage + 0x190ULL);
    const uint64_t tkeys = rd64(storage + 0x1A0ULL);
    g_cdbg_tkeys = tkeys;
    if (!MAX_PLAUSIBLE_PTR(tnext) || !MAX_PLAUSIBLE_PTR(tkeys)) return 0;
    g_cdbg_stage = 7;
    for (int guard = 0; guard < 0x100000; ++guard) {
        if ((uint32_t)rdu16(tkeys + (uint64_t)te * 2ULL) == t) break;
        te = (int32_t)rdu32(tnext + (uint64_t)te * 4ULL);
        if (te < 0) return 0;
    }
    if (te < 0) return 0;
    const uint64_t bytes = rd64(storage + 0x1B0ULL);
    const uint64_t pools = rd64(storage + 0x138ULL);
    g_cdbg_pools = pools;
    if (!MAX_PLAUSIBLE_PTR(bytes) || !MAX_PLAUSIBLE_PTR(pools)) return 0;
    g_cdbg_stage = 8;
    const uint8_t block = rd8(bytes + (uint64_t)te);
    g_cdbg_block = block;
    const uint64_t pool = rd64(pools + (uint64_t)low * 8ULL);
    g_cdbg_pool = pool;
    if (!MAX_PLAUSIBLE_PTR(pool)) return 0;
    g_cdbg_stage = 9;
    const uint64_t base = rd64(pool + (uint64_t)block * 16ULL);
    g_cdbg_base = base;
    if (!MAX_PLAUSIBLE_PTR(base)) return 0;
    g_cdbg_stage = 10;
    const uint64_t ptr = base + (uint64_t)high * (uint64_t)comp_size;
    if (!MAX_PLAUSIBLE_PTR(ptr)) return 0;
    g_cdbg_stage = 99;
    return ptr;
}

/* eoc::RaceComponent type word resolved statically:
 * 0x89cf5b8 is the word global initialised by the descriptor registration function at 0x118dee0, whose slow
 * path registers ls::GetTypeName<eoc::RaceComponent>() ("0x8096744"). Struct layout (bg3se Data.h): Guid Race
 * at +0x00 (16 bytes, Microsoft mixed-endian; Guid::ToString prints p[3..0]-p[5..4]-p[7..6]-p[9..8]-p[11,10,13,12,15,14]). */
#define TTPC_RACE_TYPE_WORD_ADDR 0x89CF5B8ULL
#define TTPC_GUID_BEAST_0 0x4C2C1F5C27A5799EULL
#define TTPC_GUID_BEAST_1 0xA64E0276FE1C9ADFULL
#define TTPC_GUID_ELEMENTAL_0 0x4DF97D7E24DFAB7BULL
#define TTPC_GUID_ELEMENTAL_1 0x8980B4EF7212AA23ULL

/* v0.73: resolve a 32-bit ls::FixedString index via the PS5 GlobalStringTable.
 * Statically derived from FixedString::DecRef (0x6d5a3e0) + CreateFromString (0x6d59e90):
 *   base = [0x8bf00a8]; subtable stride 0x1000; EntrySize=[sub+0x1088]; Buckets=[sub+0x1140];
 *   id: bits 0..3 subtable, bits 4..19 bucket, bits 20..31 entry; header {hash,refcount,length,id,next};
 *   string bytes at header+0x18. Read-only. */
static int bridge_fixedstring_text(uint32_t id, char* out, int cap)
{
    if (!out || cap <= 0) return 0;
    out[0] = 0;
    if (id == 0xFFFFFFFFu || !g_base) return 0;
    const uint64_t base = rd64(g_base + 0x8BF00A8ULL);
    if (!MAX_PLAUSIBLE_PTR(base)) return 0;
    const uint32_t subidx = id & 0xFu;
    if (subidx >= 11) return 0;
    const uint64_t sub = base + (uint64_t)subidx * 0x1000ULL;
    const uint64_t entry_size = rd64(sub + 0x1088ULL);
    const uint32_t entries_per_bucket = rdu32(sub + 0x1090ULL);
    const uint32_t num_buckets = rdu32(sub + 0x10C0ULL);
    const uint64_t buckets = rd64(sub + 0x1140ULL);
    if (entry_size < 0x19ULL || entry_size > 0x1000ULL || !MAX_PLAUSIBLE_PTR(buckets)) return 0;
    const uint32_t bucket = (id >> 4) & 0xFFFFu;
    const uint32_t entry = id >> 20;
    /* v0.77: validate bucket/entry against SubTable NumBuckets (+0x10C0) / EntriesPerBucket (+0x1090); scanning
     * arbitrary dwords in v0.76 produced an out-of-range bucket -> bogus bucket_base 0x800000000 -> SIGSEGV. */
    if (num_buckets == 0 || bucket >= num_buckets) return 0;
    if (entries_per_bucket == 0 || entry >= entries_per_bucket) return 0;
    const uint64_t bucket_base = rd64(buckets + (uint64_t)bucket * 8ULL);
    if (!MAX_PLAUSIBLE_PTR(bucket_base)) return 0;
    const uint64_t hdr = bucket_base + (uint64_t)entry * entry_size;
    if (!MAX_PLAUSIBLE_PTR(hdr)) return 0;
    const uint32_t len = rdu32(hdr + 8ULL);
    if (len == 0 || len > 127) return 0;
    const char* src = (const char*)(hdr + 0x18ULL);
    int n = (int)len < cap - 1 ? (int)len : cap - 1;
    memcpy(out, src, (size_t)n);
    out[n] = 0;
    return n;
}

/* Upstream BootstrapServer.lua WILDSHAPE_SIZE_PUSH + UNSTABLE_BOUNDS_STATUS_IDS. */
struct ttpc_wildshape_push { const char* key; float zoom; float vert; };
static const ttpc_wildshape_push g_wildshape_push[] = {
    { "WILDSHAPE_CAT_PLAYER", 0.20f, 0.04f },
    { "WILDSHAPE_MYRMIDON_AIR_PLAYER", 0.70f, 0.07f },
    { "WILDSHAPE_MYRMIDON_EARTH_PLAYER", 0.70f, 0.07f },
    { "WILDSHAPE_MYRMIDON_FIRE_PLAYER", 0.70f, 0.07f },
    { "WILDSHAPE_MYRMIDON_WATER_PLAYER", 0.70f, 0.07f },
    { "WILDSHAPE_RAVEN_PLAYER", 1.00f, 0.10f },
    { "WILDSHAPE_SABERTOOTH_TIGER_PLAYER", 1.00f, 0.10f },
    { "WILDSHAPE_PANTHER_PLAYER", 1.00f, 0.10f },
    { "WILDSHAPE_DILOPHOSAURUS_PLAYER", 1.30f, 0.00f },
    { "WILDSHAPE_BADGER_PLAYER", 1.50f, 0.00f },
    { "WILDSHAPE_WOLF_DIRE_PLAYER", 2.00f, 0.00f },
    { "WILDSHAPE_BEAR_POLAR_PLAYER", 2.00f, 0.00f },
    { "WILDSHAPE_DEEP_ROTHE_PLAYER", 2.50f, 0.00f },
    { "WILDSHAPE_SPIDER_GIANT_PLAYER", 3.20f, 0.00f },
    { "WILDSHAPE_OWLBEAR_PLAYER", 4.00f, 0.40f },
};
/* v0.79: approximate raw cloth height (metres) per wildshape form for immediate entry framing before the game's
 * cloth bounds refresh. Values follow the form's model size; cat 0.90 and bear/owlbear 4.1 are observed live.
 * If the actual raw height later differs >25%, the normal stable-raw detector refines it automatically. */
struct ttpc_wild_height { const char* key; float raw_h; };
static const ttpc_wild_height g_wildshape_height[] = {
    { "WILDSHAPE_CAT_PLAYER", 0.90f },
    { "WILDSHAPE_BADGER_PLAYER", 0.55f },
    { "WILDSHAPE_RAVEN_PLAYER", 0.45f },
    { "WILDSHAPE_PANTHER_PLAYER", 0.90f },
    { "WILDSHAPE_SPIDER_GIANT_PLAYER", 1.57f },
    { "WILDSHAPE_WOLF_DIRE_PLAYER", 1.45f },
    { "WILDSHAPE_SABERTOOTH_TIGER_PLAYER", 1.65f },
    { "WILDSHAPE_DILOPHOSAURUS_PLAYER", 1.90f },
    { "WILDSHAPE_DEEP_ROTHE_PLAYER", 1.95f },
    { "WILDSHAPE_BEAR_POLAR_PLAYER", 4.10f },
    { "WILDSHAPE_OWLBEAR_PLAYER", 4.13f },
    { "WILDSHAPE_MYRMIDON_AIR_PLAYER", 2.50f },
    { "WILDSHAPE_MYRMIDON_EARTH_PLAYER", 2.50f },
    { "WILDSHAPE_MYRMIDON_FIRE_PLAYER", 2.50f },
    { "WILDSHAPE_MYRMIDON_WATER_PLAYER", 2.50f },
};
#define TTPC_STATUS_TYPE_WORD_ADDR 0x89D12F8ULL

static void update_live_statuses(uint64_t trig)
{
    if (!g_cfg.auto_forms) { g_live_wild = 0; g_live_unstable = 0; g_live_wild_zoom = 0.f; g_live_wild_vert = 0.f; return; }
    const uint32_t w_status = rdu32(g_base + TTPC_STATUS_TYPE_WORD_ADDR) & 0x7FFFu;
    uint64_t comp = 0;
    uint32_t values_size = 0, keys_size = 0;
    uint64_t values_ptr = 0;
    char names[16][96];
    memset(names, 0, sizeof(names));
    int n_names = 0;
    if (w_status != 0 && w_status != 0x7FFFu) comp = bridge_entity_component_ptr(trig, w_status, 0x40);
    if (comp) {
        keys_size = rdu32(comp + 0x2CULL);
        values_ptr = rd64(comp + 0x30ULL);
        values_size = rdu32(comp + 0x38ULL);
        if (values_size > 0 && values_size <= 64 && MAX_PLAUSIBLE_PTR(values_ptr)) {
            for (uint32_t i = 0; i < values_size && i < 16; ++i) {
                const uint32_t id = rdu32(values_ptr + (uint64_t)i * 4ULL);
                if (bridge_fixedstring_text(id, names[n_names], (int)sizeof(names[0])) > 0) ++n_names;
            }
        }
    }
    int wild = 0, unst = 0; float wz = 0.f, wv = 0.f;
    char wild_name[96]; wild_name[0] = 0;
    for (int i = 0; i < n_names; ++i) {
        if (!wild) {
            for (size_t k = 0; k < sizeof(g_wildshape_push) / sizeof(g_wildshape_push[0]); ++k) {
                const size_t kl = strlen(g_wildshape_push[k].key);
                if (strncmp(names[i], g_wildshape_push[k].key, kl) == 0) {
                    wild = 1; wz = g_wildshape_push[k].zoom; wv = g_wildshape_push[k].vert;
                    strncpy(wild_name, names[i], sizeof(wild_name) - 1); wild_name[sizeof(wild_name) - 1] = 0;
                    break;
                }
            }
        }
        if (strcmp(names[i], "COL_RESONANCESTONE_BUFF") == 0) unst = 1;
    }
    if (g_auto_status_probe_log < 4) {
        ++g_auto_status_probe_log;
        tlog("autoStatus probe: trig=%#llx status_type=%u comp=%#llx keys_size=%u values_size=%u values_ptr=%#llx resolved=%d first=[%s][%s][%s][%s]",
             (unsigned long long)trig, w_status, (unsigned long long)comp, keys_size, values_size,
             (unsigned long long)values_ptr, n_names,
             n_names > 0 ? names[0] : "", n_names > 1 ? names[1] : "", n_names > 2 ? names[2] : "", n_names > 3 ? names[3] : "");
    }
    /* v0.78: comp==0 means this client component is absent; leave g_live_wild/unstable to the client status-object
     * scanner. Writing 0 here every frame ping-ponged against update_live_client_statuses (0->1->0 each poll,
     * re-applying cat zoom +0.20 every other status sample -> dz 2.50/2.70 and trackH 0.90/0.92 jitter). */
    if (!comp) return;
    if (wild != (int)g_live_wild || unst != (int)g_live_unstable) {
        tlog("auto status: wildshape %d -> %d (%s zoom=%.2f vert=%.2f), unstable %d -> %d (statuses=%d)",
             (int)g_live_wild, wild, wild_name[0] ? wild_name : "-", (double)wz, (double)wv,
             (int)g_live_unstable, unst, n_names);
        g_live_wild = wild; g_live_unstable = unst; g_live_wild_zoom = wz; g_live_wild_vert = wv;
    } else if (wild) { g_live_wild_zoom = wz; g_live_wild_vert = wv; }
}

/* v0.76: client status objects on ecl::Character (g_char + CH_STATUS_MGR, arrays at 0x1E0/0x268/0x278 the sneak
 * check already walks). Each status object has a RELRO vtable and (per bg3se Status) a FixedString StatusId field;
 * scan dwords in the first 0x100 bytes, resolve valid FixedStrings and look for WILDSHAPE_* / unstable names. */
static void update_live_client_statuses(void)
{
    if (!g_cfg.auto_forms) return;
    static uint64_t last_call = 0;
    if (g_calls - last_call < 15) return; /* ~4 Hz */
    last_call = g_calls;
    if (!MAX_PLAUSIBLE_PTR(g_char)) return;
    const uint64_t sm = rd64(g_char + CH_STATUS_MGR);
    if (!MAX_PLAUSIBLE_PTR(sm)) return;
    const uint64_t offs[3] = { 0x1E0ULL, 0x268ULL, 0x278ULL };
    char names[16][96]; int n_names = 0; int n_objs = 0;
    memset(names, 0, sizeof(names));
    for (int a = 0; a < 3; ++a) {
        const uint64_t arr = sm + offs[a];
        const uint64_t buf = rd64(arr);
        const uint32_t cap = rdu32(arr + 8);
        const uint32_t sz = rdu32(arr + 12);
        if (!MAX_PLAUSIBLE_PTR(buf) || sz == 0 || sz > 64 || cap < sz) continue;
        const uint32_t lim = sz < 32 ? sz : 32;
        for (uint32_t i = 0; i < lim && n_names < 16; ++i) {
            const uint64_t obj = rd64(buf + (uint64_t)i * 8);
            if (!MAX_PLAUSIBLE_PTR(obj)) continue;
            const uint64_t vtbl = rd64(obj);
            if (vtbl < g_base + 0x6E54000ULL || vtbl >= g_base + OFF_EBOOT_END) continue;
            ++n_objs;
            for (uint64_t off = 8; off <= 0xF8 && n_names < 16; off += 4) {
                const uint32_t id = rdu32(obj + off);
                if (id == 0xFFFFFFFFu) continue;
                char txt[96];
                if (bridge_fixedstring_text(id, txt, (int)sizeof(txt)) < 4) continue;
                int printable = 1;
                for (const char* c = txt; *c; ++c) if (*c < 32 || *c > 126) { printable = 0; break; }
                if (!printable) continue;
                int dup = 0;
                for (int k = 0; k < n_names; ++k) if (strcmp(names[k], txt) == 0) { dup = 1; break; }
                if (!dup) { strncpy(names[n_names], txt, 95); names[n_names][95] = 0; ++n_names; }
            }
        }
    }
    char sig[512]; sig[0] = 0;
    for (int k = 0; k < n_names && strlen(sig) < 200; ++k) { strncat(sig, names[k], 55); strncat(sig, "|", 2); }
    int wild = 0, unst = 0, elem = 0; float wz = 0.f, wv = 0.f; char wname[96]; wname[0] = 0;
    for (int k = 0; k < n_names; ++k) {
        if (!wild) {
            for (size_t j = 0; j < sizeof(g_wildshape_push) / sizeof(g_wildshape_push[0]); ++j) {
                const size_t kl = strlen(g_wildshape_push[j].key);
                if (strncmp(names[k], g_wildshape_push[j].key, kl) == 0) {
                    wild = 1; wz = g_wildshape_push[j].zoom; wv = g_wildshape_push[j].vert;
                    strncpy(wname, names[k], 95); break;
                }
            }
        }
        if (strcmp(names[k], "COL_RESONANCESTONE_BUFF") == 0) unst = 1;
        /* v0.86: upstream IsControllingElementalForm = controlled race GUID 24dfab7b... (elemental). The client
         * entity has no Race component; the wildshape elemental forms (myrmidon) are identified by their
         * WILDSHAPE_MYRMIDON_*_PLAYER status instead (drives the 0.05 m elemental moving lift). */
        if (strncmp(names[k], "WILDSHAPE_MYRMIDON_", 19) == 0) elem = 1;
    }
    /* v1.04: only dump the status-name list when something relevant changed (wildshape / unstable / elemental)
     * or on the first scan; transient VFX statuses no longer spam the log. */
    {
        static int s_names_logged = 0;
        const int rel = (wild != (int)g_live_wild) || (unst != (int)g_live_unstable) || (elem != (int)g_live_elemental);
        if (!s_names_logged || rel) {
            s_names_logged = 1;
            tlog("autoStatus2: objs=%d names=%d [%s]", n_objs, n_names, sig);
        }
    }
    static char last_form[96] = "";
    if (wild != (int)g_live_wild || unst != (int)g_live_unstable || (wild && strcmp(wname, last_form) != 0)) {
        tlog("autoStatus2 form: wildshape %d -> %d (%s zoom=%.2f vert=%.2f), unstable %d -> %d (objs=%d names=%d)",
             (int)g_live_wild, wild, wname[0] ? wname : "-", (double)wz, (double)wv, (int)g_live_unstable, unst, n_objs, n_names);
        g_live_wild = wild; g_live_unstable = unst; g_live_wild_zoom = wz; g_live_wild_vert = wv;
        if (wild && strcmp(wname, last_form) != 0) {
            for (size_t hi = 0; hi < sizeof(g_wildshape_height) / sizeof(g_wildshape_height[0]); ++hi) {
                const size_t hl = strlen(g_wildshape_height[hi].key);
                if (strncmp(wname, g_wildshape_height[hi].key, hl) == 0) {
                    g_height_force_target = g_wildshape_height[hi].raw_h;
                    tlog("autoStatus2: %s -> immediate height target %.2f", wname, (double)g_height_force_target);
                    break;
                }
            }
            strncpy(last_form, wname, sizeof(last_form) - 1); last_form[sizeof(last_form) - 1] = 0;
        }
        if (!wild) last_form[0] = 0;
    } else if (wild) { g_live_wild_zoom = wz; g_live_wild_vert = wv; }
    if (elem != (int)g_live_elemental) {
        tlog("autoStatus2 elemental %d -> %d (myrmidon wildshape status)", (int)g_live_elemental, elem);
        g_live_elemental = elem;
    }

    /* v0.87/88/93: planar ally push (upstream PLANAR_ALLY_OFFSET_PUSH keyed by ServerCharacter.Template.Name).
     * Client equivalent: CharacterTemplate pointer inside ecl::Character -> GameObjectTemplate vtable/FixedString
     * names. v0.87 probed ch+0x58 only and resolved status-like names (offset mismatch on the PS5 build); v0.88
     * probed 0x40..0x88; v0.93 widens to 0x20..0xF0 and skips candidates whose names are only PublicSplitScreen
     * (status objects), still requiring an eboot-rodata vtable + "PlanarAlly" for detection. Logs up to 12
     * candidates (`planar probe: ... off=...`). */
    int pa = 0, pelev = 0; float pz = 0.f, pv = 0.f, ph = 0.f; char pname[96]; pname[0] = 0;
    {
        static int planar_probe_logs = 0;
        for (int off = 0x20; off <= 0xF0 && !pname[0]; off += 8) {
            const uint64_t tptr = rd64(g_char + (uint64_t)off);
            if (!MAX_PLAUSIBLE_PTR(tptr) || (tptr & 7ULL) != 0) continue;
            const uint64_t dc = tptr > g_char ? (tptr - g_char) : (g_char - tptr);
            if (dc > 0x40000000ULL) continue;
            const uint64_t tvt = rd64(tptr);
            if (tvt < g_base + 0x6E54000ULL || tvt >= g_base + OFF_EBOOT_END) continue;
            char probe[160]; probe[0] = 0;
            for (int o2 = 0x10; o2 <= 0x2C; o2 += 4) {
                char txt[96];
                if (bridge_fixedstring_text(rdu32(tptr + (uint64_t)o2), txt, sizeof(txt)) >= 3) {
                    int printable = 1;
                    for (const char* c = txt; *c; ++c) if (*c < 32 || *c > 126) { printable = 0; break; }
                    if (!printable) continue;
                    if (strlen(probe) < 120) { if (probe[0]) strncat(probe, "|", sizeof(probe) - strlen(probe) - 1); strncat(probe, txt, sizeof(probe) - strlen(probe) - 1); }
                    if (strstr(txt, "PlanarAlly")) { strncpy(pname, txt, 95); pname[95] = 0; }
                }
            }
            /* v0.95: only log a candidate when it matches "PlanarAlly" (the v0.88-94 candidate scan found only
             * status-name objects at 0x58..0xD0 on the PS5 client character; logging each one was just noise). */
            if (pname[0] && planar_probe_logs < 4) {
                ++planar_probe_logs;
                tlog("planar probe: ch=%#llx off=%#x tmpl=%#llx MATCH names=[%s]", (unsigned long long)g_char, off, (unsigned long long)tptr, probe);
            }
        }
        if (pname[0]) {
            pa = 1;
            if (strstr(pname, "Cambion")) { pz = 2.000f; pv = -0.180f; ph = -0.100f; pelev = 0; }
            else if (strstr(pname, "Deva")) { pz = 2.000f; pv = -0.180f; ph = -0.100f; pelev = 1; }
            else if (strstr(pname, "Djinni")) {
                if (strstr(pname, "Female")) { pz = 0.000f; pv = -0.220f; } else { pz = 0.300f; pv = -0.240f; }
                ph = 0.000f; pelev = 1;
            }
        }
    }
    if (pa != (int)g_live_planar_active || pz != (float)g_live_planar_zoom || pv != (float)g_live_planar_vert ||
        ph != (float)g_live_planar_horiz || pelev != (int)g_live_planar_elevate) {
        tlog("autoStatus2 planar active %d -> %d (%s zoom=%.3f vert=%.3f horiz=%.3f elevate=%d)",
             (int)g_live_planar_active, pa, pname[0] ? pname : "-", (double)pz, (double)pv, (double)ph, pelev);
        g_live_planar_active = pa; g_live_planar_zoom = pz; g_live_planar_vert = pv; g_live_planar_horiz = ph; g_live_planar_elevate = pelev;
    }
}

static void update_live_forms(uint64_t cam, int cam_ok)
{
    if (!g_cfg.auto_forms) { g_live_beast = 0; g_live_elemental = 0; return; }
    int beast = 0, elem = 0;
    uint64_t trig = 0, comp = 0, g0 = 0, g1 = 0;
    uint32_t w_race = 0;
    if (cam_ok && MAX_PLAUSIBLE_PTR(cam)) {
        trig = rd64(cam + 0x00ULL);
        if (valid_entity_handle(trig)) {
            w_race = rdu32(g_base + TTPC_RACE_TYPE_WORD_ADDR) & 0x7FFFu;
            if (w_race != 0 && w_race != 0x7FFFu) comp = bridge_entity_component_ptr(trig, w_race, 16);
            int imm_hit = 0;
            if (!comp && w_race != 0 && w_race != 0x7FFFu) {
                /* immediate-world-cache fallback (same lookup as native getter 0x6c01380 -> 0x6c05450) */
                const uint64_t world = bridge_entity_world();
                if (world) {
                    const uint64_t imm = rd64(world + 0x2E8ULL);
                    if (MAX_PLAUSIBLE_PTR(imm)) {
                        typedef uint64_t (*imm_get_fn)(uint64_t, uint64_t, uint32_t);
                        imm_get_fn fn = (imm_get_fn)(g_base + 0x6C05450ULL);
                        const uint64_t r = fn(imm, trig, w_race);
                        if (r) { comp = rd64(r); imm_hit = 1; }
                    }
                }
            }
            if (comp) {
                g0 = rd64(comp);
                g1 = rd64(comp + 8ULL);
                beast = (g0 == TTPC_GUID_BEAST_0 && g1 == TTPC_GUID_BEAST_1) ? 1 : 0;
                elem = (g0 == TTPC_GUID_ELEMENTAL_0 && g1 == TTPC_GUID_ELEMENTAL_1) ? 1 : 0;
            }
            update_live_statuses(trig);
            if (g_auto_form_probe_log < 4) {
                ++g_auto_form_probe_log;
                tlog("autoForm probe: trig=%#llx race_type=%u comp=%#llx guid=%016llx:%016llx beast=%d elem=%d imm=%d racebit=%d",
                     (unsigned long long)trig, w_race, (unsigned long long)comp,
                     (unsigned long long)g0, (unsigned long long)g1, beast, elem, imm_hit,
                     bridge_entity_has_component(trig, w_race));
                tlog("autoForm diag: stage=%d storage=%#llx hcount=%d ent0=%d dense=%d packed=%#x low=%u high=%u tcount=%d te=%d block=%u hbuckets=%#llx hhandles=%#llx hpacked=%#llx tbuckets=%#llx tkeys=%#llx pools=%#llx pool=%#llx base=%#llx",
                     g_cdbg_stage, (unsigned long long)g_cdbg_storage, g_cdbg_hcount, g_cdbg_ent0, g_cdbg_dense,
                     g_cdbg_packed, (unsigned)g_cdbg_low, (unsigned)g_cdbg_high, g_cdbg_tcount, g_cdbg_te,
                     (unsigned)g_cdbg_block, (unsigned long long)g_cdbg_hbuckets, (unsigned long long)g_cdbg_hhandles,
                     (unsigned long long)g_cdbg_hpacked, (unsigned long long)g_cdbg_tbuckets, (unsigned long long)g_cdbg_tkeys,
                     (unsigned long long)g_cdbg_pools, (unsigned long long)g_cdbg_pool, (unsigned long long)g_cdbg_base);
            }
        }
    }
    /* v0.86: client entity has no Race component (comp==0): leave g_live_beast/g_live_elemental to the client
     * status scanner (update_live_client_statuses), like the v0.78 status-object fix. */
    if (!comp) return;
    if (beast != (int)g_live_beast || elem != (int)g_live_elemental) {
        tlog("auto form: beast %d -> %d, elemental %d -> %d (guid=%016llx:%016llx trig=%#llx)",
             (int)g_live_beast, beast, (int)g_live_elemental, elem,
             (unsigned long long)g0, (unsigned long long)g1, (unsigned long long)trig);
        g_live_beast = beast;
        g_live_elemental = elem;
    }
}

/* Type words resolved from query-spec lambdas: Character=0x899a878, Assigned=0x89b3b90, ActiveTurn=0x89b3b50,
 * IsInCombat=0x89e9758, TurnBased=0x89d3d08, IsInFtbComponent=0x89e0de8, IsInTurnBasedModeComponent=0x89e08f8. */
static void update_live_ftb(uint64_t cam, int cam_ok)
{
    if (!g_cfg.auto_ftb) { g_live_ftb = 0; return; }
    int fb = 0, tb = 0, cb = 0;
    uint64_t trig = 0, storage = 0;
    if (cam_ok && MAX_PLAUSIBLE_PTR(cam)) {
        trig = rd64(cam + 0x00ULL);
        if (valid_entity_handle(trig)) {
            const uint32_t w_ftb = rdu32(g_base + 0x89E0DE8ULL) & 0x7FFFu;
            const uint32_t w_tb = rdu32(g_base + 0x89E08F8ULL) & 0x7FFFu;
            const uint32_t w_char = rdu32(g_base + 0x899A878ULL) & 0x7FFFu;
            storage = bridge_entity_storage(trig);
            fb = bridge_entity_has_component(trig, w_ftb);
            tb = bridge_entity_has_component(trig, w_tb);
            cb = bridge_entity_has_component(trig, w_char);
            if (g_auto_ftb_probe_log < 3) {
                ++g_auto_ftb_probe_log;
                tlog("autoFTB probe: trig=%#llx storage=%#llx types(char=%u ftb=%u tb=%u) bits(char=%d ftb=%d tb=%d)",
                     (unsigned long long)trig, (unsigned long long)storage, w_char, w_ftb, w_tb, cb, fb, tb);
            }
        }
    }
    const int in_ftb = (fb || tb) ? 1 : 0;
    /* v0.86: upstream FTB clear is debounced 700 ms (BootstrapServer.lua RecalculateFtbAggregateState:
     * Ext.Timer.WaitFor(700) before ApplyFtbState(false)); rising edge applies immediately. */
    static double ftb_clear_since = 0.0;
    const double nowf = now_sec();
    if (in_ftb) {
        ftb_clear_since = 0.0;
        if (!g_live_ftb) {
            tlog("auto FTB: %d -> 1 (IsInFTB=%d IsInTurnBasedMode=%d trig=%#llx)", (int)g_live_ftb, fb, tb, (unsigned long long)trig);
            g_live_ftb = 1;
        }
    } else if (g_live_ftb) {
        if (ftb_clear_since <= 0.0) ftb_clear_since = nowf;
        else if (nowf - ftb_clear_since >= 0.700) {
            tlog("auto FTB: 1 -> 0 after %.0f ms clear debounce (IsInFTB=%d IsInTurnBasedMode=%d trig=%#llx)",
                 (nowf - ftb_clear_since) * 1000.0, fb, tb, (unsigned long long)trig);
            g_live_ftb = 0;
            ftb_clear_since = 0.0;
        }
    } else {
        ftb_clear_since = 0.0;
    }
}

static void bridge_lookup_log(const char *why, uint64_t handle, uint64_t world, uint64_t storage, uint32_t type, uint64_t slot, uint64_t comp)
{
    static int nfail = 0, nok = 0;
    const uint64_t chent = (g_cfg.char_probe > 0 && MAX_PLAUSIBLE_PTR(g_char)) ? rd64(g_char + 0x10ULL) : 0;
    if (comp) {
        if (nok < 4) { ++nok; tlog("bridge trigger lookup OK (%s): handle=%#llx world=%#llx storage=%#llx type=%u slot=%#llx comp=%#llx", why, (unsigned long long)handle, (unsigned long long)world, (unsigned long long)storage, type, (unsigned long long)slot, (unsigned long long)comp); }
    } else if (nfail < 12) {
        ++nfail;
        uint64_t ch_res = 0, ch_alt = 0;
        uint64_t other = bridge_other_world();
        if (MAX_PLAUSIBLE_PTR(world)) { typedef uint64_t (*res_fn)(uint64_t, uint64_t); ch_res = ((res_fn)(g_base + OFF_RESOLVE_ENTITY))(world, handle); }
        if (MAX_PLAUSIBLE_PTR(other) && other != world) { typedef uint64_t (*res_fn)(uint64_t, uint64_t); ch_alt = ((res_fn)(g_base + OFF_RESOLVE_ENTITY))(other, handle); }
        tlog("bridge trigger lookup FAIL (%s): handle=%#llx world=%#llx other=%#llx storage=%#llx type=%u slot=%#llx comp=%#llx char=%#llx charEnt=%#llx chRes=%#llx chAlt=%#llx", why, (unsigned long long)handle, (unsigned long long)world, (unsigned long long)other, (unsigned long long)storage, type, (unsigned long long)slot, (unsigned long long)comp, (unsigned long long)g_char, (unsigned long long)chent, (unsigned long long)ch_res, (unsigned long long)ch_alt);
    }
}

static int bridge_trigger_position(uint64_t handle, float out[3])
{
    if (!valid_entity_handle(handle)) return 0;
    const uint64_t world = bridge_entity_world();
    if (!world) { bridge_lookup_log("no-world", handle, 0, 0, 0, 0, 0); return 0; }
    const uint64_t storage = rd64(world + 0x2E8ULL);
    const uint32_t type = rdu32(g_base + 0x89B4050ULL) & 0x7FFFu;
    if (!MAX_PLAUSIBLE_PTR(storage) || type == 0 || type == 0x7FFFu) {
        bridge_lookup_log("pre", handle, world, storage, type, 0, 0);
        return 0;
    }
    /* v0.67: 0x6c05450 is the ImmediateWorldCache (ECB write/read changes) lookup, not committed storage;
     * use the game's committed TransformComponent getter 0x356a4a0(out[3], world, &handle) instead. */
    uint64_t tf_out[3] = {0, 0, 0};
    uint64_t h = handle;
    typedef void (*gettf_fn)(uint64_t *, uint64_t, uint64_t *);
    ((gettf_fn)(g_base + 0x356A4A0ULL))(tf_out, world, &h);
    const uint64_t slot = tf_out[0];
    const uint64_t comp = slot;
    if (!MAX_PLAUSIBLE_PTR(comp)) { bridge_lookup_log("badcomp", handle, world, storage, type, slot, comp); return 0; }
    const float x = rdf(comp + 0x10ULL), y = rdf(comp + 0x14ULL), z = rdf(comp + 0x18ULL);
    bridge_lookup_log("ok", handle, world, storage, type, slot, comp);
    if (!(fabsf(x) < 1e7f && fabsf(y) < 1e7f && fabsf(z) < 1e7f)) return 0;
    out[0] = x; out[1] = y; out[2] = z;
    return 1;
}

static void bridge_do_recenter(uint64_t cam, const float pos[3])
{
    float d[3], c[3];
    ttpc::RecenterTarget(pos, d, c);
    wrf(cam + 0x24ULL, d[0]); wrf(cam + 0x28ULL, d[1]); wrf(cam + 0x2CULL, d[2]);
    wrf(cam + 0x48ULL, c[0]); wrf(cam + 0x4CULL, c[1]); wrf(cam + 0x50ULL, c[2]);
    wr8(cam + 0x144ULL, 0); /* behavior.PlayerInControl = false */
}

static void update_script_bridge(uint64_t cam, int cam_ok, uint32_t flags, double now)
{
    if (!g_cfg.script_bridge) return;
    if (!cam_ok) { g_cur->sb_sel_until = 0.0; g_cur->sb_action_active = 0; g_cur->sb_prev_action_phase = 0; return; }

    const uint64_t trig = rd64(cam + 0x00ULL);
    const uint64_t target = rd64(cam + 0x08ULL);
    float tpos[3] = {0.f, 0.f, 0.f};
    int tpos_tried = 0, tpos_ok = 0;
    #define BRIDGE_ENSURE_TPOS() do { if (!tpos_tried) { tpos_tried = 1; tpos_ok = trig ? bridge_trigger_position(trig, tpos) : 0; } } while (0)

    const int sel = (rdu32(cam + 0x14CULL) & 0xFF) != 0;
    const int was = (rdu32(cam + 0x14DULL) & 0xFF) != 0;

    /* 1) recenter during the 500 ms window after leaving SelectMode (BootstrapClient.lua Tick #1) */
    if (was && !sel) {
        g_cur->sb_sel_until = now + ttpc::kRecenterWindowMs / 1000.0;
        g_cur->sb_sel_logged = 0;
        BRIDGE_ENSURE_TPOS();
        tlog("script bridge: SelectMode exit -> 500 ms recenter window (trig=%#llx pos_ok=%d)", (unsigned long long)trig, tpos_ok);
    }
    if (g_cur->sb_sel_until > 0.0) {
        if (sel) {
            g_cur->sb_sel_until = 0.0;
        } else if (now >= g_cur->sb_sel_until) {
            g_cur->sb_sel_until = 0.0;
        } else {
            BRIDGE_ENSURE_TPOS();
            if (tpos_ok) {
            if (!g_cur->sb_sel_logged) {
                g_cur->sb_sel_logged = 1;
                tlog("script bridge: recenter (select exit) trigger=(%.2f,%.2f,%.2f) -> target=(%.2f,%.2f,%.2f)",
                     tpos[0], tpos[1], tpos[2], tpos[0], tpos[1] + ttpc::kRecenterHeightOffset, tpos[2]);
            }
            bridge_do_recenter(cam, tpos);
            }
        }
    }

    /* 2) combat action-phase / input-lock recenter windows (BootstrapClient.lua Tick #2) */
    const int raw_c = raw_combat_or_tb(flags);
    const int cv = g_cur->close_view ? 1 : 0;
    const int focus_enabled = cv && g_cfg.immersive_mode && (raw_c || g_eff_unstable);
    const int action_phase = cv && g_cfg.immersive_mode && raw_c && !g_cur->delayed_targeting_for_combat;
    const int just_entered = action_phase && !g_cur->sb_prev_action_phase;
    int ic_active = 1;
    const int have_ic = live_input_controller_active(&ic_active);
    const int ic_eff = have_ic ? ic_active : g_cur->sb_prev_ic_active;
    const int ic_just_locked = g_cur->sb_prev_ic_active && !ic_eff;
    const int input_lock_trigger = ic_just_locked && trig != 0 && focus_enabled;
    const int in_control = (rdu32(cam + 0x144ULL) & 0xFF) != 0;
    if ((just_entered || input_lock_trigger) && in_control) {
        if (!g_cur->sb_action_active) {
            g_cur->sb_action_active = 1;
            g_cur->sb_action_started = now;
            g_cur->sb_action_saw_lock = 0;
            g_cur->sb_action_logged = 0;
            tlog("script bridge: action recenter window start (%s%s) trig=%#llx",
                 just_entered ? "actionPhase" : "", input_lock_trigger ? "inputLock" : "", (unsigned long long)trig);
        }
    }
    if (g_cur->sb_action_active) {
        if (!ic_eff) g_cur->sb_action_saw_lock = 1;
        const double elapsed_ms = (now - g_cur->sb_action_started) * 1000.0;
        if (ttpc::ActionRecenterFinished(g_cur->sb_action_saw_lock != 0, ic_eff != 0, elapsed_ms)) {
            g_cur->sb_action_active = 0;
        } else {
            BRIDGE_ENSURE_TPOS();
            if (tpos_ok) {
                const float dest[3] = { rdf(cam + 0x24ULL), rdf(cam + 0x28ULL), rdf(cam + 0x2CULL) };
                if (ttpc::TargetHasDrifted(dest, tpos)) {
                if (!g_cur->sb_action_logged) {
                    g_cur->sb_action_logged = 1;
                    tlog("script bridge: recenter (action window) drift dest=(%.2f,%.2f,%.2f) trigger=(%.2f,%.2f,%.2f) -> target y=%.2f",
                         dest[0], dest[1], dest[2], tpos[0], tpos[1], tpos[2], tpos[1] + ttpc::kRecenterHeightOffset);
                }
                    bridge_do_recenter(cam, tpos);
                }
            }
        }
    }
    g_cur->sb_prev_action_phase = action_phase;
    g_cur->sb_prev_ic_active = ic_eff;

    /* 3) combat focus tracking: Target or Trigger becomes Targets[1] while SelectMode / focus enabled */
    if (focus_enabled || sel) {
        const uint64_t want = target ? target : trig;
        if (want) {
            const uint64_t tptr = rd64(cam + 0x130ULL);
            const uint32_t tcap = rdu32(cam + 0x138ULL);
            const uint32_t tsz = rdu32(cam + 0x13CULL);
            if (tsz == 0 && tptr && tcap > 0) {
                uint64_t w = want;
                memcpy((void *)tptr, &w, 8);
                wr32v(cam + 0x13CULL, 1);
            } else if (tsz == 0 && now - g_cur->sb_focus_last_log_t >= 5.0) {
                g_cur->sb_focus_last_log_t = now;
                tlog("script bridge: focus Targets empty but cap=%u ptr=%#llx want=%#llx (skipped)", tcap, (unsigned long long)tptr, (unsigned long long)want);
            }
        }
    }
    /* v0.96 polish: only log a failed transform lookup for a valid entity handle; during character-switch frames
     * the camera Trigger briefly holds an invalid handle (0xffc0000000000000) and the lookup "failure" is noise. */
    if (tpos_tried && !tpos_ok && trig && valid_entity_handle(trig) && now - g_cur->sb_focus_last_log_t >= 5.0) {
        g_cur->sb_focus_last_log_t = now;
        tlog("script bridge: trigger transform lookup failed (trig=%#llx world=%#llx)", (unsigned long long)trig, (unsigned long long)bridge_entity_world());
    }
    #undef BRIDGE_ENSURE_TPOS
}

/* --------------------------------------------------------------------------------------------- */
/* per-player slots (upstream CameraController::GetOrAssignPlayerSlot + PlayerData[2])            */
/* --------------------------------------------------------------------------------------------- */
static void slot_defaults(SlotState *s, int close_view)
{
    memset(s, 0, sizeof(*s));
    s->close_view = close_view ? 1 : 0;
    s->height_resample_pending = 1;
    s->height_ratio = 1.0f;
    s->eff_height_ratio = 1.0f;
    s->pitch_dt = 1.f / 60.f;
    s->run_dt = 1.f / 60.f;
    s->smoothed_dt = 1.f / 60.f;
    s->pitch_trans_speed = 4.f;
    s->pitch_last_log = 1e9f;
    s->pad_lx = s->pad_ly = s->pad_rx = s->pad_ry = 128;
    s->pad_l2 = s->pad_r2 = 0;
    s->floor_clip_eased_zoom = -1.f;
    s->input_pad_index = -1;
    s->sb_prev_ic_active = 1;
}

static int read_ctx_native_pid(void *ctx)
{
    if (!ctx) return -1;
    uint64_t player = 0;
    memcpy(&player, (const char *)ctx + 0x10, 8);
    if (!MAX_PLAUSIBLE_PTR(player)) return -1;
    int16_t pid = 0;
    memcpy(&pid, (const void *)(player + 0x38), 2);
    return (int)pid;
}

/* returns slot index 0..1 or -1 (third player: upstream returns 0 = no slot) */
static int slot_index_for_pid(int pid)
{
    const int idx = g_slot_map.FindOrAssign(pid);
    if (idx < 0) return -1;
    if (!g_slots[idx].assigned) {
        if (idx != 0) slot_defaults(&g_slots[idx], g_persisted_close_view); /* new slot: PersistedCloseViewMode */
        g_slots[idx].assigned = 1;
        g_slots[idx].native_player_id = pid;
        tlog("player slot %d assigned: native_player_id=%d close_view=%d", idx + 1, pid, g_slots[idx].close_view);
    }
    return idx;
}

static void select_slot_for_ctx(void *ctx)
{
    int pid = read_ctx_native_pid(ctx);
    if (g_cfg.debug_native_player_id > 0) pid = g_cfg.debug_native_player_id;
    /* v0.82: upstream playerId 0 (cameraContext->currentPlayer == null, e.g. enemy action camera) uses a
     * dummy state and leaves the player slot untouched; do NOT fall back to player slot 0. */
    if (pid <= 0) { g_cur = &g_dummy_slot; g_foreign_cam_active = 1; return; }
    const int idx = slot_index_for_pid(pid);
    if (idx < 0) { g_cur = &g_dummy_slot; g_foreign_cam_active = 1; return; }
    g_cur = &g_slots[idx];
    g_cur->native_player_id = pid;
}

/* each slot reads its own pad (upstream GetPadIndexForPlayer default: playerId - 1; falls back to pad 0) */
static void copy_pad_to_cur(void)
{
    if (g_overlay_capture) { /* v0.60: ShellUI overlay owns the controller */
        g_cur->pad_buttons = 0;
        g_cur->pad_lx = g_cur->pad_ly = g_cur->pad_rx = g_cur->pad_ry = 128;
        g_cur->pad_l2 = g_cur->pad_r2 = 0;
        return;
    }
    /* v0.59: upstream GetPadIndexForPlayer + ControllerInput::ResolvePadIndex: use the pad index captured from
     * input events when available, else playerId-1 (slot index); fall back to pad 0 when that handle is missing. */
    const int slot_fallback = (g_cur == &g_slots[1]) ? 1 : 0;
    const int pidx = ttpc::ResolvePadIndex(g_cur->input_pad_index, slot_fallback, g_pad_nhandles);
    if (g_overlay_release_mask) {
        /* spec 3.1: after overlay close, mask still-held inputs until everything is released */
        const pad_vals_t *pv = &g_pads[pidx];
        const int active = pv->buttons != 0 || pv->lx < 118 || pv->lx > 138 || pv->ly < 118 || pv->ly > 138 ||
                           pv->rx < 118 || pv->rx > 138 || pv->ry < 118 || pv->ry > 138 || pv->l2 > 16 || pv->r2 > 16;
        if (active) {
            g_cur->pad_buttons = 0;
            g_cur->pad_lx = g_cur->pad_ly = g_cur->pad_rx = g_cur->pad_ry = 128;
            g_cur->pad_l2 = g_cur->pad_r2 = 0;
            return;
        }
        g_overlay_release_mask = 0;
    }
    g_cur->pad_buttons = g_pads[pidx].buttons;
    g_cur->pad_lx = g_pads[pidx].lx; g_cur->pad_ly = g_pads[pidx].ly;
    g_cur->pad_rx = g_pads[pidx].rx; g_cur->pad_ry = g_pads[pidx].ry;
    g_cur->pad_l2 = g_pads[pidx].l2; g_cur->pad_r2 = g_pads[pidx].r2;
    if (g_overlay_guard && !g_overlay_capture && (g_cur->pad_buttons & 0x6) == 0x6) g_cur->pad_buttons &= ~0x6;
}

static SlotState *slot_for_cam(uint64_t cam)
{
    for (int i = 0; i < 2; ++i)
        if (g_slots[i].assigned && g_slots[i].cam == cam) return &g_slots[i];
    return 0;
}

static int is_vanilla_far_active(void)
{
    return !g_cur->close_view && g_cfg.vanilla_far_camera;
}

static void menu_handle_input(void);
static void toast_probe(void);
static void send_toast(const char *body, const char *sub);
static void fps_csv_sync(void)
{
    const int want = g_cfg.frame_log ? 1 : 0;
    if (want == g_fps_csv_enabled) return;
    g_fps_csv_enabled = want;
    spin_lock(&g_csv_lock);
    if (want) {
        g_fps_csv_buf[0] = 0;
        g_fps_csv_len = 0;
        g_fps_csv_dirty = 0;
        g_fps_csv_fd = open("/data/ttpc/frames.csv", O_WRONLY | O_CREAT | O_TRUNC, 0666);
        if (g_fps_csv_fd >= 0) {
            const char *hdr = "t_ms,dt_ms,pre_us,upd_us,post_us,cam,flags,dz,pitch\n";
            ssize_t w = write(g_fps_csv_fd, hdr, strlen(hdr)); (void)w;
        }
    } else if (g_fps_csv_fd >= 0) {
        close(g_fps_csv_fd);
        g_fps_csv_fd = -1;
    }
    spin_unlock(&g_csv_lock);
    tlog("frame_log: %s", want ? "csv -> /data/ttpc/frames.csv" : "csv closed");
}

static void fps_frame_begin(void)
{
    const double now = now_sec();
    if (g_frame_last_t > 0.0 && now > g_frame_last_t) {
        const double raw_ms = (now - g_frame_last_t) * 1000.0;
        g_frame_dt_ms = (raw_ms < 1000.0) ? (float)raw_ms : 0.f; /* ignore load/pause gaps */
    } else {
        g_frame_dt_ms = 0.f;
    }
    g_frame_last_t = now;
    if (g_fps_t0 <= 0.0) {
        g_fps_t0 = now;
        g_fps_frames = 0;
        for (int i = 0; i < 5; ++i) g_fps_hist[i] = 0;
        g_fps_max_ms = 0.f;
    }
    if (g_frame_dt_ms > 0.f) {
        ++g_fps_frames;
        const float d = g_frame_dt_ms;
        if (d < 14.f) ++g_fps_hist[0];
        else if (d < 19.f) ++g_fps_hist[1];
        else if (d < 25.f) ++g_fps_hist[2];
        else if (d < 34.f) ++g_fps_hist[3];
        else ++g_fps_hist[4];
        if (d > g_fps_max_ms) g_fps_max_ms = d;
    }
    const double dt = now - g_fps_t0;
    if (dt >= 1.0) {
        if (g_fps_frames > 0) {
            g_fps = (float)((double)g_fps_frames / dt);
            g_fps_ms = (float)(1000.0 * dt / (double)g_fps_frames);
            if (g_wrap_hist_n > 0) {
                g_wrap_pre_avg = g_wrap_pre_acc / (float)g_wrap_hist_n;
                g_wrap_upd_avg = g_wrap_upd_acc / (float)g_wrap_hist_n;
                g_wrap_post_avg = g_wrap_post_acc / (float)g_wrap_hist_n;
            }
            char fb[192];
            int fl = snprintf(fb, sizeof(fb), "fps=%.1f ms=%.2f max=%.1f hist=%u,%u,%u,%u,%u pre_us=%.0f upd_us=%.0f post_us=%.0f calls=%llu\n",
                              (double)g_fps, (double)g_fps_ms, (double)g_fps_max_ms, g_fps_hist[0], g_fps_hist[1], g_fps_hist[2], g_fps_hist[3], g_fps_hist[4],
                              (double)g_wrap_pre_avg, (double)g_wrap_upd_avg, (double)g_wrap_post_avg, (unsigned long long)g_calls);
            if (g_cfg.fps_overlay) {
                (void)fl;
                spin_lock(&g_fps_txt_lock);
                memcpy(g_fps_txt_buf, fb, sizeof(fb) < sizeof(g_fps_txt_buf) ? sizeof(fb) : sizeof(g_fps_txt_buf));
                g_fps_txt_buf[sizeof(g_fps_txt_buf) - 1] = 0;
                g_fps_txt_dirty = 1;
                spin_unlock(&g_fps_txt_lock);
            }
            tlog("frame stats: fps=%.1f mean=%.2fms max=%.2fms hist(<14/<19/<25/<34/>=34)=%u/%u/%u/%u/%u wrap_us pre=%.0f upd=%.0f post=%.0f",
                 (double)g_fps, (double)g_fps_ms, (double)g_fps_max_ms, g_fps_hist[0], g_fps_hist[1], g_fps_hist[2], g_fps_hist[3], g_fps_hist[4],
                 (double)g_wrap_pre_avg, (double)g_wrap_upd_avg, (double)g_wrap_post_avg);
            /* v0.26: no periodic kernel toasts - they never display in-game on PS5 (v0.25 test);
             * the FPS readout lives in /data/ttpc/fps.txt -> web panel http://127.0.0.1:8791 */
        }
        g_fps_frames = 0;
        for (int i = 0; i < 5; ++i) g_fps_hist[i] = 0;
        g_fps_max_ms = 0.f;
        g_wrap_hist_n = 0; g_wrap_pre_acc = g_wrap_upd_acc = g_wrap_post_acc = 0.f;
        g_fps_t0 = now;
    }
    fps_csv_sync();
}

static void pre_update(uint64_t a1, void *ctx)
{
    g_pitch_passthrough = 0;
    g_block_triggers_asm = 0;
    const uint64_t n = __sync_add_and_fetch(&g_calls, 1);
    fps_frame_begin();

    /* per-player slot (split-screen): pick slot from cameraContext->currentPlayer->playerId_38 */
    select_slot_for_ctx(ctx);
    /* v0.82: a camera whose GameCameraBehavior.Trigger is not the controlled player's character is an
     * enemy/action camera (e.g. spider attack cinematic). Upstream treats those as playerId 0: the player's
     * close-view state and anchor state must NOT be driven by them (this previously overwrote the player's
     * lastLockedAnchor with the spider's position and pinned the camera between two destinations). */
    {
        uint64_t ecam = 0;
        if (ctx) memcpy(&ecam, (const char *)ctx + 0x30, 8);
        const int ecam_ok = MAX_PLAUSIBLE_PTR(ecam);
        if (ecam_ok && g_cur != &g_dummy_slot) {
            /* v0.83: resolve the character currently controlled for this ctx player every frame. The
             * controlled character's entity handle changes when the player switches party members, so a
             * cached handle from the previous character would misclassify the player's own camera as foreign
             * and disable the mod (pitch unlock lost). */
            const uint64_t cur_ch = get_current_character(a1, ctx, 0);
            if (cur_ch && valid_entity_handle(g_last_char_handle)) {
                if (valid_entity_handle(g_cur->player_handle) && g_last_char_handle != g_cur->player_handle) {
                    g_cur->anchor_reset_pending = 1; /* character switch: re-seed anchor from native root */
                    if (g_cfg.char_probe >= 1)
                        tlog("character switch: controlled handle %#llx -> %#llx (ch=%#llx)",
                             (unsigned long long)g_cur->player_handle, (unsigned long long)g_last_char_handle,
                             (unsigned long long)cur_ch);
                }
                g_cur->player_handle = g_last_char_handle;
            }
            const uint64_t etrig = rd64(ecam + 0x00ULL);
            if (cur_ch && valid_entity_handle(etrig) && valid_entity_handle(g_cur->player_handle) && etrig != g_cur->player_handle) {
                static uint64_t last_foreign_log = 0;
                if (g_calls - last_foreign_log >= 300) {
                    last_foreign_log = g_calls;
                    tlog("foreign camera %#llx (trigger=%#llx player=%#llx) -> player mod bypassed",
                         (unsigned long long)ecam, (unsigned long long)etrig, (unsigned long long)g_cur->player_handle);
                }
                SlotState *cs = g_cur;
                g_cur = &g_dummy_slot;
                g_foreign_cam_active = 1;
                /* v0.85: remember the foreign camera's last root/pitch so the player camera can glide back from it
                 * instead of hard-cutting when the intro/action camera returns control. */
                float fr[3]; rdvec3(ecam + CAM_ROOT, fr);
                if (fr[0] > -10000.f && fr[0] < 10000.f && fr[1] > -10000.f && fr[1] < 10000.f && fr[2] > -10000.f && fr[2] < 10000.f) {
                    g_foreign_last_root[0] = fr[0]; g_foreign_last_root[1] = fr[1]; g_foreign_last_root[2] = fr[2];
                    g_foreign_last_pitch = rdf(ecam + CAM_CURRENT_PITCH);
                    rdvec3(ecam + 0x70ULL, g_foreign_last_rot);
                    g_foreign_last_zoom = rdf(ecam + CAM_CURRENT_ZOOM_A);
                    g_foreign_pose_valid = 1;
                }
                /* v0.88: inside the combat-intro window keep our camera on the player (see hold_foreign_camera). */
                if (g_cfg.combat_intro_hold && now_sec() < g_combat_intro_until && g_player_pose_valid) {
                    g_hold_active = 1; g_hold_cam = ecam; g_hold_slot = cs;
                    static int hold_pre_dbg = 0;
                    const int hp = __sync_add_and_fetch(&hold_pre_dbg, 1);
                    if (hp <= 8 || (hp % 120) == 0) {
                        float prr[3], prot[3]; rdvec3(ecam + CAM_ROOT, prr); rdvec3(ecam + 0x70ULL, prot);
                        tlog("hold pre #%d: cam=%#llx root=(%.2f,%.2f,%.2f) rot=(%.3f,%.3f,%.3f) dz=%.2f zA=%.2f p=%.1f", hp,
                             (unsigned long long)ecam, prr[0], prr[1], prr[2], prot[0], prot[1], prot[2],
                             (double)rdf(ecam + CAM_DESIRED_ZOOM), (double)rdf(ecam + CAM_CURRENT_ZOOM_A), (double)rdf(ecam + CAM_CURRENT_PITCH));
                    }
                }
            } else if (g_foreign_cam_active) {
                g_cur->anchor_reset_pending = 1; /* re-seed anchor from native root after enemy action camera */
                g_foreign_cam_active = 0;
                if (g_hold_active) {
                    /* v0.88: intro hold kept the camera on the player; the player camera returns to the same pose -> no
                     * glide needed, hand over directly. */
                    g_hold_active = 0; g_hold_cam = 0; g_hold_slot = 0;
                    g_foreign_pose_valid = 0;
                    tlog("player camera %#llx resumed after intro hold -> anchor reset pending", (unsigned long long)ecam);
                } else if (g_foreign_pose_valid) {
                    /* v0.86: only glide for nearby intro/action cameras; a far foreign root (different area /
                     * cinematic) would swoop across the map, so snap instead. */
                    float nr[3]; rdvec3(ecam + CAM_DESIRED_ROOT, nr);
                    const float ddx = g_foreign_last_root[0] - nr[0], ddy = g_foreign_last_root[1] - nr[1], ddz = g_foreign_last_root[2] - nr[2];
                    const float gdist = sqrtf(ddx * ddx + ddy * ddy + ddz * ddz);
                    /* v0.92: during enemy turns the game repeatedly cuts between enemy action cameras and the
                     * player camera. Running the 0.55 s glide back to the character on every one of those returns
                     * made the camera swing to the character and straight back out to the next spider. Keep the
                     * glide for the combat-intro hand-off (inside the intro window) and for returns to the player's
                     * own turn (input controller active); skip it on enemy-turn returns. */
                    int ia_live = 1;
                    const int have_ia_live = live_input_controller_active(&ia_live);
                    const int enemy_turn_now = have_ia_live && !ia_live;
                    const int in_intro_window = now_sec() < g_combat_intro_until;
                    if (enemy_turn_now && !in_intro_window) {
                        tlog("resume glide SKIP (enemy turn, input controller inactive) dist=%.1fm", (double)gdist);
                        g_foreign_pose_valid = 0;
                    } else if (gdist > 18.f) {
                        tlog("resume glide SKIP (distance %.1fm from foreign root to player root)", (double)gdist);
                        g_foreign_pose_valid = 0;
                    } else {
                    g_cur->resume_glide_active = 1;
                    g_cur->resume_glide_elapsed = 0.f;
                    g_cur->resume_glide_start[0] = g_foreign_last_root[0];
                    g_cur->resume_glide_start[1] = g_foreign_last_root[1];
                    g_cur->resume_glide_start[2] = g_foreign_last_root[2];
                    g_cur->resume_rot_start[0] = g_foreign_last_rot[0];
                    g_cur->resume_rot_start[1] = g_foreign_last_rot[1];
                    g_cur->resume_rot_start[2] = g_foreign_last_rot[2];
                    g_cur->resume_rot_valid = 1;
                    if (g_foreign_last_zoom > 0.4f && g_foreign_last_zoom < 40.f)
                        g_cur->floor_clip_eased_zoom = g_foreign_last_zoom; /* zoom continues from the intro camera */
                    /* pitch continuity: continue from the intro camera's last pitch toward our targets */
                    if (g_foreign_last_pitch > -89.f && g_foreign_last_pitch < 89.f) {
                        g_pitch = g_foreign_last_pitch; g_pitch_valid = 1; g_pitch_has_target = 0;
                    }
                    tlog("resume glide START: from=(%.2f,%.2f,%.2f) to=(%.2f,%.2f,%.2f) dist=%.1fm pitch=%.2f", g_cur->resume_glide_start[0], g_cur->resume_glide_start[1], g_cur->resume_glide_start[2], nr[0], nr[1], nr[2], (double)gdist, (double)g_pitch);
                    g_foreign_pose_valid = 0;
                    }
                }
                tlog("player camera %#llx resumed (trigger=%#llx) -> anchor reset pending", (unsigned long long)ecam, (unsigned long long)etrig);
            }
        }
        /* v0.84: while a foreign (enemy action / intro cinematic) camera is active the mod is bypassed, but the
         * shared camera definitions still carried our close-view values (fovClose 40, horiz 0.50, vert 0.74,
         * zoom limits 0.5..20 / 1..15). The game's own intro camera reads those definitions, which made its
         * sweep zoom too close, offset the target downward and swing unnaturally. Restore the captured vanilla
         * baselines for the whole bypassed interval; pre_update re-applies close-view defs on the resume frame. */
        if (g_foreign_cam_active && !g_hold_active) {
            const uint64_t sing_f = g_singleton_slot ? rd64(g_singleton_slot) : 0;
            if (MAX_PLAUSIBLE_PTR(sing_f)) restore_baselines(sing_f);
        }
    }
    /* v0.59: upstream Hook_HandleCameraInput -> NotifyPadIndexForPlayer: apply the pad index captured from the
     * previous camera input event to the slot that owns that native player id (reject 4+, reject a pad index
     * already claimed by the other player slot). */
    {
        const int pad = g_cave_last_pad;
        if (pad >= 0 && pad < 4) {
            const int pid = g_cave_last_pid;
            g_cave_last_pad = -1;
            const int sidx = g_slot_map.Find(pid);
            if (sidx >= 0 && g_slots[sidx].assigned) {
                int others[2];
                int no = 0;
                for (int j = 0; j < 2; ++j)
                    if (j != sidx && g_slots[j].assigned) others[no++] = g_slots[j].input_pad_index;
                if (ttpc::AcceptPadIndex(&g_slots[sidx].input_pad_index, others, no, pad)) {
                    if (g_cfg.pad_verbose || g_slots[sidx].input_pad_index != pad || 1)
                        tlog("pad index: slot %d (native=%d) -> pad %d", sidx + 1, pid, pad);
                }
            }
        }
    }

    /* v0.60: ShellUI overlay pad-capture lease handshake (see host_glue_ps5.cpp). While the request file exists the
     * game's pad reads are neutralised (hook_pad_readstate/read) and our own pad handling ignores the pad; the ack
     * file is created only while the request is honoured (fail-closed on the overlay side). */
    if ((n % 8) == 0) { /* v0.60: poll every 8 UpdateCamera calls (~133 ms) so overlay acquire (<1 s) is fast */
        /* v1.04: liveness = ready marker exists AND was touched by the overlay within the last 6 s (heartbeat every
         * ~400 ms). A crashed reloaded overlay can no longer leave a stale ready marker / capture request behind:
         * the old marker hidden L3+R3 forever and a stale request neutralised the game pad. */
        int alive = 0;
        struct stat st_r;
        if (stat(OVERLAY_READY_MARKER, &st_r) == 0) {
            const long age = (long)time(NULL) - (long)st_r.st_mtime;
            alive = (age >= -30 && age <= 6) ? 1 : 0;
        }
        g_overlay_guard = alive;
        const int req = (access(OVERLAY_CAPTURE_REQ, F_OK) == 0) ? 1 : 0;
        if (req && !g_overlay_capture && alive) {
            g_overlay_capture = 1;
            g_overlay_release_mask = 0;
            int fd = open(OVERLAY_CAPTURE_ACK, O_WRONLY | O_CREAT | O_TRUNC, 0666);
            if (fd >= 0) close(fd);
            tlog("overlay capture: ON (game pad neutralised while %s exists)", OVERLAY_CAPTURE_REQ);
        } else if (g_overlay_capture && (!req || !alive)) {
            g_overlay_capture = 0;
            g_overlay_release_mask = 1; /* mask held buttons/sticks until release */
            unlink(OVERLAY_CAPTURE_ACK);
            if (!alive) unlink(OVERLAY_CAPTURE_REQ); /* stale lease: overlay heartbeat lost */
            tlog("overlay capture: OFF%s", !alive ? " (stale lease: overlay heartbeat lost)" : "");
        } else if (req && !alive) {
            unlink(OVERLAY_CAPTURE_REQ); /* stale request with no live overlay */
            tlog("overlay capture: dropped stale request (no overlay heartbeat)");
        }
    }
    /* controller: poll libScePad handles (up to 4 pads); each slot reads its own pad (slot 1 -> pad 0, slot 2 -> pad 1).
     * Hold Square 0.25 s toggles close view, hold Triangle 0.25 s flips the horizontal offset (upstream
     * HoldToggleInput.cpp: X/Square hold 0.25 s, Y/Triangle flip). */
    if (g_pad_nhandles > 0) (void)pad_poll(g_cfg.pad_verbose); /* poll every frame (was every 2nd: half-rate input + extra lag) */
    copy_pad_to_cur();
    {
        /* v0.16: controller-mode detection for the inlined camera input remap (cave hook): pad activity in the last ~10 s */
        static uint64_t s_pad_last_active_call = 0;
        const uint32_t pb = (uint32_t)g_cur->pad_buttons;
        const int act = pb != 0 || g_cur->pad_lx < 118 || g_cur->pad_lx > 138 || g_cur->pad_ly < 118 || g_cur->pad_ly > 138 ||
                        g_cur->pad_rx < 118 || g_cur->pad_rx > 138 || g_cur->pad_ry < 118 || g_cur->pad_ry > 138 ||
                        g_cur->pad_l2 > 16 || g_cur->pad_r2 > 16;
        if (act) s_pad_last_active_call = n;
        g_yaw_remap_on = (g_pad_nhandles > 0 && (n - s_pad_last_active_call) < 600) ? 1 : 0;
        const float ydz = g_cfg.pitch_deadzone;
        g_yaw_dz = ydz; g_yaw_inv = 1.f / (1.f - ydz); g_yaw_mult = g_cfg.controller_cam_rot_mult;
    }
    {
        const uint32_t btns = (uint32_t)g_cur->pad_buttons;
        const double now = now_sec();
        /* v0.53: upstream ToggleCloseView guard - close view cannot be entered while in combat/TB/tactical
         * (IsCombatOrTurnBasedOrTacticalMode; immersive mode ignores raw combat flags). */
        uint64_t tcam = 0;
        if (ctx) memcpy(&tcam, (const char *)ctx + 0x30, 8);
        const int toggle_blocked = !g_cur->close_view && MAX_PLAUSIBLE_PTR(tcam) &&
                                   is_combat_tb_tactical(rdu32(tcam + CAM_FLAGS));
        if (!g_menu_active && (btns & (uint32_t)g_cfg.toggle_button)) {
            if (!g_toggle_hold_active) { g_toggle_hold_active = 1; g_toggle_hold_start = now; }
            else if (g_toggle_hold_active == 1 && (now - g_toggle_hold_start) * 1000.0 >= (double)g_cfg.toggle_hold_ms) {
                g_toggle_hold_active = 2; /* fired; wait for release */
                if (!toggle_blocked) {
                    g_cur->close_view = g_cur->close_view ? 0 : 1;
                    tlog("button toggle: close_view -> %d (slot=%d native=%d buttons=%#x)", g_cur->close_view,
                         (g_cur == &g_slots[0]) ? 1 : 2, g_cur->native_player_id, btns);
                } else {
                    tlog("button toggle blocked: close view cannot be entered in combat/TB/tactical (flags=%#x ftb=%d immersive=%d)",
                         rdu32(tcam + CAM_FLAGS), g_eff_ftb, g_cfg.immersive_mode);
                }
            }
        } else g_toggle_hold_active = 0;
        if (!g_menu_active && (btns & (uint32_t)g_cfg.flip_button)) {
            if (!g_flip_hold_active) { g_flip_hold_active = 1; g_flip_hold_start = now; }
            else if (g_flip_hold_active == 1 && (now - g_flip_hold_start) * 1000.0 >= (double)g_cfg.toggle_hold_ms) {
                g_flip_hold_active = 2;
                g_flip_horiz = !g_flip_horiz;
                tlog("button flip: horizontal_offset_flipped -> %d (slot=%d buttons=%#x)", g_flip_horiz, (g_cur == &g_slots[0]) ? 1 : 2, btns);
            }
        } else g_flip_hold_active = 0;
    }
    if (g_cur != &g_dummy_slot) menu_handle_input();

    /* reload when config.txt / settings.json / active_preset.txt / preset file mtime changes
     * (button toggles persist in memory until a file changes) */
    const int check_cfg = ((n % 30) == 0);
    if (check_cfg) {
        g_cave_force_center = (access("/data/ttpc/sim_camera_center.txt", F_OK) == 0) ? 1 : 0;
        const int mask = config_files_changed();
        refresh_state_files();
        const int old_cfg_close_view = g_cfg.close_view;
        if (mask && reload_all(&g_cfg, (mask & 1) ? 1 : 0)) {
            if ((mask & 1) && g_cfg.close_view != old_cfg_close_view) {
                /* config.txt is the PS5 control channel: a changed close_view value applies to all assigned
                 * slots (editing other keys keeps each player's runtime toggle state) */
                for (int i = 0; i < 2; ++i) if (g_slots[i].assigned) g_slots[i].close_view = g_cfg.close_view;
                g_slots[0].close_view = g_cfg.close_view;
                g_persisted_close_view = g_cfg.close_view;
            }
            tlog("settings reloaded (%s%s%s): close_view=%d close_zoom=%.2f far_zoom=%.2f fov=%.1f/%.1f horiz=%.2f vert=%.2f lock=%d dt=[%.2f,%.2f,%.2f] pitch=%.1f/%.1f target=%.1f/%.1f",
                 g_preset_loaded ? "preset " : (g_preset_name[0] ? "preset-missing " : "settings "), g_preset_loaded ? g_preset_name : "", "",
                 g_cfg.close_view, g_cfg.close_zoom, g_cfg.far_zoom, g_cfg.close_fov, g_cfg.combat_fov,
                 g_cfg.close_horiz, g_cfg.close_vert, g_cfg.position_lock,
                 g_cfg.one_euro_min_cutoff, g_cfg.one_euro_beta, g_cfg.one_euro_d_cutoff,
                 g_cfg.pitch_center_deg, g_cfg.pitch_far_deg, g_cfg.pitch_center_deg, g_cfg.pitch_far_deg);
        }
    }

    uint64_t singleton = g_singleton_slot ? rd64(g_singleton_slot) : 0;
    if (!MAX_PLAUSIBLE_PTR(singleton)) return;
    capture_baselines(singleton);
    compute_effective_state();

    uint64_t cam = 0;
    if (ctx) memcpy(&cam, (const char *)ctx + 0x30, 8);
    g_live_cam = cam; /* v0.62: GameCameraBehavior component pointer for native client snapshot */
    const int cam_ok = MAX_PLAUSIBLE_PTR(cam);
    g_cam_gameplay = (cam_ok && rdu32(cam + 0x13CULL) == 1) ? 1 : 0; /* v1.11: pad hooks only mask controls during gameplay */
    update_live_ftb(cam, cam_ok);
    g_eff_ftb = g_cfg.ftb_active || (g_state.loaded && g_state.ftb) || (g_live_ftb != 0);
    update_live_forms(cam, cam_ok);
    update_live_client_statuses();
    if (g_cfg.auto_forms) {
        if (g_live_beast || g_live_wild) g_eff_beast = 1;
        if (g_live_elemental) g_eff_elemental = 1;
        if (g_live_unstable) g_eff_unstable = 1;
        if (g_live_wild) { g_eff_bz = g_live_wild_zoom; g_eff_bv = g_live_wild_vert; }
        if (g_live_planar_active) {
            g_eff_planar_active = 1; g_eff_pz = g_live_planar_zoom; g_eff_pv = g_live_planar_vert;
            g_eff_ph = g_live_planar_horiz; g_eff_planar_elevate = g_live_planar_elevate;
        }
    }
    const uint32_t flags = cam_ok ? rdu32(cam + CAM_FLAGS) : 0;
    const float pre_dt = pre_dt_update();
    /* v0.88: combat-intro hold window (starts on the rising edge of combat flag or auto FTB) */
    {
        static int prev_ftb = 0, prev_combat = 0;
        const int cf = (flags & 1u) != 0;
        const int ftb = (g_eff_ftb != 0);
        if ((ftb && !prev_ftb) || (cf && !prev_combat)) g_combat_intro_until = now_sec() + 12.0;
        prev_ftb = ftb; prev_combat = cf;
    }
    if (g_cur == &g_dummy_slot) return; /* upstream playerId 0: vanilla camera untouched */
    /* Far -> close transition: advance the framing blend (horizontal/vertical offsets) in lockstep with the zoom
     * ease. Initialized to 0 on the transition's first frame in the want_view block below, so it stays exactly 0
     * on the toggle frame and starts easing on the next one. */
    if (g_cur->close_enter_zoom_active && g_cur->close_enter_blend < 1.f) {
        const float adt = ttpc::Clamp(pre_dt, 0.f, 0.1f);
        g_cur->close_enter_blend += (1.f - g_cur->close_enter_blend) * ttpc::ZoomEaseAlpha(adt, ttpc::kCloseEnterZoomEaseTau);
        if (g_cur->close_enter_blend > 0.995f) g_cur->close_enter_blend = 1.f;
    }
    /* v0.16: cave hook (inlined UpdateCamera input dispatch) zeroes native ZoomIn/ZoomOut (ids 0x68/0x69)
     * whenever we own zoom/pitch: close view (zoom locked) or pitch unlocked in exploration (upstream
     * HandleCameraInput turns ZoomIn/ZoomOut into pitch on the stick/triggers, zeroing the zoom input). */
    g_cave_l3_down = (g_pad_buttons & 0x2) ? 1 : 0;
    /* v0.32: on PS5 retail inputController+0x20 is always 0, but the native cursor/selector mode (L3
     * toggle-input-mode) zeroes the camera position fields cam+0xC4/C8/CC for as long as it is active
     * (close view ON: nonzero; cursor view: 0). Debounce 4 frames. */
    if (g_active && cam_ok && rdf(cam + 0xC4ULL) == 0.f && rdf(cam + 0xC8ULL) == 0.f && rdf(cam + 0xCCULL) == 0.f) {
        if (g_cur->cpos_zero_n < 1000) g_cur->cpos_zero_n++;
    } else {
        g_cur->cpos_zero_n = 0;
    }
    if (!g_pspeed_overridden) {
        const int unlocked_p = ttpc::IsPitchUnlockedForMode(flags, g_cfg.immersive_mode != 0, g_cfg.pitch_unlock != 0);
        /* Our pitch control now also runs in far view when VanillaFarCamera is on (free look must still work), so
         * override the pitch-follow speed there too - except while following the native zoom-dependent default
         * pitch, which needs the vanilla smoothing. */
        if (g_cfg.pitch_unlock && (unlocked_p || g_pitch_valid) && !g_cur->pitch_follow_vanilla) {
            for (int d = 0; d < 4; ++d) {
                const uint64_t def = singleton + g_pspeed_defs[d];
                for (int f = 0; f < 3; ++f) {
                    g_pspeed_saved[d][f] = rdf(def + g_pspeed_flds[f]);
                    wrf(def + g_pspeed_flds[f], 100000.f);
                }
            }
            g_pspeed_overridden = 1;
        }
    }
    if (cam_ok) g_cur->cam = cam;

    /* character probes only in gameplay (mode13c==1: loading/menu camera objects crashed the first v0.8 run);
     * while the game is in another camera context (cursor/toggle-input-mode, transitions) keep the cached
     * character pointer (upstream resolves it independently of the camera object) so action-mode suspend
     * keeps working when L3 toggles the game's cursor mode. */
    if (cam_ok && rdu32(cam + 0x13C) == 1 && n > 120 && (g_cfg.char_probe > 0 || g_cfg.action_probe > 0)) {
        update_character_state(a1, ctx, g_smoothed_dt);
    } else if (!cam_ok) {
        g_char = 0;
        g_sneaking = 0;
        g_crouch_cur = 0.f;
    }

    /* OFF -> ON */
    if (g_cur->close_view && !g_active) {
        g_active = 1;
        g_cur->zoom_mode = 0; /* right stick returns to pitch in close view */
        reset_filters();
        save_camera_state();
        g_height_resample_pending = 1;
        g_close_transition_timer = close_transition_seconds();
        g_exploration_selector_pitch_init = 0;
        if (cam_ok) {
            wrf(cam + CAM_DESIRED_ZOOM, g_cfg.close_zoom);
            wrf(cam + CAM_CURRENT_ZOOM, g_cfg.close_zoom);
            g_pitch = rdf(cam + CAM_CURRENT_PITCH);
            g_pitch_valid = 1;
            g_pitch_follow_vanilla = 0;
            set_pitch_target_t(g_cfg.pitch_center_deg, g_cfg.pitch_transition_speed);
        }
        apply_close_view_defs(singleton, flags);
        tlog("close-view ON (cam=%#llx): zoom -> %.2f, fov %.1f/%.1f, horiz=%.2f vert=%.2f, lock=%d -> fovClose=%.2f h=%.2f v=%.2f, pitch -> %.1f (from %.2f) transition=%.2fs",
             (unsigned long long)cam, g_cfg.close_zoom, g_cfg.close_fov, g_cfg.combat_fov, g_cfg.close_horiz, g_cfg.close_vert,
             g_cfg.position_lock, rdf(singleton + DEF_EXP + DEF_FOV_CLOSE), rdf(singleton + DEF_EXP + DEF_HORIZ_MULT),
             rdf(singleton + DEF_EXP + DEF_VERT_MULT), g_cfg.pitch_center_deg, g_pitch, (double)g_close_transition_timer);
    }
    /* ON -> OFF */
    if (!g_cur->close_view && g_active) {
        g_active = 0;
        g_view_applied = 0;
        g_cur->close_enter_zoom_active = 0;
        g_cur->zoom_mode = 0; /* far view starts in free-look pitch mode; tap R3 for zoom mode */
        restore_baselines(singleton);
        if (cam_ok) {
            wrf(cam + CAM_DESIRED_ZOOM, g_cfg.far_zoom);
            wrf(cam + CAM_CURRENT_ZOOM, g_cfg.far_zoom);
            g_pitch = rdf(cam + CAM_CURRENT_PITCH);
            g_pitch_valid = 1;
            if (is_vanilla_far_active()) {
                /* VanillaFarCamera: let the pitch glide to the game's native zoom-dependent default (as vanilla
                 * does on zoom-out), then track it until the player tilts the camera with the right stick. */
                g_pitch_follow_vanilla = 1;
                g_pitch_has_target = 0;
            } else {
                g_pitch_follow_vanilla = 0;
                set_pitch_target_t(g_cfg.pitch_far_deg, g_cfg.pitch_transition_speed);
            }
        }
        reset_filters();
        g_cur->floor_lift = 0.f;
        save_camera_state();
        g_close_transition_timer = close_transition_seconds();
        g_selector_mode = 0; g_selector_reliable = 0; g_cast_blend = 0.f;
        g_action_suspend = 0; g_selector_active = 0; g_genuinely_targeting = 0;
        g_prev_active_close_view = 0;
        tlog("close-view OFF (cam=%#llx): restored fovClose=%.2f h=%.2f v=%.2f, zoom -> %.2f",
             (unsigned long long)cam, rdf(singleton + DEF_EXP + DEF_FOV_CLOSE), rdf(singleton + DEF_EXP + DEF_HORIZ_MULT),
             rdf(singleton + DEF_EXP + DEF_VERT_MULT), g_cfg.far_zoom);
        return;
    }

    /* remember the pre-UpdateCamera zoom in far view so post_update can cancel the game's native
     * trigger zoom while L2/R2 are remapped to pitch (upstream HandleCameraInput behaviour) */
    g_cur->zoom_pre_valid = 0;
    if (!g_active && cam_ok && !is_vanilla_far_active()) {
        g_cur->zoom_pre_desired = rdf(cam + CAM_DESIRED_ZOOM);
        g_cur->zoom_pre_current = rdf(cam + CAM_CURRENT_ZOOM);
        g_cur->zoom_pre_valid = 1;
    }

    /* close-view transition timer decay (upstream ApplyZoomToggleCameraOverrides) */
    if (g_close_transition_timer > 0.f) {
        g_close_transition_timer -= pre_dt;
        if (g_close_transition_timer < 0.f) g_close_transition_timer = 0.f;
    }

    /* action mode / selector detection (upstream UpdateActionModeSuspend) */
    update_action_mode(cam, cam_ok, flags, pre_dt);
    update_script_bridge(cam, cam_ok, flags, now_sec());

    /* v0.30: native cursor/selector mode (L3 toggle-input-mode in exploration, inputController+0x20) is
     * incompatible with our selector close framing on PS5: forcing desiredZoom 5.0 + pitch 40 + close FOV/offsets
     * on the native cursor camera put the camera inside the character / geometry (black screen). Mirror vanilla
     * cursor mode instead: suspend close-view framing (default defs, far_zoom, vanilla pitch, native root) until
     * the cursor mode exits, then resume close view. */
    /* PS5 cursor mode (L3 toggle-input-mode) is tracked via our L3-tap selector toggle (g_l3_selector_active,
     * cleared by Circle like the native cursor) and the upstream inputController+0x20 flag when set (PC layout;
     * 0 on PS5 retail). In cursor mode close-view framing is suspended -> vanilla pulled-back cursor camera. */
    /* v0.73: cpos==0 alone is NOT enough: wildshape transitions zero cam+0xC4/C8/CC for ~3 s while not in cursor
     * mode, which previously suspended close framing and snapped zoom to far_zoom (10.0). Only treat the zero
     * position as cursor mode when action/selector state is actually active (or L3/native selector is set). */
    const int cpos_cursor = (g_cur->cpos_zero_n >= 4 && g_selector_active);
    const int cursor_selector_mode = g_active && !raw_combat_or_tb(flags) && (g_native_selector || g_l3_selector_active || cpos_cursor);
    g_pitch_passthrough = cursor_selector_mode;
    /* v0.16: cave hook (inlined UpdateCamera input dispatch) zeroes native ZoomIn/ZoomOut (ids 0x68/0x69)
     * whenever we own zoom/pitch: close view (zoom locked) or pitch unlocked in exploration. v0.31: not in
     * cursor mode, where native trigger zoom is left untouched like vanilla. */
    g_zero_zoom_on = (!cursor_selector_mode && (g_cur->close_view || ttpc::IsPitchUnlockedForMode(flags, g_cfg.immersive_mode != 0, g_cfg.pitch_unlock != 0))) ? 1 : 0;
    /* v0.38: our trigger remap owns L2/R2 in gameplay (close view, or pitch unlocked outside vanilla-far) ->
     * hide L2/R2 from the game's pad reads so holding R2 only pitches (no native radial wheel / native zoom). */
    {
        const int unlocked_p2 = ttpc::IsPitchUnlockedForMode(flags, g_cfg.immersive_mode != 0, g_cfg.pitch_unlock != 0);
        const int l3_held = (g_pad_buttons & 0x2) != 0;
        /* v0.39: in close view, hold L3 + R2/L2 passes the triggers through to the game again -> the native radial /
         * character wheel opens (plain R2/L2 still only pitches, wheel stays suppressed). In far view L3+triggers
         * remains our far zoom (triggers stay blocked there). */
        const int own_trig = g_cfg.trigger_pitch && !cursor_selector_mode && !(l3_held && g_active) &&
                             (g_active || (unlocked_p2 && !is_vanilla_far_active()));
        g_block_triggers_asm = own_trig ? 1 : 0;
        g_block_triggers_ts = (unsigned long long)monotonic_us();
    }
    /* v0.53: upstream ApplyZoomToggleCameraOverrides lines 219-234: when the native combat / turn-based /
     * tactical state flips while close view is on, reset desiredZoom/currentZoom_160 to far zoom (entering) or
     * close zoom (leaving) and clear action-mode suspend (SetActionModeSuspend(false)). */
    {
        const int native_c = is_combat_tb_tactical(flags);
        if (!g_cur->prev_native_cb_init) {
            g_cur->prev_native_cb_init = 1;
            g_cur->prev_native_combat_or_tb = native_c;
        } else if (native_c != g_cur->prev_native_combat_or_tb) {
            g_cur->prev_native_combat_or_tb = native_c;
            if (g_active && cam_ok) {
                const float z = native_c ? g_cfg.far_zoom : g_cfg.close_zoom;
                wrf(cam + CAM_DESIRED_ZOOM, z);
                wrf(cam + CAM_CURRENT_ZOOM, z);
                if (native_c) set_action_suspend(cam, flags, 0);
                tlog("nativeCombatOrTB -> %d: zoom -> %.2f (close_view=%d flags=%#x)", native_c, z, g_active, flags);
            }
        }
    }
    /* close-view framing active? (upstream ShouldApplyCloseViewFraming) */
    const int want_view = g_active && should_apply_close_view_framing(flags) && !cursor_selector_mode;
    if (want_view != g_view_applied) {
        g_view_applied = want_view;
        reset_filters();
        g_height_resample_pending = 1;
        if (want_view) {
            if (cam_ok) {
                /* far -> close: remember the zoom we are leaving so the zoom-in eases instead of snapping (the
                 * native spring gives the close -> far direction its smooth zoom-out). */
                float start_zoom = rdf(cam + CAM_CURRENT_ZOOM_A);
                if (!(start_zoom > 0.05f && start_zoom < 500.f)) start_zoom = g_cfg.far_zoom;
                g_cur->floor_clip_eased_zoom = start_zoom;
                g_cur->close_enter_zoom_active = 1;
                g_cur->close_enter_blend = 0.f;
                wrf(cam + CAM_DESIRED_ZOOM, g_cfg.close_zoom);
                wrf(cam + CAM_CURRENT_ZOOM, g_cfg.close_zoom);
                g_pitch = rdf(cam + CAM_CURRENT_PITCH);
                g_pitch_valid = 1;
                g_pitch_follow_vanilla = 0;
                set_pitch_target_t(g_cfg.pitch_center_deg, g_cfg.pitch_transition_speed);
            }
            tlog("close-view framing RESUMED (flags=%#x)", flags);
        } else if (cursor_selector_mode) {
            g_cur->close_enter_zoom_active = 0;
            restore_baselines(singleton);
            if (cam_ok) {
                wrf(cam + CAM_DESIRED_ZOOM, g_cfg.far_zoom);
                wrf(cam + CAM_CURRENT_ZOOM, g_cfg.far_zoom);
            }
            g_pitch_valid = 0;
            g_pitch_has_target = 0;
            tlog("close-view framing SUSPENDED (cursor/selector mode, flags=%#x)", flags);
        } else {
            g_cur->close_enter_zoom_active = 0;
            restore_baselines(singleton);
            if (cam_ok) {
                wrf(cam + CAM_DESIRED_ZOOM, g_cfg.far_zoom);
                wrf(cam + CAM_CURRENT_ZOOM, g_cfg.far_zoom);
                g_pitch = rdf(cam + CAM_CURRENT_PITCH);
                g_pitch_valid = 1;
                if (is_vanilla_far_active()) {
                    g_pitch_follow_vanilla = 1;
                    g_pitch_has_target = 0;
                } else {
                    g_pitch_follow_vanilla = 0;
                    set_pitch_target_t(g_cfg.pitch_far_deg, g_cfg.pitch_transition_speed);
                }
            }
            tlog("close-view framing SUSPENDED (flags=%#x combat=%d tactical=%d rawCombat=%d ftb=%d immersive=%d)",
                 flags, (flags & 1u) != 0, (flags & 4u) != 0, raw_combat_or_tb(flags), g_eff_ftb, g_cfg.immersive_mode);
        }
    }
    const int close_view_just_activated = (want_view && !g_prev_active_close_view);
    if (close_view_just_activated) g_height_resample_pending = 1;
    g_prev_active_close_view = want_view;

    /* enemy turn forces height ratio 1.0 (upstream; needs client_state.json snapshot) */
    g_eff_height_ratio = g_height_ratio;
    {
        int sm = 0, ia = 1, et = 0;
        if (find_snapshot_for_player(&sm, &ia, &et) && et) g_eff_height_ratio = 1.0f;
    }

    if (g_view_applied) {
        /* the game can swap camera objects (load, character switch): re-apply close zoom on a new object */
        if (cam_ok && cam != g_last_cam) {
            wrf(cam + CAM_DESIRED_ZOOM, g_cfg.close_zoom);
            wrf(cam + CAM_CURRENT_ZOOM, g_cfg.close_zoom);
            /* v0.16: do NOT reset the One-Euro position filter on camera object change: the game swaps the
             * current camera object very frequently (30+ objects per session, sometimes alternating every
             * frame); resetting made the filtered root snap between lagged and exact -> rubberband glitches. */
            static uint64_t s_last_newcam_log = 0;
            if (g_calls - s_last_newcam_log >= 120) {
                s_last_newcam_log = g_calls;
                tlog("new camera object %#llx while close-view ON -> zoom %.2f", (unsigned long long)cam, g_cfg.close_zoom);
            }
        }
        apply_close_view_defs(singleton, flags);
    } else if (!is_vanilla_far_active()) {
        /* v0.53: upstream non-close branch (far-view defaults, far FOV, persistent zoom limits) every frame */
        apply_far_view_defs(singleton);
    }

    /* selector zoom + exploration selector pitch (upstream CloseViewFraming.cpp lines 449-480) */
    g_selector_mode = 0; g_selector_reliable = 0;
    if (cam_ok && g_active && !is_combat_tb_tactical(flags) && !cursor_selector_mode) {
        const int reliable_selector = raw_combat_or_tb(flags);
        const int selector_mode = should_release_position_lock(flags) && (reliable_selector || g_close_transition_timer <= 0.f);
        g_selector_mode = selector_mode; g_selector_reliable = reliable_selector;
        if (!reliable_selector) {
            if (!g_exploration_selector_pitch_init || selector_mode != g_prev_exploration_selector_mode) {
                g_exploration_selector_pitch_init = 1;
                g_prev_exploration_selector_mode = selector_mode;
                set_pitch_target_t(selector_mode ? g_cfg.pitch_far_deg : g_cfg.pitch_center_deg, g_cfg.pitch_transition_speed);
                tlog("exploration selector=%d -> pitch target %.1f (transitionTimer=%.2f actionSuspend=%d selectorActive=%d)",
                     selector_mode, g_pitch_target, (double)g_close_transition_timer, g_action_suspend, g_selector_active);
            }
        }
        if (selector_mode) {
            wrf(cam + CAM_DESIRED_ZOOM, reliable_selector ? g_cfg.selector_close_value : g_cfg.cast_min_zoom);
        } else {
            const float close_zoom_value = g_cfg.close_zoom + g_run_zoom + eff_beast_zoom_push(g_eff_height_ratio) + (g_eff_planar_active ? g_eff_pz : 0.f);
            wrf(cam + CAM_DESIRED_ZOOM, close_zoom_value);
            wrf(cam + CAM_CURRENT_ZOOM, close_zoom_value);
        }
    }


    /* immersive combat: delayed targeting 0.4 s + pitch target 40 (targeting) / 8 (action), speed 6 */
    {
        const int raw_c = raw_combat_or_tb(flags);
        if (g_active && g_cfg.immersive_mode && raw_c) {
            if (g_genuinely_targeting) {
                g_combat_selector_entry_delay_timer += pre_dt;
                if (g_combat_selector_entry_delay_timer >= 0.4f) g_delayed_targeting_for_combat = 1;
            } else {
                g_combat_selector_entry_delay_timer = 0.f;
                g_delayed_targeting_for_combat = 0;
            }
        }
    }
    {
        const int raw_c = raw_combat_or_tb(flags);
        const int immersive_combat_close_view = g_active && g_cfg.immersive_mode && raw_c;
        if (immersive_combat_close_view) {
            /* v0.92: entering combat no longer commands pitch 8 (kCombatActionPitch): that reset the player's
             * manually pitched view (e.g. looking down at the enemies) and tilted the camera away from them.
             * Only react to a genuine delayedTargeting change (aiming/selector phase) or entering combat while
             * already in the targeting phase. */
            const int delayed_changed = g_delayed_targeting_for_combat != g_prev_genuinely_targeting_pitch;
            const int entered_targeting = !g_prev_immersive_combat_close_view && g_delayed_targeting_for_combat;
            if (delayed_changed || entered_targeting) {
                set_pitch_target_t(g_delayed_targeting_for_combat ? g_cfg.pitch_far_deg : g_cfg.pitch_center_deg, 6.0f);
                tlog("immersive combat pitch target=%.1f (delayedTargeting=%d, speed 6)", g_pitch_target, g_delayed_targeting_for_combat);
            } else if (!g_prev_immersive_combat_close_view) {
                tlog("immersive combat: pitch preserved (%.2f) on combat entry (no pitch target)", (double)g_pitch);
            }
            g_prev_genuinely_targeting_pitch = g_delayed_targeting_for_combat;
        }
        g_prev_immersive_combat_close_view = immersive_combat_close_view;
    }

    /* cast blend + combat action camera (upstream lines 519-559). v0.53: runs in every view (upstream gates
     * only on character && camera && immersive mode), so aiming in far view also blends FOV/vert/zoom to the
     * cast camera (cast_min_zoom 5.0, close FOV 40 / combat action FOV 50) and back. combatActionCamera still
     * requires close view (upstream pd.closeViewMode && immersive && rawCombatOrTB). */
    if (g_char && cam_ok && g_cfg.immersive_mode && !cursor_selector_mode && !is_vanilla_far_active()) {
        const int raw_c = raw_combat_or_tb(flags);
        const int combat_action_camera = g_active && g_cfg.immersive_mode && raw_c;
        const float blend_speed = combat_action_camera ? 30.f : 6.f;
        const int targeting_signal = combat_action_camera ? g_delayed_targeting_for_combat : g_genuinely_targeting;
        g_cast_blend = ttpc::InterpTo(g_cast_blend, targeting_signal ? 1.f : 0.f, pre_dt, blend_speed);
        if (g_cast_blend > 0.001f) {
            const float cast_fov = combat_action_camera ? g_cfg.combat_action_fov : g_cfg.close_fov;
            const float cast_vert = 0.7f * g_eff_height_ratio + g_crouch_cur;
            const float cast_zoom = combat_action_camera ? g_cfg.combat_action_zoom : g_cfg.cast_min_zoom;
            const float blend = g_cast_blend;
            const uint64_t def = current_def_for(singleton, flags);
            if (def) {
                wrf(def + DEF_FOV_CLOSE, ttpc::InterpTo(rdf(def + DEF_FOV_CLOSE), cast_fov, blend, 1.f));
                wrf(def + DEF_VERT_MULT, ttpc::InterpTo(rdf(def + DEF_VERT_MULT), cast_vert, blend, 1.f));
            }
            const float lerped = ttpc::InterpTo(rdf(cam + CAM_CURRENT_ZOOM), cast_zoom, blend, 1.f);
            wrf(cam + CAM_DESIRED_ZOOM, lerped);
            wrf(cam + CAM_CURRENT_ZOOM, lerped);
        }
        if (combat_action_camera) {
            const float max_combat_zoom = ttpc::Max(g_cfg.selector_close_value, g_cfg.combat_action_zoom);
            if (rdf(cam + CAM_CURRENT_ZOOM) > max_combat_zoom) wrf(cam + CAM_CURRENT_ZOOM, max_combat_zoom);
            if (rdf(cam + CAM_DESIRED_ZOOM) > max_combat_zoom) wrf(cam + CAM_DESIRED_ZOOM, max_combat_zoom);
        }
    }

    g_last_cam = cam;
}

/* v0.57/v1.00/v1.01: upstream CameraController::AdjustCameraZoomForPitch, the far-view half of upstream's
 * Hook_AfterUpdateCameraZoom. v1.01: starts from the engine's own currentZoomA (0x54, already includes native
 * camera-arm collision), only steps DOWN, re-queries the real floor per step, writes only currentZoomA (0x54)
 * and leaves currentZoomB (0x58, zoom spring state) untouched (see floor_clip_zoom_at). Called from
 * ttpc_after_zoom_update for every frame that is NOT close view / selector when UnlockedPitchLimitClipping is on. */
static void far_floor_clip_update(uint64_t cam)
{
    const float z0 = rdf(cam + CAM_CURRENT_ZOOM_A);
    if (!(z0 > 0.5f && z0 < 500.f)) return;
    ttpc_cam_floor_clip_t r;
    ttpc_cam_floor_clip_at(cam, z0, &r);
    if (!r.clipped) return;
    wrf(cam + CAM_CURRENT_ZOOM_A, r.z);
    static uint64_t s_last_log_call = 0;
    static float s_last_log_zoom = -1.f;
    if (g_calls - s_last_log_call >= 30 || fabsf(r.z - s_last_log_zoom) > 0.25f) {
        s_last_log_call = g_calls;
        s_last_log_zoom = r.z;
        tlog("far floor clip: zoom %.2f -> %.2f (floor y=%.2f src=%d it=%d) slot=%d", z0, r.z, r.floor_y, r.src, r.iters,
             (g_cur == &g_slots[1]) ? 2 : 1);
    }
}

/* v0.52: upstream CameraController::AdjustCameraZoomForPitch is absent on PS5 (GetFloorLevel not located), but
 * the close-view half of upstream's Hook_AfterUpdateCameraZoom is fully portable: while close view (or selector)
 * is active, override the native collision-limited zoom with the eased desiredZoom so the camera keeps the full
 * close distance (2.50 m) at every pitch. Called from the mid-UpdateCamera cave at 0x38ba9c1, i.e. after the
 * native zoom spring and before the camera position (unkRootB + rot * currentZoomA) is computed. */
extern "C" void ttpc_after_zoom_update(unsigned long long cam)
{
    if (g_cur == &g_dummy_slot) {
        /* v0.90: combat-intro hold - write EVERY held camera field at the cave, right before the native camera
         * position (unkRootB + rot * zoomA) is computed for this frame (v0.88 only wrote rot here and the root/zoom
         * writes in post_update had no visible effect on the intro camera). */
        SlotState *hs = g_hold_slot ? (SlotState *)g_hold_slot : 0;
        if (g_hold_active && hs && cam == g_hold_cam) {
            const uint32_t fl = rdu32(cam + CAM_FLAGS);
            const float pr = hs->pitch * 3.14159265f / 180.f;
            const float cp = cosf(pr), sp = sinf(pr);
            float rot[3] = { sinf(g_player_yaw) * cp, sp, cosf(g_player_yaw) * cp };
            wrvec3(cam + 0x70ULL, rot);
            wrvec3(cam + CAM_ROOT, g_player_hold_root);
            wrvec3(cam + CAM_DESIRED_ROOT, g_player_hold_root);
            wrvec3(cam + CAM_UNK_ROOT_A, g_player_hold_root);
            wrvec3(cam + CAM_UNK_ROOT_B, g_player_hold_root);
            float zt = raw_combat_or_tb(fl) ? g_cfg.selector_close_value : g_cfg.close_zoom;
            if (!(zt > 0.2f && zt < 30.f)) zt = 2.5f;
            wrf(cam + CAM_CURRENT_ZOOM_A, zt);
            wrf(cam + CAM_CURRENT_ZOOM_B, zt);
            wrf(cam + CAM_DESIRED_ZOOM, zt);
            wrf(cam + CAM_CURRENT_ZOOM, zt);
            wrf(cam + CAM_CURRENT_PITCH, hs->pitch);
            wrf(cam + CAM_HORIZ_PAN, 0.f); wrf(cam + CAM_VERT_PAN, 0.f);
        }
        return;
    }
    if (!MAX_PLAUSIBLE_PTR(cam)) return;
    /* v0.88: during a resume glide blend the camera direction vector from the foreign camera's last rot toward
     * the player camera's native rot (both root and direction interpolate -> no orientation cut). */
    if (g_cur->resume_glide_active && g_cur->resume_rot_valid) {
        const float dur = 0.55f;
        const float t = ttpc::Clamp(g_cur->resume_glide_elapsed / dur, 0.f, 1.f);
        const float sm = t * t * (3.f - 2.f * t);
        float nr[3]; rdvec3(cam + 0x70ULL, nr);
        float rr[3];
        for (int k = 0; k < 3; ++k) rr[k] = g_cur->resume_rot_start[k] * (1.f - sm) + nr[k] * sm;
        const float rl = sqrtf(rr[0] * rr[0] + rr[1] * rr[1] + rr[2] * rr[2]);
        if (rl > 1e-4f) { rr[0] /= rl; rr[1] /= rl; rr[2] /= rl; wrvec3(cam + 0x70ULL, rr); }
    }
    const uint32_t fl = rdu32(cam + CAM_FLAGS);
    if (is_vanilla_far_active()) {
        g_cur->floor_clip_eased_zoom = -1.f;
        g_cur->close_enter_zoom_active = 0;
        return;
    }
    const int close_view_mode = g_active && !g_action_suspend && !is_combat_tb_tactical(fl);
    const int allow_floor_clip = close_view_mode || (g_selector_active && g_view_applied);
    if (allow_floor_clip) {
        float target_zoom = rdf(cam + CAM_DESIRED_ZOOM);
        /* v0.85: at the exploration->combat flip the native update transiently writes desiredZoom=15.0; the
         * floor-clip ease then pulled currentZoomA/B out to ~3.4 for a frame before post restored 2.9, which
         * read as an intentional "pull away quickly then zoom back in" at combat entry. While zoom is locked and
         * no cast blend is running, use the same target the post zoom_lock block uses. */
        if (g_view_applied && g_cfg.zoom_lock && !(g_cast_blend > 0.001f)) {
            if (g_selector_mode) target_zoom = g_selector_reliable ? g_cfg.selector_close_value : g_cfg.cast_min_zoom;
            else target_zoom = g_cfg.close_zoom + g_run_zoom + eff_beast_zoom_push(g_eff_height_ratio) + (g_eff_planar_active ? g_eff_pz : 0.f);
        }
        if (target_zoom > 0.05f && target_zoom < 500.f) {
            if (g_cur->floor_clip_eased_zoom < 0.f) {
                g_cur->floor_clip_eased_zoom = target_zoom;
                g_cur->close_enter_zoom_active = 0;
            } else {
                const float adt = ttpc::Clamp(g_pre_dt > 0.f ? g_pre_dt : 1.f / 60.f, 0.f, 0.1f);
                /* Slow ease while entering close view (matches the native zoom-out time); after that the normal
                 * 0.12 s floor-clip/zoom-lock ease applies. */
                const float tau = g_cur->close_enter_zoom_active ? ttpc::kCloseEnterZoomEaseTau
                                                                 : ttpc::kCloseFloorClipEaseTau;
                const float alpha = ttpc::ZoomEaseAlpha(adt, tau);
                g_cur->floor_clip_eased_zoom += (target_zoom - g_cur->floor_clip_eased_zoom) * alpha;
                if (g_cur->close_enter_zoom_active && fabsf(target_zoom - g_cur->floor_clip_eased_zoom) < 0.01f) {
                    g_cur->floor_clip_eased_zoom = target_zoom;
                    g_cur->close_enter_zoom_active = 0;
                    g_cur->close_enter_blend = 1.f;
                }
            }
            /* v1.02: port-side improvement beyond upstream - also keep the close/selector view camera above the
             * floor by pulling the zoom in (upstream TTPC only runs AdjustCameraZoomForPitch in far view, so the
             * close camera sinks under the floor at steep up-look). The eased target state is left untouched, so
             * the camera eases back out to the normal close zoom when the clip releases. */
            float zw = g_cur->floor_clip_eased_zoom;
            ttpc_cam_floor_clip_t cr;
            ttpc_cam_floor_clip_at(cam, zw, &cr);
            const float z15c_before = rdf(cam + CAM_POS_ZOOM);
            const float zd_before = rdf(cam + 0xA4ULL);
            if (g_cfg.clip_debug && (g_calls % 12) == 0) {
                float droot_d[3], drot_d[3];
                rdvec3(cam + CAM_UNK_ROOT_B, droot_d); rdvec3(cam + 0x70ULL, drot_d);
                tlog("clipdbg: eased=%.3f clipped=%d final=%.3f floorY=%.2f src=%d it=%d rotY=%.3f yaw=%.3f root=(%.2f,%.2f,%.2f) z15c=%.3f z54=%.3f",
                     (double)g_cur->floor_clip_eased_zoom, cr.clipped, (double)zw, (double)cr.floor_y, cr.src, cr.iters,
                     (double)drot_d[1], (double)atan2f(drot_d[0], drot_d[2]),
                     (double)droot_d[0], (double)droot_d[1], (double)droot_d[2], (double)z15c_before,
                     (double)rdf(cam + CAM_CURRENT_ZOOM_A));
            }
            if (cr.clipped) {
                zw = cr.z;
                static uint64_t s_last_close_log_call = 0;
                static float s_last_close_log_zoom = -1.f;
                if (g_calls - s_last_close_log_call >= 30 || fabsf(zw - s_last_close_log_zoom) > 0.2f) {
                    s_last_close_log_call = g_calls;
                    s_last_close_log_zoom = zw;
                    tlog("close floor clip: zoom %.2f -> %.2f (floor y=%.2f src=%d it=%d z15c=%.2f zd=%.3f) slot=%d",
                         g_cur->floor_clip_eased_zoom, zw, cr.floor_y, cr.src, cr.iters, z15c_before, zd_before,
                         (g_cur == &g_slots[1]) ? 2 : 1);
                }
            }
            wrf(cam + CAM_CURRENT_ZOOM_A, zw);
            wrf(cam + CAM_CURRENT_ZOOM_B, zw);
            /* v1.03: the native position calc uses prevZoom_15C (0x38baa82: unkRootB + rot * [0x15c]) and only
             * copies 0x54 -> 0x15c under gates (zoomDelta / mode flags); write it directly so the clipped zoom
             * always reaches the rendered camera this frame. */
            wrf(cam + CAM_POS_ZOOM, zw);
        }
    } else {
        /* far view / non-close: upstream AdjustCameraZoomForPitch when Prevent Floor Clipping is enabled */
        if (g_cfg.unlocked_pitch_clipping) far_floor_clip_update(cam);
        g_cur->floor_clip_eased_zoom = rdf(cam + CAM_CURRENT_ZOOM_A);
        g_cur->close_enter_zoom_active = 0;
    }
}

/* v0.88: keep the player's close-view camera pose while the game's combat-intro ("Commence Battle!") cuts between
 * enemy cameras. Writes the cached player root, yaw (+ current pitch) and combat zoom into the active foreign camera
 * object every frame so the view stays on the character until the engine switches back to the player camera. */
static void hold_foreign_camera(void)
{
    const uint64_t cam = g_hold_cam;
    SlotState *hs = g_hold_slot ? (SlotState *)g_hold_slot : 0;
    if (!MAX_PLAUSIBLE_PTR(cam) || !hs) return;
    const uint32_t fl = rdu32(cam + CAM_FLAGS);
    const float dt = ttpc::Clamp(g_pre_dt > 0.f ? g_pre_dt : 1.f / 60.f, 0.f, 0.1f);
    if (hs->pitch_has_target) {
        hs->pitch = ttpc::InterpTo(hs->pitch, hs->pitch_target, dt, hs->pitch_trans_speed);
        if (fabsf(hs->pitch - hs->pitch_target) < 0.05f) { hs->pitch = hs->pitch_target; hs->pitch_has_target = 0; }
    }
    wrvec3(cam + CAM_ROOT, g_player_hold_root);
    wrvec3(cam + CAM_DESIRED_ROOT, g_player_hold_root);
    wrvec3(cam + CAM_UNK_ROOT_A, g_player_hold_root);
    wrvec3(cam + CAM_UNK_ROOT_B, g_player_hold_root);
    wrf(cam + CAM_HORIZ_PAN, 0.f); wrf(cam + CAM_VERT_PAN, 0.f);
    wrf(cam + CAM_CURRENT_PITCH, hs->pitch);
    float zt = raw_combat_or_tb(fl) ? g_cfg.selector_close_value : g_cfg.close_zoom;
    if (!(zt > 0.2f && zt < 30.f)) zt = 2.5f;
    /* v0.90 diagnostics: what native left in the camera fields just before our post writes */
    {
        float nr[3], nrot[3];
        rdvec3(cam + CAM_ROOT, nr); rdvec3(cam + 0x70ULL, nrot);
        static int hold_dbg_n = 0;
        const int hn = __sync_add_and_fetch(&hold_dbg_n, 1);
        if (hn <= 8 || (hn % 120) == 0) {
            tlog("hold post #%d: cam=%#llx fl=%#x native root=(%.2f,%.2f,%.2f) rot=(%.3f,%.3f,%.3f) dz=%.2f zA=%.2f p=%.1f -> hold root=(%.2f,%.2f,%.2f) rot=(%.3f,%.3f,%.3f) z=%.2f pitch=%.1f",
                 hn, (unsigned long long)cam, fl, nr[0], nr[1], nr[2], nrot[0], nrot[1], nrot[2],
                 (double)rdf(cam + CAM_DESIRED_ZOOM), (double)rdf(cam + CAM_CURRENT_ZOOM_A), (double)rdf(cam + CAM_CURRENT_PITCH),
                 g_player_hold_root[0], g_player_hold_root[1], g_player_hold_root[2],
                 (double)(sinf(g_player_yaw) * cosf(hs->pitch * 3.14159265f / 180.f)), (double)sinf(hs->pitch * 3.14159265f / 180.f),
                 (double)(cosf(g_player_yaw) * cosf(hs->pitch * 3.14159265f / 180.f)), (double)zt, (double)hs->pitch);
        }
    }
    wrf(cam + CAM_DESIRED_ZOOM, zt);
    wrf(cam + CAM_CURRENT_ZOOM, zt);
    wrf(cam + CAM_CURRENT_ZOOM_A, zt);
    wrf(cam + CAM_CURRENT_ZOOM_B, zt);
    const uint64_t singleton = g_singleton_slot ? rd64(g_singleton_slot) : 0;
    if (MAX_PLAUSIBLE_PTR(singleton)) apply_close_view_defs(singleton, fl);
}

static void post_update(void *ctx)
{
    /* v0.43 diagnostic: fields as left by native UpdateCamera (before our post writes) when log_period<=1 */
    if (g_cfg.log_period == 1 && ctx) {
        uint64_t dcam = 0; memcpy(&dcam, (const char *)ctx + 0x30, 8);
        if (MAX_PLAUSIBLE_PTR(dcam)) {
            float r0[3], d0[3];
            rdvec3(dcam + CAM_ROOT, r0); rdvec3(dcam + CAM_DESIRED_ROOT, d0);
            tlog("nat #%llu root=(%.3f,%.3f,%.3f) droot=(%.3f,%.3f,%.3f) zA=%.3f zB=%.3f dz=%.3f z160=%.3f rot=(%.3f,%.3f,%.3f) p164=%.2f",
                 (unsigned long long)g_calls, r0[0], r0[1], r0[2], d0[0], d0[1], d0[2],
                 (double)rdf(dcam + CAM_CURRENT_ZOOM_A), (double)rdf(dcam + CAM_CURRENT_ZOOM_B), (double)rdf(dcam + CAM_DESIRED_ZOOM),
                 (double)rdf(dcam + CAM_CURRENT_ZOOM), (double)rdf(dcam + 0x70ULL), (double)rdf(dcam + 0x74ULL), (double)rdf(dcam + 0x78ULL),
                 (double)rdf(dcam + CAM_CURRENT_PITCH));
        }
    }
    if (g_pspeed_overridden) {
        const uint64_t sing = g_singleton_slot ? rd64(g_singleton_slot) : 0;
        if (MAX_PLAUSIBLE_PTR(sing)) {
            for (int d = 0; d < 4; ++d) {
                const uint64_t def = sing + g_pspeed_defs[d];
                for (int f = 0; f < 3; ++f) wrf(def + g_pspeed_flds[f], g_pspeed_saved[d][f]);
            }
        }
        g_pspeed_overridden = 0;
    }
    if (g_cur == &g_dummy_slot) {
        if (g_hold_active) hold_foreign_camera();
        return;
    }
    uint64_t cam = 0;
    if (ctx) memcpy(&cam, (const char *)ctx + 0x30, 8);
    if (!MAX_PLAUSIBLE_PTR(cam)) return;

    float dz = rdf(cam + CAM_DESIRED_ZOOM);
    float z160 = rdf(cam + CAM_CURRENT_ZOOM);

    /* cancel native trigger zoom while pitch is unlocked in exploration and L2/R2 adjust pitch (L3 not held) */
    if (g_cur->zoom_pre_valid) {
        const float trig_c = ((float)g_pad_l2 - (float)g_pad_r2) / 255.f;
        const uint32_t fl_c = rdu32(cam + CAM_FLAGS);
        if (ttpc::ShouldCancelNativeTriggerZoom(g_active != 0, g_cfg.trigger_pitch != 0, (g_pad_buttons & 0x2) != 0,
                                               is_vanilla_far_active(), fl_c, g_cfg.immersive_mode != 0,
                                               g_cfg.pitch_unlock != 0, trig_c)) {
            wrf(cam + CAM_DESIRED_ZOOM, g_cur->zoom_pre_desired);
            wrf(cam + CAM_CURRENT_ZOOM, g_cur->zoom_pre_current);
            dz = g_cur->zoom_pre_desired;
            z160 = g_cur->zoom_pre_current;
        }
    }
    g_cur->zoom_pre_valid = 0;

    /* far-view zoom. Two ways:
     *   1. hold L3 + L2/R2 (L3 is the modifier; the pad hooks hide L3 and L2/R2 from the game so no cursor mode or
     *      radial/side menus open while zooming);
     *   2. tap R3 to toggle zoom mode, then right stick up/down zooms (up = in, down = out), tap R3 again to exit.
     * Both scale by ControllerZoomMult and use the same far_zoom_rate. Works in modded far view and with
     * VanillaFarCamera (the range then comes from the baseline camera definition). */
    if (!g_active && g_cam_gameplay) {
        float zinput = 0.f;
        const char *zsrc = 0;
        if (g_pad_buttons & 0x2) {
            zinput = ((float)g_pad_l2 - (float)g_pad_r2) / 255.f; /* L3 held: L2 = out (+), R2 = in (-) */
            if (fabsf(zinput) > 0.05f) zsrc = "L3+L2/R2";
        } else if (g_cur->zoom_mode) {
            const float in = ((float)g_pad_ry - 128.f) / 128.f;
            const float zdz = g_cfg.pitch_deadzone;
            if (fabsf(in) > zdz) {
                zinput = (in < 0.f ? -1.f : 1.f) * (fabsf(in) - zdz) * (1.f / (1.f - zdz)); /* stick up (ry<128) = in */
                zsrc = "R3 zoom mode";
            }
        }
        if (zsrc) {
            const uint64_t singleton = g_singleton_slot ? rd64(g_singleton_slot) : 0;
            const uint32_t fl = rdu32(cam + CAM_FLAGS);
            const uint64_t def = current_def_for(singleton, fl);
            float minZ = def ? rdf(def + DEF_MIN_ZOOM) : 3.5f;
            float maxZ = def ? rdf(def + DEF_MAX_ZOOM) : 32.0f;
            if (!(minZ > 0.1f && minZ < 100.f)) minZ = 3.5f;
            if (!(maxZ > minZ && maxZ < 200.f)) maxZ = 32.0f;
            const float dt = ttpc::Clamp(g_pre_dt > 0.f ? g_pre_dt : 1.f / 60.f, 0.f, 0.1f);
            float nz = dz + zinput * g_cfg.far_zoom_rate * g_cfg.controller_zoom_mult * dt;
            nz = ttpc::Clamp(nz, minZ, maxZ);
            wrf(cam + CAM_DESIRED_ZOOM, nz);
            wrf(cam + CAM_CURRENT_ZOOM, nz);
            g_l3_used_for_zoom = 1;
            dz = z160 = nz;
            if (g_calls - g_last_zoom_log_call >= 30) {
                g_last_zoom_log_call = g_calls;
                tlog("far zoom (%s): input=%.2f -> desiredZoom=%.2f currentZoom=%.2f (range %.1f..%.1f)", zsrc, zinput, nz, nz, minZ, maxZ);
            }
        }
    }

    /* upstream sanity guard: the game sometimes produces absurd zoom values */
    const int dz_sane = dz >= -500.f && dz <= 500.f;
    const int z_sane = z160 >= -500.f && z160 <= 500.f;
    if (!dz_sane || !z_sane) {
        const float fb = g_view_applied ? g_cfg.close_zoom : g_cfg.far_zoom;
        wrf(cam + CAM_DESIRED_ZOOM, fb);
        wrf(cam + CAM_CURRENT_ZOOM, fb);
        if (g_cfg.log_period >= 0) {
            tlog("zoom sanity fallback: desiredZoom=%.2f currentZoom=%.2f -> %.2f", dz, z160, fb);
        }
        dz = z160 = fb;
    }

    /* ---- running speed ramp (upstream CloseViewFraming.cpp): speed of desiredCameraRootPos above 2.6 m/s
     * raises the close-view FOV (default +5) and pulls zoom in (default -0.1), eased in/out at speed 4. ---- */
    if (g_view_applied) {
        const double now = now_sec();
        float dt = g_run_dt;
        if (g_run_last_t > 0.0 && now > g_run_last_t) {
            const double raw = now - g_run_last_t;
            if (raw > 0.0005 && raw < 0.2) {
                g_run_dt += ((float)raw - g_run_dt) * 0.1f;
                dt = g_run_dt;
            } else {
                g_run_dt = 1.f / 60.f;
                dt = g_run_dt;
                g_run_have_prev = 0;
            }
        }
        g_run_last_t = now;

        float droot[3];
        rdvec3(cam + CAM_DESIRED_ROOT, droot);
        float speed = 0.f;
        if (g_run_have_prev) {
            const float dx = droot[0] - g_run_prev_root[0];
            const float dy = droot[1] - g_run_prev_root[1];
            const float dz2 = droot[2] - g_run_prev_root[2];
            const float dist = sqrtf(dx * dx + dy * dy + dz2 * dz2);
            speed = dt > 0.f ? dist / dt : 0.f;
        }
        if (g_cfg.debug_speed_mps > 0.f) { speed = g_cfg.debug_speed_mps; g_run_speed_lp = speed; }
        else {
            /* v0.16: low-pass the measured speed: dt/position jitter made the speed flicker around the
             * 2.6 m/s running threshold, pulsing the running FOV +5 / zoom -0.1 ramp (visible zoom pulsing). */
            if (speed > 12.f) speed = g_run_speed_lp; /* ignore camera-object/teleport discontinuities */
            const float sp_alpha = dt / (dt + 0.25f);
            g_run_speed_lp += (speed - g_run_speed_lp) * sp_alpha;
        }
        g_run_prev_root[0] = droot[0]; g_run_prev_root[1] = droot[1]; g_run_prev_root[2] = droot[2];
        g_run_have_prev = 1;

        const float rawRamp = ttpc::RunningRampForSpeed(g_run_speed_lp);
        const float targetFov = ttpc::ScaleBySpeedRamp(g_cfg.running_fov_increase, rawRamp);
        const float targetZoom = ttpc::ScaleBySpeedRamp(g_cfg.running_zoom_increase, rawRamp);
        const float targetHoriz = ttpc::ScaleBySpeedRamp(g_cfg.running_horiz_increase, rawRamp);
        const float targetVert = ttpc::ScaleBySpeedRamp(g_cfg.running_vert_increase, rawRamp);
        g_run_fov = ttpc::InterpTo(g_run_fov, targetFov, dt, g_cfg.running_interp_speed);
        g_run_zoom = ttpc::InterpTo(g_run_zoom, targetZoom, dt, g_cfg.running_interp_speed);
        g_run_horiz = ttpc::InterpTo(g_run_horiz, targetHoriz, dt, g_cfg.running_interp_speed);
        g_run_vert = ttpc::InterpTo(g_run_vert, targetVert, dt, g_cfg.running_interp_speed);
        /* elemental / planar flyers: small vertical lift while moving (upstream kElementalMovingOffsetAmount 0.05, >= 0.3 m/s) */
        const int elevate = g_eff_elemental || (g_eff_planar_active && g_eff_planar_elevate);
        const float targetIdle = (elevate && speed >= 0.3f) ? 0.05f : 0.f;
        g_elemental_idle = ttpc::InterpTo(g_elemental_idle, targetIdle, dt, 4.0f);
    } else {
        g_run_fov = g_run_zoom = g_run_horiz = g_run_vert = 0.f;
        g_elemental_idle = 0.f;
        g_run_have_prev = 0;
        g_run_last_t = 0.0;
        g_run_speed_lp = 0.f;
    }

    if (g_view_applied && g_cfg.zoom_lock && !(g_cast_blend > 0.001f)) {
        /* upstream: while close view is active the zoom input is suppressed; camera stays at the selector zoom
         * (combat / selector mode) or the close zoom + running + beast/planar pushes */
        float targetZoom;
        if (g_selector_mode) targetZoom = g_selector_reliable ? g_cfg.selector_close_value : g_cfg.cast_min_zoom;
        else targetZoom = g_cfg.close_zoom + g_run_zoom + eff_beast_zoom_push(g_eff_height_ratio) + (g_eff_planar_active ? g_eff_pz : 0.f);
        if (fabsf(dz - targetZoom) > 0.001f || fabsf(z160 - targetZoom) > 0.001f) {
            wrf(cam + CAM_DESIRED_ZOOM, targetZoom);
            wrf(cam + CAM_CURRENT_ZOOM, targetZoom);
            dz = z160 = targetZoom;
        }
    }

    if (g_view_applied && g_cfg.position_lock && !should_release_position_lock(rdu32(cam + CAM_FLAGS))) {
        double now = 0.0;
        struct timespec ts;
        if (clock_gettime(CLOCK_MONOTONIC, &ts) == 0) now = (double)ts.tv_sec + (double)ts.tv_nsec * 1e-9;
        float dt = g_smoothed_dt;
        int dt_ok = 0;
        if (g_have_time && now > g_last_time) {
            double raw = now - g_last_time;
            if (raw > 0.0 && raw < 0.2) {
                /* v0.53 upstream CameraUpdateHook kDtHistorySize=5: median of the last 5 frame dts, then
                 * smoothedDt += (median - smoothedDt) * kDtSmoothingStrength (0.05). */
                g_cur->dt_hist[g_cur->dt_hist_idx] = (float)raw;
                g_cur->dt_hist_idx = (g_cur->dt_hist_idx + 1) % 5;
                if (g_cur->dt_hist_count < 5) g_cur->dt_hist_count++;
                float sorted[5];
                for (int i = 0; i < g_cur->dt_hist_count; ++i) sorted[i] = g_cur->dt_hist[i];
                for (int i = 1; i < g_cur->dt_hist_count; ++i) {
                    const float key = sorted[i];
                    int j = i - 1;
                    while (j >= 0 && sorted[j] > key) { sorted[j + 1] = sorted[j]; --j; }
                    sorted[j + 1] = key;
                }
                const float med = sorted[g_cur->dt_hist_count / 2];
                g_smoothed_dt += (med - g_smoothed_dt) * 0.05f;
                dt = g_smoothed_dt;
                dt_ok = 1;
            } else {
                g_smoothed_dt = 1.f / 60.f;
                g_cur->dt_hist_count = 0;
                g_cur->dt_hist_idx = 0;
                dt = g_smoothed_dt;
                reset_filters();
            }
        }
        g_last_time = now;
        g_have_time = 1;

        /* v0.74: during wildshape transitions the game zeroes cam+0xC4/C8/CC and briefly moves desiredCameraRoot
         * ~10 m sideways before restoring it. Hold the previous locked root while cpos==0 instead of following
         * that transient desired root (observed spider form: x 9.77 -> 20.19 -> 9.79 in ttpc.log). */
        if (g_cur->cpos_zero_n > 0 && g_cur->cpos_hold_valid) {
            float hold[3] = { g_cur->cpos_hold_root[0], g_cur->cpos_hold_root[1], g_cur->cpos_hold_root[2] };
            wrvec3(cam + CAM_ROOT, hold);
            wrvec3(cam + CAM_UNK_ROOT_A, hold);
            wrvec3(cam + CAM_UNK_ROOT_B, hold);
            wrf(cam + CAM_HORIZ_PAN, 0.f);
            wrf(cam + CAM_VERT_PAN, 0.f);
            g_cur->cpos_hold_resume = 1;
            g_cur->floor_lift = 0.f;
        } else {
        if (g_cur->cpos_hold_resume) {
            g_euro_x.Reset(); g_euro_y.Reset(); g_euro_z.Reset(); g_cur->cpos_hold_resume = 0;
            if (g_cfg.char_switch_duration > 0.f) {
                float tgt[3];
                rdvec3(cam + CAM_DESIRED_ROOT, tgt);
                const float dx = tgt[0] - g_cur->cpos_hold_root[0];
                const float dy = tgt[1] - g_cur->cpos_hold_root[1];
                const float dz = tgt[2] - g_cur->cpos_hold_root[2];
                const float d2 = dx * dx + dy * dy + dz * dz;
                if (d2 <= 2.5f * 2.5f) { /* v0.76: only short form-height transitions; teleports/loads snap normally */
                    memcpy(g_glide_start, g_cur->cpos_hold_root, sizeof(g_glide_start));
                    g_glide_elapsed = 0.f;
                    g_in_glide = 1;
                    tlog("transition glide START: start=(%.2f,%.2f,%.2f) target=(%.2f,%.2f,%.2f) dur=%.2f",
                         (double)g_glide_start[0], (double)g_glide_start[1], (double)g_glide_start[2],
                         (double)tgt[0], (double)tgt[1], (double)tgt[2], (double)g_cfg.char_switch_duration);
                } else {
                    tlog("transition glide SKIP (distance %.2fm): target=(%.2f,%.2f,%.2f)", (double)sqrtf(d2),
                         (double)tgt[0], (double)tgt[1], (double)tgt[2]);
                }
            }
        }
        float target[3];
        rdvec3(cam + CAM_DESIRED_ROOT, target);
        float filtered[3];
        if (!dt_ok || !g_euro_x.initialized) {
            filtered[0] = g_euro_x.Filter(target[0], 1.f / 60.f, g_cfg.one_euro_min_cutoff, g_cfg.one_euro_beta, g_cfg.one_euro_d_cutoff);
            filtered[1] = g_euro_y.Filter(target[1], 1.f / 60.f, g_cfg.one_euro_min_cutoff, g_cfg.one_euro_beta, g_cfg.one_euro_d_cutoff);
            filtered[2] = g_euro_z.Filter(target[2], 1.f / 60.f, g_cfg.one_euro_min_cutoff, g_cfg.one_euro_beta, g_cfg.one_euro_d_cutoff);
            /* first call initializes exactly to target (Filter returns x when !initialized) */
        } else {
            filtered[0] = g_euro_x.Filter(target[0], dt, g_cfg.one_euro_min_cutoff, g_cfg.one_euro_beta, g_cfg.one_euro_d_cutoff);
            filtered[1] = g_euro_y.Filter(target[1], dt, g_cfg.one_euro_min_cutoff, g_cfg.one_euro_beta, g_cfg.one_euro_d_cutoff);
            filtered[2] = g_euro_z.Filter(target[2], dt, g_cfg.one_euro_min_cutoff, g_cfg.one_euro_beta, g_cfg.one_euro_d_cutoff);
        }
        /* diagnostic: force a fake character-switch every debug_glide_interval seconds */
        if (g_cfg.debug_glide_interval > 0.f) {
            if (g_last_debug_glide_t == 0.0) g_last_debug_glide_t = now;
            else if (now - g_last_debug_glide_t >= (double)g_cfg.debug_glide_interval) {
                g_last_debug_glide_t = now;
                g_char_changed_pending = 1;
                tlog("debug: forcing character-switch glide");
            }
        }

        /* character-switch glide: blend root/anchor positions from the switch moment to the filtered target
         * over char_switch_duration (0.7 s) with smoothstep, resetting the One-Euro filter (upstream) */
        if (g_char_changed_pending) {
            g_char_changed_pending = 0;
            if (g_cfg.char_switch_duration > 0.f) {
                float cur[3];
                rdvec3(cam + CAM_ROOT, cur);
                memcpy(g_glide_start, cur, sizeof(cur));
                g_glide_elapsed = 0.f;
                g_in_glide = 1;
                g_euro_x.Reset(); g_euro_y.Reset(); g_euro_z.Reset();
                tlog("char-switch glide START: start=(%.2f,%.2f,%.2f) target=(%.2f,%.2f,%.2f) dur=%.2f",
                     cur[0], cur[1], cur[2], filtered[0], filtered[1], filtered[2], g_cfg.char_switch_duration);
            }
        }
        float outv[3];
        if (g_in_glide) {
            g_glide_elapsed += dt;
            const float t = ttpc::Clamp(g_glide_elapsed / g_cfg.char_switch_duration, 0.f, 1.f);
            const float sm = t * t * (3.f - 2.f * t); /* smoothstep */
            for (int k = 0; k < 3; ++k) outv[k] = g_glide_start[k] + (filtered[k] - g_glide_start[k]) * sm;
            if (t >= 1.f) {
                g_in_glide = 0;
                tlog("char-switch glide END after %.3fs -> root=(%.2f,%.2f,%.2f)", (double)g_glide_elapsed, outv[0], outv[1], outv[2]);
            }
        } else {
            outv[0] = filtered[0]; outv[1] = filtered[1]; outv[2] = filtered[2];
        }
        /* v0.52: upstream UpdateCameraHook parity - the position lock only writes the One-Euro filtered
         * desiredCameraRootPos into root/unkRootA/unkRootB. No root lift, no horizontal pull-in (both were
         * port-only floor workarounds from the era when close_zoom 2.50 was silently clamped to 3.50). */
        g_cur->floor_lift = 0.f;
        g_cur->cpos_hold_root[0] = outv[0]; g_cur->cpos_hold_root[1] = outv[1]; g_cur->cpos_hold_root[2] = outv[2];
        g_cur->cpos_hold_valid = 1;
        wrvec3(cam + CAM_ROOT, outv);
        wrvec3(cam + CAM_UNK_ROOT_A, outv);
        wrvec3(cam + CAM_UNK_ROOT_B, outv);
        wrf(cam + CAM_HORIZ_PAN, 0.f);
        wrf(cam + CAM_VERT_PAN, 0.f);
        }
    }

    /* ---- upstream AfterUpdateCameraZoom emulation, part 2 (CameraZoomHook.cpp) ----
     * The floor-clip eased zoom (currentZoomA/B override in close view) now runs in ttpc_after_zoom_update via the
     * mid-UpdateCamera cave at 0x38ba9c1 (where upstream's AfterUpdateCameraZoom hook sits, before the camera
     * position is computed). This block keeps the selector-mode anchor easing (30 m/s max, 0.5 s left-stick ramp,
     * 40 m active ceiling, idle pin). AdjustCameraZoomForPitch (GetFloorLevel) is still not located on PS5. */
    {
        const float adt = ttpc::Clamp(g_pre_dt > 0.f ? g_pre_dt : 1.f / 60.f, 0.f, 0.1f);
        if (is_vanilla_far_active()) {
            g_cur->has_last_locked_anchor = 0;
            g_cur->has_eased_anchor = 0;
            g_cur->anchor_reset_pending = 0;
        } else {
            if (g_cur->anchor_reset_pending) {
                /* v0.82: after an enemy/action camera, re-anchor to the native desired root instead of the old
                 * idle pin so the player camera returns cleanly to the new native destination. */
                g_cur->anchor_reset_pending = 0;
                rdvec3(cam + CAM_DESIRED_ROOT, g_cur->last_locked_anchor);
                g_cur->has_last_locked_anchor = 1;
                g_cur->has_eased_anchor = 0;
                g_cur->was_cursor_active = 0;
                g_cur->cursor_activation_ramp = 0.f;
            }
            const int anchor_action_mode = g_selector_active && g_view_applied;
            if (!anchor_action_mode) {
                rdvec3(cam + CAM_DESIRED_ROOT, g_cur->last_locked_anchor);
                g_cur->has_last_locked_anchor = 1;
                g_cur->has_eased_anchor = 0;
                g_cur->was_cursor_active = 0;
                g_cur->cursor_activation_ramp = 0.f;
                g_cur->resume_glide_active = 0;
            } else if (g_cur->has_last_locked_anchor) {
                if (g_cur->resume_glide_active) {
                    /* v0.85: soft hand-off from the intro/action camera: glide the orbit root from the foreign
                     * camera's last root to the player's native root (smoothstep 0.55 s) instead of snapping. */
                    float tgt[3];
                    rdvec3(cam + CAM_DESIRED_ROOT, tgt);
                    g_cur->resume_glide_elapsed += adt;
                    const float dur = 0.55f;
                    const float t = ttpc::Clamp(g_cur->resume_glide_elapsed / dur, 0.f, 1.f);
                    const float sm = t * t * (3.f - 2.f * t);
                    float e[3];
                    for (int k = 0; k < 3; ++k) e[k] = g_cur->resume_glide_start[k] + (tgt[k] - g_cur->resume_glide_start[k]) * sm;
                    memcpy(g_cur->eased_anchor, e, sizeof(e));
                    memcpy(g_cur->idle_pin_anchor, e, sizeof(e));
                    memcpy(g_cur->last_locked_anchor, tgt, sizeof(tgt));
                    g_cur->has_eased_anchor = 1;
                    g_cur->was_cursor_active = 0;
                    g_cur->cursor_activation_ramp = 0.f;
                    wrvec3(cam + CAM_DESIRED_ROOT, e);
                    wrvec3(cam + CAM_ROOT, e);
                    wrvec3(cam + CAM_UNK_ROOT_A, e);
                    wrvec3(cam + CAM_UNK_ROOT_B, e);
                    if (t >= 1.f) {
                        g_cur->resume_glide_active = 0;
                        g_cur->resume_rot_valid = 0;
                        tlog("resume glide END -> root=(%.2f,%.2f,%.2f)", e[0], e[1], e[2]);
                    }
                } else {
                if (!g_cur->has_eased_anchor) {
                    g_cur->has_eased_anchor = 1;
                    memcpy(g_cur->eased_anchor, g_cur->last_locked_anchor, sizeof(g_cur->eased_anchor));
                    memcpy(g_cur->idle_pin_anchor, g_cur->last_locked_anchor, sizeof(g_cur->idle_pin_anchor));
                    g_cur->cursor_activation_ramp = 0.f;
                }
                float tgt[3];
                rdvec3(cam + CAM_DESIRED_ROOT, tgt);
                const float lx = ((float)g_pad_lx - 128.f) / 127.f, ly = ((float)g_pad_ly - 128.f) / 127.f;
                const int cursor_active = (lx * lx + ly * ly) > (0.2395f * 0.2395f); /* XInput left thumb deadzone */
                ttpc::AnchorEaseStep(g_cur->eased_anchor, tgt, g_cur->last_locked_anchor, g_cur->idle_pin_anchor,
                                    &g_cur->cursor_activation_ramp, &g_cur->was_cursor_active, cursor_active, adt);
                wrvec3(cam + CAM_DESIRED_ROOT, g_cur->eased_anchor);
                wrvec3(cam + CAM_ROOT, g_cur->eased_anchor);
                wrvec3(cam + CAM_UNK_ROOT_A, g_cur->eased_anchor);
                wrvec3(cam + CAM_UNK_ROOT_B, g_cur->eased_anchor);
                }
            }
        }
    }

    /* v0.88/91: cache the player camera pose for the combat-intro hold - ONLY when this camera is really the
     * player's (Trigger == controlled character handle). On the frame the game switches to the intro camera, the
     * director has already changed Trigger/root on this object before post_update, which previously cached the
     * intro camera's root as the player pose. */
    {
        const uint64_t ptrig = rd64(cam + 0x00ULL);
        if (valid_entity_handle(ptrig) && valid_entity_handle(g_cur->player_handle) && ptrig == g_cur->player_handle) {
            float rr[3]; rdvec3(cam + 0x70ULL, rr);
            if (rr[0] * rr[0] + rr[2] * rr[2] > 1e-4f) g_player_yaw = atan2f(rr[0], rr[2]);
            float rt[3]; rdvec3(cam + CAM_ROOT, rt);
            if (rt[0] > -10000.f && rt[0] < 10000.f && rt[1] > -10000.f && rt[1] < 10000.f && rt[2] > -10000.f && rt[2] < 10000.f) {
                g_player_hold_root[0] = rt[0]; g_player_hold_root[1] = rt[1]; g_player_hold_root[2] = rt[2];
                g_player_pose_valid = 1;
            }
        }
    }

    /* status log */
    const int lp = g_cfg.log_period;
    if (lp > 0 && (g_calls % (uint64_t)lp) == 0) {
        const uint32_t flags = rdu32(cam + CAM_FLAGS);
        float root[3], droot[3];
        rdvec3(cam + CAM_ROOT, root);
        rdvec3(cam + CAM_DESIRED_ROOT, droot);
        const uint64_t singleton2 = g_singleton_slot ? rd64(g_singleton_slot) : 0;
        float def_fov = 0.f, def_h = 0.f, def_v = 0.f;
        if (MAX_PLAUSIBLE_PTR(singleton2)) {
            def_fov = rdf(singleton2 + DEF_EXP + DEF_FOV_CLOSE);
            def_h = rdf(singleton2 + DEF_EXP + DEF_HORIZ_MULT);
            def_v = rdf(singleton2 + DEF_EXP + DEF_VERT_MULT);
        }
        const int slot_no = (g_cur == &g_slots[0]) ? 1 : ((g_cur == &g_slots[1]) ? 2 : 0);
        int liac = -1; (void)live_input_controller_active(&liac);
        const uint64_t lcam = g_live_cam;
        const int csel = MAX_PLAUSIBLE_PTR(lcam) ? ((rdu32(lcam + 0x14CULL) & 0xFF) != 0) : 0;
        const int cwas = MAX_PLAUSIBLE_PTR(lcam) ? ((rdu32(lcam + 0x14DULL) & 0xFF) != 0) : 0;
        const int etgt = MAX_PLAUSIBLE_PTR(lcam) ? (valid_entity_handle(rd64(lcam + 0x08ULL)) ? 1 : 0) : 0;
        const uint64_t ltrig = MAX_PLAUSIBLE_PTR(lcam) ? rd64(lcam + 0x00ULL) : 0;
        tlog("status #%llu close_view=%d active=%d lock=%d cam=%#llx flags=%#x dz=%.2f z160=%.2f pitch164=%.2f root=(%.2f,%.2f,%.2f) droot=(%.2f,%.2f,%.2f) run=(fov %.2f zoom %.2f h %.2f v %.2f) char=%#llx sneak=%d rawH=%.2f trackH=%.2f ratio=%.3f crouch=%.2f sel=%d sus=%d gen=%d cast=%.2f idle=%.2f effR=%.3f defE=(%.2f,%.2f,%.2f) slot=%d native=%d clipZ=%.2f z15c=%.2f anc=%d yh=%u zh=%u rot=(%.3f,%.3f,%.3f) ad=%.3f yin=(%.3f,%.3f) zin=%.3f cpos=(%.2f,%.2f,%.2f) z64=%.2f z68=%.2f zb=%.3f fps=%.1f ms=%.2f fmax=%.1f tc=%u tid=%d c0=%u c0p=%d th=%u ta=%u mb=%u pg=%d fl=%.2f bt=%d cid=%d cev=%u liac=%d csel=%d cwas=%d etgt=%d trig=%#llx aftb=%d bst=%d elm=%d",
             (unsigned long long)g_calls, g_cur->close_view, g_active, g_cfg.position_lock, (unsigned long long)cam,
             flags, dz, z160, rdf(cam + CAM_CURRENT_PITCH), root[0], root[1], root[2], droot[0], droot[1], droot[2],
             g_run_fov, g_run_zoom, g_run_horiz, g_run_vert,
             (unsigned long long)g_char, g_sneaking, g_char_raw_height, g_tracked_height, g_height_ratio, g_crouch_cur,
             g_selector_mode, g_action_suspend, g_genuinely_targeting, g_cast_blend, g_elemental_idle,
             g_eff_height_ratio, def_fov, def_h, def_v, slot_no, g_cur->native_player_id,
             rdf(cam + CAM_CURRENT_ZOOM_A), rdf(cam + CAM_POS_ZOOM), g_cur->has_eased_anchor, (unsigned)g_cave_yaw_hits, (unsigned)g_cave_zoomzero_hits,
             rdf(cam + 0x70ULL), rdf(cam + 0x74ULL), rdf(cam + 0x78ULL), rdf(cam + 0x9CULL),
             (double)g_cave_yaw_vin, (double)g_cave_yaw_vout, (double)g_cave_zoom_vin,
             rdf(cam + 0xC4ULL), rdf(cam + 0xC8ULL), rdf(cam + 0xCCULL), rdf(cam + 0x64ULL), rdf(cam + 0x68ULL),
             (double)rdf(cam + CAM_CURRENT_ZOOM_B),
             (double)g_fps, (double)g_fps_ms, (double)g_fps_max_ms, (unsigned)g_toggle_calls, (int)g_toggle_last_id,
             (unsigned)g_toggle_c0_seen, (int)g_toggle_c0_pressed, (unsigned)g_toggle_skip_hits, (unsigned)g_toggle_arm_hits,
             (unsigned)g_menu_blocked_events, g_pad_got_patched, (double)g_cur->floor_lift, triggers_blocked_now(),
             (int)g_cave_last_id, (unsigned)g_cave_event_count, liac, csel, cwas, etgt, (unsigned long long)ltrig, (int)g_live_ftb, (int)g_live_beast, (int)g_live_elemental);
    }
}

static double monotonic_us(void)
{
    struct timespec ts;
    if (clock_gettime(CLOCK_MONOTONIC, &ts) != 0) return 0.0;
    return (double)ts.tv_sec * 1e6 + (double)ts.tv_nsec * 1e-3;
}
static void hook_update_camera(uint64_t a1, uint64_t a2, uint64_t a3, void *ctx)
{
    const double t0 = monotonic_us();
    pre_update(a1, ctx);
    const double t1 = monotonic_us();
    ((updatecam_fn)g_tramp_update_addr)(a1, a2, a3, ctx);
    const double t2 = monotonic_us();
    post_update(ctx);
    const double t3 = monotonic_us();
    const float pre = (float)(t1 - t0), upd = (float)(t2 - t1), post = (float)(t3 - t2);
    g_wrap_pre_us = pre; g_wrap_upd_us = upd; g_wrap_post_us = post;
    if (pre < 50000.f && upd < 200000.f && post < 50000.f) {
        ++g_wrap_hist_n;
        g_wrap_pre_acc += pre; g_wrap_upd_acc += upd; g_wrap_post_acc += post;
    }
    if (g_frame_dt_ms > 0.f) {
        uint64_t cam = 0;
        if (ctx) memcpy(&cam, (const char *)ctx + 0x30, 8);
        const uint32_t fl = MAX_PLAUSIBLE_PTR(cam) ? rdu32(cam + CAM_FLAGS) : 0;
        const float dz = MAX_PLAUSIBLE_PTR(cam) ? rdf(cam + CAM_DESIRED_ZOOM) : 0.f;
        const float pp = MAX_PLAUSIBLE_PTR(cam) ? rdf(cam + CAM_CURRENT_PITCH) : 0.f;
        const double tms = monotonic_us() / 1000.0;
        char line[160];
        int ll = snprintf(line, sizeof(line), "%.3f,%.2f,%.0f,%.0f,%.0f,0x%llx,0x%x,%.2f,%.2f\n",
                          tms, (double)g_frame_dt_ms, (double)pre, (double)upd, (double)post,
                          (unsigned long long)cam, fl, (double)dz, (double)pp);
        if (ll > 0 && g_fps_csv_enabled) {
            spin_lock(&g_csv_lock);
            if (g_fps_csv_len + ll < (int)sizeof(g_fps_csv_buf)) {
                memcpy(g_fps_csv_buf + g_fps_csv_len, line, (size_t)ll);
                g_fps_csv_len += ll;
                g_fps_csv_dirty = 1;
            }
            spin_unlock(&g_csv_lock);
        }
    }
}

/* --------------------------------------------------------------------------------------------- */
/* 38e1210 CalculateCameraPitch: C wrapper (vanilla pitch via trampoline + upstream PitchControl)  */
/* --------------------------------------------------------------------------------------------- */

typedef float (*pitch_fn)(void *cam, uint8_t a2, uint8_t a3);
static pitch_fn g_tramp_pitch_fn = 0;

/* Port of CameraController::CalculateCameraPitch (PitchControl.cpp):
 *   exploration (not combat/tactical) is unlocked: pitch = player pitch in [-85, 85], driven by the right
 *   stick Y delta, with optional transition target (close view -> 8 deg, far view -> 40 deg).
 *   When locked (combat/tactical) the player pitch blends back to the vanilla value. */
static float pitch_control(void *camv, float vanilla)
{
    const uint64_t cam = (uint64_t)camv;
    const uint32_t flags = rdu32(cam + CAM_FLAGS);
    if (g_pitch_passthrough) { g_pitch_valid = 0; g_pitch_has_target = 0; return vanilla; }
    /* VanillaFarCamera: the close-view framing/zoom are vanilla, but free look (right-stick pitch) stays active.
     * The native default pitch (vanilla) depends on zoom; follow it until the player moves the pitch stick, then
     * hand over to the normal player-controlled pitch (and back to following on the next toggle). */
    const int vanilla_far = is_vanilla_far_active();
    /* upstream GetCurrentCameraMode + CanAdjustPitch: locked only for combat+tactical, or combat without immersive mode */
    const int unlocked = ttpc::IsPitchUnlockedForMode(flags, g_cfg.immersive_mode != 0, g_cfg.pitch_unlock != 0);

    /* PS5 calls CalculateCameraPitch twice per UpdateCamera with the same camera: integrate / ease the
     * pitch transition only on the first call of each frame (v0.14 applied it on both calls, doubling
     * the pitch rate and the target-transition speed and causing jitter/overshoot). */
    const double now = now_sec();
    float dt = 1.f / 60.f;
    if (g_pitch_last_t > 0.0 && now > g_pitch_last_t) {
        const double raw = now - g_pitch_last_t;
        if (raw < 0.002) {
            return g_pitch_valid ? g_pitch : vanilla;
        }
        dt = (raw < 0.05) ? (float)raw : (1.f / 60.f);
    }
    g_pitch_last_t = now;
    g_pitch_dt = dt;

    if (!unlocked) {
        if (g_pitch_valid) {
            if (g_pitch != vanilla) g_pitch = ttpc::InterpTo(g_pitch, vanilla, dt, 5.f);
            else g_pitch_valid = 0;
        }
        return g_pitch_valid ? g_pitch : vanilla;
    }

    /* controller pitch axis (upstream PitchControl.cpp + HandleCameraInput zoom->pitch remap):
     * BG3 pitch convention: larger pitch = more overhead / looking down. Pushing the right stick UP
     * must tilt the view UP (smaller pitch), so up (ry < 128) gives a negative input (v0.15 sign fix).
     * Triggers: R2 (zoom in) -> -pitch (view up), L2 (zoom out) -> +pitch (view down), same as upstream
     * (sign = inputId == kZoomIn ? -1 : +1). */
    const float dz = g_cfg.pitch_deadzone;
    float pd = 0.f;
    {
        /* v1.11: while far-view zoom mode is active (tap R3), right stick Y adjusts zoom in post_update, not pitch */
        const float input = (g_cur->zoom_mode && !g_active) ? 0.f : (((float)g_pad_ry - 128.f) / 128.f);
        if (fabsf(input) > dz) {
            const float sign = input < 0.f ? -1.f : 1.f;
            float v = sign * (fabsf(input) - dz) * (1.f / (1.f - dz));
            if (g_cfg.invert_pitch) v = -v;
            pd += v * g_cfg.controller_cam_rot_mult;
        }
    }
    if (g_cfg.trigger_pitch && !(g_pad_buttons & 0x2)) {
        /* L2/R2 adjust pitch only while L3 (toggle-input-mode) is NOT held; with L3 held they are zoom (see post_update) */
        const float trig = ((float)g_pad_l2 - (float)g_pad_r2) / 255.f; /* L2 = zoom out -> +pitch, R2 = zoom in -> -pitch */
        if (fabsf(trig) > 0.05f) {
            const float sign = trig < 0.f ? -1.f : 1.f;
            float v = sign * (fabsf(trig) - 0.05f) * (1.f / (1.f - 0.05f));
            if (g_cfg.invert_pitch) v = -v;
            pd += v * g_cfg.controller_cam_rot_mult;
        }
        /* v0.18: removed the [-1,1] clamp (it capped stick pitch at pd=1.0, i.e. 45 deg/s, so full deflection and
         * diagonal input gave the same pitch speed while yaw kept scaling -> lopsided diagonal response).
         * Upstream controllerPitchDelta = value * ControllerCameraRotationMult (up to 2.0) with no clamp. */
    }
    const float rot_speed = rdf(cam + CAM_ROTATION_SPEED);
    const float pitchDelta = pd * dt * rot_speed * g_cfg.controller_pitch_mult;

    if (vanilla_far) {
        if (!g_pitch_valid) g_pitch_follow_vanilla = 1;
        if (g_pitch_follow_vanilla) {
            if (pitchDelta == 0.f) {
                g_pitch = vanilla;
                g_pitch_valid = 1;
                g_pitch_has_target = 0;
                return vanilla;
            }
            /* first manual pitch input: free look starts from the pitch currently on screen */
            g_pitch = rdf(cam + CAM_CURRENT_PITCH);
            g_pitch_valid = 1;
            g_pitch_follow_vanilla = 0;
        }
    }

    if (g_pitch_has_target && pitchDelta != 0.f) g_pitch_has_target = 0;

    const float pmin = g_cfg.pitch_min_deg, pmax = g_cfg.pitch_max_deg;
    /* v0.52: upstream PitchControl.cpp unlocks pitch to the configured range ([-85, 85]) with no character or
     * horizontal-distance clamp. v1.04: close view caps the up-look at close_pitch_min_deg (default -45 deg)
     * so the camera does not swing all the way under the character's feet / straight up at the character
     * (floor clip keeps it above ground, but -85 deg close view ends up at the feet). Far view keeps -85. */
    float pmin_eff = pmin;
    if (g_active && g_cur != &g_dummy_slot && g_cur->close_view && !g_action_suspend && !is_combat_tb_tactical(flags)) {
        float cmin = g_cfg.close_pitch_min_deg;
        if (!(cmin >= pmin && cmin <= pmax)) cmin = (pmin <= -45.f && pmax >= -45.f) ? -45.f : pmin;
        if (cmin > pmin_eff) pmin_eff = cmin;
    }
    if (!g_pitch_valid) {
        g_pitch = ttpc::Clamp(vanilla_far ? vanilla : 25.f, pmin, pmax);
        g_pitch_valid = 1;
    } else if (g_pitch_has_target) {
        g_pitch = ttpc::InterpTo(g_pitch, g_pitch_target, dt, g_pitch_trans_speed);
        if (fabsf(g_pitch - g_pitch_target) < 0.05f) { g_pitch = g_pitch_target; g_pitch_has_target = 0; }
    } else if (g_pitch + pitchDelta > pmax) {
        g_pitch = ttpc::Min(g_pitch, pmax);
    } else if (g_pitch + pitchDelta < pmin_eff) {
        g_pitch = ttpc::Max(g_pitch, pmin_eff);
    } else {
        g_pitch += pitchDelta;
    }
    if (g_pitch > pmax) g_pitch = ttpc::InterpTo(g_pitch, pmax, dt, 5.f);
    else if (g_pitch < pmin_eff) g_pitch = ttpc::InterpTo(g_pitch, pmin_eff, dt, 5.f);
    return g_pitch;
}

static float hook_pitch(void *cam, uint8_t a2, uint8_t a3)
{
    const float vanilla = g_tramp_pitch_fn(cam, a2, a3);
    if (!MAX_PLAUSIBLE_PTR((uint64_t)cam)) return vanilla;
    /* v0.84: foreign camera (enemy action / combat intro) -> vanilla pitch untouched. Previously slot_for_cam
     * still matched the stale g_slots[i].cam because the foreign camera can reuse the player camera object, so
     * our pitch unlock/transition targets were applied to the game's cinematic camera (awkward top-down tilt). */
    if (g_cur == &g_dummy_slot) return vanilla;
    /* upstream GetPlayerIdFromCameraObject: match the camera object back to its player slot */
    SlotState *prev = g_cur;
    SlotState *s = slot_for_cam((uint64_t)cam);
    if (s) g_cur = s;
    if (g_cur == &g_dummy_slot) { g_cur = prev; return vanilla; }
    const float out = pitch_control(cam, vanilla);
    const uint64_t n = __sync_add_and_fetch(&g_pitch_calls, 1);
    if (n <= 3 || (n % 1200) == 0 || fabsf(out - g_pitch_last_log) >= 1.0f) {
        g_pitch_last_log = out;
        tlog("pitch #%llu vanilla=%.2f out=%.2f valid=%d target=%.1f(has=%d) ry=%d l2=%d r2=%d dt=%.4f rs=%.2f flags=%#x slot=%d",
             (unsigned long long)n, vanilla, out, g_pitch_valid, g_pitch_target, g_pitch_has_target, g_pad_ry,
             g_pad_l2, g_pad_r2, g_pitch_dt, rdf((uint64_t)cam + CAM_ROTATION_SPEED), rdu32((uint64_t)cam + CAM_FLAGS), (g_cur == &g_slots[1]) ? 2 : 1);
    }
    g_cur = prev;
    return out;
}

/* --------------------------------------------------------------------------------------------- */
/* v0.55: upstream Hook_SetDefaultZoom (Hooks/CameraInputHook.cpp lines 157-173)                 */
/*                                                                                               */
/* PS5: UpdateCamera calls 0x387d5c0 at 0x38bd5a4 (input event id 0x61 branch; upstream pattern */
/* "call SetDefaultZoom; call next; jmp" -> 0x38bd5a4 call 0x387d5c0; 0x38bd5ac call 0x387d7d0;  */
/* 0x38bd5b1 jmp 0x38bdd2b). The callee selects the camera definition's default zoom and writes  */
/* it into cam+0x5C desiredZoom and cam+0x160 currentZoom_160 (0x387d7b7/0x387d7bc). The wrapper  */
/* saves desiredZoom, calls the vanilla function via a 14-byte prologue trampoline and restores   */
/* desiredZoom + currentZoom_160 to the saved value (upstream kResetZoomOnZoneChange = false),    */
/* unless VanillaFarCamera is active (far view + close view off).                                 */
/* --------------------------------------------------------------------------------------------- */
/* v0.98 probe: native camera collision/placement query helper 0x38c3bd0.
 * Observed call site (0x38b87cd): rdi=out struct (0x30 bytes; +0x18 float hit fraction, 0x7f7fffff = no hit),
 * rsi=a1 (UpdateCamera arg1), rdx=physics/level context pointer, rcx=TargetCurrent vec3, r8=point along the camera
 * arm, r9d=flag (camera byte +0x18a), xmm0=radius (camera definition +0xe0). Body calls through a vtable
 * ([ctx vtable + 0x78]). Probe logs the first 6 calls (args, the two points, and the result struct) so a native
 * floor query (sweep straight down from the camera position) can be implemented with the real context pointers. */
typedef void (*zdef_fn)(void *ctx);
static void hook_set_default_zoom(void *ctx)
{
    uint64_t cam = 0;
    if (ctx) memcpy(&cam, (const char *)ctx + 0x20, 8);
    const int ok = MAX_PLAUSIBLE_PTR(cam);
    const float saved = ok ? rdf(cam + CAM_DESIRED_ZOOM) : 0.f;
    ((zdef_fn)g_tramp_zdef_addr)(ctx);
    if (ok && !is_vanilla_far_active()) {
        const float native_reset = rdf(cam + CAM_DESIRED_ZOOM);
        wrf(cam + CAM_DESIRED_ZOOM, saved);
        wrf(cam + CAM_CURRENT_ZOOM, saved);
        tlog("SetDefaultZoom preserve: zoom %.2f (native reset would be %.2f) close_view=%d slot=%d flags=%#x",
             saved, native_reset, g_cur->close_view, (g_cur == &g_slots[1]) ? 2 : 1, rdu32(cam + CAM_FLAGS));
    }
}

/* --------------------------------------------------------------------------------------------- */
/* crash diagnostics (kept from the hook debugging: raw ucontext dump to /data/ttpc/crash.log)     */
/* --------------------------------------------------------------------------------------------- */
static int g_crash_fd = -1;
static void crash_handler(int sig, siginfo_t *si, void *ucv)
{
    char buf[512];
    int o = 0;
    const char *pfx = "=== CRASH sig=";
    while (*pfx) buf[o++] = *pfx++;
    buf[o++] = (char)('0' + sig / 10); buf[o++] = (char)('0' + sig % 10);
    uint64_t addr = (uint64_t)(uintptr_t)si->si_addr;
    struct { const char *name; uint64_t val; } regs[] = {{" addr=", addr}};
    for (unsigned k = 0; k < sizeof(regs) / sizeof(regs[0]); ++k) {
        const char *n = regs[k].name;
        while (*n) buf[o++] = *n++;
        uint64_t v = regs[k].val;
        int started = 0;
        for (int sh = 60; sh >= 0; sh -= 4) {
            int d = (int)((v >> sh) & 0xF);
            if (d || started || sh == 0) { buf[o++] = (char)(d < 10 ? '0' + d : 'a' + d - 10); started = 1; }
        }
    }
    buf[o++] = '\n';
    if (g_crash_fd >= 0) {
        ssize_t r = write(g_crash_fd, buf, (size_t)o); (void)r;
        const unsigned char *ucb = (const unsigned char *)ucv;
        static const char hx[] = "0123456789abcdef";
        for (int off = 0; off < 512; off += 32) {
            int p = 0;
            buf[p++] = 'U'; buf[p++] = 'C'; buf[p++] = '+';
            buf[p++] = hx[(off >> 8) & 0xF]; buf[p++] = hx[(off >> 4) & 0xF]; buf[p++] = hx[off & 0xF]; buf[p++] = ':'; buf[p++] = ' ';
            for (int k = 0; k < 32; ++k) {
                unsigned char b = ucb[off + k];
                buf[p++] = hx[b >> 4]; buf[p++] = hx[b & 0xF]; buf[p++] = ' ';
            }
            buf[p++] = '\n';
            r = write(g_crash_fd, buf, (size_t)p); (void)r;
        }
    }
    _exit(128 + sig);
}

static void install_crash_handler(void)
{
    struct sigaction sa;
    memset(&sa, 0, sizeof(sa));
    sa.sa_sigaction = crash_handler;
    sa.sa_flags = SA_SIGINFO | SA_ONSTACK;
    sigemptyset(&sa.sa_mask);
    int sigs[] = {SIGSEGV, SIGBUS, SIGILL, SIGTRAP, SIGFPE, SIGABRT};
    for (unsigned i = 0; i < sizeof(sigs) / sizeof(sigs[0]); ++i) sigaction(sigs[i], &sa, NULL);
}

/* --------------------------------------------------------------------------------------------- */
/* v0.21: in-game settings menu + PS5 system toast feedback (libSceNotification sceNotificationSend)  */
/* toast: on-screen feedback channel; fallback menu (overlay not installed): hold L3 + D-pad Up 0.6 s  */
/* open/close, D-pad up/down select, D-pad left/right adjust, Circle close. Plain R3 stays native World */
/* Info (hold) and remains the far-view zoom tap. Controller handling uses the plugin's own pad polling. */
/* --------------------------------------------------------------------------------------------- */
typedef int (*toast_send_fn)(int, int, const char *);
static toast_send_fn g_toast_fn = 0;
static int g_toast_ready = 0;

extern "C" int sceKernelSendNotificationRequest(int device, void *req, size_t size, int blocking);
typedef struct { char useless1[45]; char message[3075]; } ttpc_knotify_t; /* PS5 kernel ABI: 3120 bytes (ps5upload/websrv notify_request) */
static int g_toast_kernel_fallback = 0;

static void toast_init(void)
{
    if (g_toast_ready) return;
    g_toast_ready = 1;
    const int pid = (int)getpid();
    const char *mods[] = {"libSceNotification", "libSceNotification.sprx", "libSceNotification.prx"};
    uint32_t h = 0; const char *mod = 0;
    for (int i = 0; i < 3; ++i) {
        uint32_t hh = 0;
        int rc = kernel_dynlib_handle(pid, mods[i], &hh);
        if (rc == 0 && hh) { h = hh; mod = mods[i]; break; }
    }
    intptr_t sym = 0;
    if (h) {
        sym = kernel_dynlib_dlsym(pid, h, "sceNotificationSend");
        if (!sym) sym = kernel_dynlib_resolve(pid, h, "c8+NhsJglWs");
    }
    g_toast_fn = (toast_send_fn)sym;
    g_toast_kernel_fallback = (sym == 0) ? 1 : 0;
    tlog("toast: libSceNotification handle=%#x mod=%s sceNotificationSend=%p fallback_kernel=%d", h, mod ? mod : "(none)", (void *)sym, g_toast_kernel_fallback);
}

static void send_toast(const char *body, const char *sub)
{
    toast_init();
    if (!g_toast_fn) {
        if (!g_toast_kernel_fallback) return;
        ttpc_knotify_t req;
        memset(&req, 0, sizeof(req));
        if (sub && sub[0]) snprintf(req.message, sizeof(req.message), "TTPC %s - %s", body, sub);
        else snprintf(req.message, sizeof(req.message), "TTPC %s", body);
        int krc = sceKernelSendNotificationRequest(0, &req, sizeof(req), 0);
        tlog("toast[kernel]: rc=%d msg='%s'", krc, req.message);
        return;
    }
    char payload[1200];
    snprintf(payload, sizeof(payload),
        "{\"rawData\":{\"viewTemplateType\":\"InteractiveToastTemplateB\",\"channelType\":\"Downloads\",\"useCaseId\":\"IDC\","
        "\"toastOverwriteType\":\"No\",\"isImmediate\":true,\"priority\":100,\"viewData\":{"
        "\"message\":{\"body\":\"%s\"},\"subMessage\":{\"body\":\"%s\"}},"
        "\"platformViews\":{\"previewDisabled\":{\"viewData\":{\"icon\":{\"type\":\"Predefined\",\"parameters\":{\"icon\":\"download\"}},"
        "\"message\":{\"body\":\"%s\"}}}}},\"createdDateTime\":\"2026-12-28T10:00:00.000Z\",\"localNotificationId\":\"777001\"}",
        body, sub, body);
    int rc = g_toast_fn(0xFE, 1, payload);
    tlog("toast: send rc=%d body='%s' sub='%s'", rc, body, sub);
}

static void toast_probe(void)
{
    if (access("/data/ttpc/toast_test.txt", F_OK) != 0) return;
    send_toast("TTPC menu test", "Close view: ON  zoom 2.50");
    unlink("/data/ttpc/toast_test.txt");
}

/* menu state */
static int g_menu_sel = 0;
static int g_menu_prev_btns = 0;
static double g_menu_last_toast_t = 0.0;
static int g_menu_r3_state = 0;
static double g_menu_r3_start = 0.0;
static int g_menu_chord_state = 0;
static double g_menu_chord_start = 0.0;

#define TTPC_MENU_ITEMS 19
static const char *const g_menu_names[TTPC_MENU_ITEMS] = {
    "Close view", "Close zoom", "Far zoom", "Close FOV", "Combat FOV",
    "Horiz offset", "Vert offset", "Position lock", "Zoom lock", "Pitch unlock",
    "Invert pitch", "Horiz flip", "Pitch center", "Pitch far", "Yaw sensitivity", "Combat intro cam"
};
static const char *const g_menu_names2[TTPC_MENU_ITEMS] = {
    "Close view", "Close zoom", "Far zoom", "Close FOV", "Combat FOV",
    "Horiz offset", "Vert offset", "Position lock", "Zoom lock", "Pitch unlock",
    "Invert pitch", "Horiz flip", "Pitch center", "Pitch far", "Pitch sensitivity",
    "Yaw sensitivity", "Preset", "FPS panel", "Combat intro cam"
};
static const char *const g_preset_list[] = {
    "default", "relysia_default", "hellblade", "witcher3", "rdr2", "elden_ring",
    "arkham_knight", "avatar", "split_screen", "wide_angle"
};
#define TTPC_PRESET_COUNT ((int)(sizeof(g_preset_list) / sizeof(g_preset_list[0])))
/* v0.93: custom presets (upstream TrueThirdPersonCamera/Presets/_manifest.json model). The preset files live in
 * /data/ttpc/presets/<name>.json (loaded generically by reload_all when active_preset.txt names them; the ShellUI
 * overlay and web UI already enumerate that folder). The fallback menu adds the names listed in
 * /data/ttpc/presets/_manifest.json (JSON string array) after the built-ins. */
#define TTPC_PRESET_MAX 40
static char g_preset_names[TTPC_PRESET_MAX][48];
static int g_preset_name_count = 0;
static void preset_list_refresh(void)
{
    static long last_m = -1;
    struct stat st;
    const long m = (stat("/data/ttpc/presets/_manifest.json", &st) == 0) ? (long)st.st_mtime : 0;
    if (m == last_m && g_preset_name_count > 0) return;
    last_m = m;
    g_preset_name_count = 0;
    for (int i = 0; i < TTPC_PRESET_COUNT && g_preset_name_count < TTPC_PRESET_MAX; ++i)
        snprintf(g_preset_names[g_preset_name_count++], sizeof(g_preset_names[0]), "%s", g_preset_list[i]);
    if (m != 0) {
        char buf[2048];
        if (read_text_file("/data/ttpc/presets/_manifest.json", buf, sizeof(buf)) > 0) {
            /* v0.94: JSON string-array parsing moved to core/preset_manifest.h (host-tested in
             * host_tests/test_preset_manifest.cpp) */
            g_preset_name_count = ttc_manifest_add_names(buf, g_preset_names, g_preset_name_count, TTPC_PRESET_MAX);
        }
    }
    tlog("preset list: %d entries (%d custom) from %s", g_preset_name_count,
         g_preset_name_count - TTPC_PRESET_COUNT, m ? "manifest" : "built-ins");
}
static char g_menu_preset_pending[40] = "";
static const char *menu_cur_preset_name(void)
{
    if (g_menu_preset_pending[0]) return g_menu_preset_pending;
    return g_preset_name[0] ? g_preset_name : "default";
}

static void menu_value_str(int i, char *out, int cap)
{
    switch (i) {
        case 0: snprintf(out, cap, "%s", g_cur->close_view ? "ON" : "OFF"); break;
        case 1: snprintf(out, cap, "%.2f", g_cfg.close_zoom); break;
        case 2: snprintf(out, cap, "%.2f", g_cfg.far_zoom); break;
        case 3: snprintf(out, cap, "%.1f", g_cfg.close_fov); break;
        case 4: snprintf(out, cap, "%.1f", g_cfg.combat_fov); break;
        case 5: snprintf(out, cap, "%.2f", g_cfg.close_horiz); break;
        case 6: snprintf(out, cap, "%.2f", g_cfg.close_vert); break;
        case 7: snprintf(out, cap, "%s", g_cfg.position_lock ? "ON" : "OFF"); break;
        case 8: snprintf(out, cap, "%s", g_cfg.zoom_lock ? "ON" : "OFF"); break;
        case 9: snprintf(out, cap, "%s", g_cfg.pitch_unlock ? "ON" : "OFF"); break;
        case 10: snprintf(out, cap, "%s", g_cfg.invert_pitch ? "ON" : "OFF"); break;
        case 11: snprintf(out, cap, "%s", g_flip_horiz ? "ON" : "OFF"); break;
        case 12: snprintf(out, cap, "%.1f", g_cfg.pitch_center_deg); break;
        case 13: snprintf(out, cap, "%.1f", g_cfg.pitch_far_deg); break;
        case 14: snprintf(out, cap, "%.2f", g_cfg.controller_pitch_mult); break;
        case 15: snprintf(out, cap, "%.2f", g_cfg.controller_cam_rot_mult); break;
        case 16: snprintf(out, cap, "%s", menu_cur_preset_name()); break;
        case 17: snprintf(out, cap, "%s", g_cfg.fps_overlay ? "ON" : "OFF"); break;
        case 18: snprintf(out, cap, "%s", g_cfg.combat_intro_hold ? "Modded hold" : "Stock intro"); break;
        default: out[0] = 0; break;
    }
}

/* v0.26: mirror the controller menu to /data/ttpc/menu.txt (written by the async I/O thread) so the web panel
 * at http://127.0.0.1:8791 shows the live menu selection/values (PS5 system notifications never show in-game). */
static void menu_mirror_update(void)
{
    char buf[2048];
    int off = 0;
    char val[48];
    menu_value_str(g_menu_sel, val, sizeof(val));
    off += snprintf(buf + off, sizeof(buf) - (size_t)off, "active=%d\nsel=%d\ncount=%d\nitem=%s\nvalue=%s\nitems=",
                    g_menu_active, g_menu_sel, TTPC_MENU_ITEMS, g_menu_names2[g_menu_sel], val);
    for (int i = 0; i < TTPC_MENU_ITEMS && off < (int)sizeof(buf) - 80; ++i) {
        char v2[48];
        menu_value_str(i, v2, sizeof(v2));
        off += snprintf(buf + off, sizeof(buf) - (size_t)off, "%s%s=%s", i ? "|" : "", g_menu_names2[i], v2);
    }
    if (off < 0) off = 0;
    if (off > (int)sizeof(buf) - 2) off = (int)sizeof(buf) - 2;
    buf[off++] = '\n';
    buf[off] = 0;
    spin_lock(&g_menu_mirror_lock);
    memcpy(g_menu_mirror_buf, buf, (size_t)off + 1);
    g_menu_mirror_dirty = 1;
    spin_unlock(&g_menu_mirror_lock);
}

static void menu_clamp(float *v, float lo, float hi) { if (*v < lo) *v = lo; if (*v > hi) *v = hi; }

static void menu_adjust(int i, int dir, float fdir)
{
    switch (i) {
        case 0: g_cur->close_view = g_cur->close_view ? 0 : 1; break;
        case 1: g_cfg.close_zoom = (g_cfg.close_zoom + dir * 0.05f); menu_clamp(&g_cfg.close_zoom, 1.0f, 6.0f); break;
        case 2: g_cfg.far_zoom = (g_cfg.far_zoom + dir * 0.5f); menu_clamp(&g_cfg.far_zoom, 4.0f, 20.0f); break;
        case 3: g_cfg.close_fov = (g_cfg.close_fov + dir * 1.0f); menu_clamp(&g_cfg.close_fov, 25.0f, 80.0f); break;
        case 4: g_cfg.combat_fov = (g_cfg.combat_fov + dir * 1.0f); menu_clamp(&g_cfg.combat_fov, 20.0f, 80.0f); break;
        case 5: g_cfg.close_horiz = (g_cfg.close_horiz + fdir * 0.02f); menu_clamp(&g_cfg.close_horiz, -1.0f, 1.2f); break;
        case 6: g_cfg.close_vert = (g_cfg.close_vert + fdir * 0.02f); menu_clamp(&g_cfg.close_vert, 0.0f, 1.5f); break;
        case 7: g_cfg.position_lock = !g_cfg.position_lock; break;
        case 8: g_cfg.zoom_lock = !g_cfg.zoom_lock; break;
        case 9: g_cfg.pitch_unlock = !g_cfg.pitch_unlock; break;
        case 10: g_cfg.invert_pitch = !g_cfg.invert_pitch; break;
        case 11: g_flip_horiz = !g_flip_horiz; break;
        case 12: g_cfg.pitch_center_deg = (g_cfg.pitch_center_deg + dir * 1.0f); menu_clamp(&g_cfg.pitch_center_deg, -20.0f, 60.0f); break;
        case 13: g_cfg.pitch_far_deg = (g_cfg.pitch_far_deg + dir * 1.0f); menu_clamp(&g_cfg.pitch_far_deg, 0.0f, 85.0f); break;
        case 14: g_cfg.controller_pitch_mult = (g_cfg.controller_pitch_mult + fdir * 0.05f); menu_clamp(&g_cfg.controller_pitch_mult, 0.05f, 2.0f); break;
        case 15: g_cfg.controller_cam_rot_mult = (g_cfg.controller_cam_rot_mult + fdir * 0.1f); menu_clamp(&g_cfg.controller_cam_rot_mult, 0.5f, 4.0f); break;
        case 16: {
            preset_list_refresh();
            const int n = g_preset_name_count > 0 ? g_preset_name_count : 0;
            if (n <= 0) break;
            const char *cur = menu_cur_preset_name();
            int idx = 0;
            for (int k = 0; k < n; ++k) if (strcmp(g_preset_names[k], cur) == 0) { idx = k; break; }
            idx = (idx + (dir >= 0 ? 1 : n - 1)) % n;
            const char *nm = g_preset_names[idx];
            snprintf(g_menu_preset_pending, sizeof(g_menu_preset_pending), "%s", nm);
            int fd = open("/data/ttpc/active_preset.txt", O_WRONLY | O_CREAT | O_TRUNC, 0666);
            if (fd >= 0) { ssize_t w = write(fd, nm, strlen(nm)); (void)w; close(fd); tlog("menu: active_preset -> %s", nm); }
            break;
        }
        case 17: g_cfg.fps_overlay = !g_cfg.fps_overlay; break;
        case 18: g_cfg.combat_intro_hold = !g_cfg.combat_intro_hold;
                 tlog("menu: combat_intro_hold -> %d (%s)", g_cfg.combat_intro_hold, g_cfg.combat_intro_hold ? "modded hold" : "stock intro camera");
                 break;
        default: break;
    }
}

/* write current settings back to /data/ttpc/config.txt so menu changes persist (and the local web UI sees them) */
static void save_config_file(void)
{
    FILE *f = fopen("/data/ttpc/config.txt", "w");
    if (!f) { tlog("menu: could not open config.txt for write"); return; }
    fprintf(f, "close_view=%d\n", g_cur->close_view ? 1 : 0);
    fprintf(f, "immersive_mode=%d\n", g_cfg.immersive_mode);
    fprintf(f, "combat_intro_hold=%d\n", g_cfg.combat_intro_hold);
    fprintf(f, "close_zoom=%.3f\n", g_cfg.close_zoom);
    fprintf(f, "close_fov=%.2f\n", g_cfg.close_fov);
    fprintf(f, "combat_fov=%.2f\n", g_cfg.combat_fov);
    fprintf(f, "close_horiz=%.3f\n", g_cfg.close_horiz);
    fprintf(f, "close_vert=%.3f\n", g_cfg.close_vert);
    fprintf(f, "running_fov_increase=%.2f\n", g_cfg.running_fov_increase);
    fprintf(f, "running_zoom_increase=%.3f\n", g_cfg.running_zoom_increase);
    fprintf(f, "running_horiz_increase=%.3f\n", g_cfg.running_horiz_increase);
    fprintf(f, "running_vert_increase=%.3f\n", g_cfg.running_vert_increase);
    fprintf(f, "running_interp_speed=%.2f\n", g_cfg.running_interp_speed);
    fprintf(f, "far_zoom=%.3f\n", g_cfg.far_zoom);
    fprintf(f, "vanilla_far_camera=%d\n", g_cfg.vanilla_far_camera);
    fprintf(f, "controller_cam_rot_mult=%.3f\n", g_cfg.controller_cam_rot_mult);
    fprintf(f, "controller_pitch_mult=%.3f\n", g_cfg.controller_pitch_mult);
    fprintf(f, "pitch_deadzone=%.3f\n", g_cfg.pitch_deadzone);
    fprintf(f, "pitch_transition_speed=%.2f\n", g_cfg.pitch_transition_speed);
    fprintf(f, "pitch_center_deg=%.2f\n", g_cfg.pitch_center_deg);
    fprintf(f, "pitch_far_deg=%.2f\n", g_cfg.pitch_far_deg);
    fprintf(f, "close_pitch_min_deg=%.2f\n", g_cfg.close_pitch_min_deg);
    fprintf(f, "trigger_pitch=%d\n", g_cfg.trigger_pitch);
    fprintf(f, "invert_pitch=%d\n", g_cfg.invert_pitch);
    fprintf(f, "pitch_unlock=%d\n", g_cfg.pitch_unlock);
    fprintf(f, "toggle_hold_ms=%d\n", g_cfg.toggle_hold_ms);
    fprintf(f, "position_lock=%d\n", g_cfg.position_lock);
    fprintf(f, "zoom_lock=%d\n", g_cfg.zoom_lock);
    fprintf(f, "controller_zoom_mult=%.3f\n", g_cfg.controller_zoom_mult);
    fprintf(f, "far_zoom_rate=%.2f\n", g_cfg.far_zoom_rate);
    fprintf(f, "char_probe=%d\n", g_cfg.char_probe);
    fprintf(f, "persist_close_view=%d\n", g_cfg.persist_close_view);
    fprintf(f, "close_transition_s=%.3f\n", g_cfg.close_transition_s);
    fprintf(f, "ftb_active=%d\n", g_cfg.ftb_active);
    fprintf(f, "beast_form=%d\n", g_cfg.beast_form);
    fprintf(f, "elemental_form=%d\n", g_cfg.elemental_form);
    fprintf(f, "unstable_bounds=%d\n", g_cfg.unstable_bounds);
    fprintf(f, "beast_zoom_push=%.3f\n", g_cfg.beast_zoom_push);
    fprintf(f, "beast_vert_push=%.3f\n", g_cfg.beast_vert_push);
    fprintf(f, "planar_active=%d\n", g_cfg.planar_active);
    fprintf(f, "planar_zoom_push=%.3f\n", g_cfg.planar_zoom_push);
    fprintf(f, "planar_vert_push=%.3f\n", g_cfg.planar_vert_push);
    fprintf(f, "planar_horiz_push=%.3f\n", g_cfg.planar_horiz_push);
    fprintf(f, "planar_elevate_on_fly=%d\n", g_cfg.planar_elevate_on_fly);
    fprintf(f, "log_period=%d\n", g_cfg.log_period);
    fprintf(f, "clip_debug=%d\n", g_cfg.clip_debug);
    fprintf(f, "action_probe=%d\n", g_cfg.action_probe);
    fprintf(f, "debug_speed_mps=%.3f\n", g_cfg.debug_speed_mps);
    fprintf(f, "debug_glide_interval=%.3f\n", g_cfg.debug_glide_interval);
    fprintf(f, "debug_native_player_id=%d\n", g_cfg.debug_native_player_id);
    fprintf(f, "fps_overlay=%d\n", g_cfg.fps_overlay);
    fprintf(f, "frame_log=%d\n", g_cfg.frame_log);
    fprintf(f, "script_bridge=%d\n", g_cfg.script_bridge);
    fprintf(f, "auto_ftb=%d\n", g_cfg.auto_ftb);
    fprintf(f, "auto_forms=%d\n", g_cfg.auto_forms);
    fclose(f);
    tlog("menu: settings saved to config.txt");
}

/* v0.30: PS5 shows kernel notifications as stacked "Debug:" boxes at the top-left (readable in-game on TV).
 * Menu open = one multi-line notification with the whole 18-item list (selected row marked ">"); every
 * selection/adjust = one short one-line notification (newest appears at the top of the stack). */
static void menu_feedback_open(void)
{
    char buf[1024];
    int off = snprintf(buf, sizeof(buf), "menu %d/%d  D-pad: select/adjust, Circle: close", g_menu_sel + 1, TTPC_MENU_ITEMS);
    for (int i = 0; i < TTPC_MENU_ITEMS && off > 0 && off < (int)sizeof(buf) - 56; ++i) {
        char v2[48]; menu_value_str(i, v2, sizeof(v2));
        off += snprintf(buf + off, sizeof(buf) - (size_t)off, "\n%s %2d. %s = %s", i == g_menu_sel ? ">" : " ", i + 1, g_menu_names2[i], v2);
    }
    send_toast(buf, 0);
}

static void menu_feedback(const char *prefix)
{
    /* v0.31: every selection/adjust re-sends the whole menu as the newest TV box (top-left), so the top box
     * always shows the live selection marker + values; prefix only used for the open event. */
    (void)prefix;
    menu_feedback_open();
}

static int g_menu_block_hold = 0;
static void menu_update_block(void)
{
    const uint32_t b = (uint32_t)g_cur->pad_buttons;
    if (g_menu_active) g_menu_block_hold = 1;
    else if ((b & (0x2u | 0x4u | 0x10u | 0x20u | 0x40u | 0x80u | 0x2000u)) == 0) g_menu_block_hold = 0;
    g_menu_block_asm = (g_menu_active || g_menu_block_hold) ? 1 : 0;
}

static void menu_handle_input(void)
{
    const uint32_t b = (uint32_t)g_cur->pad_buttons;
    const double now = now_sec();
    const int fallback_chord = ((b & 0x2u) != 0) && ((b & 0x10u) != 0); /* v1.14: L3 + D-pad Up */
    /* v1.14: hold L3 + D-pad Up 0.6 s to open/close the fallback menu. Plain R3 hold stays native BG3 World Info
     * (highlights unopened containers etc.); R3 tap still toggles far-view zoom mode. */
    if (fallback_chord) {
        if (!g_menu_chord_state) { g_menu_chord_state = 1; g_menu_chord_start = now; }
        else if (g_menu_chord_state == 1 && now - g_menu_chord_start >= 0.6) {
            g_menu_chord_state = 2;
            g_menu_active = !g_menu_active;
            tlog("menu: %s", g_menu_active ? "open" : "close");
            if (g_menu_active) {
                g_menu_sel = 0;
                preset_list_refresh();
                menu_feedback_open();
                g_menu_last_toast_t = now;
            } else {
                save_config_file();
                send_toast("Menu closed", 0);
            }
            menu_mirror_update();
        }
    } else {
        g_menu_chord_state = 0;
    }
    const int r3 = (b & 0x4u) != 0;
    if (r3) {
        if (!g_menu_r3_state) { g_menu_r3_state = 1; g_menu_r3_start = now; }
    } else {
        if (g_menu_r3_state == 1 && now - g_menu_r3_start < 0.35) {
            /* v1.11: release edge of a quick R3 tap in far view toggles zoom mode (right stick up/down zooms, no L3
             * hold needed). Holding R3 is left untouched for native World Info. */
            if (!g_menu_active && g_cam_gameplay && !g_cur->close_view) {
                g_cur->zoom_mode = !g_cur->zoom_mode;
                tlog("zoom mode -> %d (R3 tap; right stick up/down adjusts far zoom)", g_cur->zoom_mode);
                send_toast(g_cur->zoom_mode ? "Zoom mode ON - right stick up/down" : "Zoom mode OFF", 0);
            }
        }
        g_menu_r3_state = 0;
    }
    if (!g_menu_active) { g_menu_prev_btns = (int)b; menu_update_block(); return; }
    const uint32_t pressed = b & ~(uint32_t)g_menu_prev_btns;
    g_menu_prev_btns = (int)b;
    int changed = 0;
    if (pressed & 0x40u) { g_menu_sel = (g_menu_sel + 1) % TTPC_MENU_ITEMS; changed = 1; }        /* D-pad down */
    else if (pressed & 0x10u) { g_menu_sel = (g_menu_sel + TTPC_MENU_ITEMS - 1) % TTPC_MENU_ITEMS; changed = 1; } /* up */
    if (pressed & 0x20u) { menu_adjust(g_menu_sel, +1, +1.f); changed = 1; }   /* D-pad right */
    else if (pressed & 0x80u) { menu_adjust(g_menu_sel, -1, -1.f); changed = 1; } /* left */
    if (pressed & 0x2000u) { g_menu_active = 0; save_config_file(); changed = 0; send_toast("Menu closed", 0); menu_mirror_update(); }
    if (changed && g_menu_active) menu_mirror_update();
    if (changed && g_menu_active && now - g_menu_last_toast_t >= 0.12) {
        g_menu_last_toast_t = now;
        menu_feedback(0);
    }
    /* v0.36: keep-alive - the PS5 "Debug:" notification box expires after a few seconds; while the menu is
     * open re-send the current full menu every 1.8 s so it never disappears until Circle/chord closes it. */
    if (g_menu_active && now - g_menu_last_toast_t >= 1.8) {
        g_menu_last_toast_t = now;
        menu_feedback_open();
    }
    menu_update_block();
}

/* --------------------------------------------------------------------------------------------- */
/* install                                                                                        */
/* --------------------------------------------------------------------------------------------- */
/* v1.07: canonical data directory is /data/ttpc. For upgrades from the pre-rename layout (/data/ttc), create the
 * new directory and copy existing config / settings / presets / overlay rows / state across (never deletes the old
 * directory, never overwrites an existing file in the new one). */
static void copy_file_if_missing(const char *src, const char *dst)
{
    struct stat st;
    if (stat(dst, &st) == 0) return;
    int in = open(src, O_RDONLY);
    if (in < 0) return;
    int out = open(dst, O_WRONLY | O_CREAT | O_TRUNC, 0666);
    if (out >= 0) {
        char buf[4096];
        ssize_t n;
        while ((n = read(in, buf, sizeof(buf))) > 0) { ssize_t w = write(out, buf, (size_t)n); (void)w; }
        close(out);
    }
    close(in);
}
static void copy_dir_files_if_missing(const char *src_dir, const char *dst_dir)
{
    DIR *d = opendir(src_dir);
    if (!d) return;
    struct dirent *e;
    char src[320], dst[320];
    while ((e = readdir(d)) != NULL) {
        const char *nm = e->d_name;
        if (nm[0] == '.' || !strstr(nm, ".json")) continue;
        snprintf(src, sizeof(src), "%s/%s", src_dir, nm);
        snprintf(dst, sizeof(dst), "%s/%s", dst_dir, nm);
        copy_file_if_missing(src, dst);
    }
    closedir(d);
}
static void ensure_data_dir(void)
{
    struct stat st;
    if (stat("/data/ttpc", &st) != 0) {
        mkdir("/data/ttpc", 0777);
        const char *legacy = "/data/tt" "c"; /* pre-v1.07 directory name */
        struct stat ls;
        if (stat(legacy, &ls) == 0) {
            static const char *files[] = { "config.txt", "settings.json", "active_preset.txt", "camera_state.json",
                                           "camera_state.txt", "overlay_state.json" };
            char src[320], dst[320];
            for (unsigned i = 0; i < sizeof(files) / sizeof(files[0]); ++i) {
                snprintf(src, sizeof(src), "%s/%s", legacy, files[i]);
                snprintf(dst, sizeof(dst), "/data/ttpc/%s", files[i]);
                copy_file_if_missing(src, dst);
            }
            mkdir("/data/ttpc/presets", 0777);
            snprintf(src, sizeof(src), "%s/presets", legacy);
            copy_dir_files_if_missing(src, "/data/ttpc/presets");
            mkdir("/data/ttpc/overlay", 0777);
            snprintf(src, sizeof(src), "%s/overlay/rows.json", legacy);
            copy_file_if_missing(src, "/data/ttpc/overlay/rows.json");
        }
    }
    mkdir("/data/ttpc/presets", 0777);
    mkdir("/data/ttpc/overlay", 0777);
}

int main(void)
{
    const int pid = (int)getpid();
    ensure_data_dir();
    g_fd = open("/data/ttpc/ttpc.log", O_WRONLY | O_CREAT | O_APPEND, 0666);
    async_io_start();
    g_crash_fd = open("/data/ttpc/crash.log", O_WRONLY | O_CREAT | O_APPEND, 0666);
    install_crash_handler();

    settings_defaults(&g_defaults);
    g_cfg = g_defaults;
    reload_all(&g_cfg, 1);
    (void)config_files_changed();
    refresh_state_files();
    compute_effective_state();
    int had_cfg = (access("/data/ttpc/config.txt", F_OK) == 0) || (access("/data/ttpc/settings.json", F_OK) == 0) || g_preset_loaded;
    int loaded_state = load_camera_state();
    if (g_cfg.persist_close_view && (access("/data/ttpc/camera_state.txt", F_OK) == 0 || access("/data/ttpc/camera_state.json", F_OK) == 0)) {
        g_cfg.close_view = loaded_state;
        tlog("camera_state loaded: close_view=%d", loaded_state);
    }
    g_persisted_close_view = g_cfg.close_view ? 1 : 0;
    slot_defaults(&g_slots[0], g_cfg.close_view);
    slot_defaults(&g_slots[1], 0);
    g_cur = &g_slots[0]; /* transitions to g_cur->close_view on the first exploration frame */

    uint32_t handle = 0;
    if (kernel_dynlib_handle(pid, "eboot.bin", &handle) == 0)
        g_base = (uint64_t)kernel_dynlib_mapbase_addr(pid, handle);
    g_singleton_slot = g_base + OFF_SINGLETON_SLOT;
    tlog("=== TTPC-PS5 v1.14 start pid=%d base=%#llx cfg_file=%s close_view=%d close_zoom=%.2f near=%.2f fov=%.1f/%.1f horiz=%.2f vert=%.2f lock=%d dt=[%.2f,%.2f,%.2f]",
         pid, (unsigned long long)g_base, had_cfg ? "yes" : "defaults", g_cfg.close_view, g_cfg.close_zoom, g_cfg.far_zoom,
         g_cfg.close_fov, g_cfg.combat_fov, g_cfg.close_horiz, g_cfg.close_vert, g_cfg.position_lock,
         g_cfg.one_euro_min_cutoff, g_cfg.one_euro_beta, g_cfg.one_euro_d_cutoff);
    if (g_base < 0x10000ULL) return 1;

    /* make our .bss pages executable */
    uint64_t p0 = (uint64_t)g_stub_pitch & ~0xFFFULL;
    uint64_t p1a = (uint64_t)g_tramp_zdef & ~0xFFFULL;
    if (p1a < p0) p0 = p1a;
    uint64_t p1 = ((uint64_t)g_stub_pitch + sizeof(g_stub_pitch) + sizeof(g_tramp_pitch) + sizeof(g_tramp_update) + sizeof(g_tramp_zdef) + 0xFFFULL) & ~0xFFFULL;
    uint64_t p1b = ((uint64_t)g_tramp_zdef + sizeof(g_tramp_zdef) + 0xFFFULL) & ~0xFFFULL;
    if (p1b > p1) p1 = p1b;
    for (uint64_t pg = p0; pg <= p1; pg += 0x1000)
        kernel_set_vmem_protection(pid, (intptr_t)pg, 0x1000, 7);

    /* ---- hook 0: UpdateCamera (C wrapper) ---- */
    {
        uint64_t entry = g_base + OFF_UPDATE_CAMERA;
        uint64_t page = entry & ~0xFFFULL;
        int pr0 = kernel_get_vmem_protection(pid, (intptr_t)page, 0x1000);
        if (pr0 != 7) kernel_set_vmem_protection(pid, (intptr_t)page, 0x1000, 7);
        static const unsigned char expect[12] = {0x55, 0x48, 0x89, 0xe5, 0x41, 0x57, 0x41, 0x56, 0x41, 0x55, 0x41, 0x54};
        unsigned char orig[12];
        memcpy(orig, (const void *)entry, 12);
        if (memcmp(orig, expect, 12) != 0) {
            tlog("UpdateCamera prologue mismatch at %#llx (%02x %02x %02x %02x) - abort", (unsigned long long)entry, orig[0], orig[1], orig[2], orig[3]);
            return 1;
        }
        memcpy(g_tramp_update, orig, 12);
        ps5kit_emit_abs_jmp(g_tramp_update + 12, entry + 12);
        g_tramp_update_addr = (uint64_t)g_tramp_update;
        tlog("UpdateCamera hook: entry=%#llx tramp=%#llx wrapper=%p prot %d->7", (unsigned long long)entry,
             (unsigned long long)g_tramp_update_addr, (void *)&hook_update_camera, pr0);
        unsigned char patch[12];
        ps5kit_emit_abs_jmp(patch, (uint64_t)&hook_update_camera);
        memcpy((void *)entry, patch, 12);
        __builtin___clear_cache((char *)entry, (char *)entry + 12);
    }

    /* ---- hook 1: GetDefaultPitch 0x38e1210 (spy, float return preserved by asm stub) ---- */
    {
        uint64_t entry = g_base + OFF_DEFAULT_PITCH;
        uint64_t page = entry & ~0xFFFULL;
        int pr0 = kernel_get_vmem_protection(pid, (intptr_t)page, 0x1000);
        if (pr0 != 7) kernel_set_vmem_protection(pid, (intptr_t)page, 0x1000, 7);
        static const unsigned char expect[12] = {0x80, 0xbf, 0xe4, 0x01, 0x00, 0x00, 0x00, 0x74, 0x0e, 0x40, 0x84, 0xf6};
        unsigned char orig[12];
        memcpy(orig, (const void *)entry, 12);
        if (memcmp(orig, expect, 12) != 0) {
            tlog("pitch prologue mismatch at %#llx - skip pitch hook", (unsigned long long)entry);
        } else {
            /* position-independent trampoline:
             *   cmp byte [rdi+0x1e4],0 ; jne .notzero ; jmp entry+0x17 ; .notzero: test sil,sil ; jmp entry+12 */
            unsigned char *t = g_tramp_pitch;
            int tl = 0;
            memcpy(t, orig, 7); tl = 7;
            t[tl++] = 0x75; t[tl++] = 0x0C;
            ps5kit_emit_abs_jmp(t + tl, entry + 0x17); tl += 12;
            t[tl++] = 0x40; t[tl++] = 0x84; t[tl++] = 0xF6;
            ps5kit_emit_abs_jmp(t + tl, entry + 12); tl += 12;
            g_tramp_pitch_addr = (uint64_t)t;
            g_tramp_pitch_fn = (pitch_fn)g_tramp_pitch_addr;
            __builtin___clear_cache((char *)g_tramp_pitch, (char *)g_tramp_pitch + tl);
            unsigned char patch[12];
            ps5kit_emit_abs_jmp(patch, (uint64_t)&hook_pitch);
            memcpy((void *)entry, patch, 12);
            __builtin___clear_cache((char *)entry, (char *)entry + 12);
            tlog("pitch hook: entry=%#llx tramp=%#llx (len %d) wrapper=%p prot %d->7",
                 (unsigned long long)entry, (unsigned long long)g_tramp_pitch_addr, tl, (void *)&hook_pitch, pr0);
        }
    }

    /* ---- hook 2: inlined camera input dispatch in UpdateCamera (event-load site 0x38bd3ae) ----
     * controller RotateLeft/RotateRight (ids 0x6b/0x6c) yaw remap, upstream HandleCameraInput parity. */
    {
        uint64_t site = g_base + 0x38BD3AEULL;
        uint64_t page = site & ~0xFFFULL;
        int pr0 = kernel_get_vmem_protection(pid, (intptr_t)page, 0x1000);
        if (pr0 != 7) kernel_set_vmem_protection(pid, (intptr_t)page, 0x1000, 7);
        static const unsigned char expect[14] = {0xc5,0xfa,0x10,0x50,0x14, 0xc5,0xfa,0x10,0x48,0x18, 0x0f,0xb6,0x40,0x1c};
        unsigned char orig[14];
        memcpy(orig, (const void *)site, 14);
        if (memcmp(orig, expect, 14) != 0) {
            tlog("camera input remap site mismatch at %#llx (%02x %02x %02x %02x) - skip", (unsigned long long)site, orig[0], orig[1], orig[2], orig[3]);
        } else {
            g_cave_back = site + 14; /* 0x38bd3bc */
            unsigned char patch[14] = {0xff, 0x25, 0x00, 0x00, 0x00, 0x00, 0, 0, 0, 0, 0, 0, 0, 0};
            uint64_t cave = (uint64_t)&ttpc_input_cave;
            memcpy(patch + 6, &cave, 8);
            memcpy((void *)site, patch, 14);
            __builtin___clear_cache((char *)site, (char *)site + 14);
            tlog("camera input remap hook: site=%#llx cave=%#llx back=%#llx prot %d->7", (unsigned long long)site,
                 (unsigned long long)cave, (unsigned long long)g_cave_back, pr0);
        }
    }

    /* ---- hook 3: input event dispatcher entry 0xf2e430 (upstream HandleToggleInputMode skip-toggle parity) ---- */
    {
        uint64_t entry = g_base + 0xF2E430ULL;
        uint64_t page = entry & ~0xFFFULL;
        int pr0 = kernel_get_vmem_protection(pid, (intptr_t)page, 0x1000);
        if (pr0 != 7) kernel_set_vmem_protection(pid, (intptr_t)page, 0x1000, 7);
        static const unsigned char expect[14] = {0x55,0x48,0x89,0xe5,0x41,0x56,0x53,0x48,0x8b,0x05,0x2a,0x02,0xb4,0x07};
        unsigned char orig[14];
        memcpy(orig, (const void *)entry, 14);
        if (memcmp(orig, expect, 14) != 0) {
            tlog("toggle-input-mode hook site mismatch at %#llx - skip", (unsigned long long)entry);
        } else {
            g_toggle_back = entry + 14;
            g_toggle_slot_ptr = g_base + 0x8A6E668ULL;
            unsigned char patch[14] = {0xff, 0x25, 0x00, 0x00, 0x00, 0x00, 0, 0, 0, 0, 0, 0, 0, 0};
            uint64_t cave = (uint64_t)&ttpc_toggle_cave;
            memcpy(patch + 6, &cave, 8);
            memcpy((void *)entry, patch, 14);
            __builtin___clear_cache((char *)entry, (char *)entry + 14);
            tlog("toggle-input-mode hook: entry=%#llx cave=%#llx back=%#llx slot=%#llx prot %d->7", (unsigned long long)entry,
                 (unsigned long long)cave, (unsigned long long)g_toggle_back, (unsigned long long)g_toggle_slot_ptr, pr0);
        }
    }

    /* ---- hook 4: mid-UpdateCamera AfterUpdateCameraZoom parity (upstream CameraZoomHook.cpp) ----
     * site 0x38ba9c1, 19 bytes: mov rcx,[rsp+0x10]; mov eax,[rcx+0x2c]; mov [rcx+0x20],eax;
     * mov rax,[rcx+0x24]; mov [rcx+0x18],rax  (droot -> root copy right after the inlined zoom update). */
    {
        uint64_t site = g_base + 0x38BA9C1ULL;
        uint64_t page = site & ~0xFFFULL;
        int pr0 = kernel_get_vmem_protection(pid, (intptr_t)page, 0x1000);
        if (pr0 != 7) kernel_set_vmem_protection(pid, (intptr_t)page, 0x1000, 7);
        static const unsigned char expect[19] = {0x48,0x8b,0x4c,0x24,0x10, 0x8b,0x41,0x2c, 0x89,0x41,0x20, 0x48,0x8b,0x41,0x24, 0x48,0x89,0x41,0x18};
        unsigned char orig[19];
        memcpy(orig, (const void *)site, 19);
        if (memcmp(orig, expect, 19) != 0) {
            tlog("after-zoom hook site mismatch at %#llx (%02x %02x %02x %02x %02x) - skip", (unsigned long long)site,
                 orig[0], orig[1], orig[2], orig[3], orig[4]);
        } else {
            g_after_zoom_back = site + 19; /* 0x38ba9d4 */
            unsigned char patch[19];
            memset(patch, 0x90, sizeof(patch));
            ps5kit_emit_abs_jmp(patch, (uint64_t)&ttpc_after_zoom_cave); /* 12 bytes + 7 nops */
            memcpy((void *)site, patch, 19);
            __builtin___clear_cache((char *)site, (char *)site + 19);
            tlog("after-zoom hook: site=%#llx cave=%#llx back=%#llx prot %d->7", (unsigned long long)site,
                 (unsigned long long)&ttpc_after_zoom_cave, (unsigned long long)g_after_zoom_back, pr0);
        }
    }

    /* ---- hook 5: upstream SetDefaultZoom (CameraInputHook.cpp 157-173) ----
     * callee entry 0x387d5c0, 14-byte prologue: push rbp; mov rbp,rsp; push r15; push r14; push rbx;
     * push rax; mov rax,[rdi+0x28]  -> trampoline then jmp back to 0x387d5ce (mov rdi,r14). */
    {
        uint64_t entry = g_base + OFF_SET_DEFAULT_ZOOM;
        uint64_t page = entry & ~0xFFFULL;
        int pr0 = kernel_get_vmem_protection(pid, (intptr_t)page, 0x1000);
        if (pr0 != 7) kernel_set_vmem_protection(pid, (intptr_t)page, 0x1000, 7);
        static const unsigned char expect[14] = {0x55,0x48,0x89,0xe5,0x41,0x57,0x41,0x56,0x53,0x50,0x48,0x8b,0x47,0x28};
        unsigned char orig[14];
        memcpy(orig, (const void *)entry, 14);
        if (memcmp(orig, expect, 14) != 0) {
            tlog("SetDefaultZoom prologue mismatch at %#llx (%02x %02x %02x %02x) - skip", (unsigned long long)entry,
                 orig[0], orig[1], orig[2], orig[3]);
        } else {
            memcpy(g_tramp_zdef, orig, 14);
            ps5kit_emit_abs_jmp(g_tramp_zdef + 14, entry + 14);
            g_tramp_zdef_addr = (uint64_t)g_tramp_zdef;
            __builtin___clear_cache((char *)g_tramp_zdef, (char *)g_tramp_zdef + 26);
            unsigned char patch[14];
            memset(patch, 0x90, sizeof(patch));
            ps5kit_emit_abs_jmp(patch, (uint64_t)&hook_set_default_zoom);
            memcpy((void *)entry, patch, 14);
            __builtin___clear_cache((char *)entry, (char *)entry + 14);
            tlog("SetDefaultZoom hook: entry=%#llx tramp=%#llx wrapper=%p prot %d->7", (unsigned long long)entry,
                 (unsigned long long)g_tramp_zdef_addr, (void *)&hook_set_default_zoom, pr0);
        }
    }

    /* ---- hook 6 (v0.98): native camera placement/collision query 0x38c3bd0 (probe for floor query) ----
     * 20-byte prologue without rip-relative instructions: push rbp; mov rbp,rsp; push r15..rbx; sub rsp,0xb8. */
    {
        const uint64_t entry = g_base + OFF_CAM_QUERY;
        const uint64_t page = entry & ~0xFFFULL;
        const int pr0 = kernel_get_vmem_protection(pid, (intptr_t)page, 0x1000);
        if (pr0 != 7) kernel_set_vmem_protection(pid, (intptr_t)page, 0x1000, 7);
        static const unsigned char expect[20] = {0x55,0x48,0x89,0xe5,0x41,0x57,0x41,0x56,0x41,0x55,0x41,0x54,0x53,0x48,0x81,0xec,0xb8,0x00,0x00,0x00};
        unsigned char orig[20];
        memcpy(orig, (const void *)entry, 20);
        if (memcmp(orig, expect, 20) != 0) {
            tlog("cam query prologue mismatch at %#llx (%02x %02x %02x %02x) - skip", (unsigned long long)entry,
                 orig[0], orig[1], orig[2], orig[3]);
        } else {
            memcpy(g_tramp_query, orig, 20);
            ps5kit_emit_abs_jmp(g_tramp_query + 20, entry + 20);
            ttpc_cam_set_query_trampoline(g_tramp_query);
            __builtin___clear_cache((char *)g_tramp_query, (char *)g_tramp_query + 32);
            unsigned char patch[14];
            memset(patch, 0x90, sizeof(patch));
            ps5kit_emit_abs_jmp(patch, (uint64_t)&ttpc_cam_hook_query);
            memcpy((void *)entry, patch, 14);
            __builtin___clear_cache((char *)entry, (char *)entry + 14);
            tlog("cam query hook: entry=%#llx tramp=%#llx wrapper=%p prot %d->7", (unsigned long long)entry,
                 (unsigned long long)g_tramp_query, (void *)&ttpc_cam_hook_query, pr0);
        }
    }

    toast_probe();
    pad_init();
    if (g_cfg.pad_probe_seconds > 0 && g_pad_nhandles > 0) {
        tlog("pad: probing %d s ...", g_cfg.pad_probe_seconds);
        for (int i = 0; i < g_cfg.pad_probe_seconds * 20; ++i) {
            (void)pad_poll(1);
            usleep(50000);
        }
        tlog("pad: probe done");
    }
    tlog("=== TTPC-PS5 v1.14 installed (waiting for UpdateCamera)");
    send_toast("v1.14 loaded", "L3+R3 menu / L3+D-pad Up simple");
    return 0;
}
