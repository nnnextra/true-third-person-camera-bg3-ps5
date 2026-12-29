# Community launch kit

Everything is already live: the repository, the visual site and the current release. This file has the facts, links,
ready-to-post drafts and a short checklist so the same message can be posted in the right places without rewriting it.

## Links

- **Repository:** https://github.com/nnnextra/true-third-person-camera-bg3-ps5
- **Visual site (screenshots + clips + install/controls):** https://nnnextra.github.io/true-third-person-camera-bg3-ps5/
- **Release:** https://github.com/nnnextra/true-third-person-camera-bg3-ps5/releases/latest
  (release `ttpc-ps5 v1.14`, plugin `TTPC-PS5 v1.14`)
- **PC original (Nexus Mods):** https://www.nexusmods.com/baldursgate3/mods/23959
- **PC original source:** https://github.com/TheRelysia/BG3-True-Third-Person-Camera

## Keep these facts straight

- Port of Relysia's **True Third-Person Camera** (PC), which builds on Ershin's Native Camera Tweaks. GPL-3.0-or-later.
- **Requires a jailbroken PS5 with nexHEN running** (specifically nexHEN, tested with v1.50 build 240; other HENs are
  not supported) plus a way to send one ELF payload (Payload Manager, elfldr, etc.; tested on firmware 14.42) and
  **Baldur's Gate 3 on PS5, `PPSA14002 v01.800.905`** — exact game version required. ElNino + Payload Manager users
  must autoload/start nexHEN first.
- **Install is one payload:** the player sends `dist/ttpc_install.elf` with their existing ELF loader and starts the
  game; the payload installs the plugin, settings files, overlay and a small autoload watcher.
- The full L3 + R3 settings menu needs `ttpc_overlay_host.elf` loaded into the PS5 system shell. Without it, the mod
  still works and a hold-L3 + D-pad Up fallback menu is available. Holding R3 stays native World Info.
- No game files are included. Unofficial; not affiliated with or endorsed by Larian.
- Don't call the stock-vs-mod comparison "before/after pressing Square": it is **stock camera vs True Third-Person
  Camera** at the same spot.
- Known limitations (link them instead of hiding them): enemy-turn camera moves and the combat intro use the game's
  cameras; split-screen, Lv10+ wild shapes, planar allies and the "Steeped in Bliss" status are unverified on PS5;
  tiny/large wild-shape forms can clip the close camera at the default zoom; Photo Mode's L3 + R3 chord belongs to the
  menu overlay while it is loaded.

## Media to attach or link

All files are on the site; smaller press copies are in `docs/press/`.

| Use | File |
|---|---|
| Main image | `https://nnnextra.github.io/true-third-person-camera-bg3-ps5/press/hero-1600.jpg` |
| Stock vs TTPC comparison | `https://nnnextra.github.io/true-third-person-camera-bg3-ps5/press/stock-vs-ttpc-1600.jpg` |
| Close Camera Toggle (4 s) | `https://nnnextra.github.io/true-third-person-camera-bg3-ps5/visuals/toggle.mp4` · `toggle.gif` |
| Moonrise Towers look-up / pan (15 s) | `https://nnnextra.github.io/true-third-person-camera-bg3-ps5/visuals/moonrise-pan.mp4` |
| Walking comparison (17 s) | `https://nnnextra.github.io/true-third-person-camera-bg3-ps5/visuals/walking-comparison.mp4` |
| Moonrise staircase still | `https://nnnextra.github.io/true-third-person-camera-bg3-ps5/press/moonrise-stairway-1600.jpg` |
| Menu (Global tab) | `https://nnnextra.github.io/true-third-person-camera-bg3-ps5/press/menu-global-1600.jpg` |

For Reddit posts, attach 2–4 images (hero, comparison, one Moonrise still, menu) and link the site or clips in the body.
For Discord, link the site and the toggle GIF.

## Post 1 — r/ps5homebrew

**Title:** True Third-Person Camera for Baldur's Gate 3 on PS5 — open-source plugin (v1.14)

**Body:**

> I ported the PC mod True Third-Person Camera (by Relysia, GPL-3.0) to PS5 as an ELF plugin.
>
> It adds a close, over-the-shoulder camera to Baldur's Gate 3 on PS5: free look, a combat camera, 8 camera presets,
> shoulder swap and an in-game settings menu. The stock camera view is still there; Square switches between close and
> wider view.
>
> **Requirements**
> - Jailbroken PS5 with **nexHEN running** (specifically nexHEN, tested v1.50 build 240; other HENs not supported; ElNino/Payload Manager users: autoload nexHEN or start it from Payload Manager) plus a payload sender (Payload Manager, elfldr, etc.); tested on firmware 14.42
> - Baldur's Gate 3 on PS5, title `PPSA14002`, version `v01.800.905` — this exact version is required
> - The installer sets up the menu overlay automatically; a hold-L3 + D-pad Up fallback menu works without it
>
> Screenshots, clips, install steps and controls: https://nnnextra.github.io/true-third-person-camera-bg3-ps5/
>
> Source and release (GPL-3.0-or-later, no game files):
> https://github.com/nnnextra/true-third-person-camera-bg3-ps5
>
> Known limitations are in the README. Feedback and bug reports are welcome.

## Post 2 — r/BG3mods (also suitable for other BG3 modding forums)

