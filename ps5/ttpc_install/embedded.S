/* Embedded resources for the one-file TTPC installer (GPL-3.0-or-later). */
    .section .rodata

    .macro EMBED name, path
    .balign 64
    .global \name\()_start
    .global \name\()_end
\name\()_start:
    .incbin "\path"
\name\()_end:
    .endm

    EMBED emb_plugin, "../../dist/ttpc.elf"
    EMBED emb_watch, "../../dist/ttpc_watch.elf"
    EMBED emb_overlay_payload, "../../packages/shellui-mod-menu/overlay/bin/ttpc_overlay_payload.elf"
    EMBED emb_rows, "../../packages/shellui-mod-menu/overlay/rows.json"
    EMBED emb_preset_arkham_knight, "../../presets/arkham_knight.json"
    EMBED emb_preset_avatar, "../../presets/avatar.json"
    EMBED emb_preset_elden_ring, "../../presets/elden_ring.json"
    EMBED emb_preset_hellblade, "../../presets/hellblade.json"
    EMBED emb_preset_rdr2, "../../presets/rdr2.json"
    EMBED emb_preset_relysia_default, "../../presets/relysia_default.json"
    EMBED emb_preset_split_screen, "../../presets/split_screen.json"
    EMBED emb_preset_witcher3, "../../presets/witcher3.json"