**Title:** True Third-Person Camera for Baldur's Gate 3 on PS5 (open-source port of the PC mod)

**Body:**

> I ported Relysia's True Third-Person Camera mod to PS5. It is a free, open-source plugin for **jailbroken PS5
> consoles with nexHEN** running — specifically nexHEN, tested with v1.50 build 240; other HENs are not supported — and Baldur's Gate 3 `PPSA14002 v01.800.905` — it is not usable on a retail/unmodified PS5.
>
> It adds a close, over-the-shoulder camera with free look, a combat camera, presets, shoulder swap and an in-game
> settings menu. Here is the same spot on the Rosymorn Monastery Trail with the stock camera and with the mod:
> [comparison image]
>
> Screenshots and clips: https://nnnextra.github.io/true-third-person-camera-bg3-ps5/
> Source and install: https://github.com/nnnextra/true-third-person-camera-bg3-ps5
>
> Credits to Relysia (True Third-Person Camera) and Ershin (Native Camera Tweaks); GPL-3.0-or-later. No game files are
> included. Known limitations (enemy-turn cameras, unverified split-screen / high-level wild shapes) are listed in the
> README.

## Post 3 — GBAtemp / Wololo PS5 forum thread

**Title:** True Third-Person Camera for Baldur's Gate 3 (PS5) — ELF plugin, free look, combat camera, presets

**Body:**

> I released a PS5 port of the PC camera mod True Third-Person Camera for Baldur's Gate 3.
>
> The plugin hooks the game's camera functions and adds a close over-the-shoulder view with free look, a combat camera,
> shoulder swap and eight presets. A separate ShellUI overlay adds a four-tab, 40-option settings menu (hold L3 + R3);
> one installer payload sets up the plugin, overlay and boot autoload, and a hold-L3 + D-pad Up fallback menu is
> available without the overlay. Holding R3 stays native World Info.
>
> **Requirements:** a jailbroken PS5 with **nexHEN running** (specifically nexHEN, tested with v1.50 build 240; other
> HENs not supported) and a payload sender (Payload Manager, elfldr, etc.; tested on firmware 14.42), and Baldur's Gate 3
> on PS5, title `PPSA14002`, version `v01.800.905`. Other game versions
> are rejected safely.
>
> **Links**
> - Visuals, install steps and controls: https://nnnextra.github.io/true-third-person-camera-bg3-ps5/
> - Source, release and developer guide: https://github.com/nnnextra/true-third-person-camera-bg3-ps5
> - PC original by Relysia: https://www.nexusmods.com/baldursgate3/mods/23959
>
> The reusable menu and plugin pieces are also published separately (`shellui-mod-menu`, `ps5-mod-kit`,
> `bg3-ps5-camera`). GPL-3.0-or-later; no game files included. This is an unofficial fan project, not affiliated with
> Larian.

## Post 4 — Discord short blurb

> **True Third-Person Camera for Baldur's Gate 3 on PS5** — open-source port of the PC mod. Close over-the-shoulder
> camera, free look, combat camera, presets, shoulder swap and an in-game menu. Requires a jailbroken PS5 with nexHEN + game
> version `v01.800.905`. Screenshots, clips and install: https://nnnextra.github.io/true-third-person-camera-bg3-ps5/
> Source: https://github.com/nnnextra/true-third-person-camera-bg3-ps5

## Post 5 — X / social post

> True Third-Person Camera for Baldur's Gate 3 on PS5: a free, open-source port of Relysia's PC camera mod.
> Close over-the-shoulder view, free look, combat camera, presets and an in-game menu.
> Requires a jailbroken PS5 with nexHEN + game v01.800.905.
> Visuals & install: https://nnnextra.github.io/true-third-person-camera-bg3-ps5/
> Source: https://github.com/nnnextra/true-third-person-camera-bg3-ps5

Attach `hero-1600.jpg` + `stock-vs-ttpc-1600.jpg` + the `toggle.mp4` clip (or `toggle.gif`).

## Courtesy message to Relysia (PC mod author)

Send via Nexus Mods private message, the mod's posts tab, or GitHub — not as a public issue.

> Hi Relysia — I ported True Third-Person Camera to PS5 as an open-source ELF plugin for jailbroken PS5 consoles
> (game version `v01.800.905`). It's built from scratch against the PS5 build, is GPL-3.0-or-later, includes no game
> files, and credits you and Ershin in the README and site.
>
> Repo: https://github.com/nnnextra/true-third-person-camera-bg3-ps5
> Visuals: https://nnnextra.github.io/true-third-person-camera-bg3-ps5/
>
> If you're comfortable with it, a link or share on the PC mod page would help PS5 players find it. If you'd like any
> wording or credit changed, let me know and I'll update it.

## Posting checklist

1. Send the courtesy message to Relysia first; wait for a reply if you can.
2. Post to the PS5 homebrew communities first (r/ps5homebrew, PS5 homebrew Discords, GBAtemp / Wololo) — the jailbreak
   requirement is understood there.
3. Post to the BG3 modding community second, with the PS5/jailbreak requirement in the first paragraph.
4. Attach media directly where allowed; otherwise link the visual site. Check each community's self-promotion rules
   before posting and avoid posting the same text in several subreddits at once.
5. Watch the GitHub issues and community replies and link the README's known limitations when questions come up.
