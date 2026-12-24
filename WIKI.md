# Snapmaker Orca — the Neotko feature pack · User Guide

> Features conceived and designed by **[Neotko](https://github.com/sebsucmor-alt)** — inventor of *Neosanding*, now known as **Ironing** in OrcaSlicer, PrusaSlicer, Bambu Studio and Cura.

> **Prefer to play rather than read?** Open **[the site](https://sebsucmor-alt.github.io/OrcaFS-NeotkoCM/)**: every tool has its own page, with
> demos you can touch. This file stays the written reference, and the pages over there carry the `§`
> numbers of the sections they cover.

> **On the name.** The fork is **NeotkoCM**, made by Neotko. *FullSpectrum* is **Radu/Radoux's** fork, which this
> one grew out of. Radu joined the Snapmaker team and that work went into the official Snapmaker
> Orca base, which is what this pack now sits on. The two are separate projects.

This is Neotko's feature pack, on top of the official **Snapmaker Orca 2.4.2** (since 2.5.1). It adds a set of surface-quality, colour-blending, wall-generation and workflow features. Everything here is **opt-in** — with the new options left at their defaults, Snapmaker Orca behaves like the stock build. This guide explains what each feature does and how to use it; no programming knowledge required.

> **About this build.** This is a feature pack meant for **pick & choose** — each block (ColorStitch, Penultimate, Libre Mode, NeoArachne, NeoTower, Align & Construct) can be adopted independently. Some surfaces are marked **(WIP)**: they are usable but still being refined, or not yet wired in this base. Review your G-code before long prints.

---

## Philosophy — the Sandwich

Everything on the colour side of this pack revolves around one idea: a **Sandwich** of passes you build yourself.

A normal slicer treats the top of your part as one thing — one filament, one pattern, printed once. The Sandwich breaks that open. Each surface zone (the **Top layer** and the **Penultimate layer**) becomes a small **stack of passes**, and you decide what each pass is:

- A plain **Solid** pass (a normal solid fill with its own tool, angle and Z) — stack two or three of them and you get the old *MultiPass* glazing/cross-hatch effect.
- A **ColorStitch** pass that decides the filament for each fill line — stripes, dithered blends, hard bands or custom patterns.
- A **PathBlend** pass — a continuous gradient that fades between filaments across the surface.

The two zones together form the Sandwich over your fill. You build it in one place, the **Pro** department of the **ColorStitch Painter** (§6): drag dividers to split the layer height between passes, save the result as a profile, and **paint** it onto the faces you want. *(2.4.6)* A recipe only prints where it is painted. The old Sandwich Editor in the print settings, which put one recipe on the whole object, is gone (§1).

The goal is not "presets that work" — it is a **playground**. Mix, stack, experiment, save profiles, paint them, and see what surface comes out.

Beyond surface effects the pack also adds a **new wall-generation engine** — **NeoArachne** (§8) — a **post-slice wipe-tower planner** — **NeoTower** (§9) — and a set of professional/experimental unlocks under **Libre Mode** (§4), plus tools that work on the model itself: **Align & Construct** (§7), **Surface Cut** (§27), **Vector Brush and Clay** (§30), **Surface Effects** (§31) and the **Primitive Generator** (§32).

---

## Table of Contents

- [1. Surface ColorStitch — the Sandwich](#1-surface-colorstitch--the-sandwich)
    - [1a. The pass stack & pass kinds](#1a-the-pass-stack--pass-kinds)
    - [1b. ColorStitch pass — per-line color patterns](#1b-colorstitch-pass--per-line-color-patterns)
    - [1c. PathBlend pass — smooth gradient](#1c-pathblend-pass--smooth-gradient)
    - [1d. Zone and filament filters (retired in 2.4.6)](#1d-zone-and-filament-filters-retired-in-246)
    - [1e. Filament & TD preview](#1e-filament--td-preview)
    - [1f. How gradients and stripes find their lines (2.4.6)](#1f-how-gradients-and-stripes-find-their-lines-246)
    - [1g. Palette generators (the old ColorStitch Studio)](#1g-palette-generators-the-old-colorstitch-studio)
- [2. Neoweaving + Monotonic Interlayer Nesting (WIP)](#2-neoweaving--monotonic-interlayer-nesting-wip)
- [3. Penultimate Top Layers](#3-penultimate-top-layers)
- [4. Libre Mode](#4-libre-mode)
    - [4a. Enabling Libre Mode](#4a-enabling-libre-mode)
    - [4b. Floating objects](#4b-floating-objects)
    - [4c. Assembled Boolean mode](#4c-assembled-boolean-mode)
    - [4d. Per-volume XY compensation](#4d-per-volume-xy-compensation)
    - [4e. Copy / Paste Process Settings](#4e-copy--paste-process-settings)
    - [4f. Assembled Parts — full options](#4f-assembled-parts--full-options)
    - [4g. World-space import (WIP)](#4g-world-space-import-wip)
    - [4h. Internal-bridge handling](#4h-internal-bridge-handling)
    - [4i. Realistic Shading (2.3.9) — Phong + SSAO + contact shadow in Prepare](#4i-realistic-shading-239--phong--ssao--contact-shadow-in-prepare)
    - [4j. Force solid continuity (2.5.2)](#4j-force-solid-continuity-252)
    - [4k. Disable minimum sparse infill threshold (2.5.2)](#4k-disable-minimum-sparse-infill-threshold-252)
- [5. S3DFactory — Simplify3D project import](#5-s3dfactory--simplify3d-project-import)
- [6. Surface Effect Profiles & ColorStitch Painter](#6-surface-effect-profiles--colorstitch-painter)
    - [6a. Saving and managing profiles](#6a-saving-and-managing-profiles)
    - [6b. The ColorStitch Painter gizmo](#6b-the-colorstitch-painter-gizmo)
    - [6c. Palette groups, slot cap & Save All](#6c-palette-groups-slot-cap--save-all)
    - [6d. Painter mode at slice time](#6d-painter-mode-at-slice-time)
    - [6e. Profile persistence and 3MF round-trip](#6e-profile-persistence-and-3mf-round-trip)
    - [6f. Weave preview on the painted surface](#6f-weave-preview-on-the-painted-surface)
    - [6g. MixedFilament Object mode (Beta)](#6g-mixedfilament-object-mode-beta)
    - [6h. Highlight active colour — where is this colour applied? (2.4.0)](#6h-highlight-active-colour--where-is-this-colour-applied-240)
    - [6i. Painted colours stay visible outside the painter (2.4.0)](#6i-painted-colours-stay-visible-outside-the-painter-240)
    - [6j. SVG stickers (2.4.8, extended in 2.5.0 and 2.5.1)](#6j-svg-stickers-248-extended-in-250-and-251)
    - [6k. MixedFilament Depth recipe (2.5.0, experimental)](#6k-mixedfilament-depth-recipe-250-experimental)
- [7. Align & Construct — place, build and repair](#7-align--construct--place-build-and-repair)
    - [7a. Three tabs (2.5.1)](#7a-three-tabs-251)
    - [7b. See where it lands, and build parts (2.4.8)](#7b-see-where-it-lands-and-build-parts-248)
    - [7c. Remesh (voxels): repair, offset and hollow (2.4.9)](#7c-remesh-voxels-repair-offset-and-hollow-249)
    - [7d. Quick repair and Fill inside (2.5.1)](#7d-quick-repair-and-fill-inside-251)
    - [7e. Booleans with any mix of parts (2.5.2)](#7e-booleans-with-any-mix-of-parts-252)
- [8. NeoArachne — alternative wall generator](#8-neoarachne--alternative-wall-generator)
    - [8a. Turning it on](#8a-turning-it-on)
    - [8b. Per-feature engine choice](#8b-per-feature-engine-choice)
    - [8c. Edge Closure controls](#8c-edge-closure-controls)
    - [8d. Preview Lab](#8d-preview-lab)
- [9. NeoTower — post-slice wipe tower](#9-neotower--post-slice-wipe-tower)
    - [9a. Tower type](#9a-tower-type)
    - [9b. Zigurat taper](#9b-zigurat-taper)
    - [9c. Sandwich purge compaction](#9c-sandwich-purge-compaction)
    - [9d. Sandwich wipe reserve](#9d-sandwich-wipe-reserve)
    - [9e. Variable layer height (Experimental)](#9e-variable-layer-height-experimental)
- [10. Bump Mapping Editor — texture-driven wall & top-surface relief](#10-bump-mapping-editor--texture-driven-wall--top-surface-relief)
    - [10a. All mode — object-wide wall texture](#10a-all-mode--object-wide-wall-texture)
    - [10b. Painter mode — per-zone texture](#10b-painter-mode--per-zone-texture)
    - [10c. Top mode — ZBump, top-surface height-map relief](#10c-top-mode--zbump-top-surface-height-map-relief)
- [11. Precision Adaptive Layer Height — point-based layer height curve](#11-precision-adaptive-layer-height--point-based-layer-height-curve)
    - [11a. Adapt to Color (2.3.8, WIP) — color-aware height guidance](#11a-adapt-to-color-238-wip--color-aware-height-guidance)
    - [11b. Slope Pattern Recolor (2.3.8, WIP/experimental) — keep the pattern alive on slopes](#11b-slope-pattern-recolor-238-wipexperimental--keep-the-pattern-alive-on-slopes)
- [12. NeoWave Support (WIP) — Wave-Huygens roof + hollow pillar + contact layer](#12-neowave-support-wip--wave-huygens-roof--hollow-pillar--contact-layer)
    - [12a. Contact layer (new, WIP — slice-verified, print-pending)](#12a-contact-layer-new-wip--slice-verified-print-pending)
- [13. Painter Pro Mode — precision tools for the stock Color Painting gizmo](#13-painter-pro-mode--precision-tools-for-the-stock-color-painting-gizmo)
    - [13a. Brush precision](#13a-brush-precision)
    - [13b. Paint perimeters only + Extra walls](#13b-paint-perimeters-only--extra-walls)
    - [13c. Rectangle & Polygon masks](#13c-rectangle--polygon-masks)
    - [13d. Surface depth (2.3.8) — project a painted surface into the object](#13d-surface-depth-238--project-a-painted-surface-into-the-object)
    - [13e. Per color (2.3.8) — different Walls / Depth per painted color](#13e-per-color-238--different-walls--depth-per-painted-color)
- [14. NeoStitch Interlock (WIP, ⚠️ UNTESTED) — Z-axis layer interlocking](#14-neostitch-interlock-wip--untested--z-axis-layer-interlocking)
- [15. Expert G-code Reprocessor (2.3.8) — layer-ranged, per-tool G-code post-processing](#15-expert-g-code-reprocessor-238--layer-ranged-per-tool-g-code-post-processing)
- [16. PerObject Support (2.3.9) — support that avoids the other objects on the plate](#16-perobject-support-239--support-that-avoids-the-other-objects-on-the-plate)
- [17. Gravity ("True Objects") — real floor, honest bridges](#17-gravity-true-objects--real-floor-honest-bridges)
    - [17a. Snap & Drag — auto-rest on the real surface below (2.3.9, extended 2.4.0 and 2.4.3)](#17a-snap--drag--auto-rest-on-the-real-surface-below-239-extended-240-and-243)
- [18. Typographic Spacing (2.3.9) — real kerning for embossed text](#18-typographic-spacing-239--real-kerning-for-embossed-text)
    - [18a. Turning it on](#18a-turning-it-on)
    - [18b. When the checkbox is greyed out](#18b-when-the-checkbox-is-greyed-out)
    - [18c. macOS fonts — a fix specific to this fork](#18c-macos-fonts--a-fix-specific-to-this-fork)
    - [18d. Font search actually filters now](#18d-font-search-actually-filters-now)
    - [18e. Under the hood (and what comes next)](#18e-under-the-hood-and-what-comes-next)
- [19. Bridging infill extra expansion (2.4.0) — anchor bridges before they cross](#19-bridging-infill-extra-expansion-240--anchor-bridges-before-they-cross)
- [20. RealColor View — see the colour you are actually going to print](#20-realcolor-view--see-the-colour-you-are-actually-going-to-print)
    - [20a. Photo Mode in the G-code viewer (2.4.4)](#20a-photo-mode-in-the-g-code-viewer-244)
    - [20b. Notes](#20b-notes)
    - [20c. The RealView light (2.4.9)](#20c-the-realview-light-249)
- [21. Real prints — what this actually looks like off the bed](#21-real-prints--what-this-actually-looks-like-off-the-bed)
- [22. Photo Mode (2.4.2) — a photo studio inside Prepare](#22-photo-mode-242--a-photo-studio-inside-prepare)
    - [22a. The stage](#22a-the-stage)
    - [22b. Lights](#22b-lights)
    - [22c. Materials, per filament slot](#22c-materials-per-filament-slot)
    - [22d. Environment](#22d-environment)
    - [22e. Quality, and the floor reflection](#22e-quality-and-the-floor-reflection)
    - [22f. Getting the picture out](#22f-getting-the-picture-out)
    - [22g. Presets](#22g-presets)
- [23. Height Adaptive Effects (2.4.3) — settings that change with height](#23-height-adaptive-effects-243--settings-that-change-with-height)
    - [23a. Building the list](#23a-building-the-list)
    - [23b. Drawing the curve](#23b-drawing-the-curve)
    - [23c. Steps or ramp — and the number that decides](#23c-steps-or-ramp--and-the-number-that-decides)
    - [23d. The effects](#23d-the-effects)
    - [23e. What it does to a real print, measured](#23e-what-it-does-to-a-real-print-measured)
- [24. Support Zones (2.4.4, rebuilt in 2.5.1) — supports you aim](#24-support-zones-244-rebuilt-in-251--supports-you-aim)
- [25. Overhang Shadow (2.4.5) — the wall an overhang lands on](#25-overhang-shadow-245--the-wall-an-overhang-lands-on)
- [26. NeoStroke (2.4.6, debug mode only) — walls planned as strokes, for lettering](#26-neostroke-246-debug-mode-only--walls-planned-as-strokes-for-lettering)
    - [26a. What it actually does](#26a-what-it-actually-does)
    - [26b. Turning it on](#26b-turning-it-on)
    - [26c. The three controls that matter](#26c-the-three-controls-that-matter)
    - [26d. The path viewer](#26d-the-path-viewer)
    - [26e. Where it stands](#26e-where-it-stands)
- [27. Surface Cut (2.5.2) — pieces that print lying flat, and click together](#27-surface-cut-252--pieces-that-print-lying-flat-and-click-together)
- [28. NozzleAutoTune (2.5.2) — a different nozzle on each head](#28-nozzleautotune-252--a-different-nozzle-on-each-head)
- [29. Vector mode, SVG decals and Shape mask (2.4.9)](#29-vector-mode-svg-decals-and-shape-mask-249)
    - [29a. Shape mask with curves](#29a-shape-mask-with-curves)
    - [29b. Vector mode and SVG decals](#29b-vector-mode-and-svg-decals)
- [30. Vector Brush and Clay (2.5.0) — draw on the model and give it volume](#30-vector-brush-and-clay-250--draw-on-the-model-and-give-it-volume)
    - [30a. Vector Brush](#30a-vector-brush)
    - [30b. Brush effects](#30b-brush-effects)
    - [30c. Clay (experimental)](#30c-clay-experimental)
    - [30d. Draw on surface and Wrap (experimental)](#30d-draw-on-surface-and-wrap-experimental)
- [31. Surface Effects (2.5.1) — texture, rust, smooth and colour where you choose](#31-surface-effects-251--texture-rust-smooth-and-colour-where-you-choose)
    - [31a. Clean edges, here and in Clay (2.5.2)](#31a-clean-edges-here-and-in-clay-252)
- [32. Primitive Generator (2.5.0) — shapes by their real sizes, and OpenSCAD](#32-primitive-generator-250--shapes-by-their-real-sizes-and-openscad)
    - [32a. OpenSCAD scripts](#32a-openscad-scripts)
- [33. Walls on inner faces (2.5.2)](#33-walls-on-inner-faces-252)
- [34. The painting survives every edit](#34-the-painting-survives-every-edit)
    - [34a. Booleans and Split (2.4.8)](#34a-booleans-and-split-248)
    - [34b. Cut (2.4.9)](#34b-cut-249)
    - [34c. Recipes, bump zones and stickers too (2.5.2)](#34c-recipes-bump-zones-and-stickers-too-252)
- [35. Print order and stacked objects](#35-print-order-and-stacked-objects)
    - [35a. Print order (2.4.9, experimental)](#35a-print-order-249-experimental)
    - [35b. Stacked objects: real layers (2.4.8)](#35b-stacked-objects-real-layers-248)
- [36. Hotends that switch off, and Extra Energy Save (2.4.5)](#36-hotends-that-switch-off-and-extra-energy-save-245)
    - [36a. Extra Energy Save](#36a-extra-energy-save)
    - [36b. Spiral lift stays on the bed](#36b-spiral-lift-stays-on-the-bed)
- [Quick Reference](#quick-reference--where-to-find-things)
- [Frequently Asked Questions](#frequently-asked-questions)

---

## 1. Surface ColorStitch — the Sandwich

The Sandwich is the per-surface effect stack. You build it in the **Pro** department of the **ColorStitch Painter** (§6b), save it as a profile, and paint it onto the faces that should carry it.

> **(2.4.6) The Sandwich Editor is gone.** Up to 2.4.5 there was a second place to build a stack, **Quality → Surface ColorStitch → Sandwich editor…**, and whatever you built there went on every top surface of the object by itself. It has been removed so there is one system instead of two: a recipe is always a palette entry now, and it prints where you paint it.
>
> A project that used the old editor opens with its recipe moved into the palette as **From Sandwich editor** (one more for each object that had its own), the old setting switched off, and a notice that says so. Paint it again where you want it; until you do, those surfaces print plain. Surfaces you had already painted stay as they were. A process preset that still carries an old recipe gets it switched off when the app starts, with a notice naming the preset, because a preset has no palette to keep it in. Saving the preset makes the notice go away. If you need the old editor, 2.4.5 still has it.

> **Naming.** The feature family is called **ColorStitch** in the UI. You will still see *ColorMix* in a few internal places — config keys and 3MF data were not renamed, so old projects keep working. They refer to the same system.

### How a stack is laid out

The Pro department shows the three zones one after another, in printing order: **Top**, **Penultimate** and **Bottom**. Each one is an independent **stack of passes**. The passes print as thin virtual sub-layers inside the same nominal layer; you **drag the dividers** on the thickness bar to split the layer height between them, and `^` `v` move a pass up or down (§6b has the whole row layout).

Each pass exposes:
- a **kind** (see §1a),
- its **thickness**, on the bar, in mm,
- an **angle** (`-1 = auto`; scroll the wheel over the pass preview bar to rotate it),
- a button for the pass's detailed settings: **`Pattern…`** on a ColorStitch pass (§1b), **`Profile…`** on a PathBlend one (§1c).

A **Perimeter override** checkbox *clones the walls into every Solid pass*, useful when you want the perimeter reprinted with each glaze.

The **Recipe | Result** previews at the top of the panel show the stack and the colour it should come out as, worked out from the TD values in the **Object & TD** department (§1e).

---

### 1a. The pass stack & pass kinds

Each pass in a zone is one of:

| Kind | What it does |
|------|--------------|
| **None** | Empty slot — no pass here. |
| **Solid** | A normal solid fill pass with its own tool, angle and Z share. **Stack 2–3 Solid passes** and you get the classic *MultiPass* effect: cross-hatch (two angles, two colours), a glaze pass over a base, or an optical colour blend. |
| **ColorStitch** | Decides the filament line by line across the surface — stripes, dithered blends, hard bands or a custom pattern. Configured with its **`Pattern…`** button (§1b). |
| **PathBlend Half** | A gradient pass with **no complementary cap** — the ramp climbs from its floor straight up, one tool only (§1c). |
| **PathBlend Full** | A gradient pass with a ramp **and** a complementary cap in a second tool, filling the rest of the layer height (§1c). |

**MultiPass = multiple Solid passes.** There is no separate "MultiPass" button anymore — you simply add Solid passes and split the height between them with the dividers. Aim for the height shares to add up to the full layer for full coverage.

PathBlend is always a single full-height gradient — when you pick a PathBlend kind the stack collapses to one pass.

---

### 1b. ColorStitch pass — per-line color patterns

A **ColorStitch** pass decides which filament prints each fill line. Open its **`Pattern…`** button in the Painter's Pro department to configure it. *(2.4.6)* That is the only way in now. The **Edit gradient…** button went with the Sandwich Editor, and it opened this same dialog.

> **Which infill patterns does ColorStitch work on? (2.4.0)** Since 2.4.0 it works on **Monotonic**,
> **Monotonic Line**, **Rectilinear** and **Hilbert Curve** out of the box — the old "ColorStitch on
> Monotonic (continuous)" setting is gone and its behaviour is always on. It also works on
> **Concentric**, **Octogram** and **Archimedean**: the line distribution is not always uniform there,
> so the dithering is less predictable, but the results can be worth having. Getting a clean dither on
> Hilbert Curve in particular takes some tuning and does not always come out.

![The ColorStitch dialog: pick a Pattern style and only its controls show. Here, stripes set in mm](docs/images/ColorStitch-252-stripes.webp)

**Pattern style** picks *where the pattern comes from*. Only one style is active at a time — they're mutually exclusive by design (a custom string, a MixedFilament recipe, a weave, a blend and a set of stripes can't all drive the same pass at once), and a one-line note under the selector always says what the active style does, shown in amber when it overrides everything else:

| Style | What it produces |
|-------|------------------|
| **Custom pattern** | Click filament buttons to build a digit string by hand; the slicer loops it across lines (line 1 → first digit, etc.). For exact, repeating stripes you design yourself. `Clear` / `⌫ Undo digit` / `Invert` live here. |
| **MixedFilament recipe** | Pick one of your MixedFilament combinations (e.g. *F1+F2 50/50*) — it becomes the whole pattern. Only shown when MixedFilament virtual digits are enabled. Switching to another style clears the active recipe. |
| **Textile weave** | Ready-made weave structures generated for you — see below. |
| **Smooth blend — 2 colours** | Two filaments distributed across the surface with a percentage split, dithered so the transition looks smooth. The most common choice. |
| **Smooth blend — 3 colours** | Three filaments at configurable percentages; the middle colour concentrates in the centre. |
| **Stripes — band sizes in mm (real size)** | Bands of a set width in millimetres: so many mm of Colour 1, so many of Colour 2, … repeating across the surface. *(2.4.6)* The old version counted lines instead; it is gone, and a project that used it opens converted (§1f). |

One of those styles, with the live preview of how the surface will look:

![Smooth blend, 3 colours: 50 % and 33 %, the first colour takes the remaining 17 %, 60 % overlap and Slow start. The preview shows the line strip and a square sample at the pass angle](docs/images/ColorStitch-252-blend.webp)


**Colours used** — pick **Color 1–4** (each maps to a loaded filament). Only shown for the two blend styles and Stripes — Custom/MixedFilament/Weave patterns already carry their own colours in the digit string.

**Preview** — a horizontal strip plus a square "how it will look" sample, drawn at the pass's infill angle, always visible for **whatever style is active**, including Custom strings and MixedFilament recipes (previously these had no colour preview at all). Blends **stretch to fill the square once**, the same way the slicer spreads a gradient across the whole surface; patterns (Custom, MixedFilament, Weave, Stripes) **tile** as a repeating motif, matching how they actually print.

**Blend controls** (Smooth blend styles):

| Control | What it does |
|---------|--------------|
| **How much Color 1 / Color 2** | The percentage split. (In 3-colour, *Color 3 fills the rest* automatically.) |
| **Color overlap (soft ← hard zones)** | How much colours bleed into each other in 3-colour blends. |
| **Transition shape** | Even (same density everywhere) · **Slow start** (the default when you first pick a blend style) · Slow end · S-curve (smooth start & end) · Custom shape (set **γ**) · Hard step. |
| **Gradient scale** *(2.4.6)* | **Fit to surface (real position)**: the gradient runs once across each surface, measured from where its lines really are, so a hole cannot shift it. **Repeat every… mm**: the gradient repeats at a fixed size, the same on every object whatever its line width. See §1f. |
| **Skip tiny areas** | Surfaces with fewer than N fill lines use Color 1 only. |
| **Invert direction ⇆** | Reverses the per-line sequence (blend and stripe styles; Custom/Weave have their own `Invert` button instead). |

**Textile weave** — classic weave structures from real fabric construction, generated as pattern strings from two colours you pick:

| Weave | Pattern | Look |
|-------|---------|------|
| **Plain (tafetán)** | `1212` alternation | Balanced 50/50 mix, neither colour dominates. |
| **Twill 2/2 (sarga)** | `1122` | Diagonal weave — the true per-layer diagonal offset isn't implemented yet, so today it prints as a static repeat (the dialog flags this). |
| **Twill 3/1** | `1112` | One colour dominates, the other marks a diagonal (same offset caveat). |
| **Satin 5 (satén)** | `11112` | One colour covers ~80% of the surface; the other appears as scattered accent points. |
| **Houndstooth** | `1122` top / `2211` penultimate | The classic pattern only appears where Top and Penultimate cross at 90° — the dialog writes the correct half automatically for the surface you're editing and shows you the matching string for the other one. |

Pick **Colour A** / **Colour B** to substitute into the weave; if you set both to the same filament, Colour B is nudged to the next one automatically (a one-colour weave isn't a weave). **Edit as custom pattern…** copies the generated string into the Custom style for hand-tweaking.

**Stripes controls** — for each of Color 1–4: a swatch (following the colour picked above) and a band width in **mm**. Bands repeat `[Color 1, Color 2, …]` across the surface; a width of 0 skips that colour, and you need at least two bands. Under them the dialog shows how many lines each band comes to at your line width, and how long one full cycle is.

**Print options** (apply to every style):

| Control | What it does |
|---------|--------------|
| **Infill angle override** | `-1 = Auto`. Scroll the **mouse wheel over the pass preview bar** to rotate it live — the bar's stripes rotate with it. A **fixed** angle (≥ 0) is now honoured **exactly** in the G-code (the per-layer fill rotation is locked out for that pass), so the print keeps the angle you set. `-1 = Auto` lets the slicer alternate per layer (uniform finish, but the orientation won't match a static preview). |
| **Gradient repetitions** | `1 = single`; higher repeats the gradient across the surface. With **Fit to surface** it cuts the surface into that many equal cycles. |
| **ColorStitch min. line length** | Fill lines shorter than this (mm) are skipped, so they keep the surrounding colour and avoid toolchanges on tiny segments. Default **0** (don't skip). |

An estimate of how many lines a 60×60 mm surface would have at your filament width is shown next to the strip preview.

**⚠️ Required fill pattern: Monotonic Line.** ColorStitch only works correctly with the **MonotonicLine** top-surface fill pattern, because the slicer pre-splits the surface into individual straight paths before assigning tools. Monotonic and Rectilinear look fine on simple convex shapes but mis-sequence on complex objects. Set **Quality → Top surface pattern → Monotonic Line** before using ColorStitch.

---

### 1c. PathBlend pass — smooth gradient

A **PathBlend** pass creates a **continuous gradient** across the surface: one filament dominates at one edge, another at the opposite edge (Full mode), with the two flows changing in exact proportion path-by-path in between — a real, physical Z gradient within a single layer, not a dithered pattern. Choose **Half** (ramp only, no cap) or **Full** (ramp + complementary cap) when picking the kind.

**Basic controls**, on the pass's own row:
- **floor** — the ramp's starting height (mm), at the low edge of the surface.
- **ramp end** — the ramp's top height (mm), at the high edge. In **Half** mode this is locked to the full layer height (no cap exists to fill the rest). In **Full** mode you can drag it all the way up to the layer height too — that leaves **zero** of the cap's colour in that area ("techo"), useful when a translucent (high-TD) filament needs full opaque coverage instead of a thin sliver of the wrong colour on top.
- **Mode** — a cycling button through **Linear / Ease In / Ease Out / Ease In-Out**, shaping how quickly the ramp climbs (only used by an older engine path that normal settings no longer reach; the per-scanline staircase engine that actually prints today ramps linearly in `t` before the start/end zone below is applied).

**`Profile…` — start/end zone editor.** Opens a small cross-section graph of the layer: the horizontal axis is position across the surface, the vertical axis is real height in mm. Two draggable handles set the shape:
- the **low handle** — where the ramp starts to rise, and how low its floor sits;
- the **high handle** — where the ramp finishes rising, and how high its top reaches.

By default the ramp spans the full surface edge-to-edge (the classic behaviour). Drag the low handle right to add a flat "start zone" before the ramp begins climbing; drag the high handle left to add a flat "end zone" after it's done. It opens from the PathBlend pass's `Profile…` button in the Painter's Pro department.

> **(2.4.0) Fixed — a flat PathBlend on some surfaces.** The staircase gives **one height per fill line**, which quietly assumed the surface pattern hands it **one line at a time**. `Monotonic line` does; plain `Monotonic` (and other patterns that chain their lines into a long zigzag) does **not** — the whole surface arrived as a single line, got a single height, and the gradient came out flat with no Z change at all. It was most visible on **bottom surfaces**, whose default pattern is `Monotonic`, while tops set to `Monotonic line` looked fine — but the same top would have broken with the same setting. PathBlend now asks for unchained lines itself, so **the gradient no longer depends on the surface pattern you chose**.

**Which way it runs** *(2.4.6)*. Each fill line carries one height, so the ramp has to climb across the lines, and that is the direction it takes: at right angles to the fill lines, on any shape. To aim it, set the pass's **fill angle** (`-1 = auto`, or a fixed 0–359°, next to the Mode button) and the ramp turns with the lines. Before 2.4.6 the direction was worked out from where the middle of each line fell, which gives the right answer on a square or a round part and a wrong one on a long or irregular part: measured on a keychain with lines at 45°, the ramp ran 80° off, almost along the lines. Measured after the change on six test parts with lines at 45°, it runs at 135° on all of them. A hole no longer splits one line into two heights either; both pieces of a cut line get the same height.

PathBlend works best on surfaces with many fill lines; on small surfaces the gradient is coarse.

> ⚠️ **PathBlend is the most fragile part of the engine.** Its per-scanline staircase model — one physical print-height step per fill line, each step resting on the layer below and its neighbours — is validated and must not be disturbed by unrelated changes. The start/end zone and floor/ramp-end controls above are an intentionally **safe** extension of that model: left at their defaults they reproduce the exact same G-code as before. A future, more ambitious idea — letting the ramp rise **and fall** within one pass instead of always climbing — was considered and set aside for now, because the current staircase can't do that without risking unsupported overhangs at the print head; it would need a different, multi-pass engine (closer to the Bump Mapping Editor's approach, §10) to do safely.

---

### 1d. Zone and filament filters (retired in 2.4.6)

**Topmost only** and the **Filament filter** decided which surfaces a recipe from the Sandwich Editor landed on: every top surface or only the highest one, and only the regions printed with a given filament. They went with the editor in 2.4.6. A recipe goes exactly where you paint it now, which covers both jobs: paint the top step and only the top step gets it, paint the red body and the white logo stays as it is. A painted object never read these two settings anyway.

---

### 1e. Filament & TD preview

The **(TD)** grid in the Painter's **Object & TD** department (§6b) sets how passes combine optically. Each filament has a **Transmission Density (TD)** value — **low TD = opaque, high TD = translucent**:

| TD range | Type |
|----------|------|
| 0.1 – 0.5 | Highly opaque — 1–2 passes fully cover the lower colour |
| 0.5 – 3.0 | Opaque-translucent — some lower layer shows through |
| 3.0 – 7.0 | Translucent — needs several passes to block |
| 7.0 – 10+ | Highly translucent — lower colour almost always visible |

*(2.4.9)* TD is in **millimetres** everywhere, like HueForge and RealView. Before, some places read it as a number of layers.

Four **TD sliders** (one per filament) are saved **per machine** (`neotko_td_1..4`) — they describe your actual filaments, not the print profile. The Pro department's **Recipe | Result** previews use them to show the colour a stack should come out as. *(2.4.6)* The old **Filament & TD** panel at the foot of the Sandwich Editor went with the editor; the sliders were always these same four numbers.

> *(2.4.6)* The inverse colour match (**Target + Match ▸**, "find the recipe closest to a target colour", by ΔE2000) lived in the ColorStitch Studio and went with it (§1g).

---

### 1f. How gradients and stripes find their lines (2.4.6)

There used to be a setting here, **Line distribution mode** (Default, GeoSort, LaneQuant, DirCluster). It is gone, because the problem it was working around is gone.

The old engine counted lines. A gradient was dealt out over the lines in some order, and a set of stripes was "so many lines of each colour". A line count is not a size, though, and three things nobody could see from the settings kept changing it: the line width can be different on every object on the plate, the lines sit a little closer than their width so neighbours overlap, and a hole or a bit of embossed text cuts a line in two, so the count grows while the surface stays the same size. Measured on a plate of four keychains sharing one stripe setting: the band came out between 6.79 and 7.20 mm, a different size on each one.

Since 2.4.6 the design lives in millimetres on the surface, measured from the object, and every line asks "what colour is the spot where I land?". Nothing is counted, so all three problems go away together:

- **Stripes are set in mm** (§1b). On that same plate, 8 mm typed once printed between 7.92 and 8.06 mm on all four objects, with four different line widths. A band can only end between two lines, so it lands within one line of what you asked for, and that error does not add up across the surface.
- **Gradients** run across the surface from where the lines really are (**Gradient scale → Fit to surface**), or repeat at a fixed size (**Repeat every… mm**).
- **Patterns** (Custom pattern, MixedFilament recipe, Textile weave) repeat at their natural size, one digit per line, instead of being stretched over the surface once.
- **Holes stop moving things.** The two pieces of a line cut by a hole sit at the same place across the surface, so they get the same colour.
- **The top and the layer below line up**, line by line, when they share the angle, because both measure from the same point on the object.

> **For the top and the layer below to line up, give them the same number of walls.** Turn off **Only one wall on top surfaces**, or match them another way. The slicer spaces the lines of each solid region so a whole number of them fits, and a different number of walls gives a different region, so the lines land in different places.

**Older projects** are converted when they open, with a notice saying how many gradients and stripe recipes changed. Gradients keep their shape. Stripes that were set in lines become millimetres, worked out from the default top surface line width, so their size can differ slightly from what the old version printed; the exact old size cannot be known without slicing it. If you need the old behaviour for a project, open it in 2.4.5.

**Monotonic Line Replan** left the settings in the same release and is fixed at the value that was giving the cleanest corners.

> **The on-model preview has not caught up yet.** The painted surface in Prepare still draws the pattern its own way, so on a surface with holes, or with stripes in mm, a band can start in a slightly different place than in the G-code. For anything that has to be exact, slice and check it in RealColor (§20). Updating the preview is the next piece of work.

---

### 1g. Palette generators (the old ColorStitch Studio)

*(2.4.6)* The **ColorStitch Studio** lived at the foot of the Sandwich Editor and went with it. What it generated lives on in the Painter's **Generator** department (§6b): **Gradient ramp** and **ColorStitch Pattern Color** strips between a Start (A) and an End (B) filament, and a **Flat color** strip, all worked out from your filaments and their TD, each swatch a complete recipe you can pick and paint. The strips react live to the TD sliders.

Two pieces did not come across: **Target + Match ▸**, the inverse search for the recipe closest to a colour you picked (by ΔE2000), and **Name + Export**. A browser version of that search, with the same maths, still runs on the [tour's TD page](https://sebsucmor-alt.github.io/OrcaFS-NeotkoCM/tour/optics.html#studio).

For reference, the Studio's **Mode** dropdown offered:

| Mode | What it generates |
|------|-------------------|
| **Gradient ramp** | A manual **top-only** ramp between two tools (**A** visible side, **B** contrast). Set **Steps** and the **Split** (thinnest → thickest top pass, mm; floor 0.04). |
| **Flat color (predict)** | The gamut reachable by stacking solid passes — robust, predictable colours. |
| **Mixed approximation (predict)** | An extended gamut: a dithered ColorStitch base plus a translucent solid on top — colours no single filament can make. |


---

## 2. Neoweaving + Monotonic Interlayer Nesting (WIP)

> **(WIP — not wired in this build.)** Neoweaving and its companion, Monotonic Interlayer Nesting, are not ported to this base. The description below documents the intended behaviour.

**Neoweaving** alternates the Z height of successive fill lines on each layer: odd lines at the nominal height, even lines slightly higher (by an *amplitude*). The next layer inverts the pattern, so the elevated lines nestle into the recesses below — **mechanical interlocking** between layers, like puzzle pieces. It improves inter-layer adhesion and vibration damping without changing external dimensions. This is a structural technique, not a visual one.

**Monotonic Interlayer Nesting** is the companion that makes Neoweaving clean and controllable: it shifts the monotonic fill reference by half the line spacing on alternate layers, so the lines of layer N sit over the *gaps* of layer N−1. That precise registration is what lets Neoweaving's raised/recessed lines lock together layer to layer — so the two ship together.

> **Do not turn it on to make patterns line up.** Moving every other layer by half a line puts the lines of one layer over the gaps of the one below, on purpose, which is the opposite of lining them up. Registration between the top and the layer below comes from §1f.

---

## 3. Penultimate Top Layers

The layer(s) just below the top surface — the *penultimate* layer — normally behave like ordinary solid infill. This feature classifies them as their own zone so they can carry their own density and their own ColorStitch/PathBlend/Solid passes.

Set it in **Strength → Top/bottom shells**:

- **Penultimate top layers** — number of solid layers below the top treated as penultimate. **Default 0** (feature off); set 1 or 2 to enable (max 20). These use reduced density for a smoother transition and faster printing.
- **Penultimate solid infill density** — density of that layer (default 100%).

When painting (§6), **penu autonomy** auto-forces 2 penultimate layers for an object whose painted recipe declares penu activity, so the effect has a surface to print on.

---

## 4. Libre Mode

Libre Mode unlocks Snapmaker Orca for workflows where the normal constraints get in the way — **multi-part assemblies**, **professional workflows**, **experimental printing**.

### 4a. Enabling Libre Mode

Libre Mode uses a **two-key gate** so it never interferes with normal use:

1. **Master switch** — **Preferences → "Enable Neotko LibreMode (requires restart)"** (off by default). Until this is on, no Libre Mode UI exists at all (Snapmaker sees a stock build).
2. **Active toggle** — once the master switch is on (and after the restart), a side button labelled **"Neotko LM: Off / On"** appears in the toolbar. Click it to toggle the active state.

> ⚠️ Because the master switch builds UI at start-up, enabling it **requires a restart**. Some panels (e.g. full Assembled-parts options, §4f) only appear after that.

While active, Libre Mode also signals the slicer: an object with no first layer becomes a **warning** instead of a hard error, and split/assemble operations are allowed across Z=0.

---

### 4b. Floating objects

> ⚠️ **Moved.** Floating/anchoring is no longer part of Libre Mode — it is its own independent
> toggle, **"True Objects"** (Gravity), covered in full in **§17**. This section stays as a pointer
> so old links keep working. Libre Mode still opens the door to it (the button only exists once
> the Libre Mode master switch is on), but turning Libre Mode itself on/off no longer affects
> whether objects float — only **True Objects** does.

With **True Objects** active, objects can sit at **any Z height** — floating above the bed or partly below it — instead of being snapped to the plate. The slicer still generates G-code and warns (instead of erroring) when an object has no initial layer. Use it for assemblies whose parts print at specific heights, or parts that clip into a structure already on the bed.

The floating Z is **preserved across object operations** — copy/paste, *Paste Process Settings*, reload-from-disk, replace-STL, boolean, mesh simplify, move/rotate/scale/mirror and *face the camera* no longer snap a floating object back to Z=0. To drop a floating object to the bed on purpose, use the **sinking** column in the object list (that path is left intact).

**Real "is it floating?" detection.** The stock warning used a blind heuristic — *empty first layer = floating* — which is wrong the moment an object rests **on top of another object** (empty first layer of its own, but not floating). This build measures it instead: for an object whose lowest geometry starts above the bed, each instance is checked against the bed **and** against the top surface of every other object's instances — real Z gap, real XY footprint, per-instance. An object stacked on another no longer gets a bogus warning, and a genuinely floating island still surfaces one (the old blanket suppression that could hide real floaters is gone). The tree-support sharp-tail seed uses the same check. This is also the foundation of **PerObject Support** (§16) and **True Objects / Gravity** (§17), which goes further than "can it float" into "what does the slicer actually do with a stacked piece" (honest bridges instead of guesswork).

---

### 4c. Assembled Boolean mode

When you combine parts into an **Assembled** object, the stock slicer performs a boolean union. **Assembled Boolean mode** (right-click an object → toggle; `neotko_assemble_boolean`, default **on**) lets you turn that off **per object**: the parts are sliced and merged *without* a union, so overlapping multi-material geometry (inserts, interlocking colour regions) is kept as separate co-existing meshes instead of being collapsed. This mode is **print-verified**.

---

### 4d. Per-volume XY compensation

Normally XY contour/hole compensation is per-object. With Libre Mode and an Assembled object, each **volume** (individual mesh / part) can have its own XY compensation; the slicer applies the *delta* between the part's value and the object's to that part before merging. Use it for multi-material assemblies whose materials shrink differently (e.g. a PETG insert in a PLA shell). The controls appear in the part settings.

---

### 4e. Copy / Paste Process Settings

Libre Mode adds **Copy Process Settings** (a submenu with **Speed / Quality / Strength** and **All**) and **Paste Process Settings** to the object context menu. Copy one object's process settings and paste a chosen block onto another:

- **All** → replaces the target's process settings.
- A single category (Speed / Quality / Strength) → merges into the target, leaving the others untouched.

Use it to propagate a tuned block across many parts without overwriting their other settings.

---

### 4f. Assembled Parts — full options

In stock OrcaSlicer the **parts** inside an Assembled object expose only a limited subset of settings. With Libre Mode active each part's settings tab exposes the **full option set** (the combined Print-object + Print-region keys).

> ⚠️ The parts tab is built once at start-up — toggling Libre Mode may need a restart for the full set to appear.

---

### 4g. World-space import (WIP)

> **(WIP — basic functionality works.)** With Libre Mode active, objects can be imported at their **source-file world coordinates** instead of being re-centred on the plate, preserving relative positions across an assembly.

> **Recommended workflow in this build:** rather than relying on world-space import alone, import as an **Assembled** object and then **split in Libre Mode**. That is the reliable route while the world-space path is being finished.

---

### 4h. Internal-bridge handling

On floating objects and unusual geometries, internal-bridge detection can misfire and apply bridging where it isn't wanted. Note that the **stock 2.3.4 default** `internal_bridge_density` is 25% — if a top surface looks unexpectedly filled or empty, that stock setting is usually the cause, separate from Libre Mode. (The older fork's automatic "disable internal bridges" behaviour is deliberately **not** carried as-is here; it caused a layer-count bug and will return later as an explicit opt-in.)

---

### 4i. Realistic Shading (2.3.9) — Phong + SSAO + contact shadow in Prepare

With Libre Mode active, the **Prepare** tab's 3D objects render with the same Phong + fresnel +
screen-space ambient occlusion + projected contact shadow shading that RealColor already used for
shells in the **Preview** tab. Turn Libre Mode off and objects go back to the stock flat/Gouraud
look — nothing changes for a normal build.

- Applies to the normal opaque object view only; the Assemble tab and the sinking/transparent
  pass are untouched.
- The contact shadow appears on the bed under each object, same as it already did in Preview.
- No new toggle to learn — it's automatic once Libre Mode is on, and falls back silently to the
  stock shader if a shader/framebuffer isn't available on your GPU.

### 4j. Force solid continuity (2.5.2)

A layer can be solid from side to side and still come out split in two. Orca looks at what each spot has
**on top**: nothing (top surface) or the next layer (internal solid), and fills each area on its own.
The border prints as a groove with the outline of whatever rests on it: letters in an assembly, or a
step in a single part.

*Only one wall on top surfaces* adds to it. It moves the other walls to that same border, inside the solid.
Whether it does depends on *One wall threshold*, a percentage of the line width, so the same part could
split at one size and not at another, or zigzag in between.

![Same layer with Force solid continuity off (seams following the letters on top) and on (one continuous solid layer)](docs/images/LibreMode-252-solid-continuity.webp)

![A wave icon with Only one wall on top surfaces, off and on: the inner walls inside the solid are gone](docs/images/LibreMode-252-solid-continuity-walls.webp)

With the switch on:

- **It finds those layers by itself.** An area with top surface and internal solid and no sparse infill is
  filled as one surface, with your top surface settings.
- **Sparse infill is left alone.** To make a layer solid, list it in *Insert solid layers*, as always.
  The listed layers are always filled as one block.
- **No walls inside the solid.** With *Only one wall on top surfaces* on, listed layers with visible top
  surface get one outer wall and one fill. The other layers keep all their walls on the outside. This works
  with the Classic and Arachne wall generators.
- **Sandwich stickers and Sandwich paint are safe.** An area with a sticker or paint on it, or inside the
  depth of a *Depth recipe*, is left as it was.

Good to know:

- **Where:** Strength › Advanced, right below *Insert solid layers*. Per object, per part and per height
  range. **Not in the global settings.** Only visible with LibreMode on, and **off by default**.
- The covered part uses the top surface pattern and speed too. If you use ironing, it irons the whole area.
- If the whole object has an effect on its top surface (Multipass, ColorStitch, NeoWeaving) or a top surface
  density below 100%, only the listed layers are joined.
- Parts of an assembly need the same settings to be joined. With different per-part settings each part is
  still filled on its own.
- **Without LibreMode** nothing changes for anyone.

### 4k. Disable minimum sparse infill threshold (2.5.2)

Orca (inherited from Slic3r and Bambu Studio) turns every sparse infill area smaller than
*Minimum sparse infill threshold* (15 mm² by default) into internal solid infill, without telling you.
On thin walls, scallops or vases this adds solid infill you never asked for (on one bowl it was about
2 hours of extra print).

- **Where:** Strength › Advanced, right above *Minimum sparse infill threshold*. Also per object.
- **Only visible with LibreMode on**, and **on by default** there. While it is on, the threshold field
  is greyed out, so you can see it does nothing.
- **Turn it off** to get stock behaviour back.
- **Without LibreMode** nothing changes for anyone.

---

## 5. S3DFactory — Simplify3D project import

This pack can open **Simplify3D `.factory` project files** — a complete project with multiple objects, positions and extruder assignments. A `.factory` **always loads as a single Assembled object** (its parts share one world-space layout — base, texts, etc.). Use **File → Import → Import 3D model** (or drag & drop) and pick the `.factory` file.

> **Recommended workflow in this build:** after import, **split in Libre Mode** to recover the individual parts in place. The importer is functional this way; a little positioning fine-tuning is still unfinished, so the assembled→split path is the reliable route.

---

## 6. Surface Effect Profiles & ColorStitch Painter

Save Sandwich configurations as named **profiles**, then **paint them onto specific surfaces** of your model with a brush gizmo — different parts of one object can carry different Sandwiches. Profiles and painted areas are saved inside the **3MF**, so they travel with the print.

At slice time each painted area uses its own profile, and anything you did not paint prints plain. This is the cleanest way to apply several different surface effects to one object without splitting the mesh. *(2.4.6)* It is also the only way now: the Sandwich Editor, which put one recipe on the whole object from the print settings, is gone (§1).

---

### 6a. Saving and managing profiles

In the Painter, **Save** promotes the active recipe into the saved **Profiles** library, **Duplicate** makes an independent copy to edit, and **Save all** promotes every unsaved working colour at once (§6b, §6c). **Right-click a swatch** for **Duplicate / Save to palette / Delete**. *(2.4.6)* The Sandwich Editor's **Save as profile…** and **Manage Sandwich Profiles** went with the editor. A project that used the editor opens with its recipe already saved as a profile called **From Sandwich editor**.

**Orphan warning**: deleting a profile that has painted areas emits a **non-critical slicing warning** (*"…painted regions referencing deleted Surface Effect Profile(s)…"*); the slice continues and those areas just get no effect. Re-paint or re-create the profile to fix.

---

### 6b. The ColorStitch Painter gizmo

The Painter lives in the **left-side gizmo toolbar** of the 3D view.

**Tools (top row)**

| Tool | What it does |
|------|--------------|
| **Select** | Click objects in the scene to choose which ones you can paint. Shift-click removes one. |
| **Paint (smart fill)** | Click a flat face → flood-fills the coplanar region with the active profile. |
| **Eraser** | Smart-fill removes paint under the cursor. |
| **Pick** (eyedropper) | Reads the recipe under the cursor and loads it as the active colour. |
| **Sticker** | Places the loaded SVG on a flat top face (§ Stickers, in Palette). |

**Mouse rules** — left-click paints/erases/picks with the active tool; **right-click is camera only**; **Shift + left-click** is a one-shot erase.

*(2.4.0)* **You can paint several objects.** Open the Painter with nothing selected and it starts in **Select** so you can click the objects you want; open it with a selection and those objects are already picked. While painting, moving the cursor onto another chosen object switches to it automatically, and **clicking an object that isn't in the set adds it** (that first click adopts it — the one after paints).

*(2.4.0)* **The active colour tells you its state.** Next to the swatch at the top of the panel you will see one of:

| Badge | Meaning |
|-------|---------|
| **slot N** (green) | The colour already owns a paint slot on this object — painting applies it right away. |
| **ready** (grey) | A colour is chosen; it takes a slot the first time you actually paint with it. |
| **no colour** (amber) | Nothing is selected — clicking the model will not paint (and will not erase either). |

This replaces a long-standing trap where the swatch kept showing a colour that had quietly stopped being paintable after a slice or a tab change, so clicks did nothing until you re-picked it from the palette.

**The panel**

1. **Palette strips** — collapsible **Gradient ramp** and **Flat color** sections, scrollable strips of swatches generated from your filaments + TD (the generators of §1g). They regenerate when colours/TD change.
2. **Pro** — the composer, and **the Pro panel IS the active colour**: build **Top / Penultimate / Bottom** passes (Solid / ColorStitch / PathBlend Half|Full) with a per-pass Z box and a **Perimeter override** checkbox. If the active colour is linked to a saved profile, editing it here rewrites that profile in place.
   *(2.4.0)* The three zones are edited one after another in a single panel, top to bottom in printing order — the old **Top Surface / Bottom Surface** switch is gone. The **Recipe | Result** preview sits at the top of the panel, and the **(TD)** grid has moved out to the **Object & TD** department.
   *(2.4.0)* **Right-click any pass's preview bar** for **Duplicate pass**, **Move up / Move down** and **Delete pass** — the clone splits the original's thickness in half, so nothing else in the stack moves. Under each zone a **copy to:** row copies the whole zone onto another one (**Top → Penultimate / Bottom**, and back). The ColorStitch pattern is translated to the destination zone's keys on the way, and a stack landing on **Bottom** is normalised to the Bottom rules (max 2 Solid, max 1 ColorStitch, PathBlend forced to Full).
3. **Save** — promote the active recipe into the saved **Profiles** library.
4. **Duplicate** *(2.4.0)* — make an **independent copy** of the active colour and open it in Pro. Because editing in Pro rewrites the linked profile *in place* (everywhere it is already painted), this is how you make a variant without touching the original.
5. **Profiles** — saved palettes; click one to load and paint with it. **Right-click a swatch** for **Duplicate / Save to palette / Delete**.
6. **In use on this object** *(2.4.0)* — every paint slot this object is spending: its colour, its name, how many facets it covers, and two actions — **Use** (make it the active colour) and **Free** (erase that colour from this object and release the slot).
7. **Brush & view** *(2.4.0)* — **Smart fill angle** and the section-view **clipping** slider. These live **outside** the department tabs now, because the brush keeps working whichever tab is open; before, you had to go back to Palette to adjust them.
8. **Erase all painting** — the coral button in the tool row. It now **asks for confirmation** and tells you how many objects it will clear (it wipes every chosen object, not just the active one).

**How to paint**: pick a swatch or compose one in Pro mode (it becomes the active colour) → click the surface to paint. Use **Pick** to grab a colour already on the model.

> *(2.4.0)* **Fluidity.** Dragging a divider or a number in Pro used to re-schedule a slice on **every frame** of the drag. Now the heavy work is committed **once, when you let go** — the same rule the **(TD)** sliders already followed. The Recipe/Result previews still update live while you drag.

**The four departments**

![Palette: the active colour and the tools on top, the library in groups, what is in use on this object, the stickers, and the brush and view switches](docs/images/painter-246-palette.png)

![Generator: three cards, Gradient ramp, Flat color and ColorStitch Pattern Color, each with its strip of swatches](docs/images/painter-246-generator.png)

![Pro: a drawing of the zones and the Result on top, then Top, Penultimate and Bottom in printing order, each with its own passes](docs/images/painter-246-pro.png)

![Object and TD: one transmission distance for each filament, and the MixedFilament Object switch](docs/images/painter-246-object-td.png)

**Walkthrough — painting a multi-pass Sandwich, step by step**

> The panel chrome in these seven shots predates the 2.4.0 reorganisation (they still show the
> **Top Surface / Bottom Surface** switch and **(TD)** inside Pro). The **workflow is unchanged** —
> for the current layout see the four department shots just above.

![Step 1. The cube is selected and the ColorStitch Painter is one of the icons of the toolbar](docs/images/Painter-252-step-1.webp)

![Step 2. Generator: a gradient ramp from filament 4 to filament 1, and the chosen swatch says A 0.07 and B 0.13 mm](docs/images/Painter-252-step-2.webp)

![Step 3. The top face of the cube painted with the chosen colour, outlined in green](docs/images/Painter-252-step-3.webp)

![Step 4. Pro shows the recipe behind that colour: two Solid passes, filament 4 at 0.07 mm over filament 1 at 0.13](docs/images/Painter-252-step-4.webp)

![Step 5. A third Solid pass in yellow on top, and the painted face changes to the new predicted colour](docs/images/Painter-252-step-5.webp)

![Step 6. Pass 1 changed to ColorStitch with its icon, and the face shows fine lines](docs/images/Painter-252-step-6.webp)

![Step 7. Pass 1 is ColorStitch in 8 mm stripes, drawn on the face, with the two Solid passes underneath](docs/images/Painter-252-step-7.webp)

**Layout and pass rows** *(2.4.0)*. The tool row (Select · Paint · Eraser · Eyedropper · Sticker · **?** ·
Erase all) sits on **its own line** under the active-colour header, instead of sharing it — the panel had
grown too wide. Each zone is titled by a **coloured chip** (green Top, darker green Penultimate, orange
Bottom — the same codes the 3D highlight uses, see §6h), because three plain labels did not read as three
different things. In every pass row:

- The **thickness bar** on the left is twice as wide, so its millimetre value no longer collides with the
  pass number, and its **drag handles** between passes are easier to grab (they light up teal under the
  cursor and stay clear of each other on thin bands).
- **`^` `v` reorder** and **`x` remove** close the row on the **right**, with the `x` set apart: reordering
  passes (raise the Solid, lower the ColorStitch, swap them) is a core move when composing a recipe and it
  used to be hidden in a right-click menu, while the `x` sat next to the thickness control — one adjusts,
  the other destroys.
- A **`!CS`** or **`!PB`** button appears on a *Solid* pass that still carries a leftover ColorStitch or
  PathBlend payload — a pass degraded by an older build. The engine slices it as Solid (the kind wins) but
  the recipe looks like an effect, so the preview came out flat. Click it to restore the pass. New ones
  cannot be created: switching a pass to Solid now clears its payload.

---

### 6c. Palette groups, slot cap & Save All

**Working vs saved.** Colours you paint are *working colours* — created on demand, deduplicated, and garbage-collected when no face uses them (shown with an amber border while occupying a slot). Browsing palettes does **not** consume slots. *Saved* palettes are deliberate, named, and travel in the 3MF.

**Palette groups** — saved palettes are organised into **groups** (up to 10, global). Use **+ New group** to add one and the **Group** selector to switch; deleting a group moves its colours to Group 1.

**Slot cap** — up to **254** painted slots per object (slot 0 = unpainted).

**Save all** — promotes **every unsaved working colour** into the active palette group at once, so a later *Erase all* leaves nothing dangling.

Painting and the slot→profile mapping are recorded for **undo/redo** within the session.

**Save keeps the Bottom zone** *(2.4.0, bug fix)*. A colour's recipe is carried as Top + Penultimate,
and **Save** built the saved palette from those two only — a recipe with a **Bottom** zone was saved
*without* it, silently, in the very gesture meant to preserve your work. The Bottom now travels with
the colour, and it also counts when Save looks for an identical existing palette: two recipes that
match on top and differ underneath are **different colours**, and collapsing them was how twin
profiles appeared, one of them carrying the Bottom and the other not.

**The list no longer reshuffles under the cursor** *(2.4.0, bug fix)*. Working colours are listed while
they occupy a slot, and that was checked against the *active* object — which changes on simple
**hover** in Paint/Eyedropper mode. The grid reordered itself as you moved the mouse across the plate,
and with it whatever Save appeared to do. It now counts the active object **and every chosen one**, so
the list stays put until you change your selection. And if Save promotes a colour that lives in another
**group**, the view now **jumps to that group** instead of leaving you looking at an unchanged grid —
the colour is filed where it belongs, not moved behind your back.

---

### 6d. Painter mode at slice time

| Situation | What applies |
|-----------|--------------|
| Object with zero painted facets | **No effect.** *(Up to 2.4.5 the Sandwich Editor's recipe applied here. Since 2.4.6 an old project moves it into the palette when it opens, to be painted.)* |
| Painted area | The **painted profile** applies |
| **Unpainted** area | **No effect** |

For each top/penu fill at each layer the slicer uses the dominant painted slot in that Z range, so different regions at the same height each get their own effect. The wipe-tower planner uses the same lookup as the slice, so plan and G-code stay in sync.

---

### 6e. Profile persistence and 3MF round-trip

Everything is saved inside the 3MF: the **profile library** (project-level base64 JSON), the **per-volume slot tables** (slot → profile id), and the **per-triangle paint** (mirroring MMU painting). Opening a 3MF restores all three. Profiles live inside the 3MF only — there is no cross-project library; save a template 3MF to reuse a set.

> **Known limitation — PathBlend on Penu.** The penultimate PathBlend has a gradient-direction bug on multi-stair objects, so the PathBlend pass is restricted to the Top zone for now. The engine supports penu PathBlend; it will be re-enabled when the bug is fixed.

---

### 6f. Weave preview on the painted surface

Painted top surfaces show the **ColorStitch weave directly on the model** — the per-line tool stripes (or dither / gradient / hard bands) instead of a flat swatch colour. The preview is built from the **same per-line sequence the slicer produces** (`build_dithered_tools_*` / `build_custom_bands` / pattern), so the **filament colours, density and pattern match the G-code**. The same sequence builder also drives the small pass strip in the **Pro tray**, so the strip and the 3D view stay identical. *(2.4.6)* The slicer now places gradients, stripes and patterns by position (§1f) and this preview has not caught up yet; see the note at the end of §1f. (The preview is always on now; the old *Preview weave* toggle was retired.)

**Scale fits the painted area at the real line width.** The stripe pitch comes from the **resolved top line width** (config, no slice needed), and the gradient/pattern is scaled to the **painted region's own extent** — computed **per island**: each flat zone (e.g. a stair step) is detected as a connected component (edge-adjacency, so zones that only touch at a corner stay separate) and gets its **own** gradient ramp, just like the slice. Tiled patterns repeat at the real line width (shader wrap), so the stripe width matches the print regardless of zone size.

**Orientation matches the slice for a fixed angle.** The stripes run at the pass's **fixed angle**, and that angle is now **honoured exactly in the G-code**: for a fixed ColorStitch angle the slicer's per-layer fill-angle rotation is **locked out** (internally via the template-angle flag), so every layer keeps the painted orientation. Set the angle by **scrolling the mouse wheel over the pass preview bar** (Pro tray) — the bar, the 3D model and the print all rotate together in real time.

> **Auto angle (`-1`).** With auto angle the slicer **alternates the fill direction every layer** (this is what gives a uniform finish), so a static preview cannot match the print. The angle box then reads **auto**, in the same violet as the outline that pulses on the model. Set a **fixed angle** (wheel over the bar) to lock the orientation.

**The Bottom zone is previewed too** *(2.4.0)*. Until now every on-model preview read the **Top** recipe only, so a colour whose **Bottom** zone carried its own ColorStitch or PathBlend showed up flat — or worse, wearing the Top colour. Now each painted slot is previewed **per zone**: upward-facing facets show the Top recipe, downward-facing facets show the Bottom one, each with its own islands and its own scale. A Bottom made only of Solid passes has no weave to draw, so it gets its **own composed colour** instead of borrowing the Top's.

**Where you can paint.** Painting follows the **zones the colour actually uses**: a recipe with Top/Penultimate content keeps **upward-facing** facets, one with Bottom content keeps **downward-facing** ones, and a recipe with both keeps both. Side walls are never painted — that is where the effect would not print anyway.

**The preview no longer flickers when you change object** *(2.4.0)*. Chosen objects that are not the active one are drawn with their own weave now; previously they fell back to a flat composed colour, so sweeping the cursor across a plate made patterns blink in and out.

> **Remaining limitations (this version).** The stripe scale uses the painted-area projected extent, **not** the exact line count after perimeters/gap-fill are subtracted, so it can differ by a line or two. Islands wider than ~64 lines coarsen in the preview (64-entry shader LUT) — gradients just lower resolution; patterns still tile at real width.

---

### 6g. MixedFilament Object mode (Beta)

A **MixedFilament** (Filament Settings → the *MixedFilament* rows built from two of your
loaded filaments) can be assigned to a whole object as its extruder, the same way you'd
assign any normal filament. **MixedFilament Object mode** is a one-click way to make that
object's **top surface, penultimate layer and bottom surface** actually *look like* that
MixedFilament's colour, instead of printing with whatever the default treatment would be.

> **2.4.0** — the Bottom zone is new. Before, the mode replaced Top and Penultimate but left
> Bottom resolving to whatever painted recipe was underneath, so an object could print under
> two different recipes at once while the interface said it was fully governed. Fixed.

**How to use it**: open the **ColorStitch Painter** gizmo (§6b) on an object whose extruder
is a MixedFilament. A new checkbox — **"MixedFilament Object"** — appears above the palette
strips, with a small colour swatch next to it showing the approximated result.

- If the object's extruder is **not** a MixedFilament, the checkbox is greyed out with a
  tooltip telling you to assign one first.
- Turning it **on**:
  - Auto-generates a small sandwich (up to 3 solid passes) that approximates the
    MixedFilament's colour using your other loaded filaments and their **TD** values
    (§1e) — the same colour-matching math the palette generators use (§1g).
  - Turns **Perimeter override** on automatically, so the walls get reprinted to match too.
  - **Locks out** manual painting/patterns for that object (the palette strips, zone
    editors and the Perimeter override checkbox grey out) — the object is either "painted
    by hand" or "driven by its MixedFilament," not both at once.
    *(2.4.0)* The lock now covers the **brush in the 3D view** as well, not just the panel.
    Before, the controls greyed out but clicking the model still painted: slots were spent
    and re-slices scheduled for paint the engine then ignored — work lost with no warning.
    Placing a **sticker** on such an object is blocked for the same reason. **Select** and
    the **eyedropper** keep working: changing object or reading a recipe are still useful.
- Turning it **off** restores whatever was painted before (nothing is lost).

> **Beta.** This feature is functional and print-verified in principle, but still young —
> report anything that looks off. One known rough edge: the swatch shows the **colour**
> only, not a preview of the pattern/passes that will actually print.

---

### 6h. Highlight active colour — where is this colour applied? (2.4.0)

The panel always knew which colour was active; the 3D view never said **where that colour is
already applied**. With two similar colours on one plate that question had no answer other than
squinting at the mesh. **Highlight active colour** (checkbox at the bottom of the painter, next to
the brush and section-view controls) answers it.

**What it draws.** The **outline of the painted region** for one slot — the boundary edges only, so
it frames the area without covering the weave preview you are looking at — plus a faint **box around
each painted island** for reading at a distance, and a **badge** carrying the slot number. The
outline is drawn twice: solid on the surface, and as a **ghost through the object**, so a zone facing
away from you still shows without orbiting blind. A slow pulse keeps it apart from the paint itself.

**Zone colours, the same ones as the panel.** The zone chips in the Pro tray and the highlight share
one palette: **green = Top** (the Penultimate is a darker green — it is the layer under the same top
surface, not a separate thing), **orange = Bottom**. So a recipe that paints both zones is obvious at
a glance: green outline above, orange below. Each badge shows the **slot number**, a disc in the
**colour of the slot** (what colour it is), and a ring plus a wedge in the **zone colour** (where it is
applied) — the wedge points up for a top island, down for a bottom one, and bottom badges sit *under*
their island.

**Which slot is highlighted.** The **active** colour by default, so while you paint you always see
where that colour already is. **Hovering a swatch** in the palette grid, or a row of **In use on this
object**, highlights *that* colour instead — "show me where this one is". Move the cursor off the
panel and it returns to the active colour.

**The counter next to the checkbox** reads `sN — 137` (slot and facet count) or `sN — not painted
here`. That distinction matters: "the colour is active and I see nothing" has two very different
causes — it is not painted on this object, or it is painted on a face pointing away from you.

**It is an aid, not a preview of the result** — turn it off to check the clean weave preview.

> **Notes.** On a multi-instance object only the first instance is highlighted. A bottom outline can
> be hidden by the build plate, since the plate is drawn after the objects — that is what the badge
> under the island is for.

**Assembled objects now show their paint** *(2.4.0, bug fix)*. On an object made of several parts
(what **Assemble** produces) painting a colour that already had a slot recorded the facets but not
the colour itself on the other parts: the part sliced correctly while the painter showed it **grey**,
the eyedropper read no recipe there, and the highlight had nothing to light up. Paint slots are
**per part**, and the profile is what identifies a colour across parts — that is now respected
everywhere (painting, eyedropper, highlight, preview). Objects already in this state are **repaired
when the object is opened** in the painter: orphan paint recovers the colour from the sibling part
that still had it.


### 6i. Painted colours stay visible outside the painter (2.4.0)

Until now a painted Sandwich only existed **while the ColorStitch Painter was open**. Close the
gizmo and the object went back to one flat colour: nothing on the plate told you which parts were
painted, with what, or how the effect would land — you had to reopen the painter, object by object,
to find out. Plate thumbnails had the same blind spot.

Painted objects are now **drawn painted in the normal 3D view**, gizmo closed, with the **full
weave** — the same per-line stripes, dithers, hard bands and PathBlend gradients you see inside the
painter, per island and at the real line width, composed against the object's actual base colour and
its TD. It is the same code doing the drawing in both places, so there are no two versions of the
truth to drift apart.

**What is identical to the painter, and what is not.** The colours and the pattern are the same
calculation. Two differences worth knowing:

- **Lighting is not the same.** Inside the gizmo the model is drawn by the painter's own shader;
  outside it is the normal one — or Libre Mode's realistic shading with its ambient occlusion and
  shadows. Same bands, different light on top of them.
- **Small leftover facets print flat here.** Inside the painter, faces too small to form an island
  fall back to a whole-object weave. Outside they take the slot's **flat composed colour**. In
  practice this is stray fragments between zones.
- With the object **selected**, the unpainted part carries the selection tint and the painted zones
  do not — the same behaviour MMU painting has always had.

**Turning it off.** A checkbox, **Keep paint visible outside this gizmo**, sits with the other view
aids at the bottom of the painter (next to *Highlight active colour*). It is on by default and
applies to the whole project.

**With MMU painting on the same object** *(2.4.0)*. Both are drawn, each on its own faces: the
Sandwich first, the MMU on top of the faces it owns. That is now exactly what the slicer does —
**where you painted MMU, MMU rules**; everywhere else the Sandwich applies. What you see is what
prints.

In the MMU area you get **no Sandwich effect**: that surface prints plain, in its own filament.
Both painters tell you how much of your paint is affected, in amber, when it actually happens.

---

### Seeing your Sandwich effects while you paint MMU *(2.4.0)*

The MMU painter draws your Sandwich painting too, with the full weave — the same way the normal 3D
view does — so you can decide where MMU paint goes without working blind. Where both meet, MMU is
drawn on top, matching the slicer.

A checkbox, **Show Sandwich effects**, appears in the MMU panel on objects that carry Sandwich
painting. On by default, project-wide.

> **Known limitation.** Where a surface is split — by MMU paint, or anything else — each piece
> restarts its gradient instead of continuing it. The line spacing stays continuous across the
> boundary; the colours restart. Cross a ColorStitch or PathBlend zone with MMU paint and the
> pattern begins again on the far side.

---

### 6j. SVG stickers (2.4.8, extended in 2.5.0 and 2.5.1)

**Where**: ColorStitch Painter → new **Stickers** tab, the last one in the bar.

Stickers used to live in a fold at the bottom of Palette. Now:

- **Load SVG…** sits next to the Sticker tool and only shows while the tool is on.
- The **Stickers** tab shows the options of the SVG you just loaded (side, background, gradients, colours) and
  the **layers**: every sticker on the object, the top one first (it covers the ones below). Each row is one
  line: colour, side (▲ top, ▼ bottom), name, eye, move up and down, edit, duplicate and remove.
- **Edit** opens that sticker's controls right below the layers and lets you drag the sticker on the model to
  move it.

Opening the tab turns the Sticker tool on, and leaving it gives you back the tool you had. Every change can be
undone with Ctrl+Z: placing, moving (one drag is one step), rotating, resizing, mirroring, changing side,
reordering, duplicating, renaming, hiding, recolouring and removing. Before, none of them could.

All stickers are visible, inside the painter and in the normal 3D view, under the same switch as painted
colour (**Keep paint visible outside this gizmo**). The preview is cut to the face the sticker sits on, so the
part hanging outside the object, which never prints, no longer covers other objects.

**An example to open**: [Sticker-Example.3mf](docs/examples/Sticker-Example.3mf), a rainbow sticker on a white
disc, with one band changed to a ColorStitch stripe. The tour walks through it step by step.

> **Note:** after opening it, turn **Enable prime tower** off and on again before slicing, or the tower may not
> show up. It is an odd bug we still have to look into.

#### Editing a sticker

Press **Edit** on a layer and a block called **Sticker: name** opens under the layers, inside the same tab. No
floating window to move around: click its title to fold it when you need room, and press **Edit** again or pick
another layer to switch. It has two tabs, **Place** and, on multicolour stickers, **Colours**.

**Place**

- **Side**: Top or Bottom (see below). Changing it moves the sticker to the face on the other side, at the same
  spot, and turns the camera to look at it.
- **Rotate** and **Size**. Size is a percentage of the object: 100 % fits on its face with a small margin, so the
  size of the original SVG file doesn't matter. **Fit to object** centres it and sets it to 100 %.
- **Mirror ↔** and **Mirror ↕**.
- **Restore proportion**: a sticker lives on the object, so if you scale the object unevenly after placing it,
  the sticker stretches with it. The block then says how much (**Stretched 12 %**) and this button gives it
  back its own shape at the same average size. Any edit of the sticker also keeps its shape.
- On a one-colour sticker, the recipe it uses and **Use Palette colour**.

**Colours** (multicolour stickers): see below.

#### Multicolour SVG

Load an SVG with several colours and each colour gets its own recipe, made from your four filaments:

- **Flat**: solid passes, the closest match the filaments can reach.
- **ColorStitch**: two filaments alternated line by line in a single pass. It also works on bridges.

Near-identical colours (antialiasing, exporters that write #FE0000 and #FF0000) are one colour. A gradient is
always its own colour, even if its average looks like one of the flat colours of the drawing. Inside one SVG, a
shape drawn later covers the ones under it, the same as in any vector editor. Untick **Use the SVG colours** for
the old behaviour: the whole SVG takes the colour selected in Palette.

The **Colours** tab is one column, so the panel doesn't get wider:

- On top, **what the SVG asks for** and, below it, **what your filaments give**. Click the drawing to work on
  the colour under the mouse. While you do, that colour pulses on the model and the rest dims.
- Then a **row of squares**, one per colour of the drawing: the top half is what the SVG asks for, the bottom
  half what prints. An amber dot marks a colour that is clearly off. Hover one to see the difference (dE) and
  how many parts it has, click it to pick it.
- The **picked colour** comes next: its eye (a hidden colour is not printed and you see what is underneath),
  what it is (flat colour or gradient) and its **recipe** drawn the way Pro draws it (Top, Penultimate, Bottom).
  A gradient shows the ramp it asks for and the parts it prints as; click a part to pick it.
- **Edit in Pro** opens that recipe in Pro; the sticker changes as you edit. Pro shows **Back to sticker** to
  return to where you were, and leaving Pro any other way closes the sticker. Copies of a sticker share their
  recipes.
- **Use Palette colour** gives the colour selected in Palette to that colour, or to several at once
  (Ctrl/Shift-click squares to mark them).
- **Other recipes, closest first** is folded: open it to see the two automatic ones (Flat and ColorStitch) and
  your saved colours, closest first. Hover one to see its recipe before you pick it.
- At the bottom, in two lines: how many recipes the sticker uses, a maximum, and **Reduce**, which merges the
  two most alike recipes again and again until it fits (more recipes mean more tool changes and more purge).
  Below, **Recompute all** makes every recipe again as Flat or as ColorStitch.

> ⚠️ The 3D preview of a sticker shows each colour as a flat swatch. A ColorStitch weave or a smooth gradient is
> not drawn on the model yet; the slice uses the real recipe.

#### Gradients

Linear gradients in an SVG print as gradients, in the direction and length the SVG gives them. They turn with
the sticker. Any number of colour stops works. Radial gradients still print as their average colour.

- **Gradients as bands** (on by default): the gradient is cut into flat bands (**N bands**, 4 to 32, default
  12) and each band gets the closest recipe your filaments can make. Neighbouring bands share a recipe unless a
  change is clearly closer, so they follow the gradient instead of flickering between two similar recipes.
  Bands next to each other with the same recipe make one **part** (A, B, C… in the Colours tab).
- Click a part to see and change its recipe. **Split** cuts a part in two and gives the second half its own
  recipe. **Join with next** gives the next part this part's recipe.
- **Make it a smooth ramp** turns the gradient into one ColorStitch ramp between two filaments, and back.

#### On the bottom face

A sticker can go on the **bottom** of an object: the face on the bed (first layer) or the underside of an
overhang or bridge.

- Pick **Side: Bottom** next to the loaded SVG. The camera turns to look from below.
- Click the object from wherever you like: the sticker lands on the flat face of its side at that spot. With
  Bottom, a click on the top face goes to the face underneath. Moving it slides it along that face. Faces tilted
  more than about 11° are not used.
- A bottom sticker prints with the **Bottom** zone of its recipes. Its automatic recipes are made for it: the
  colour is worked out as seen from the bed (the first layer printed is the one in front), within the Bottom
  limits (two Solid passes and one ColorStitch). They are saved as "… (bottom)".
- A one-colour sticker whose recipe has no Bottom zone shows a warning and **Make a Bottom version**.
- Top and bottom stickers on the same object don't get mixed up: each layer only takes the stickers of its side.

With a bottom sticker or bottom paint on the bed face, the first layer is printed in several passes before the
normal first layer starts. The wipe tower and the first-layer settings now handle that, see **Bottom on the bed:
first layer and wipe tower** under Fixes.

#### The colours match what prints (2.4.9)

**Where**: Painter → **Stickers** (the **Result** square and the auto recipes), **Pro**, **Palette**.

The colour a recipe predicts now uses the same TD and the same layer thickness as RealColor and RealView. Before,
the prediction saw each thin pass as much more opaque than it is, so on a white part it picked plain filament
colours and never tried mixes. Now a rainbow sticker on white gets its pinks, oranges and greens, and on a coloured
part the base shows through the way it does on the print.

After updating, re-apply your stickers or press **Recompute all** so the recipes are found again with the new
prediction.

With only two thin layers on top (Top and Penultimate) there's a limit to how far a colour can move away from the
part's colour, especially with a high TD. A thin orange over white will look pale on the print too.

#### Depth recipe and Select area (2.5.0, 2.5.1)

- **Sandwich Stickers only print on the face you put them on.** Before, the sticker's outline could also
  colour nearby tops and, with Depth recipe, the edges of the object below. New **Select area** in the
  sticker's Place tab: click the face like a bucket (Angle for how far it spreads, Shift+click adds).
  Without a picked area the slicer guesses the face from the layers.

  ![Select area in the sticker's Place tab: the picked face shows in orange](docs/images/Sticker-250-select-area.webp)

  ![The rainbow cloud sticker printed with CMY + White and Snapmaker TD values](docs/images/Sticker-250-cloud-realprint.webp)
- **Sticker preview with Depth recipe** shows the colours the recipe will print (**Show: Result**) or the
  ones in the SVG (**Target**), only on the picked area, and updates when you change the recipe.
- **Sticker depth recipes, new system.** Recipes are picked with a better colour model and never go thinner
  than 1 mm. New option **Fine top passes**: the top layer and the one below it can be split into
  0.08 mm passes of two filaments, for finer colour steps. Clearly better in our tests so far, pending
  user feedback.

### 6k. MixedFilament Depth recipe (2.5.0, experimental)

**Where**: Object & TD panel, under **MixedFilament Object**, check box **Depth recipe**. Off by default.

A mixed filament wall gets its colour from the side, but the top and bottom faces show only the last few
layers over the sparse infill, so they often look darker or different from the walls. Depth recipe fixes
that using each filament's TD (transmission distance).

- **Target = the wall colour** as you see it from the side. **Base = what is really under the top**: the
  sparse infill at your infill density.
- It picks the loaded filaments and how many layers of each go under the top (and over the bottom) to
  get that colour, the same way the Sticker Depth recipe does. It stops as soon as the colour is close
  enough, so it only uses the layers it needs, up to **5 mm** (you can set 0.2 to 10 mm).
- Those layers become solid infill, with the filament of the recipe on each layer.
- **Chamfer**: the coloured zone shrinks inwards at 45° instead of going straight down, and inside it the
  inner perimeters give way to the recipe. The outer perimeter always stays, so the wall colour from the
  mix is untouched. From above, this removes the darker frame the inner perimeters leave.
- The colour maths matches RealView (TD per colour channel, with diffusion), so what RealView shows is
  what the recipe aims at.
- The **Sticker Depth recipe** is now available to everyone too.

---

## 7. Align & Construct — place, build and repair

*It was called Align & Stack until 2.4.8. It does not need Libre Mode.*

### 7a. Three tabs (2.5.1)

The tool is split by what you want to do:
  - **Align**: place #2 against #1 (beside, on top, lined up, on a face).
  - **Construct**: change the shape on purpose. Extrude from a face, booleans, and a new **Shape**
    section with Offset (thicken or thin) and Hollow, which used to live inside Remesh.
  - **Fix**: a **Check** of #1 at the top (closed, faces the right way, one piece, solid inside). A sound
    mesh just says *Ready to slice*. Otherwise it offers the one button that cures it.

### 7b. See where it lands, and build parts (2.4.8)

**Where**: the **Align & Construct** tool in the top toolbar. It is the tool that used to be called Align &
Stack, with a new panel and new jobs. It no longer needs LibreMode: everyone has it.

#### What it does

- **Place** one object or part against another: next to it, on top, centred, or with an edge lined up.
- **Extrude** any flat face of a model into a new solid, grown or shrunk around its outline.
- **Boolean**: join, cut or intersect two objects, or two parts of the same object, without assembling them first.
- It works **inside an assembled object**: you can pick a single part of it and leave the rest where it is.

#### How to use it

Click an object and it becomes **#1**, the one that stays. Click another and it is **#2**, the one that moves.
**Swap** trades them.

**Picking a part of an assembly.** The first click takes the whole object. Click it again and you get just the
part under the mouse. A third click on that part lets it go. The chip at the top shows a dot before the name
when it is a part, and the rest of the assembly turns see-through so the part stands out. #1 and #2 can be two
parts of the same object. What you picked gets a layer of its colour (orange for #1, yellow for #2), painted
models too.

**Place #2** puts one against the other.

- A pad of four arrows, drawn as the bed seen from above, with a centre button in the middle. The arrows follow
  the bed axes, like moving an object in Orca: red is X, green is Y.
- Three buttons for height: **On top**, **Centre in height** and **To bed**.
- **Next to** leaves #2 beside #1, touching it. **Align edge** moves #2 until its edge on that side lines up
  with the same edge of #1. Each has a small drawing of what it does.
- **Hover any of those buttons and #2 shows up as a ghost where it would land**, with a dotted line from
  where it is now to a target mark. The line and the mark keep their size on screen, so a 3 mm part is as easy
  to read as a big one. Click, and it lands exactly there.
- A part moves inside its own object, so it stays in the assembly. Without LibreMode, a whole object you lift
  up still drops to the bed, as everywhere else in Orca.

![Two cubes in Align & Construct: hovering the arrows and the height buttons shows #2 as a ghost where it would land, then Union fuses both into one solid](docs/images/Align-Construct.gif)

**Face of #1** works on a flat face you pick.

- Turn on **Pick a face** and click a face of #1. A flat face lights up whole, holes included.
- **Drop #2 on it** rests #2 at the height of that face.

**Extrude from the face** makes a new solid out of that face.

- Any flat face works, at any angle. The solid grows straight out of it, along the face's own direction.
- **Face** extrudes the face as it is. **Holes** extrudes only its holes, filled: pick the flat face around a
  screw hole and you get the plug of that hole.
- **Height** is how thick the new solid is, 5 mm to start. **Offset** grows its outline, or shrinks it with a
  negative value.
- **Both directions** splits the height: half grows out of the face and half goes into the model, so the new
  solid passes through the face without you having to move it. Handy as a cutter for a boolean.
- A preview shows what you will get before you commit.
- **Part** puts it inside the same object, in place. **Object** makes a separate object.
- **Create** does it. One undo removes it.

The new solid is a normal mesh: if you change the model afterwards, make it again.

![Picking the top face of a part, which lights up whole, then Extrude from the face with a Height and a negative Offset, and the new solid sitting on that face](docs/images/Align-Construct-Extrude.gif)

A real use: a 0.05 mm sheet of white over the stickers of a keyring, to soften very opaque matte colours. It
used to mean going back to the CAD program. Now it is a click on the top face.

**Boolean: #1 with #2** joins or cuts.

- Press **Union**, **Difference** (#1 with the shape of #2 carved out) or **Intersection**.
- Two separate objects: the result is a new object in the same place.
- Two parts of the same object: the result is a part of that object, in place, so the assembly stays together.
- With **Keep #1 and #2** off the result replaces both, with it on they stay.
- If the two do not overlap, or one is not a closed solid, it tells you and leaves the scene alone.

The result keeps the painting of both, and the unpainted skin of each one keeps its filament (see
**Booleans and Split keep the painting** below). It does not keep the stickers, the ColorStitch recipes or the
per-part settings of #2.

#### Example: a looser hole for a screw

A downloaded cabinet handle ([Modern minimal cabinet handle](<https://space.snapmaker.com/en/model/40043-modern-minimal-cabinet-handle-125mm-furniture-pull>))
whose screw holes come out too tight. No CAD needed:

1. Open **Align & Construct** and click the handle. It becomes #1.

![The handle picked as #1, lit in orange](docs/images/Align-Construct-Hole-Example-01.png)

2. Turn on **Pick a face** and click the floor of the hole. The rest of the model turns see-through, so you can
   see inside it.

![Pick a face on: the floor of the screw hole lights up inside the see-through handle](docs/images/Align-Construct-Hole-Example-02.png)

3. In **Extrude from the face**, set **Height** to 25 and **Offset** to 1 (1 mm wider all round, big on purpose
   so it shows), keep **Part** and press **Create**. A peg 1 mm wider than the hole appears inside it.

![The extruded peg, 1 mm wider than the hole, created as a part of the handle](docs/images/Align-Construct-Hole-Example-03.png)

4. Click the handle again to take just its body as #1, then click the peg: #2. Press **Difference**.

![The body of the handle as #1 and the peg as #2, both parts of the same object, about to use Difference](docs/images/Align-Construct-Hole-Example-04.png)

5. The handle comes back as one part with a wider hole, in its place.

![The handle with the new, wider screw hole](docs/images/Align-Construct-Hole-Example-05.png)

Things that changed from the old tool:

- **To bed** drops #2 only. It used to drop every object you had picked.
- The centre button centres #2 on #1 in X and Y together.
- **On top** leaves #1 where it is. The "#1 to bed first" checkbox is gone.

### 7c. Remesh (voxels): repair, offset and hollow (2.4.9)

**Where**: **Align & Construct**, section **Remesh (voxels)**. Pick the object (or part) as #1.

Orca's **Fix model** only exists on Windows, and the online fixers throw the painting away (and most of them
are paid). Remesh rebuilds #1 from voxels as one closed solid: holes, loose open shells and flipped faces are
gone, and with **Keep painting** on, the new mesh is painted like the old one. Everything happens on the
voxels, with no mesh boolean, so it works on meshes that are badly broken.

- **Quality**: **Draft** 0.5 mm, **Normal** 0.2, **High** 0.1, **Extreme** 0.05, or type any **Voxel** size
  from 0.02 to 2 mm. Next to it you see a rough estimate of the triangles and memory before you press
  anything. Smaller voxels keep more detail; details thinner than one voxel are lost and sharp edges round off
  by half a voxel. Extreme on a big object takes minutes and gigabytes of memory, and it warns you.
- **Offset**: moves the whole surface. + makes it fatter (thin walls get printable), - makes it thinner (room
  for a fit). 0 just repairs. Big offsets blur the painting a bit.
- **Hollow**: takes the inside away, leaving walls of **Wall** mm. **Smooth** fills the bumps of the inside,
  so it comes out like a bowl and not a copy of every tooth (it fills what is smaller than about twice its
  value). Without a picked face the hollow stays closed inside: the panel says so.
  - **Open through the picked face**, with three ways to open it:
    - **Face**: the flat face you picked, less one wall all round, so a rim stays.
    - **Angle**: spreads from where you clicked to every connected bit of skin that faces less than
      **Angle** degrees away from it, for curved skins. Flat areas open wide, tight curves stop soon, and
      on a rough mesh the edge comes out organic. The green on the model shows what it takes as you change the angle.
    - **Circle**: a round hole of **Diameter** where you clicked, straight into the surface, like a drain hole.
  - **Fast smooth** (on by default): the inside is built on coarser voxels, since it is smoothed anyway. It
    looks the same and a big Smooth takes seconds instead of minutes (High, Smooth 10: 121 s down to 16 s).
    The outside keeps the chosen Quality.
- **Result**: **Replace** #1, a **New object** (#1 stays as it was), or **Neg. part**: hollow without touching
  #1 at all. The inside, with its opening, becomes a negative part of #1's object and the slicer takes it away,
  so you can move it, cut it or delete it to undo. Happy with it? **Mesh Boolean** makes it final and keeps the
  painting.
- **Advanced** (folded, the defaults work):
  - **Max triangles**: voxels give millions of triangles; the result is simplified down to this.
  - **Adaptive**: bigger triangles where the surface is flat, small ones only on curves and details. At 0.1 a
    skull in Draft goes from 570k to 59k triangles, looks the same and slices faster. 0 makes them all the
    voxel size; very high values soften fine detail.
  - **Remove loose bits**: deletes tiny separate pieces left over from hidden geometry inside the model, so the
    result is one clean solid and Orca stops flagging it.

While it works, a window lists every step of the run (done ones ticked, the current one marked, the rest
waiting) with the elapsed time and **Cancel**, which stops within a few seconds.

**How long**: on a painted skull of 850k triangles, Draft takes about 4 s, Normal with a hollow about 23 s and
High with Smooth 10 about 24 s, painting included. Carrying the painting over takes a few seconds.

![Remesh on the painted skull: the panel in Draft](docs/images/Remesh-panel.webp)

![The same skull after Remesh in Draft with Keep painting: one closed solid, painting kept](docs/images/Remesh-keep-painting.webp)

![Close-up: Draft (0.5 mm voxels) against the original. A finer quality keeps the detail](docs/images/Remesh-closeup-draft.webp)

![Close-up of the original](docs/images/Remesh-closeup-original.webp)

![A hollow skull bowl, opened at a height, with its painting](docs/images/Remesh-hollow-bowl.webp)

**A piggy bank out of anything, in two or three clicks**: pick a face, tick **Hollow** and **Open through the picked face**, choose **Circle** and a **Diameter**, and press Remesh. This skull came out hollow, with a 2 mm wall, a 40 mm round hole in the back and its painting kept. Coins go in, and come out, through the same hole.

![The Remesh panel with Hollow, Open through the picked face and Circle 40 mm](docs/images/Remesh-circle-panel.webp)

![The skull cut open: hollow inside, 2 mm wall, a round hole in the back and the painting kept](docs/images/Remesh-circle-skull.webp)

**A real repair**: this painted skull bowl came broken from a boolean. An eyeball that lived inside the
model pokes out through the bowl. Remesh in **High** (0.1 mm), **Adaptive** 0.1, Hollow off, **Replace**: the
surface is rebuilt in about 10 s of voxel work and the painting is carried over. The ball is gone, only a
thin trace of it is left on the wall (with **Remove loose bits**, the loose leftovers go too).

![Before: the painted bowl with an eyeball poking through the inside](docs/images/Remesh-fix-before.webp)

![The settings: High, Adaptive 0.10, Replace, Keep painting](docs/images/Remesh-fix-panel.webp)

![After Remesh: the surface rebuilt, the painting kept](docs/images/Remesh-fix-after.webp)

**Non-destructive hollow**: **Neg. part** gives the inside as a negative part in 2 s. Slice to check it, then
**Mesh Boolean** (Difference) makes it final: the skull keeps its painting.

![Mesh Boolean with the negative part as the tool](docs/images/Remesh-negpart-boolean.webp)

![The result: an open bowl, painting kept](docs/images/Remesh-negpart-result.webp)

**Sliced**: the painting of the remeshed skull, in the preview.

![Painting of the remeshed skull, sliced](docs/images/Remesh-sliced-paint.webp)

**Fast smooth** on and off, High, Wall 2, Smooth 10: the same bowl, 16 s against 121 s of voxel work.

![Fast smooth on](docs/images/Remesh-fast-smooth-on.webp)

![Fast smooth off](docs/images/Remesh-fast-smooth-off.webp)

#### Remesh keeps your work (2.5.0)

Two new options in **Remesh**, both on by default:

- **Keep decals & recipes**: when the whole object is rebuilt, the new one keeps the painter's decals and
  layers (Vector and Clay settings), the mirror centre, the ColorStitch stickers and the object's own
  settings (Sandwich recipes, layer ranges). Surfaces picked by hand for Sandwich can't follow the new
  triangles: the recipe stays, pick the surfaces again.
- **Keep Clay & extra parts**: only the plain parts are rebuilt. Clay parts, engraves (negative parts),
  modifiers and blockers move to the new object as they are, instead of melting into the new skin or
  being lost. No more split, change type and re-assemble before a Remesh.

### 7d. Quick repair and Fill inside (2.5.1)

- **Quick repair (Fix tab).** Repairs without voxels, keeping every triangle: joins loose vertices, turns
  flipped faces (and whole pieces that are inside out), closes small holes, removes tiny loose bits on
  unpainted parts. New faces go at the end, so painting stays where it was. One undo step.
- **Fill inside and Close gaps (Fix > Rebuild).** For models whose skin comes doubled: they slice as a thin
  shell with nothing inside. Fill inside makes closed pockets solid; Close gaps first shuts slits up to
  about twice its value, so pockets that leak through them get filled too. The Check flags these models
  (*Solid inside* in amber) and turns Fill inside on by itself.

### 7e. Booleans with any mix of parts (2.5.2)

We compared the booleans of Align & Construct, Mesh Boolean and export with negative parts against another
engine. Two simple parts were nearly always right. Other cases were wrong with no warning:

- **Several parts in one object:** the union added the second object once per part, one over another.
- **One part inside another:** the union left both skins, and the intersection came out empty.
- **Hollow parts:** the inner wall was cut as if it were another part.

They are now worked out as whole solids and checked before you get them. 15,000 random tests: none wrong,
no crashes. About 4 times faster too (870,000 triangles: 3 seconds to 0.8).

A mesh that crosses itself can still give an odd result: use Remesh on it first.

---

## 8. NeoArachne — alternative wall generator

**NeoArachne** is a wall-generation engine that sits beside the stock Classic and Arachne engines and lets you choose, *per feature* (outer wall, inner walls, gap fill), which underlying engine prints it — plus extra controls targeting Arachne's known failure modes (width breathing, blobs at thin transitions). The default recipe — **Neotko Hybrid v2** — uses Classic for the outer wall and stock Arachne for the inner walls. It ships a **Preview Lab** (§8d) that renders wall paths before slicing.

> **NeoArachne is exposed only under Libre Mode** (§4): the **NeoArachne** entry in the wall-generator dropdown, and its controls, appear only when Libre Mode is active. It is opt-in — existing presets are unaffected.

### 8a. Turning it on

1. Enable **Libre Mode** (§4a).
2. **Quality → Wall generator** (Advanced) now offers **Classic / Arachne / NeoArachne**.
3. Select **NeoArachne** — its controls appear inline below the dropdown. Leave them at defaults for a first slice (the Neotko Hybrid v2 recipe).

### 8b. Per-feature engine choice

Three source dropdowns route each wall kind through an engine:

| Setting | Options |
|---------|---------|
| **NA — outer wall source** | Classic / Arachne (stock) / Arachne (NeotkoEdge) |
| **NA — inner walls source** | Classic / Arachne (stock) / Arachne (NeotkoEdge) |
| **NA — gap-fill source** | Off / Classic / Arachne (stock) / Arachne (NeotkoEdge) |

- **Classic** — constant width, cleanest visible surface, no breathing; can't adapt to thin features without a gap-fill pass.
- **Arachne (stock)** — variable-width beading with integrated gap fill. Best for inner walls.
- **Arachne (NeotkoEdge)** — Arachne with the NeotkoEdge bead-count stabiliser. *(Its extra tuning knobs from the older fork are not exposed in this build yet.)*

The default **Neotko Hybrid v2** = outer Classic, inner Arachne (stock), gap fill Off.

### 8c. Edge Closure controls

| Control | Range / default | What it does |
|---------|-----------------|--------------|
| **NA — allowed perimeter overlap** | 0–100%, default **0%** | How much the first inner Arachne bead may overlap the Classic outer. Raise to 5–15% only if you see a seam; high values blob. |
| **Min Line Width** | 5–100% of nozzle, default **40%** | Minimum bead width Arachne emits. Higher widens thin features (blob risk). 30–50% recommended. |
| **Max Line Width** | 100–200% of nozzle, default **200%** | Ceiling on bead width. Lower (130–150%) for more, narrower beads. |
| **Min Feature Threshold** | 1–100% of nozzle, default **10%** | Geometry thinner than this is discarded. Keep low; must stay ≤ Min Line Width. |
| **Preserve Thin Edges** | on/off, default **on** | Keeps short closure tails near the outer perimeter for cleaner seams. |

### 8d. Preview Lab

Renders planned wall paths **before slicing**: outer and inner paths in distinct colours, the execution (chain) order, seam dots, travel moves, and a head animation. Controls include a layer slider, animation speed, a ghost/printed build mode, zoom, "use selection," and a **Dump** button that exports the full plan as JSON for off-line diagnosis.

> **Moved in 2.4.6.** The panel used to sit inline under *Wall generator*, where it took up half the page and only ever lit up for NeoArachne. It was taken out of that page. The same panel is now the path viewer inside **NeoStroke → Advanced options…** (§26d), pointed at NeoStroke.

> **Known limitation**: a small visual divergence vs the real slice on the second-to-last inner wall in narrow "waist" regions of some geometries — use **Dump** to share the JSON (and the 3MF) for diagnosis.

---

## 9. NeoTower — post-slice wipe tower

**NeoTower** is an alternative wipe-tower planner. The stock planner decides geometry up front; NeoTower runs **after slicing**, when every toolchange is known — including the sub-layer primes that Sandwiches and Solid-pass stacks insert *inside* a layer. Seeing the full toolchange list first lets it build a **fixed, predictable footprint** that stays in sync with the real G-code and understands variable layer heights. Options live in **Quality → Prime tower**.

> **You usually don't have to choose it.** Any scene that uses a Sandwich or a multi-pass stack **auto-promotes to NeoTower** regardless of the setting below. NeoTower requires a prime tower to be active.

### 9a. Tower type

| Setting | Behaviour |
|---------|-----------|
| **Classic** (default) | The standard WipeTower2 planner. |
| **NeoTower** | The post-slice planner — fixed footprint, delta-Z aware, with the options below. |

### 9b. Zigurat taper

**Default: on.** Limits how fast the footprint may shrink between consecutive real layers (one perimeter width per side) so every wall ring rests on the ring below (*wall-on-wall*). Disable to save material and time, at the cost of rings only partially supported by the sparse interior grid.

### 9c. Sandwich purge compaction

Sandwich / multi-pass purges run at microscopic heights and would inflate the tower. **Purge compaction** is a flow-boost cap that compacts those thin purges into a narrower band (the surplus hangs into the hollow interior), reducing the footprint.

- **1.0** = off. Higher = more aggressive. **Default 1.7.** Range 1.0–5.0. Confirm with a test print.

### 9d. Sandwich wipe reserve

The volume (mm³) purged before each Sandwich sub-layer toolchange (Solid / ColorStitch / PathBlend, Top + Penultimate). The config key is `multipass_prime_volume`, labelled **"Sandwich wipe reserve"**.

- **Default 10 mm³.** Lower = thinner/shorter tower; higher = better purge. Set **0** to disable. Requires a wipe tower active.

### 9e. Variable layer height (Experimental)

Because NeoTower plans from the real post-slice toolchange list and is delta-Z aware, it is the mechanism that lets **adaptive / variable layer height + multiple tools + a Sandwich** coexist on one coherent tower. Stock Orca refuses to slice such scenes; NeoTower can purge each toolchange at the real per-layer height.

A new option **Variable layer height (Experimental)** sits under **Tower type** and shows with **Tower type = NeoTower**. Since 2.4.8 it no longer needs Libre Mode. **Default: off.** With it off, such a scene stops with a message that tells you to pick NeoTower and tick the box. When **on**, the slicer stops blocking:
- scenes that **mix objects with different layer heights**, and
- **adaptive / variable layer height combined with more than one filament**.

> **(Experimental.)** The wipe-tower issue that previously left **empty/short tower layers** (missing "drawers" on real layers, including the *"empty first layer"* abort) is **fixed in 2.3.1** — the tower now stays coherent under variable layer height. The capability is proven and was solid on the **2.2 line (older FS099 fork)**, and is now consistent on this 2.3.5 base too. It is still flagged Experimental: review G-code before long multi-tool runs. The option only takes effect with Tower type = NeoTower.

---

## 10. Bump Mapping Editor — texture-driven wall & top-surface relief

The **Bump Mapping Editor** is one gizmo (`GLGizmoTextureBump`) with three modes, switched via a
bar at the top of its panel: **All**, **Painter**, and **Top**. All three turn a grayscale (or
any) PNG into physical Z relief at slice time — the difference is *where* the relief goes and
*how* it's scoped.

> **Hidden behind a double gate in this build — expert-only, on purpose.** The gizmo only appears
> in the toolbar with **both** (1) **Libre Mode** active (§4a: master switch in Preferences +
> restart, then the toolbar toggle) **and** (2) the debug env var `ORCA_DEBUG_TEXTUREBUMP` set
> before launch; Top mode additionally needs `ORCA_DEBUG_ZBUMP` (or `ORCA_DEBUG_ALL=1`) for ZBump
> to actually apply when slicing. This isn't a placeholder gate — some option combinations here are
> genuinely capable of producing bad extrusion (see the Classic-wall-generator note in §10a and the
> per-mode limitations below), so it's kept off unless you've deliberately opted in and are prepared
> to read the resulting G-code. Full per-OS activation steps and the safety notes that go with them
> are in `NEOTKOCM_RELEASE_2_35.md`.

### 10a. All mode — object-wide wall texture

Applies one texture to every wall of the selected object, projected via **Planar / Cylindrical /
Spherical / Cubic** (Quality → wall texture settings, or the panel's Source/Relief/Transform
sections). Three on-canvas 3D handles adjust it without leaving the viewport:

| Handle | Colour | Drag controls |
|--------|--------|---------------|
| **V** | blue | Scale (tile size, mm) |
| **U** | orange | Repeat count |
| **Yaw ring** | purple | Rotation around the pivot |
| **Pivot** | pink | Pan — moves the tile origin |

A live textured overlay shows the pattern on the object before slicing, so you can line it up by
eye. The real object dims while the gizmo is open so the projection isn't hidden behind it.

> ⚠️ **Wall generator: Arachne only.** Wall-texture bump (All + Painter modes) requires the
> **Arachne** wall generator. It's deliberately disabled on **Classic** — a real test print showed
> Classic silently over-extrudes when adjacent walls carry different bump amounts, and the preview
> hides it while the G-code doesn't. **NeoArachne isn't wired up for it yet either.** Even on
> Arachne, adjacent walls with very different bump amounts can still show a visible gap between
> them (nothing adjusts line *width* to compensate, only the centreline moves) — this is a known,
> open limitation, not something the gate gets you past.

### 10b. Painter mode — per-zone texture

Paint zones on the model (same brush/erase interaction as the other painter gizmos) and assign
each zone its **own** texture, projection mode, scale, and thickness — independent of the
object's base (All-mode) settings and of every other zone. Each zone gets its own overlay preview
and a thumbnail in the zone list so you can tell them apart at a glance.

### 10c. Top mode — ZBump, top-surface height-map relief

A different feature entirely (no shared engine code with All/Painter's wall texture) that
modulates the **Z height of the top-surface fill**, not wall XY. A grayscale image becomes a
literal height field: brighter pixels raise the top surface, sampled point-by-point along every
top-fill line for a real 2D relief (not one flat Z per line).

| Control | What it does |
|---------|--------------|
| **Height (mm)** | Max Z displacement at full-white texture value. Shown in red past a safe-height estimate (0.8× nozzle − layer height) — a warning, not a hard cap; you can go past it and judge from the resulting G-code. |
| **Reinforcement passes** | Splits the total height across multiple stacked passes when it exceeds what one pass can safely reach on its own. |
| **Scale / Repeat** | Physical size of one image tile, and how many times it repeats. |
| **Pan X / Y** | Shifts the tiling phase — drag the on-canvas green handle, or type exact values. |
| **Edge ramp (mm)** | Smoothstep margin from the top-fill's own contour, so the wall itself stays flat. |

The green pan handle rests at the object's own center plus the current offset, and a live
textured overlay (cropped to roughly where top-fill actually starts, inset from the object's
outer edge by its perimeter walls) previews the pattern before slicing — drag the handle or the
numeric fields, both update the same preview live.

> **Preview vs. slice.** The overlay is a GUI-only approximation (perimeter inset is estimated,
> not the engine's exact fill boundary) — always meant as a placement guide, not a pixel-perfect
> match. It's cross-checked against the real slicing math via a calibration log
> (`ORCA_DEBUG_ZBUMP`, `/tmp/neotko_zbump.log`) that logs identical probe points from both the
> GUI and the engine side for direct comparison.

**Known limitation:** the on-canvas scale/rotation handles (in any mode of this gizmo) can
disappear when the print bed renders behind them, depending on camera angle — visible fine from
below. Long-standing, not specific to any one mode; not yet root-caused.

---

## 11. Precision Adaptive Layer Height — point-based layer height curve

A gizmo (left-side toolbar) that replaces the stock "Layers editing" brush with an exact,
point-based curve editor for variable layer height. Instead of clicking and dragging to add/remove
detail (imprecise — you can't say "I want exactly 0.28 mm at Z=14.2 mm"), you place **control
points** at an exact Z and height, drag them, and set a **tension** per segment to shape the curve
between them.

> This gizmo is gated behind **Libre Mode** (§4) — its icon is
> **always visible** in the toolbar but stays disabled (greyed out) until Libre Mode is active. It
> never affects the stock Variable Layer Height dialog/brush, which remains untouched and fully
> usable with Libre Mode off.

**How to use it**

1. Enable **Libre Mode** (§4a), select a single object, open the gizmo.
2. The panel shows a graph: height (mm) across, Z across the object's height vertically.
   - The **bottom point** (grey) is the object's fixed first layer — it can't be moved or deleted.
   - The **top point** (amber) can be dragged in height only.
   - **Click anywhere else in the graph** to add a new point; **drag** any non-bottom point to move
     it; **right-click** a point to delete it.
3. With 3+ points, a **tension slider** appears per segment below the graph: `0` = straight line
   (identical to the engine's default linear interpolation), `1` = a smooth curve through the
   segment (monotone — it never overshoots past the two points' heights, so it can't spike outside
   `min`/`max layer height`).
4. While dragging or hovering a point, a translucent band lights up **on the object itself**,
   showing exactly which Z-slice you're affecting — teal on hover, amber while dragging. A small
   label over the point shows the exact Z and layer height live.
5. Every discrete edit (point add/move/delete, tension change, Reset) is a normal undo step and
   triggers a re-slice, same as the stock brush.

**Resizing the object keeps your curve (2.4.5, new)**

The profile is stored as heights against Z, in millimetres from the base of the object, so scaling
the object taller or shorter leaves every Z pointing at the old height. That used to be read as a
corrupt profile and thrown away twice over: the slicer regenerated a flat one, and this editor
reseeded a flat curve the next time you opened it, which then wrote the loss into the project.
Shrinking behaved worse than growing — the curve was kept but every point except the top one was
left above the roof of the object.

Both now stretch the curve to the new height instead. The Z of each point is scaled and the layer
heights themselves are untouched, so a 0.12 layer is still a 0.12 layer and what changes is between
which heights it applies. The panel says so in amber when it has done it. A profile that is genuinely
damaged rather than merely out of date is still discarded, as before.

**Current limitations (first version)**
- Scaling the curve **by hand** — pulling the detail towards the bottom, or spreading it out, with
  the top pinned where it is — isn't in yet. Only the automatic rescale above.
- Min/max layer height are **read-only** (from the printer/nozzle) — no per-object override yet.
- Reopening the gizmo on an object that already has a *very* dense profile (e.g. one painted with
  the old stock brush) falls back to a flat 2-point start rather than importing hundreds of points
  as control points.
- No result preview from the classic Adaptive/Smooth buttons — this gizmo is a separate, precise
  path, not a replacement for those.

### 11a. Adapt to Color (2.3.8, WIP) — color-aware height guidance

Layer height and MixedFilament color are not independent: the height you slice at changes how the
color reads on the part. Turn on the **Adapt to Color** checkbox and the height editor shades the
ranges where the object's color setup actually works:

- **Red on the right — pattern-resolution ceiling.** Above the mix band (follows the "Dithering
  cadence" upper bound in your print settings), a Cycle/gradient pattern gets too coarse to read
  as a blend. Applies object-wide to any object with a mixed pattern, paint or Sandwich.
- **Red on the left — color-fidelity floor (Sandwich zones only).** Where the mesh has a plausible
  Sandwich top surface, the filaments' **TD** (translucency, from the ColorStitch settings) sets a
  minimum thickness: thinner than this and a translucent pass washes out over what's below. This
  never applies outside real Sandwich zones — a plain Cycle object shows only the ceiling.
- **Green line — optimal height per Z**, and a **Snap to optimal** button that rewrites every
  editable point of your curve to it in one click.

Dragging stays completely free within the nozzle limits — the guidance is visual (a point sitting
in a red zone turns **orange**), and the emitted profile is hard-clamped to the safe range only at
commit, so what reaches the slicer always respects the color. The info panel shows the color-safe
range for whichever point you hover or drag.

### 11b. Slope Pattern Recolor (2.3.8, WIP/experimental) — keep the pattern alive on slopes

**The problem (no stock slicer addresses this):** on a sloped surface, each layer's contour steps
inward, and that staircase ledge exposes the **interior perimeter rings** to view. Those rings
print in whatever the layer's color happens to be, so a clean MixedFilament banding degrades into
noise exactly where the model curves. The wider the step (`d = layer height × tan(slope)`), the
more rings show — at 0.2 mm on a steep slope you're already looking at one or two interior rings.

**What it does:** with the **Slope recolor** checkbox on, the gizmo scans the mesh for slope
bands, computes at your committed layer heights how many interior rings each band exposes, and
stores a per-object recolor plan (in the project 3mf, undoable, erased when you untick). At slice
time the engine applies it:

- The **external perimeter is never touched** — its per-layer alternation IS the pattern's visible
  rhythm and it keeps printing exactly as your recipe dictates.
- The **exposed interior rings** print a side-by-side combination of the recipe's own components,
  chosen by ΔE2000 color distance so the ledge's blended appearance matches the recipe's intended
  mix color — the step fills with the mix instead of a random solid.

![Adaptive Slope MixedFilament — RealColor gcode preview (TD values): default left, everything on + Sandwich auto TD right](docs/images/Adaptive-Slope-MixedFilament.png)

Works with Cycle, gradients and manual patterns. The **violet shading** in the height editor shows
which heights expose rings at each Z (drag the curve below the violet edge and thin layers cover
the slope instead — the two strategies are complementary), and the info panel reports the exposed
ring count plus the suggested ring colors for the focused point.

**Interaction with adaptive height:** you now have both answers to the same geometry problem —
**fine layers** shrink the ledge until nothing extra shows (slow, maximum quality), **Slope
recolor** accepts tall layers and colors what shows (fast, great finish at 0.12–0.2 mm). Use the
violet shading to choose per zone.

**Current limitations (WIP — needs broad print testing)**
- Best on surfaces with one dominant slope. Two very different slopes sharing the same height
  range currently share one plan (the steeper wins) — refinement planned.
- The plan is per height-band, not per-region: on a model that is sloped on one side and vertical
  on the other at the same Z, the vertical side's interior rings recolor too (invisible there, but
  it costs tool changes).
- A "Sandwich + slope" zone (top surface on a slope) still prioritizes the thick-top Sandwich —
  spreading the recipe across several thin top layers ("Sandwich 2.0") is a planned future system;
  the panel warns when you're in one of these zones.

---

## 12. NeoWave Support (WIP) — Wave-Huygens roof + hollow pillar + contact layer

> **(WIP, paused mid-implementation — Libre Mode only.)** The support roof and hollow pillar
> described below are implemented and **print-validated**. The second mechanism — a **contact-layer
> toggle** (§12a) that ripples the object's own bridge fill directly above the roof — is now shipped
> and **slice-verified**, but has not yet been through a real print (its first print is still ahead).
> Both the support engine and the contact layer are experimental; expect this section to expand in a
> later release.

![NeoWave Support — hollow supports, the Wave-Huygens roof (Andersons, Sanchez, Vaneker, Twente University), and the NeoWeaving low-contact oscillating contact layer](docs/images/NeoWave-ContactLayer.jpeg)

**NeoWave** is a support type that replaces the interface/roof fill with a *wave-front* pattern —
long, continuous paths that diffract around concavities (ported from a published wave-overhang
algorithm), instead of straight parallel lines. It optionally hollows out the support body itself
(perimeter-only, no infill) underneath that roof, trading material and print time for a support
that still closes cleanly on top.

> **Exposed only under Libre Mode** (§4): the **NeoWave** entry in **Support type**, and the Wave
> roof controls below, appear only when Libre Mode is active.

**Turning it on**

1. Enable **Libre Mode** (§4a).
2. **Support → Support type**: select **NeoWave**. Selecting NeoWave now **locks the support to its
   tested shape automatically** — **Base pattern → Hollow** and **Interface pattern → Wave (NeoWave
   roof)** are set for you and greyed out, since the other base/interface patterns don't apply to
   NeoWave and only added clutter. Switch back to a normal support type and the full choices return.
   (Previously you had to set both by hand.)

**Wave roof controls** (appear once Interface pattern = Wave)

| Control | Options / default | What it does |
|---------|-------------------|--------------|
| **Wave roof shape** | Concentric / **Wave** | *Concentric* collapses nested rings inward from the roof boundary. *Wave* sweeps open arcs across the region, diffracting around concavities. **Print-tested: Wave is the one that works — Concentric fails to close cleanly over a hollow pillar (see below).** |
| **Wave roof order** | **Smart** / ZigZag / Monotonic | Print order of the same fronts — the drawn shape doesn't change, only how it's traversed. Smart hooks each front onto whatever is already printed (fewest long travels); ZigZag chains fronts into one continuous path; Monotonic keeps every front separate. |
| **Reverse wave roof order** | on/off, default **off** | Flips which edge (or, for Concentric, which ring) the fill starts from. |
| **Hollow pillar walls** | 0–10, default **0** | Number of perimeter walls for the support body, printed with **no infill** — a hollow pillar. `0` keeps the normal solid body. The first layer always stays solid for bed adhesion. |

> **🖨️ Print result so far**: a hollow pillar (**Hollow pillar walls ≥ 1**) capped with a **Wave**
> roof of **2 interface layers** printed cleanly. The same pillar capped with a **Concentric** roof
> did **not** close properly over the hollow — use **Wave**, which is already the default shape.

### 12a. Contact layer (new, WIP — slice-verified, print-pending)

A separate, independent toggle that ripples the Z of the object's own bridge fill wherever it lands
directly above a support roof — valleys touch the roof, crests stay in the air, leaving intentional
microscopic contact gaps meant to reduce bonding force so the support separates more easily. Unlike
the original idea (a paintable Sandwich effect), this shipped as a **plain on/off toggle under
Support**, independent of the Sandwich/ColorStitch system entirely: it works whether or not the
object has any painting on it, and it never touches colour/pattern — only Z.

| Control | Options / default | What it does |
|---------|-------------------|--------------|
| **Support neoweave contact** | on/off, default **off** | Enables the wave ripple on bridge fill directly above a support roof. |
| **Contact wave amplitude** | mm, default **0.1** | How far the wave deflects (upward only — it never digs into the roof below, by construction). |
| **Contact wave period** | mm, default **0.6** | Distance between successive wave peaks along the fill line. |

> ⚠️ **Slice-verified, print-pending.** The toggle is confirmed to fire correctly wherever bridge
> fill sits over a support roof, and the resulting G-code looks correct — but this specific mechanism
> has never been through a real print. Orca's G-code preview also **doesn't render the Z variation**
> this produces (same known limitation as Neoweave top/penu and ZBump) — the G-code is right even
> though the on-screen preview looks flat.

**Known gaps (this build)**

- No dedicated key yet for roof layer count — it uses the existing **Interface top layers** setting.
- No dedicated UI panel/gizmo yet; all controls above live as plain fields under **Support**.

---

## 13. Painter Pro Mode — precision tools for the stock Color Painting gizmo

> **Not the same gizmo as §6.** This section is about Orca's own **stock multi-material painter** — the **Color Painting** tool in the left-side gizmo toolbar (needs 2+ filaments configured; it's what you'd use to hand-assign filaments to triangles in any Orca build). It is a **different tool** from this pack's own **ColorStitch Painter** (§6), which paints *Sandwich effect profiles*, not raw filament assignment. **Pro Mode** is a collapsible section added to the bottom of the stock Color Painting panel with four precision add-ons on top of the regular brush. It is **always available** — no Libre Mode needed.

The stock brush paints by hand with a circle/sphere cursor, which is naturally imprecise on small or fine details — a click can bleed well past where you meant to paint. Pro Mode's tools attack that problem from different angles: finer brush subdivision, limiting paint to a thin perimeter ring instead of filling solid, two "mask" tools that paint an exact area in one shot instead of brushing it by hand, and (2.3.8) **Surface depth** — projecting a painted top/bottom design into the object as solid material, with optional per-color control.

### 13a. Brush precision

A **Precision** slider (1×–8×) in Pro Mode subdivides the mesh more finely right where you're painting, so the edge of a brush stroke follows the surface more closely instead of stair-stepping at low mesh resolution. Higher values cost more memory/CPU on dense meshes. Default `1×` = identical to a build without Pro Mode.

![Precision x6 sharpening a painted edge instead of leaving it jagged](docs/images/Painter-Precision.png.webp)

### 13b. Paint perimeters only + Extra walls

Two checkboxes/fields that change *where* a painted colour actually gets used, without touching the brush itself:

![How the Extra walls option affects the painted zone's walls](docs/images/Painter-Walls.webp)

| Control | What it does |
|---------|--------------|
| **Paint perimeters only** | Limits the painted colour to a ring near the painted region's contour (about wall-count × line-width wide) instead of filling the whole painted area solid. The interior reverts to the object's base colour. Reduces wasted filament and colour changes buried in solid infill where nobody will ever see them. |
| **Extra walls** | Adds this many extra perimeter walls to the painted region **only**, on top of the object's normal wall count — for a painted logo or trim that needs a bit more wall depth than the rest of the print. `0` = disabled. |

Turning on **Extra walls** automatically widens the **Paint perimeters only** ring to make room for them — if you raise Extra walls after already enabling the ring, the ring re-widens to match.

> **By design: Extra walls has no effect where the painted colour matches the object's own filament.** If you paint a region with the same colour the object already prints in, there is no visible colour change there anyway — so Extra Walls is skipped for that region automatically, rather than silently doubling up walls in the same physical spot for no visible benefit. This only matters if you're using the painter to add wall thickness rather than colour — paint with a genuinely different colour (even one you don't intend to keep) to force the extra walls, or use a plain modifier mesh instead for pure geometry changes.

### 13c. Rectangle & Polygon masks

Two alternative "paint" tools for when hand-brushing an exact shape is fiddly — you outline an area on screen and it gets painted in one shot with whichever colour is currently active, instead of brushing it by hand.

| Tool | How to use it |
|------|---------------|
| **Rectangle mask** | Enable the checkbox, then click-drag a box anywhere on screen; release to paint everything under it. |
| **Polygon mask** | Enable the checkbox, then **click** to place vertices one at a time. **Click near the first vertex again** (with at least 3 placed) to close the shape and paint it. **Click-drag an existing vertex** to reposition it before closing. **Right-click** cancels and clears the in-progress shape. |

Both tools only paint **front-facing** triangles — the side of the mesh actually facing the camera — so a mask never bleeds through to the back of the object the way a naive screen-space fill would. The two checkboxes are mutually exclusive (turning one on turns the other off), the same way Vertical/Horizontal work elsewhere in this panel. Works with either **Classic** or **Arachne** as the wall generator.

> **Escape doesn't cancel a polygon in progress — right-click does.** Keep that in mind if you're used to Escape backing out of in-progress tools elsewhere in Orca.

### 13d. Surface depth (2.3.8) — project a painted surface into the object

Paint a design on the top (or bottom) of an object — a logo, a letter, a mark — and **Surface depth** extends it *into* the object as **solid infill of the painted color**, following the painted silhouette exactly, for as many layers as you choose (`0`–`20`, `0` = off).

![Surface depth — the same painted design projected straight into two test cubes, seen in preview](docs/images/Paint-Depth.gif)

- The painted shape projects **straight down** (or straight up from a bottom surface), layer after layer, keeping its size — only trimmed where the object's real geometry changes. It is not a cosmetic reclassification: those layers genuinely print as solid walls-to-walls material of the painted color, surrounded by whatever sparse infill the rest of the layer uses.
- Depth is counted in **extra layers past the painted surface** (the painted surface itself is already solid). Where the projection overlaps areas that were already solid (your normal top shell layers, vertical shells, Sandwich internals), nothing double-counts — the projection only converts sparse infill, and never touches Sandwich's penultimate layers.
- Works symmetrically for **bottom-painted** surfaces, projecting upward.
- Deep projections can add tool changes on layers that previously had none — same as if you had painted deeper by hand. The wipe tower handles it with its normal machinery.

### 13e. Per color (2.3.8) — different Walls / Depth per painted color

The **Per color** checkbox switches "Extra walls" and "Surface depth" from one global value to a **per-color table**: one row per filament, showing its color swatch plus a **Walls** (`0`–`8`) and a **Depth** (`0`–`20`) field. A value of `0` in the table means "use the global value" — so you can, say, give a silver logo 8 extra walls and 5 layers of depth while a red mark next to it gets 2 and 20, without touching each other.

![Per color — the Pro Mode table assigning different Walls and Depth per painted color](docs/images/Paint-Depth-Basic.png)

- Clicking a **color swatch** in the table also selects that color for painting — same colors, same selection highlight as the filament strip at the top of the panel.
- With the checkbox off, the two global fields behave exactly as before.
- Mixed-filament note: **Depth** distinguishes mixed slots individually; **Extra walls** for mixed slots falls back to the global value (mixed paint resolves to its physical components at wall-generation time).

> **Known edge case (not a Surface depth bug):** a MixedFilament blend that **ends in the same color as the object's own filament** will not generate its lower blend layers either — the whole blend chain is skipped, not just the (correctly redundant) top layer. Suspected stock-pipeline gap. Workaround: don't end the blend on the object's base color.

---

## 14. NeoStitch Interlock (WIP, ⚠️ UNTESTED) — Z-axis layer interlocking

> ⚠️ **Brand new, work-in-progress, and genuinely UNTESTED — preview-only, never printed.** Everything
> below is confirmed working **in the 3D preview only**. Treat this section as a curiosity/early-look,
> not a feature to rely on. One of its own controls (fill speed, see table below) is a **confirmed
> no-op bug** — turning it doesn't currently change anything in the resulting G-code.

![Z NeoStitch Interlayer Lock — alternating notch/fill segments on a cylinder wall: front view, and top view showing the phase flip between layers](docs/images/NeoStitch-InterlayerLock.jpeg)

**NeoStitch** interlocks consecutive printed layers of a chosen wall **without ever moving Z**. Along
the wall's own path, each layer alternates short **notch** segments (the wall deflects inward, leaving
a gap at the nominal position) and **fill** segments (the wall over-extrudes there instead to fill the
gap left by the layer above/below). The pattern's phase flips on alternating layers, so a fill segment
always lands over the notch of the layer beneath it — a vertical "stitch" between layers, mechanically
different from a Z-brick-layer interlock (Z itself never moves; only XY position and extrusion width
change).

**Where to find it**: **Strength → NeoStitch Interlock** (per-region setting, same place/pattern as
Fuzzy Skin).

| Control | Default | What it does |
|---------|---------|---------------|
| **NeoStitch Interlock** | **Disabled** | Which wall gets the interlock: Outermost / Second / Third / Innermost wall. |
| **Stitch depth** | 0 mm (**auto** = the wall's own line width) | How far the notch deflects inward. An explicit value overrides the auto. |
| **Stitch length** | 3.0 mm | The flat plateau length of each notch/fill segment. |
| **Ramp length** | 1.0 mm | The transition ramp in/out of each segment (also smooths the pressure/flow change). |
| **Stitch period** | 10.0 mm | Distance between successive notch/fill events along the wall. |
| **Stitch flow** | 100% | Scales the fill segment's extra extrusion; 100% = automatic volume conservation for the notch depth being filled. |
| **Skip bottom layers** | 3 | Extra layers to skip above the object's first layer before the interlock starts. |
| **Fill speed** | 75% | ⚠️ **Known bug — does not currently work.** Intended to slow down only the fill segments (Klipper's pressure advance doesn't like the non-constant flow at full speed); confirmed via G-code inspection that the speed does not actually change yet. Root cause not yet found. |
| **Fill margin** | 1.0 mm | Shrinks the fill segment shorter than its matching notch by this much per side, so the over-extrusion lands *inside* the gap instead of bridging across it. **Confirmed working.** |

**Why "notch"/"fill" instead of moving Z**: the whole point is to interlock layers without changing
layer height or printing outside the normal Z steps — it's a pure XY-deflection + flow-modulation
effect, always fully backward compatible with normal slicing when turned off (**Disabled** by default,
per-region, exactly like Fuzzy Skin).

**Known limitations / open items (this build)**:
- **Fill speed control doesn't work yet** (see table above) — everything else in this section is
  otherwise implemented.
- Only verified visually in the 3D preview — the alternating notch/fill pattern is visible and
  registers correctly from layer to layer, but **no real print has been made with it yet**.
- Only Arachne wall generation is supported (v1); Classic walls are unaffected by this setting.
- Interacts with Fuzzy Skin / Bump Mapping by mutual exclusion, not composition — if either of those
  is active on the same wall, NeoStitch skips that wall rather than stacking effects.
- A cascade to neighbouring walls (so an interior wall "follows" the perturbed contour of the wall
  NeoStitch targets, instead of keeping its original offset) is designed but not implemented.

---

## 15. Expert G-code Reprocessor (2.3.8) — layer-ranged, per-tool G-code post-processing

> 🧪 **Expert-only, Libre Mode only.** Edits real G-code. A warning shows once, when you turn the
> panel on. **Print-verified** (2.3.8): a real multi-tool print ran clean with by-tool speed/flow/
> fan/Z-offset rules active, and the exported G-code was checked afterward line-by-line.
> **"Avoid Wipetower" is separately G-code-verified** (2.3.8): checked directly against an
> exported file to confirm a rule with it enabled never touches wipe-tower purge G-code.

![G-code Reprocessor — the GLOBAL/BY TOOL toggle, per-tool bars, and a Flow rule with Avoid Wipetower's gold glow active](docs/images/ReProcesor.png)

**Where to find it**: G-code **Preview** → the view-type dropdown (the same one **RealColor**
lives in) → **"Gcode Reprocessor"**, when **Libre Mode** is on. It renders inside the same legend
panel as every other view mode — no separate floating window.

Master **"Reprocessor enabled"** checkbox at the top gates the whole panel — when off, none of the
rules below do anything, however many you have. Below it, a **GLOBAL / BY TOOL** toggle switches
the chart between rules that apply everywhere and rules scoped to one tool; each tool gets its own
column (**T0, T1, T2, ...** — 0-based, matching the real `T<n>` G-code command).

**The chart is the only editor** — there's no separate list of fields to fill in:
- **Right-click empty space** in the chart to add a rule at that layer (and tool, in BY TOOL
  view) — a small menu offers the four rule types, color-coded.
- **Drag either endpoint** of a rule's bar to change its layer range — dragging the top endpoint
  all the way up snaps it to "to the end of the file."
- **Click either layer number** (in the text summary below the chart) to type it instead of
  dragging (2.4.5, new). The chart is around 200 px tall and the whole print has to fit in it, so on
  a 1200 layer print one pixel is worth six layers and some numbers can't be reached with a mouse at
  all. The upper number also carries a **to END** tick, and typing the last layer means the same
  thing, exactly as dragging a point to the top always did. Both routes clamp the range identically,
  so there's only one answer to what counts as a valid range.
- **Click a rule's colored value badge** (in the text summary below the chart) to type its exact
  number — percent for speed/flow, raw PWM for fan, mm for Z-offset.
- **Right-click an existing point** for a menu that starts with a field to **type that endpoint's
  layer** (2.4.5, new — whichever end you clicked), then **"Skip WT" / "Don't Skip WT"** (see below)
  and **"Delete this rule."**

A typed layer number saves the moment you type it, while a dragged one saves when you let go. Both
end up in the same rule.

A rule whose layer range no longer exists (e.g. the object got shorter after the rule was
created) shows its dot pinned to the chart's edge in gray instead of disappearing off-screen —
still fully draggable and deletable from there.

- **Speed override rules** — `M220 S<1-300%>` from layer X to Y (or a tool's active stretch).
- **Flow override rules** (2.3.8, new) — `M221 S<20-200%>`, same behaviour as speed.
- **Fan override rules** — `M106 S<0-255>` (raw PWM, not percent) from layer X to Y.
- **Z-offset rules** (2.3.8, new) — `SET_GCODE_OFFSET Z=<value>`, clamped to **±0.3mm, 0.01mm
  steps**. By-tool Z-offset rules restore right before a toolchange and re-apply right after —
  timed around the physical tool swap on purpose.

Global rules (the default) affect the whole ranged layers; by-tool rules only affect that range
while the picked tool is actually active — the effect automatically reverts when the print
switches to another tool, and re-applies when it comes back, all without touching the wipe
tower's own toolchange G-code. Mode is per rule, so a global fan rule and a by-tool speed rule can
both be active together. **No "Apply" button** — every edit saves immediately.

**"Avoid Wipetower" (2.3.8, new)** — any rule can independently opt out of applying inside wipe
tower G-code, shown as a permanent gold glow on its chart bar. On machines where the wipe tower
fires between layers for drip control, not only at toolchanges, a rule's range can otherwise land
inside that purge G-code rather than only "real" printing — this excludes every wipe-tower
segment from the rule's active range, splitting the range around a purge that falls in the
middle rather than skipping the whole thing.

Also fixed in 2.3.7 alongside the original version of this panel: Snapmaker U1/Klipper
toolchanges were forcing `M220 S100` on every color change (wiping any manual speed override) and
emitting `M220 B`/`M220 R` — both leftover from older Marlin-based Snapmaker machines and
meaningless on the U1's Klipper firmware. Both are gone now; toolchange G-code is simpler and no
longer fights a manual speed setting.

---

## 16. PerObject Support (2.3.9) — support that avoids the other objects on the plate

Stock slicers generate each object's support as if it were alone on the plate. Two separate
(non-Assembled) objects close enough that their supports share space produce a collision — each
support grows through the other object and through the other's support. The only stock workaround is
to merge everything into one Assembled object, which changes how the parts slice and defeats the
point when they're meant to be separate.

**PerObject Support** (checkbox directly under **Support → Enable support**, `support_cross_object_avoidance`,
default **off**) makes an object's support treat every *other* object on the plate — its body **and**
its already-generated support — as collision geometry to route around, keeping the normal
support/object XY distance from them. No Assemble, no boolean union: the objects stay independent and
the support simply stops colliding.

![PerObject Support — tree supports building around two separate (non-Assembled) objects, each routing around the other instead of through it](docs/images/Per-Object-Supports.gif)

**Turning it on**

1. **Support → Enable support**.
2. Tick **PerObject Support** on each object that should avoid the others.
3. Slice. It only takes effect when the plate prints **all objects at once (by layer)** — in
   sequential by-object printing the neighbors aren't on the bed yet, so avoidance is inert.

**What it covers**

| Support kind | Cross-object avoidance |
|--------------|------------------------|
| Tree — Default / Slim / Strong / Hybrid | ✅ (hybrid tree engine) |
| Tree — Organic | ✅ (separate organic engine) |
| Normal / Grid | ✅ (classic engine) |
| NeoWave (§12) | ✅ (built on the classic engine) |

- **Support vs. support** — not just bodies. When two objects' supports would tangle, the one
  generated second routes around the first's finished support, not only around its body.
- **Move-aware** — nudging one object regenerates every nearby object's support against the new
  position. (Stock Orca never invalidated an object's own support on a move, because support was a
  per-object silo; PerObject Support adds that dependency.)

**Trade-off (deliberate).** The wide first-layer base/brim that support engines grow for bed
adhesion is a free outward offset stock code never clips against anything (exaggerate it and it
collides even with itself). Under PerObject Support that first-layer expansion is dropped to keep
bases from spilling across objects — supports grab the bed a little less at the very first layer in
exchange for never colliding. Only applies while the toggle is on.

Built on the real cross-instance contact detector (§4b): support avoidance and floating-object
detection share the same geometry. Stored per-object in the project (3mf). First appearance of
cross-object support avoidance in this slicer family.

---

## 17. Gravity ("True Objects") — real floor, honest bridges

Stock slicing assumes a few things that are only true when an object sits alone on the bed: "my
layer 0 is the bed", "below me is only my own previous layer", "support only ever grows from the
bed". Those assumptions break the moment two **separate** (non-Assembled) objects are placed one
on top of the other — a face resting on another object gets misclassified as a bridge over thin
air, even though there's solid material right underneath it.

**Gravity** measures what's *really* underneath every surface — the bed, another object, or
genuine air — and slices accordingly, **by area, not by object**: the part of a face that rests on
something solid prints as a normal contact surface; the part that's genuinely unsupported still
prints as a real bridge, in the same layer if that's how the geometry actually sits.

**Turning it on**

The toggle is called **"True Objects: On/Off"**, a toolbar side button next to the Libre Mode
button — it appears once the Libre Mode **master switch** is on (Preferences → Enable Neotko
LibreMode), but it is its own **independent axis**: turning Libre Mode's own active state on/off
does **not** turn True Objects on/off, and vice versa. Think of it as: *Libre Mode opens the door
to the fork's pro features; True Objects decides whether things fall.*

> Upgrading from an older build that already had Libre Mode's floating active? True Objects is
> seeded to match it automatically the first time, so existing floating/stacked projects keep
> working exactly as before — nothing falls to the bed on upgrade.

**What changes with True Objects on**

| Before (stock) | With True Objects |
|---|---|
| A face resting on another object → false bridge (bridge speed/fan, wrong angle) | Same face → normal solid contact surface, correct fill angle |
| An object's own floating first layer → always solid, even over open air | The part genuinely over air → a real bridge |
| Perimeter overhang measured only against this object's own layer below | Measured against the *real* floor — a wall resting on a neighbor isn't flagged overhang |
| Support requested under a face that's actually resting on another object | No support requested there — the neighbor's top counts as ground |
| Elephant-foot compensation applied to any first layer, even a stacked one | Never applied to a face that isn't touching the bed — stacked contact faces keep their true size |
| PerObject Support (§16) is opt-in per object | Forced on for every object while True Objects is active (nothing is overwritten — turn True Objects off and each object's own PerObject Support setting is exactly as you left it) |

**Where it shows up**: two objects stacked exactly on top of each other (pair this with **Align &
Stack**, §7, to place them precisely) — the touching face prints solid instead of showing up as a
bridge in the preview. An object resting **partly** on another and partly hanging over open air
shows **both** in the same layer: solid where it's supported, bridge where it truly isn't — that
split is the clearest way to see the feature working.

**A note on Assembled objects.** If your stacked pieces are already combined into one **Assembled**
object (one `ModelObject`, multiple parts), this was never broken — the slicer already sees the
whole stack as one body. Gravity/True Objects is specifically for pieces that stay **separate**
objects on the plate.

**Limits (v1)** — things Gravity does not do yet:
- Support still only lands on the bed or on the object's own body — it does not yet *land on* the
  top of another object (that's a future extension).
- Auto-arrange/auto-orient can still scatter a hand-placed stack across the plate — it has no
  concept of "these objects are meant to stay stacked". Don't run auto-arrange after stacking by
  hand.
- Only takes effect in **by-layer** printing (the whole plate rises together); in sequential
  by-object printing a neighbor object may not exist yet at a given height, so nothing is treated
  as floor there.

### 17a. Snap & Drag — auto-rest on the real surface below (2.3.9, extended 2.4.0 and 2.4.3)

With **True Objects** on, dragging an object in the viewport can rest it on whatever it is really
above, instead of leaving it floating wherever you dropped it.

**Where the settings live (2.4.3).** Click the **magnet icon** in the plate's icon column — under
the camera — and a small **Snap & Drag** panel opens with everything in one place: the master
switch, **Snap to bed**, and **Move selection as one block**. It stays open while you work and
closes with its own ✕ or by clicking the magnet again.

Before 2.4.3 these lived in an object's right-click menu, which meant they were only reachable for
the selection that produced *that particular* menu — select several objects and they simply weren't
there, which is exactly when they matter most. The magnet doesn't depend on the selection, so the
problem is gone rather than patched. (Snap & Drag is still a sub-behaviour of True Objects, not a
separate axis: with True Objects off the panel says so and its controls are greyed out.)

![Snap & Drag — dragging an object over another makes it rest on the real surface underneath instead of staying where the mouse was released](docs/images/SnapANDDrag.gif)

**How it decides where to land.** Detection is by 2D footprint overlap, not a raycast under the
cursor — a corner that only barely overlaps a pillar is not treated as resting on it (the overlap
must clear a threshold before it engages, and a slightly lower threshold to stay engaged once it
has — this hysteresis is what stops the object flickering up/down when you drag near a pillar's
edge). Once a candidate qualifies, its landing height is sampled with a handful of real raycasts
against the candidate's **actual mesh**, not its flat bounding-box top — so a hollow box (tall
rim, low interior floor) resolves correctly depending on exactly where the overlap lands, instead
of always reporting rim height. If several candidates qualify, the object rests on the **highest**
real surface under it; if an object has more than one instance and they'd land on pillars of
different heights, the whole object uses the **lowest** of those targets, so one instance landing
on something tall never silently drags the others up with it.

**Does the plate count? (2.4.0, renamed 2.4.3)** By default yes: **Snap to bed** in the magnet
panel is on, and an object dragged over empty space lands on the build plate, the way placement
behaves in any ordinary slicer. Switch it off and only other objects can catch you — an object with
nothing underneath keeps floating exactly where you dropped it, which is what you want while
assembling something in mid-air. The plate never competes with a real object: it is simply a floor
of height zero, and the highest surface under your footprint always wins. (This is the option that
was called **Snap & Drag: Allow Bed** in 2.4.0–2.4.2; same setting, same default, new home.)

With Allow Bed off and nothing qualifying underneath, the object is left exactly where it is —
Snap & Drag then only ever pulls something *down* onto a floor it actually finds, in keeping with
True Objects' own "nothing auto-drops" promise.

![Snap & Drag with Allow Bed: an object dragged over the plate lands on it, hovering above its
landing spot while the drag is live, with the recognised zone and the sample points visible
underneath](docs/images/SnapDrag-Bed.gif)

**Landing indicator (2.4.0).** While a drag is engaged the object hovers a little above its landing
spot rather than sitting flat on it, so what is underneath stays visible, and that gap is filled
with the evidence behind the decision:

- the **corner marks** of the box where the object will come to rest;
- the **recognised zone** — the exact patch being read as the height — highlighted on the surface
  it was found on;
- a translucent **column** standing between that zone and the object's underside;
- the **sample points** the height was actually taken from, as fat dots at their real hit heights;
- **colour**: cyan when another object caught you, amber when the plate did.

Underneath it all is the older soft contact shadow. None of this takes part in the calculation — but
it is what makes aiming possible: when a large part refuses to catch a thin rim, the dots show you
that the samples went through the opening instead of onto the rim.

**Dragging several objects at once (2.4.0).** By default a multi-object selection is resolved by
*stacks*. Anything standing on another member of the same selection travels with it and keeps its
exact relative height; anything with nothing of its own underneath resolves its own floor and falls
independently. Pick up a stack of three plus a loose box, move them together, and the stack lands
intact while the loose box drops to the plate — in the same drag. Two objects count as stacked when
one overlaps the other's footprint and sits within about a millimetre of its top, so hand-built
stacks that were never seated perfectly still hold together.

**Move selection as one block (2.4.3).** Sometimes that independence is the wrong answer: you are
not placing parts, you are *carrying* an arrangement somewhere else and it must arrive unchanged.
Tick **Move selection as one block** in the magnet panel and the whole selection becomes one rigid
body — **nothing changes height relative to anything else**, and the block falls until its **first**
part meets a surface, then stops. Nothing is ever pushed through its own floor to make some other
part land.

That last point is the practical difference. With the option off, a loose object dragged together
with an assembled one is its own stack and finds its own floor, so it can drop to the plate while
the assembled part stays high — correct behaviour when placing, surprising when moving a finished
arrangement. With it on, they travel as they are.

It's **off by default**: parts falling independently is what Snap & Drag is for most of the time,
and it's the behaviour every earlier version had. The option only affects selections of more than
one object or instance — a single object is a rigid body all by itself.

**Limits:** vertical (-Z) detection only — it does not help with side-by-side mating inside
Assemble View, which has no single "down" direction. The magnet icon itself only appears in
**LibreMode**, and only on the Prepare plate. No chaining *outside* the selection: moving an
object that something else is resting on does not drag that object along, only things picked up
together move together.

---

## 18. Typographic Spacing (2.3.9) — real kerning for embossed text

Stock Orca doesn't compose text, it **drops glyphs**: every letter is placed at a fixed advance and
that is the whole of it. The **Char gap** control it offers is *tracking* — one shift applied
identically between every pair of characters. That is not kerning.

**Kerning** is the correction the type designer builds into the font for *specific pairs*, so that
`AV`, `To` or `Wa` close the diagonal gap that plain advances leave gaping. Orca never read it.

### 18a. Turning it on

**Left-side gizmo toolbar → Text (Emboss) → Advanced → Font kerning.**

Tick it and the embossed text uses the kerning pairs stored in the font. **Char gap** is unchanged
and the two are independent: tracking shifts everything uniformly, kerning fixes individual pairs.
The setting is stored per style in the project (`.3mf`).

With **Font kerning** off, embossed text is identical to what earlier versions produced — this is a
pure opt-in.

### 18b. When the checkbox is greyed out

Not every font ships kerning data. When the selected font carries none, the checkbox is disabled and
labelled **"Font has no kerning data"** instead of silently doing nothing.

Typical fonts without kerning data: monospaced faces (Courier, Andale Mono, SF Mono), symbol and
Braille fonts, CJK fallbacks, and a number of display faces (Copperplate, Big Caslon, Bodoni 72).
Across a typical macOS font library of ~900 styles, roughly three quarters do carry usable kerning.

### 18c. macOS fonts — a fix specific to this fork

The font library Orca is built on reads the **Microsoft `kern`** table and **OpenType GPOS**, but
silently ignores the **Apple `kern` version 1.0** table. That is precisely the format the macOS
system fonts use — Helvetica included. Without a fix, "Font kerning" would appear to work for some
fonts (Helvetica Neue, most Google/Microsoft fonts) and do nothing at all for others, with no
explanation.

This fork adds a reader for the Apple format, so both layouts work.

A handful of fonts use Apple's state-machine kerning subtables (formats 2/3 — Geeza Pro, Apple
Chancery); those are still reported as having no usable kerning data.

### 18d. Font search actually filters now

Unrelated to kerning but in the same gizmo: typing in the font selector used to make the entire list
**disappear** instead of narrowing it. The search was implemented correctly — but the cached font
list, which is what you get from your second launch onward, populated only the names drawn on screen
and left the list the search matches against empty, so any keystroke matched zero fonts. Only a
first launch on a clean profile ever worked.

Fixed: the font selector filters as you type. The bug is present in upstream Orca as well.

### 18e. Under the hood (and what comes next)

The glyph advance used to be baked into the shape cache, which is keyed by character alone — so a
per-*pair* value could not be expressed at any price. Text composition now happens in one place,
`Emboss::layout_text()`, which the geometry goes through and which future typographic controls
(manual pair kerning, baseline shift, per-range scaling) will hook into.

---

## 19. Bridging infill extra expansion (2.4.0) — anchor bridges before they cross

**Quality → Bridging → Bridging infill extra expansion** (mm, default **0**).

Orca already grows each bridge region a little into the area around it, so the strand has somewhere to
land instead of starting in mid-air. Two things are wrong with how it does that: the amount is
hard-wired, and it is derived from your **wall count** — raise `wall_loops` for stiffness and you
silently change the anchoring of every bridge in the part. This setting adds millimetres on top of the
automatic amount and decouples the two.

What it buys you: the bridge takes over the neighbouring region **of the same part**, so the nozzle is
already extruding over solid, supported material before it reaches open air. A strand that starts
anchored behaves very differently from one that starts unattached — each pass has something to grab,
and the filament tensions across the gap instead of simply hanging.

![Bridging infill extra expansion, off vs on, on a beam resting on two blocks. Off: the bridge stops where the supported area begins and that area prints as ordinary solid infill at its own angle, leaving a visible boundary between the two. On: the bridge has claimed the neighbouring supported region, so the whole span prints as one continuous bridge in a single direction](docs/images/Bridging%20Infill%20Extra%20Expansion.png)

**There is no cap.** Turning it up until the bridge claims the entire surrounding region is a normal
way to use this — it removes the seam artefact where the bridged area meets the supported one, and
gives the layer a single continuous direction. Values in the hundreds are accepted.

### Notes

- **Additive.** At 0 the slicer behaves exactly as before, byte for byte.
- Applies to **external bridges** only.
- The custom **bridge angle** is honoured across the expanded region.
- The expansion grows into solid infill, sparse infill, top surfaces and **supported bottom
  surfaces**. That last one is the important case: a beam resting on two blocks ("dolmen") has its
  bridge sitting right next to the supported area, and that supported area is the best possible
  landing ground — solid, with material directly underneath.
- Costs a little extra material and some bridge-speed travel over a region that was already solid.

### Debugging

`ORCA_DEBUG_BOTTOM=1` writes `BRIDGE_EXPAND` / `BRIDGE_EXPAND_DONE` lines to
`/tmp/neotko_bottom.log`, one pair per layer that contains a bridge:

- `extra_cfg` — the value that reached the engine. If this is 0 when you set something else, the
  problem is config invalidation, not the expansion.
- `exp_solid_mm` / `exp_sparse_mm` — how far the bridge may grow into each kind of neighbour.
- `zone_solid_mm2` / `zone_sparse_mm2` / `zone_top_mm2` / `zone_bottom_mm2` — how much area of each
  neighbour actually exists next to the bridge. All zeros means there is nowhere to grow, which is
  the usual reason for "it does nothing". `zone_bottom_mm2` reads `-1` when the setting is 0, since
  that zone is only created when you ask for extra expansion.
- `delta_mm2` — how much bridge area was actually gained.

---

## 20. RealColor View — see the colour you are actually going to print

**Where to find it**: G-code **Preview** → the view-type dropdown at the top of the legend panel →
**RealColor**.

Every slicer shows you multi-material G-code the same way: each extrusion drawn in its filament's raw
colour. That tells you *which tool* prints *where*, which is the right answer for a tool-change
preview and the wrong one for this pack. A Sandwich surface is not "some blue lines and some pink
lines" — it is a **stack** whose colours mix optically as light passes through the upper passes and
bounces back off the ones underneath. Read line by line, that surface looks like stripes. Printed, it
is one blended colour.

**RealColor** renders the second thing. It composites each surface the way the eye will resolve it,
using each filament's **TD** (§1e) to decide how much of what is underneath shows through.

![Side by side on the same G-code: on the left the traditional preview, where every extrusion is drawn in its filament's raw colour and each surface reads as hard diagonal stripes of blue, pink and orange; on the right RealColor, where those stripes resolve into the single blended tone the print will actually have — the striped tiles become continuous salmon, sand and lilac, and only the genuinely single-colour tiles look the same in both](docs/images/RealColor.png)

Same G-code in both halves. Only the interpretation changes. Look at any tile that reads as stripes on
the left: on the right it has become the one colour your eye will see on the finished part. The tiles
that were already a single filament barely move — which is the point, because that is exactly where
the two ways of drawing agree.

### Notes

### 20a. Photo Mode in the G-code viewer (2.4.4)

**Where**: the RealColor legend → **Photo mode…**

RealColor got close enough to a photograph of a printed part that going back to the Prepare tab to
light one stopped making sense. The lighting of the G-code view is no longer fixed: **key and fill
can be aimed by dragging a ball**, and the part is lit in the room rather than by a lamp bolted to
the camera — orbit and the light stays where you put it.

**Raised lettering casts real shadows onto its own face.** Until 2.4.4 nothing in this view knew
where the light came from, so embossed text read as *sunken* rather than as lit from a direction.
The object's own mesh now casts a proper shadow onto the printed surface. Supports, brim and the
wipe tower are not part of that mesh and do not cast.

**Getting the picture out** — **Save PNG…** and **Copy image**, at 1080p, 1440p or 2160p:

- **Pure white or fully transparent background**, your choice. No bed, no plate, no grid — just the
  print.
- **The cast shadow is preserved in the transparency.** Paste the PNG onto any colour and the part
  still sits on a soft shadow instead of floating. It is what separates a cutout from a product shot.
- Nothing about the print is changed: this is presentation, and it never touches the G-code.

> Filament finish and TD live in their own window (**Filament finish…**, next to it in the legend) and
> are shared with the normal view — there is deliberately no second copy of them inside Photo Mode.

### 20b. Notes

- **TD is what makes it accurate.** RealColor is only as good as the transmission-distance values you
  gave each filament. With TD roughly right the match to the printed part is genuinely close; with TD
  left at defaults on filaments that differ a lot in opacity, expect the preview to drift. Tuning TD
  (§1e, and the **Object &amp; TD** department of the painter, §6b) pays off here more than anywhere
  else.
- **It is a simulation, not a promise.** The panel says so itself: *"Approximated optical simulation —
  not a guarantee of the final print colour."* Surface finish, lighting and the printer's own
  colour-blending behaviour all move the result.
- Changes **nothing** about the G-code. It is a rendering mode, and switching back to **Filament**
  gives you the standard view instantly.
- The RealColor legend shows **Filament Usage** and **Time Estimation** only — the per-tool tower/cost
  breakdown and the Travel/Retract/Seams toggles belong to the Filament view.

### 20c. The RealView light (2.4.9)

**Where**: the **RealColor** view of the preview.

RealColor now uses the same light model as RealView (our raytraced G-code renderer). Each filament lets through the
colours it doesn't absorb, so a thin yellow over blue turns greenish and a deep colour gets more saturated, the way it
happens on the printed part. Light also spreads a little inside the plastic, and the walls seen at an angle look
thicker, like they do in real life.

**Quality** has two choices, and **Draft** is the default:

- **Draft**: about a second per view. It only looks a few layers deep, so a thick translucent area can look a bit
  off, but the colours are the ones you'll get. Good to find angles and check colours.
- **Full**: looks all the way through the plastic. Very demanding: with a high TD it can take 15–20 s every time
  the view changes.

**Photo mode** always renders at full quality. **Wipe tower** and **Supports** show or hide those in the view.

![Top: the slug before and with the RealView model. Bottom: RealColor with supports, and with supports hidden](docs/images/RealColor-RealView-model.png)

---

## 21. Real prints — what this actually looks like off the bed

Everything above is previews and dialogs. This section is the printed result, so you can judge for
yourself how far the simulation is from the plastic.

### Hilbert Curve × ColorStitch

![G-code preview — three rows of test tiles, each row sweeping the mix ratio of one filament (cyan, red, yellow) against a dark blue, dithered along a Hilbert Curve infill. In G-code view the dither reads as scattered fragments](docs/images/REALPRINTS/RealPrint-01A.webp)

![The same tiles printed. What looked like noise in G-code resolves into continuous tone, because the eye integrates the dither instead of resolving individual lines](docs/images/REALPRINTS/RealPrint-01B_web.png)

This pair is the clearest argument for why the G-code view alone is misleading for this pack, and why
**RealColor** (§20) exists.

### The BIGTEST board

![BIGTEST.3mf printed — a full board of tiles covering many filament pairs, mix ratios and pass structures at once](docs/images/REALPRINTS/RealPrint-02.webp)

![Close-up of part of the same board: smooth blends sit next to tiles where the ColorStitch dither is deliberately coarse enough to read as texture](docs/images/REALPRINTS/RealPrint-03.webp)

The `BIGTEST.3mf` project used for this board is in the fork's GitHub repository, so you can slice and
print the same reference yourself.

### MultiPass gradients

![Two-colour gradient built from stacked Solid passes, with the mix percentage varying per tile](docs/images/REALPRINTS/RealPrint-04a.webp)

![The same construction with a different filament pair — the achievable range depends heavily on the opacity of the two filaments involved](docs/images/REALPRINTS/RealPrint-04b.webp)

### Print vs screen

![A printed part next to the RealColor preview of the same G-code on screen](docs/images/REALPRINTS/realprint-realcolor.webp)

With TD values set correctly for the filaments in use, the match is close. That is the whole point of
tuning TD (§1e) rather than leaving it at defaults.

---

## 22. Photo Mode (2.4.2) — a photo studio inside Prepare

**Where to find it**: **Prepare** → the **camera button** at the bottom of the plate's icon column
(also in the right-click menu on empty space). **Requires Libre Mode** (§4).

A client asks what the part looks like in a different colour. You change it — and now you need a
picture. Opening a real renderer for that is a five-minute detour for a thirty-second question, so in
practice you send a screenshot of the slicer: gantry, grid, Snapmaker logo, toolbars and all.

Photo Mode turns the Prepare viewport into a small photo studio. Your object does not move and does
not change; everything *around* it does.

It changes **nothing** about the model, the settings or the G-code. Esc, the camera button, or
switching to Preview leaves it.

### 22a. The stage

| Stage | What you get |
|---|---|
| **Print bed** | Everything as normal. For when the bed *is* the context you want to show. |
| **Lightbox** | A **cyclorama**: a floor that sweeps up into a back wall through a rounded corner, with no visible seam. The white sweep a product photographer shoots against. |
| **Backdrop** | The floor alone, no wall. For top-down shots. |

On Lightbox and Backdrop the bed, grid, exclusion zones, plate numbers, the Snapmaker logo, the
gizmos and the toolbars all disappear — the logo first, because it is the single most obvious "this
is a screenshot of a slicer" element in the frame. The camera button stays, because it is also how
you get out.

Floor colour, size (as a multiple of your bed) and corner radius are adjustable.

### 22b. Lights

Three: **key**, **fill** and **rim**. Each has a **draggable ball** instead of three number boxes —
drag toward where you want the light and the shadow follows. Azimuth and elevation are also shown in
degrees, so a setup you liked can be written down and reproduced.

The light lives **in the room, not on the camera**. Orbit around the object and the lighting stays
put, the way it would in a real studio. (The normal viewport does the opposite: its light is pinned
to your eye. That is why the object never has a dark side while you spin it.)

Only the key light casts the shadow. Each light has an intensity and a colour tint.

**Presets** sit at the top and do most of the work:

| Preset | What it is for |
|---|---|
| **Neutral (as viewport)** | Identical to the normal 3D view. The default — entering Photo Mode changes the scene around the object, not the object. |
| **Studio 3-point** | Key high to one side, fill opposite to open the shadows, rim behind to separate the object from the backdrop. |
| **Softbox top** | One big overhead source, heavy ambient. The "product on white" look. |
| **Rim / backlight** | Weak key, strong edge light from behind. Sells profile and surface finish. |
| **Flat catalog** | Deliberately boring: almost no shadow, heavy ambient. What a shop listing wants, and what survives being cropped. |
| **Dramatic** | Grazing key, almost no fill. Long shadows — sells geometry rather than colour. |

### 22c. Materials, per filament slot

Each slot gets its own finish, picked from a list that shows the slot's **real colour** beside it:

| Material | Reads as |
|---|---|
| **Plastic** | The default — pixel-for-pixel the shading you already had. |
| **Glossy / resin** | Small, hard highlight. Polished or resin-printed. |
| **Matte PLA** | Broad, weak sheen. |
| **Rubber / TPU** | Almost no highlight at all — which is exactly what makes TPU look like TPU. |
| **Metal** | Highlight tinted by the object's own colour, no diffuse. |
| **Silk** | Half-metallic: a coloured sheen over a coloured body. What silk PLA actually is. |

On a **painted multi-colour object** the material follows the **colour**, not the part. One keyring
body can be matte on the stripes and metal on the lettering, from a single mesh.

> **Metal and Silk look much better with the Environment on** (§22d) — a metal is sold by what it
> reflects. They work without it, reflecting your lights directly, but there is not much *in* the
> reflection until you give them a room.

### 22d. Environment

Off by default. When on, it builds a **virtual room out of your own three lights**, which the objects
then reflect: move the key light and its reflection moves with it. There is a **rotate room**
control, which turns the reflections without moving the lighting — the fastest way to make a metal
look right.

It is off by default on purpose: with it on, Photo Mode no longer reproduces the normal viewport
exactly, and that equivalence is worth keeping as the starting point.

### 22e. Quality, and the floor reflection

| Quality | Shadow map | Floor reflection |
|---|---|---|
| **Normal** | 2048 px | — |
| **High** | 4096 px | available |
| **Ultra** | 8192 px | available |

The higher tiers also **widen the shadow's soft edge** to match the resolution. Raising the
resolution alone would give you a thinner but equally hard edge — better measured, worse looking.

**Floor reflection** mirrors the objects in the floor, stronger at grazing angles than face-on, with
an adjustable strength. It is a genuine reflection of the scene rather than a screen-space
approximation, so it does not fall apart at the object's outline — which is the part of a reflection
anyone actually looks at.

It draws the whole scene a second time, which is why it is gated above Normal. On an **M4 with a
fairly complex model, Ultra with the reflection on runs at 10–15 fps** — fine for framing a still,
not meant for modelling. Drop to High if you want to orbit comfortably.

### 22f. Getting the picture out

**Hide UI for screenshot** clears every control — including the Photo Mode panel itself — for an
adjustable few seconds, so you can grab the frame with your system screenshot tool (⌘⇧4 on macOS).
Esc cancels the countdown; a second Esc leaves the mode.

> **Save PNG** and **Copy to clipboard** are still **disabled here**, as of 2.4.4. The off-screen
> render frames the shot wrongly and a button that writes a broken file is worse than no button.
> The screenshot route above is the supported way in **Prepare**.
>
> **The G-code viewer's Photo Mode does export properly** (§20a) — same lights, plus PNG, clipboard
> and shadows carried in the transparency. If what you want is a file rather than a screenshot,
> that is the route that works today.

### 22g. Presets

**My presets** saves lights, materials, stage, environment and quality under a name you choose.

They are stored **with the application, not in the 3MF**. A lighting setup is your preference as the
person taking the picture — it should follow you across every project, rather than ride along inside
a model file that gets shared and printed. Saving over an existing name replaces it.

### Notes

- **Libre Mode must be on.** Photo Mode is built on the Libre Mode object renderer (shadows, ambient
  occlusion, contact shadows); with Libre Mode off the button does not appear at all, rather than
  appearing and doing nothing.
- **Transparent materials are deliberately not supported.** Showing a client a semi-transparent part
  would be *dishonest* — that is not how it comes off the printer. If you want to see inside a part,
  that is what **RealColor** (§20) is for, where the translucency is the whole point.
- Switching to **Preview**, **Device** or **Project** leaves Photo Mode automatically.

---

## 23. Height Adaptive Effects (2.4.3) — settings that change with height

**Where to find it**: left-side gizmo toolbar → **Height Adaptive Effects**. **Requires Libre
Mode** (§4). Per object.

Orca can already vary settings by height — that is what height range modifiers are. The problem is
that you type a Z into a box and find out where the transition actually landed *after* slicing.

This gizmo turns it around: you draw a curve **on top of the object's real layer bands**, adaptive
layer height included. The horizontal lines in the graph are the layers you are going to get, so
the layer you are affecting is visible while you affect it.

Curves are stored **per object**, so they travel inside the 3MF and go through undo/redo like
anything else. An object with no curve slices exactly as before.

### 23a. Building the list

The panel starts empty. Press **Add**, pick an effect from the list, and it joins *this object's*
effects — so the panel only ever shows what you actually use, no matter how many effects exist.

- **Trash button on a row** removes the effector completely, curve and all.
- **Clear** (at the bottom) empties the curve but keeps the effect in the list.
- Each row carries a **small preview of its own curve** and its point count, which is what keeps a
  list of similarly-named effects readable at a glance.

### 23b. Drawing the curve

Inside the graph: **click** to add a point, **drag** to move it, **right-click** to delete it.
Height runs up the left edge, the effect's value across the top.

- Hovering anywhere in the graph gives a **live readout** of the Z you are on and what the curve is
  worth there — you do not have to grab a point to read a number.
- Dragging a point highlights the matching **band on the object itself**, in 3D.
- **Open Z points** opens a numeric table, one row per point, with the layer number each Z lands
  on — for when you want to type an exact value instead of dragging to it.
- **Presets** seed a shape for the effects that have sensible ones.
- **Refresh layers** re-reads the bands after you change the adaptive layer height profile (§11).

> Z is measured from the **bottom of the object**, not from the bed. If you print with a raft, the
> raft is not part of this axis.

### 23c. Steps or ramp — and the number that decides

**Steps** holds the value constant inside each band and changes it in one jump at a layer boundary;
every point snaps to a real layer. **Ramp** varies it continuously.

Steps is not just the cautious option. Sparse infill deliberately keeps its spacing constant across
layers so the lines stack on the ones below — a width that drifts walks every line off its support.

But what breaks the stacking is the drift **between consecutive layers**, which depends on how
*steep* your curve is, not on it being a curve. A slow ramp moves each layer by a fraction of a
micron. So instead of forbidding ramps, the panel measures yours:

- **Line shift per layer** shows how far the infill of one layer lands from the one below, at the
  far edge of the object, as a percentage of the line width. It turns amber above roughly 25%.
- **Staircase** turns your ramp into that many layer-aligned bands, keeping the shape while giving
  the lines back their constant spacing inside each band.

A **shortest-band warning** also appears in steps mode: under about four layers, the jump costs
more than it gives.

### 23d. The effects

| Effect | What it is for |
|---|---|
| **Sparse infill width** | Thin lines low down where the infill has to support the solid above it, thick lines deep inside where nothing rests on them. Same density, same material, less time. |
| **Outer wall width** / **Inner wall width** | Wall thickness following the height. |
| **Fuzzy skin thickness** | Texture that is born and dies with the height. |
| **Fuzzy skin point distance / noise scale / octaves / persistence** | The texture's *character* changing with height, not only its depth. |

Only the three line widths that **stack** are offered. Internal solid infill and top surface were
wired up, looked at, and deliberately taken back out: a ramp there varies the width of the very
surfaces the eye reads as flat, which is not something a print wants.

Two things worth knowing:

- **Fuzzy skin thickness reaching 0 switches the fuzzy skin off** for that layer, rather than
  merely flattening it. A zero-amplitude fuzzy would otherwise still resample every perimeter into
  thousands of points: same printed result, much fatter G-code.
- The curves **scale** fuzzy skin, they do not turn it on. If fuzzy skin is off for the object, the
  panel says so rather than letting you slice and find nothing changed.

### 23e. What it does to a real print, measured

A 26.6 mm cube, 0.2 mm layers, 25% crosszag infill, one curve on **sparse infill width**. Reading
the numbers back out of the G-code layer by layer:

| | near the bottom | through the middle | up near the top |
|---|---|---|---|
| line width | 0.43 mm | 0.66 mm | 0.39 mm |
| line spacing | 1.53 mm | 2.47 mm | 1.40 mm |
| lines in the layer | 45 | 27 | 50 |
| **density** | **25.0%** | **25.0%** | **25.0%** |

The density does not move on any of the 135 layers. What moves is the width, and the spacing
follows it, because `line_spacing = flow spacing / density`. So the widest band prints 27 lines
where the top prints 50, out of the same grams, and its cell is a little over **three times the
area**.

That last part makes it a structural control as much as a speed one. A cell three times the area
built from struts nearly twice as thick is a different lattice at the same weight. Put the open
band where you want the part to give and the fine band where you want it stiff and you have a
damper, a clip, a bumper or a foot, out of one object with no modifiers and no boolean surgery.

> **Density itself is not on the list.** The width moves and the density holds, which is what keeps
> the grams constant. If you want a genuine density change with height, that is still a height
> range modifier.

### Notes

- A setting driven by a curve is **greyed out** in the object's settings panel, so the same value
  is never being set from two places at once.
- A curve needs **at least two points** to mean anything. One point is a constant, which is what a
  plain per-object override is for.

---

## 24. Support Zones (2.4.4, rebuilt in 2.5.1) — supports you aim

> **Requires Libre Mode** (§4). Left toolbar, **Support Zones**. [Its page](https://sebsucmor-alt.github.io/OrcaFS-NeotkoCM/tour/support.html#zones) has two demos.

You say what to hold up **and where the column comes down**. A stock support enforcer is a box: it says what to support, and everything about it below the object is thrown away, so the column falls straight down wherever you put it.

| Stock enforcer block | With a support zone |
|---|---|
| You draw a box. The slicer routes the column its own way, straight down, and the only way to find out what you got is to slice and look. | You point at the surface, then at the landing. You see the whole pillar before you create it, and what you draw is what prints. |

These are supports you think about. The tool measures, draws and warns, and it never plants anything you did not ask for. Automatic supports already exist and they are one checkbox away.

There are two ways to say what to hold up: **Square** for flat surfaces and **Choose** for tips, hair and awkward shapes.

### Square: a pillar under a surface

Point at a surface that faces down and the whole pillar is drawn under the cursor, down to the bed. Click to take it. When several surfaces are stacked there, the mouse wheel goes through them.

![Square in three steps: pick the surface and the whole pillar is shown; open the foot and the base widens; sliced, the column follows the drawing](docs/images/SupportZones-251-square.webp)

*Square: the pillar shown before you click, the foot opened, and the sliced column.*

| Control | What it does |
|---|---|
| **expand** | The side of the square, up to 200 mm. It can be rough: the slicer trims the support away from the model on every layer. |
| **roof** | How high the top may climb above the point you picked. It stops a big square from going up a tip or a wall. |
| **head** and **foot** | How wide the pillar is where it holds and where it stands. Set them different and it tapers: narrow below saves material, wide below is steadier. |
| **lean** | The angle of the leaning stretch. See below. |

The roof is a flat plane tilted like the surface you picked, and the column widens towards the shape you drew at the lean angle. A pillar may pass through the part: the tool tells you, and that stretch is simply not printed.

### Choose: tips, hair and spikes

Brush over the tips with a circle on screen. **What lights up yellow is what a click takes.** Only surface that faces down is picked, and only what is joined to the closest tip, so the hair behind is left alone. The cursor can even be in the air next to a tip. Hold Shift to take away.

![Choose in six steps: brush the tip and yellow is what you take; the stump goes straight below; move it and the leg leans at 45 degrees; a lower lean gives a longer leg; a wider body; sliced, the leg prints as shown](docs/images/SupportZones-251-choose.webp)

*Choose: brush the tip, place the stump, lean the leg, and it prints as drawn.*

| Control | What it does |
|---|---|
| **brush** | The size of the circle around the cursor, in pixels on screen. |
| **zone** | How deep the brush reaches behind the closest tip. |
| **tip** | How wide the support is where it touches. |
| **body** | How wide it is on its way down. |
| **stump** | How wide each foot is where it stands. |
| **One pillar per island** | Every separate patch you painted gets its own pillar, as its own zone, so you can lean it or move it later. |

Each tip gets its own roof at its own height, travels to the stump on its own and joins the others when they meet, into **one trunk**. The first stump is planted for you, under the centre of everything you painted, and one is nearly always enough. With several it comes down as **legs**, one for each stump, like a tripod.

The column closes while it travels, so leaning far costs less filament. If a wall is in the way, it slides down next to it to the bed.

![Three cases, before and in 2.5.2: two tips that reach one stump, a leaning column that uses less filament, and a column that slides down a wall to the bed](docs/images/SupportZones-252-trunk.webp)

*The same three cases before and in 2.5.2, cut from the sliced G-code.*

In an assembly the brush skips the faces that rest on another part.

### Where it lands, and the lean

The landing is placed for you, straight below. **Move it again** lets you put it somewhere else: the bed, or a lower surface of the part. The pillar then leans at the angle you set, reaches a **knee**, and drops straight down from there.

45° is the default. The tool recommends a limit for your layer height and line width, because a column can only step so far sideways from one layer to the next. You can go past it, up to 75°, and it tells you what that asks for: above 50° enough width and top gap, above 60° low speed.

| Word | What it is |
|---|---|
| **Lean** | The angle, measured from the vertical. |
| **Recommended limit** | `atan(0.75 × support line width ÷ layer height)`. A thicker layer means a lower limit. With adaptive layer height the thickest layer counts. |
| **Reach** | How far to the side the foot can sit: the height under the surface times the tangent of the lean. |
| **Knee** | Where the lean ends and the straight drop begins. A straight pillar has none. |

**You see the route.** Every leg is drawn while you work and stays drawn with the tool closed: cyan reaches its foot, red does not. **Show routes** hides them.

### What still needs holding

**Green** marks surface facing down that a zone has caught. **Red** marks surface that leans past your angle and sits in no zone. They are drawn through the part, so you also see the gap behind the model. **View from below** puts the camera under the part, where these surfaces are.

Red means it might need support. It does not mean that it does: where the model meets the bed it often shows red and prints fine. That call is yours.

### Cut supports

Draw a polygon on screen and everything behind it, in the direction you are looking, gets no support. That includes columns coming down from above, which a normal support blocker lets through. Turn the view first, because the cut goes through the whole part.

![Three steps: a pillar under a bridge, a cut drawn on screen over its lower left part, and the slice with that part of the support gone](docs/images/SupportZones-252-cut.webp)

*A pillar, the cut drawn from the front, and what prints.*

Cuts can be merged into one, or taken out of the zones for good with **apply to zones**. After that those zones can no longer be reopened. Cuts work on normal and snug supports, not on tree supports.

A cut goes 5 mm past the part on each side. A zone that sticks out further keeps that slice, so check it from an angle.

### The filament of the roof

Each zone can use its own filament for the roof, the part that touches your model. A soluble roof gives you a clean underside while the body stays in whatever is cheap. Every layer that has both needs a tool change, and that purge goes to the wipe tower.

Zones that touch and share their settings print as one column.

### It sets the object up for you

Opening the tool sets the support style of that object to **Snug**, so a leaning column slides instead of coming out in steps. The first pillar writes the rest, and only what you have not set yourself. You can see and undo all of it in the object list.

| Setting | Value |
|---|---|
| Support type | Tree supports become normal, keeping auto or manual |
| Top gap | 0.2 mm |
| Support walls | 1 |
| Interface layers | 3, solid |

Tick **only my zones** if you do not want the automatic supports on top of yours.

### Reopen a zone

Press the pencil on its card and everything comes back: what you picked, the landing, the stumps and the angle. Change it and press **Apply changes**. Nothing is written until then, and one edit is one undo.

That works while the zone is **locked**. If you move, turn, scale or duplicate it with the ordinary tools it becomes a normal support block: it still prints, but it can no longer be reopened.

### Why this instead of tree supports

A pillar is one column that goes where you put it, and the head prints it in one place and moves on. Tree supports branch, and each branch is one more island on the layer, with its travel and its retraction. Fewer retractions is faster, and much kinder to flexible filaments and the ones that take up moisture. You also decide where the foot lands, so it can stay off a delicate surface.

### What to know before you use it

- It was printed in 2.4.4 and 2.4.5. The shape was rebuilt in 2.5.1 and 2.5.2. That part is tested by slicing and has not been printed yet.
- Choose zones saved before 2.5.2 print with the new shape of the trunk. Slice and look before you print them.
- Square grows in width and length at once.
- A stump too far for the lean is not reached. The tool says so: bring it closer, or raise the lean.
- Zones made before 2.5.1 with Whole patch, Round or Paint still open and print.

---

## 25. Overhang Shadow (2.4.5) — the wall an overhang lands on

> **Requires Libre Mode** (§4). Verified in the G-code and printed.

Orca slows the outer wall of an overhang down and turns the fan on it. The inner wall right behind
that overhang went down a few seconds earlier at full inner wall speed, because the slicer measured
it as supported. It is supported. The wall it has to hold up is not.

So the anchor for the overhang is the fastest, least controlled bead in the area, and everything the
overhang settings do is spent landing carefully onto it. If the layer below came out perfect then the
overhang above is well anchored and none of this matters. That assumption is the thing worth removing.

### How it works

Orca decides how much to slow a wall by measuring how far each of its points sits from the edge of
what was printed underneath (`estimate_extrusion_quality()` in `GCode/ExtrusionProcessor.hpp`). The
measurement is a signed distance: negative while the point is over solid material, positive once it
is over air. The overhang speed bands are that distance cut into ranges.

The whole feature is one piece of arithmetic on that number. The wall being protected sits one line
width further out than the one being measured, so adding **ratio × reach** to the distance walks the
inner wall that far towards its neighbour and lets the existing grading do the rest. At 100% it is
graded exactly as the overhanging wall it supports. The overhang fan follows on its own, because the
fan reads the same measurement.

Away from an overhang it costs nothing and there is nothing to detect. A wall with solid material
under it sits far inside that boundary, and shifting it one line width does not move it into another
band. The geometry does the filtering, so there is no region to compute and no extra pass.

### Controls

| Control | Default | What it does |
|---|---|---|
| Slow down inner walls next to overhangs | Off | The feature. Needs **Slow down for overhang** on, which is the machinery it feeds. |
| Inner wall slowdown | 30% | How much of the neighbour's treatment this wall borrows. 100% grades it exactly as the overhanging wall, fan included. |
| Inner wall reach | 200% | How far outwards to look, as a percentage of line width. 100% is the wall immediately next to this one. |

Changing any of the three exports the G-code again without reslicing the plate.

### The print

The test plate is a row of overhang steps from 70 down to 45 degrees, printed twice with everything
else the same, once with the box off and once with it on. The undersides come out visibly better on
the second one, by more than the size of the change would lead you to expect. The overhang comes out
better because the bead it lands on was printed better.

![Four panels. Top left and top right show the same overhanging nose in the Gcode speed view, off and on: off, only the outermost line is blue and the wall behind it stays at full speed; on, the blue band widens to take in the wall behind it and the tip slows further. Bottom right is the SLOWINNER test plate, two copies of a row of overhang steps from 70 down to 45 degrees. Bottom left are photographs of the printed steps seen from underneath](docs/images/Inner-Slowdown.png)

### Where it does nothing, measured

On the first model this was tested on, 96% of the inner wall running within 1.3 mm of an overhang was
**already** being slowed by Orca on its own, median 50 mm/s against 200 elsewhere, and that median was
the same with the feature off.

The window is narrower than it first looks and worth stating plainly. Grading starts about a quarter
of a line width past the edge, and the inner wall sits a full line width behind the outer one, so the
inner wall does not start slowing by itself until a layer steps out by more than roughly 1.25 line
widths. Below that the outer wall is over air while the inner one is still at full speed, which is
the case this exists for. Above it, Orca was going to slow both anyway.

It has no effect at all when walls print outer wall first, since then the inner wall goes down after
the overhang and there is nothing left to anchor.

Someone asked upstream for this kind of control and the request closed with no answer,
[OrcaSlicer #3891](https://github.com/OrcaSlicer/OrcaSlicer/issues/3891).

---

## 26. NeoStroke (2.4.6, debug mode only) — walls planned as strokes, for lettering

**NeoStroke** is a fourth wall generator, next to Classic, Arachne and NeoArachne. It exists for one
job: small raised lettering and thin strokes, the case where the other three leave holes.

> ### ⚠️ Debug mode only, and it means it
>
> **NeoStroke does not print reliably yet.** It is published so people can look at it and help, not
> so it can be used on parts that matter. Reading the toolpaths and understanding how the wall
> engine works is part of using it. If you are not going to check the G-code before you print, this
> is not for you.
>
> Since 2.4.7 it takes **one key**: tick **Preferences → Enable NeoStroke wall generator (unstable)**.
> Libre Mode is no longer needed. (In 2.4.6 the checkbox was missing from the Preferences window.)
>
> The same key can be turned with the environment variable **`ORCA_DEBUG_NEOSTROKE=1`** before Orca
> starts (`ORCA_DEBUG_ALL=1` covers it too). The checkbox and the variable do the same thing: they
> open the same channel. The checkbox applies straight away, no restart.
>
> Without the key, picking **NeoStroke** in the wall generator dropdown shows a warning and offers
> to put the setting back to Arachne. The engine has the same check, so a project file or a
> command line carrying `wall_generator = neostroke` falls back to the normal NeoArachne path and
> says so in the log.

### 26a. What it actually does

Every other generator builds a wall as a **loop** and then works inwards, loop after loop. On a
letter 1 mm wide that runs out of room after the outer wall, and whatever is left over gets handed
to gap fill, which breaks it into short strokes with a start and a stop on each one.

NeoStroke keeps the outer wall from Classic and then throws the loops away. It takes the **middle
line of the shape** (its skeleton) and lays beads **along** each stroke of the letter, as many as
fit side by side, with the width following the room available. The stem of a T is printed as one
long path down the stem, not as a ring around it.

The outer wall is always Classic. There is no setting for it.

### 26b. Turning it on

1. In **Preferences**, tick **Enable NeoStroke wall generator (unstable)**. (Or start Orca with
   `ORCA_DEBUG_NEOSTROKE=1` instead; same effect.)
2. **Quality → Wall generator** now accepts **NeoStroke**.
3. The **NeoStroke** section appears below the dropdown with three controls, and a button for the
   rest.

The probe line for each layer is written to `/tmp/neotko_logs/neostroke.log`: island count, stroke
and path counts, how much area was left uncovered, how much of it was wide enough for a real bead,
and the widths that came out. That file is the first thing to read when a layer looks wrong.

### 26c. The three controls that matter

| Control | Default | What it does |
|---------|---------|--------------|
| **NS — thinnest line at tips** | **23%** of reference | How thin the tip of a stroke may get. |
| **NS — widest line allowed** | **175%** of reference | No line is ever wider than this. A line much wider than the nozzle does not lie flat and its edges stop merging with the neighbour. |
| **NS — join line ends (no flow stops)** | **on** | The lines of a stroke are joined at its ends and printed in one go, instead of stopping and restarting the flow at every turn. The join runs straight across the end. |

"Reference" is **NS — reference line width** (0.3 mm by default), the width every NeoStroke
percentage is measured against, except **NS — thinnest printable line**, which is a percentage of
the nozzle.

**Two things that changed in 2.4.7 and matter more than any single control:**

- **NS — fewer lines where it narrows** (Advanced, on). A stroke no longer keeps the same number of
  lines along its whole length. Where it narrows, lines drop out so none goes below **NS — thinnest
  printable line**, and a dropped line tapers out while its neighbours take its room. Rings keep one
  count all the way round.
- **Infill/Wall overlap now applies to NeoStroke.** NeoStroke reaches under Classic's outer wall by
  that percentage. That closes the small pockets the wall leaves at inside corners, which were the
  holes in letters like B and E. 20 % worked best on our test plates; 35 % started to push neighbouring
  letters into each other.

Everything else lives behind **Advanced options…**, in a window with the path viewer beside it
(§26d). The defaults there are the ones from the best test plate to date, so a first slice needs
nothing changed.

### 26d. The path viewer

The **Advanced options…** button opens the remaining controls, grouped (line widths, shape, extra
flow, path order and travel), next to a live drawing of the
paths NeoStroke plans, without slicing. Change a number on the left and the drawing on the right
follows. It is the same panel that used to sit under *Wall generator* as the NeoArachne
**Preview Lab** (§8d), pointed at NeoStroke instead.

The window also carries **Classic wall and its overlap**: Orca's own `outer_wall_line_width`,
`inner_wall_line_width` and **Infill/Wall overlap**. They are there because the width Classic takes
for the outer wall is exactly the room NeoStroke does not get, so it is the one number that moves
every path at once, and it is worth seeing that happen.

**What the drawing shows.** The viewer draws each bead at the width its **flow** implies, not at the
width written in the G-code comment. They are usually the same, but a few settings add material
without changing the stated width (NeoStroke's **extra flow on wide lines** is one), and on those the stated
width would tell you nothing. The dump prints both: `w=` is what goes into `;WIDTH:`, `flow_w=` is
what actually lands.

**Matching a layer against the G-code.** The layer slider is a layer number, and its label reads
`Layer 14/15 · Z 2.85 mm`. That Z is the same number the G-code writes in its `;Z:` line for that
layer, so the two can be put side by side without any arithmetic. Only layers whose slicing plane
falls inside the object are offered, and a plane outside it now says so instead of quietly showing
a different layer.

**Picking islands.** The viewer can only plan 8 separate islands at a time, because planning thirty
of them on every tick of the layer slider leaves the panel hanging. A plate of letters passes that
count immediately. When it does, the viewer draws the islands instead of giving up: click the ones
you want and it plans only those. Click a picked island again to drop it. Picking nothing means all
of them, which is the old behaviour.

The choice is stored as a point inside each island, not as a position in a list, so it survives
moving the layer slider. Islands are recalculated at every Z and their order changes, so a list
position would quietly point at a different letter. If you move to a height where none of the picked
islands exist, the viewer says so and asks you to pick again. Taking a new snapshot with **Use
current selection** clears the choice, since the stored points belong to the old mesh.

One limit remains: the geometry is a snapshot of whatever object was selected when you pressed
**Use current selection**, so moving the object on the plate does not update it until you press it
again.

### 26e. Where it stands

What has been measured, on test plates:

- On thin strokes it covers ground the other engines leave empty, and with fewer separate paths,
  which means fewer starts and stops.
- A letter comes out clean when roughly **95%** of its interior is covered by a real bead. Below
  about **60%** it comes out with holes. That number can be read off the log without printing
  anything, which is the point of the probe.

What is not settled:

- **Flow cuts.** The paths are continuous on screen, but the emitted G-code still breaks into more
  short moves than it should in places, and a break in the flow shows on the part.
- It has not been through a wide enough range of shapes and nozzle sizes to say what it does
  outside small lettering. On bold text, Classic or Arachne is still the safer answer.

This is why it is behind the gate. When it prints reliably the gate comes off.

---

## 27. Surface Cut (2.5.2) — pieces that print lying flat, and click together

The Cut tool slices with a plane. A neck, an arm or a face rarely ends on a plane, and the pieces it leaves are
often awkward to print. **Surface Cut** splits the model along a curve you draw on it.

- **Where:** toolbar of the 3D view, last icon, the figure with a cut across it. No gate.
- **Ring:** drag a line across the model and you get the whole loop around it. **Draw:** click point by point
  on the surface and close the loop on the first point. Drag any point afterwards, or click on the line to add one.
- Several cuts at once, each with its own settings if you want.

Anything you can draw a line around can be its own piece: arms and hands with two rings, an eye or an ear point by point.

![A ring on the upper arm and another on the wrist, then the arm and the hand cut off, with their two clips](docs/images/SurfaceCut-252-parts.webp)

![Point by point around an eye: click around it, close it on the first point, drag a point to adjust it, and the eye is its own piece](docs/images/SurfaceCut-252-points.webp)

*Real cuts by the same engine, with the lines drawn on top. Figure and bust: design by Neotko.*

![Four steps: draw a line around a head, the cut ends in a flat base with four slots, the face prints lying down, and the clip that joins them](docs/images/SurfaceCut-252-bust.webp)

*A real cut on a 160 mm bust, with its four clips. Bust: design by Neotko.*

**Cut shape: how the cut goes inside**

- **Easy print** (default): the cut goes into the model and ends in a flat base, so the piece can lie on the
  bed. It tries many directions and depths and keeps the one that needs the least support.
- **Flat base:** the same, by hand, with *Depth*, *Wall*, *Tilt up* and *Tilt side*. It starts from what Easy print found.
- **Curved:** a tight skin across your line, as if you closed it with a membrane.

One example, the face of a 160 mm bust at 0.2 mm with tree supports: with the curved cut, 70 g and 4 h 17 min,
12.8 g of it support. With Easy print, 60 g and 3 h 46 min, with no support.

**Connectors**

| Connector | What it is |
|---|---|
| **None** | A clean cut, to glue. |
| **Pin** | One piece has the pin, the other one its hole. Round, hex, square or triangle. |
| **Dowel** | A hole in both pieces and a loose pin, printed apart. |
| **Clip** (default) | A loose clip with two arms at each end. Push it in and it clicks, no glue. It prints lying down, so its layers run along the arms. |
| **Snap** | The same click, with the arms growing from one of the pieces. |
| **Magnet** | A round hole in both pieces for a disc magnet: 5 x 2, 6 x 2, 6 x 3, 8 x 3, 10 x 2, 10 x 3, or your own size. |

- **Clip and Snap:** *Soft click*, *Medium* or *Firm*, and *Comes apart* if you want to take the pieces off again.
  The panel tells you how much each arm stretches and whether PLA can take it or you need PETG.
- **Magnet:** the holes are a hair deeper than the magnet, so the faces always close. Glue them in (*Clearance* 0.10)
  or press them (0.05). **Mind the poles:** stack your magnets and draw a mark on the top of each one. In the piece
  with a small dot next to the hole, glue them mark up; in the other piece, mark down. A cut with room for only one
  magnet also gets a small *Guide pin*, so the piece does not turn.
- **No support inside the holes:** in the piece that prints standing up, the magnet holes end in a point and the clip slots
  go diagonal.

Every cut can have several. Drag one to move it, ⌥ + click (Alt on Windows and Linux) on the cut to add one, and
the same on a connector to remove it. If one does not fit where you leave it, it moves to the nearest good place.

![The panel in four steps: Ring draws the line, Easy print finds the flat base with magnets chosen, Flat base sets it by hand, and the two pieces lie on the plate next to their clips](docs/images/SurfaceCut-252-steps.webp)

*The panel, step by step. Pictures 2 and 3 have Magnet chosen, picture 4 was cut with Clip. Bust: design by Neotko.*

**Good to know**

- Colours, recipes, stickers and the rest of your painting stay on each piece, and no piece comes out open: if
  one did, the tool refuses to cut.
- **Red dots** mean the two sides are still joined somewhere (a lock of hair, an ear). Move the line a few
  millimetres, or add a second cut.
- A big head on a thin neck still asks for support, cut it as you like: the base is only as big as the neck.
- A model made of many separate shells is cut only where your line touches. Merge them first (Remesh, or a union).
- The lines you draw live while the app is open. They are not saved in the 3MF; the pieces are.
- **New: the clips and the magnets are not print tested yet.** The sizes come from calculation and were checked in the
  sliced G-code. Print a small test before a big model, and tell us how they fit on your printer and filament.

---

## 28. NozzleAutoTune (2.5.2) — a different nozzle on each head

> 🧪 **Experimental, PLA only so far.** Working and tested on real prints (0.2 + 0.4 on the U1), but it
> needs many more prints from users before we call it done. Feedback welcome.

The U1 has four heads, so it is the natural machine for fine detail and fast bulk in the same print: a
0.2 nozzle for lettering or eyes, 0.4 for the rest. Until now the slicer kept one nozzle size for all
heads. NozzleAutoTune lets you mix them without touching the printer profile.

![Use as virtual nozzle: each head with its own size, and close-ups of the lines](docs/images/NozzleAutoTune-252-virtual-button.webp)

- **One click:** in the sidebar, change *Diameter* on one nozzle tab. The usual warning now offers
  **Use as virtual nozzle**: only that head gets the new size, the printer profile and the G-code header
  keep the declared one (0.4 on every head), so the printer sees a normal job. Once Virtual nozzles is on,
  every change there is virtual. Choose the declared size again to make a head plain.
- **Automatic adjustment (on by default):** every line width is the automatic one for the real nozzle,
  and wall loops change to keep the wall thickness (2 loops on a 0.4 become 4 on a 0.2). Change a nozzle
  and every object follows; nothing to adapt by hand.
  - **Width %** per nozzle, and one **Imaginary layers width %** for MultiPass, Sandwich, ColorStitch,
    PathBlend and stickers.
  - **Base** per nozzle: *Factory* (Orca's automatic width) or a Snapmaker process preset of that size,
    for example *0.12mm Standard* for the 0.2. Its line widths become the 100 % of Width %, read again at
    every slice, so updated Snapmaker profiles are followed. Only the widths are taken from it.
  - Turn it off for manual mode: the process and object widths are used, and **Adapt objects** sets
    widths (with a drag bar showing the usable and best range) and wall loops object by object.
- **What follows the real nozzle, per head:** line widths, maximum flow (the 0.2 starts at
  **5 mm³/s**), nozzle temperature (new **Temp** column; a 0.2 at 7 mm³/s printed clean at 230 °C),
  minimum and maximum layer height (the 0.2 goes up to 0.20 mm), first layer (the thickest nozzle sets
  it, finer nozzles split it into equal layers printed as first layer), retraction, supports, brim and skirt.
- **Every multi-colour mode:** MultiPass and Sandwich passes, their walls (perimeter override), ColorStitch,
  PathBlend ramps and caps, sticker colours and their depth layers, painted and mixed filaments: each line
  is laid with the line of the head that prints it, not the one of the object underneath.
- **Saved with the project:** the 3MF keeps the Virtual nozzles settings and restores them when opened.
- **After slicing,** a green note says which heads are virtual and what changed (outer wall before and
  after, flow), and reminds you to mount the real nozzles.
- **Where:** *Bed and Nozzle Extras* (under *Bed type*), tab **Nozzles**. An orange *Virtual nozzles ON*
  line under the button tells you it is on.
- **Your change-filament G-code:** for a slower pre-extrusion on the 0.2, add `SPEED=50 LENGTH=10` to
  `SM_PRINT_PREEXTRUDE_FILAMENT` when `nozzle_diameter[next_extruder] < 0.3`.
- **Switch off:** the G-code is exactly what it was before.

![The panel and a mixed 0.2 + 0.4 print](docs/images/NozzleAutoTune-252-panel-print.webp)

---

## 29. Vector mode, SVG decals and Shape mask (2.4.9)

### 29a. Shape mask with curves

**Where**: Painter → **Pro Mode** → **Shape mask** (it replaces Polygon mask).

Draw a shape on the part and paint exactly what's inside it, with smooth curves instead of straight segments:

- **Click** places a corner point, **click and drag** places a curved one and pulls out its handles, like in a
  vector drawing program.
- Click the first point to close the shape. It doesn't paint yet: it stays on screen, filled with the colour of the
  selected filament, so you can still move points and handles, or click on the outline to add a point.
  **Alt + click** turns a point from corner to curve and back, **Alt + drag** moves one handle on its own.
- **Apply** paints it, **Erase** removes the paint inside, **Cancel** (or right click) drops it. Each Apply is one
  Ctrl+Z.
- **Keep shape after Apply** leaves it on screen, so you can paint the same shape again with another filament or
  nudge it and paint again.
- **Lock view** (on by default) freezes the camera while you draw. The shape lives on the screen, so moving the
  camera would make it miss the part; with the lock off, moving the camera drops an unfinished shape.

The Rectangle and Shape masks also stopped painting through the part: only what you can see gets painted, not
the inside of a hole or a wall hidden behind another bit of the model.

![Shape mask on a Godzilla foot: the curved shape with its handles, closed and ready to Apply](docs/images/Painter-Shape-mask-curves.webp)

![The same foot sliced: two colours painted with one shape, the second one with Keep shape after Apply](docs/images/Painter-Shape-mask-sliced.png)

### 29b. Vector mode and SVG decals

**Where**: the multi-material Painter now has two modes at the top of its panel, **Brush** (key **B**) and
**Vector** (key **V**). Brush is the painter you know. Vector is for shapes and SVG files, placed and painted in
one go.

![Three SVG decals on a skull in Vector mode: a clown face, the Decals list and the panel](docs/images/Decals-clown-anim.webp)

**Load an SVG and paint it in its own colours**

- **Load SVG...** reads the file with the same engine as the Stickers: every colour of the SVG gets its own row,
  and each row picks the filament (or Mixed Filament) it paints with. The eye on a row leaves that colour out,
  so whatever is under it stays as it was.
- Drag inside its frame to move it, and use **Scale** and **Rotate**. **Deform corners** gives you four handles to
  bend it in perspective, like a sticker pressed onto a slanted face. Straight lines stay straight.
- Painting is fast: a multicolour SVG on a model of a million triangles applies in under a second.

![Two clown SVGs and a sticker laid on a head with On surface, before applying: each SVG outlined in blue](docs/images/Decals-clown-preview.webp)

![The same three decals applied: the clown face painted on the head in four filaments](docs/images/Decals-clown-applied.webp)

**Parts: pick any piece of the SVG**

- **Pick parts**, then click a piece of the SVG to select it (Shift + click adds or removes one). The selection
  is outlined in orange.
- The **Selected** row gives those pieces their own filament (or **Colour** to follow their colour row) and an
  eye to switch them off. A piece that is off lets through what the SVG has under it. **Reset** puts them back.
- The **Part list** shows the parts you changed or selected, or all of them. Hovering a row outlines that part.

**Decals: the SVG stays where you put it**

- **Pin to view** keeps the SVG as a **decal** of the object, seen from that camera. It's saved in the 3mf and
  follows the object when you move it.
- Every decal is a row in the **Decals** list: show or hide it, lock it, change the order, and **Apply**,
  **Erase**, **Edit** or **Delete** it. **Apply all** paints them all in order, the ones lower in the list on top.
- **Projection**: **Perspective** projects from the eye you pinned it from, like the camera saw it. **Parallel**
  keeps the same size at any depth.
- **Depth**: **First surface** paints only what the rays meet first. **Through** paints every surface they cross,
  folds and hidden faces too (and the back of the object).
- **On surface** shows every decal laid on the model, exactly where it will paint. Turn it off to see them as
  cards floating around the object.

![The painted skull with the clown decal hidden in the Decals list](docs/images/Decals-skull-applied.webp)

![The clown decal shown with On surface: laid on the skull exactly where it will paint, outlined in blue](docs/images/Decals-skull-preview.webp)

**Move, turn and scale on the model**

- **Move on object**: drag on the model and the decal slides over it, wrapping around the object. You see live
  where it lands.
- **Turn** and **Size**, or with Move on object on: **mouse wheel** to turn, **Shift + wheel** to scale.

**Mirror**

- **Left/Right**, **Front/Back** and **Top/Bottom** paint mirrored copies through the centre of the object. Two
  of them give three copies. The copies follow the decal and show on the model before you apply.
- **Keep readable** places the copies on the other side without flipping them, for text and logos.
- **Mirror centre**: **Pick on object** to set where the mirror planes cross (an orange mark), for a model that
  isn't centred in its box.

![Mirror Left/Right: one ornament SVG placed on the skull, its mirrored copy shown in blue on the other side](docs/images/Decals-henna-mirror.webp)

![The ornament painted twice, mirrored, from one decal](docs/images/Decals-henna-result.webp)

**Draw your own shapes**

- **Draw shape**, right under Brush and Vector, then click on the part: the same curved Shape mask as in Pro
  Mode. **Close shape** and **Apply** it, or **Save as decal** to keep it like an SVG.
- A shape saved as a decal keeps its points: **Edit** it, then **Edit points** to move its points and handles
  again, and **Save** to update the same decal.
- Until you press Draw shape, dragging on the model turns the camera as usual.

**Mirror brush**

- In **Brush** mode, **Left/Right**, **Front/Back** and **Top/Bottom** repeat every brush stroke on the
  mirrored side, through the same orange centre as the decal mirrors. Dashed rings show where the copies land.
  Works with the Circle and Sphere brushes.

**More control over the SVG**

- **Width** and **Height** stretch the SVG along one axis only.
- Small SVGs enlarged a lot now keep smooth curves.

In Brush mode, **Show decals** keeps them on screen as a reference while you paint by hand.

---

## 30. Vector Brush and Clay (2.5.0) — draw on the model and give it volume

### The painter, reorganised

**Where**: the painter (Color painting). Three tabs on top: **Brush** (key **B**), **Vector** (key **V**),
**Clay** (key **K**), plus **Vector Brush** (key **P**).

- One **Decals** list shared by Vector and Clay. Every layer has an **eye** (show or hide) and a **lock**
  (no moving or editing by accident). **Shift + click** marks several layers.
- **A small bar on the canvas**, over the selected decal: move, ✓ done, pencil (edit), drop (paint it on
  the object). It stays see-through until you put the mouse on it.
- While you edit on screen, a floating **✓ / ✕** accepts or cancels, so you don't have to go back to the
  panel.
- **Merge N layers**: Shift + click two or more layers and merge them into one decal. Each colour keeps its
  filament. Only for layers placed from almost the same view (15° or less), you get a warning otherwise.
- **Duplicate**: copies the selected layer right under it, same place and settings.
- **Mirror** buttons are now icons: left/right, front/back and up/down. Green = on, the tooltip says which
  plane.
- **Through depth** (Vector, with Depth Through): how deep the paint goes through the object. With
  15 to 20 mm the colour reaches the walls and the bottom of a hollow without coming out at the back.
- The mouse wheel is always the camera, also while you drag a decal.

### 30a. Vector Brush

**Where**: the painter, **Vector Brush** tab (key **P**).

Draw free hand on the object and the stroke comes out smooth and natural, like a drawing app. The tick
saves the strokes as a vector decal, so it gets colours, mirror and Clay like any SVG.

- **Quill** stroke engine (default): exact quadratic curves with few nodes. Method by
  **Gabriel Suchowolski (microbians)**, MIT: <https://github.com/microbians/bezier>,
  <https://github.com/microbians/sktch>, maths at <https://microbians.com/math>.
- **Styles**: Natural, Quill ink, Pen, Marker, Dirty ink, with Width (Speed, Ink, Constant), Inertia
  and Drops.
- **Each stroke keeps its own knobs and its own filament.** Change Size, Style or the filament and only the
  next strokes change. Paint hair in one colour, switch filament and paint a clean line over it, then
  press the tick once: you get one decal with one zone per filament. Where strokes overlap, the newest one
  wins, the way layers work in a drawing app.
- **Tool**: Brush (free hand), **Line** (click point by point, click and drag pulls out a curve, Alt for a
  corner, Enter or a click on the first point finishes it), **Wrap** (Experimental, see below) and
  **Eraser** (key **E**).
- **Eraser**: erases every stroke it goes over, whatever its filament, and never destroys anything: **Undo
  stroke** brings it back (one pass = one step). **Alt + click** a stroke to edit its knobs.
- **Ctrl+Z** inside the brush takes back the last stroke or point, not the decal you saved before.
- **Preview** box under the knobs: the next stroke as it will come out with these settings, in the
  filament's colour.
- The view stays put while there are unsaved strokes, so they land where you drew them. An orange line
  says so.

### 30b. Brush effects

**Where**: Vector Brush, **Effect**. A drop down with a live picture of every effect.

| Effect | What it does | Knobs |
|---|---|---|
| Plain | the stroke as it is | |
| Hair / fur | strands that grow out of the stroke | Density, Length, Root, Lean, Randomness |
| Stipple | the stroke made of dots | Density, Dot size, Edge falloff |
| Dashed | dashes and gaps along the stroke | Dash, Fill |
| Grass | blades standing up from the stroke | Density, Length, Root, Sway, Randomness |
| Calligraphy | a flat nib: thin along its angle, thick across | Nib angle, Thin stroke |
| Dither edge | a solid core whose edge breaks into dots | Halo, Density, Dot size, Falloff |

- Every effect is still a vector: the tick saves it as a decal, so it gets Clay, mirror and colours.
- For two colours, layer two strokes (see *each stroke keeps its own filament* above).
- ⚠️ Dots and strands thinner than one line (about 0.4 mm on the object) may not print. Use a bigger
  Dot size, or check the slice.

### 30c. Clay (experimental)

**Where**: the painter, **Clay** tab (key **K**).

![An SVG crack loaded on a face is raised with Clay, then dragged across the cheek: the part follows the surface and rebuilds on the spot](docs/images/Clay-living-crack.gif)

![The same crack set to Engrave, in the G-code preview: it sinks into the skin with its own colour](docs/images/Reel-250-crack-slice.webp)

![The Akira skull with its decals raised as Clay parts, turning](docs/images/Clay-akira-skull.gif)

Raise your decals off the surface as real parts, or carve them into the object. Each colour of the decal
becomes its own part with that colour's filament, so it slices like any other part.

- **Height** for the whole decal, plus **Height per colour** (the general Height scales them all).
- **Raise / Engrave / Off** per colour. Engrave makes one negative part per decal, with a step where two
  depths meet.
- **Apply all engraves** cuts every engrave into the object at once. If the fast boolean fails, a second,
  slower one takes over, and a check makes sure nothing ever loses more volume than the engraves.
- **Anchor raise to engrave** (on by default): a raised colour that sits inside an engrave goes down to the
  bottom of the hole instead of floating.
- **Edge**: Flat, Chamfer or Round, with a **Falloff** for how soft the edge is. The edge follows the SVG
  exactly, so small text slices clean.
- **Surface smooth** (default 0.2 mm): fills the grooves and sinks the bumps under the part (veins on a skull,
  for example). The top always stays at least 0.4 mm over the real surface.
- **Relief warning**: if the surface under the decal has detail finer than your layer height can print, the
  panel tells you.
- **Advanced growth**:
  - **Follow surface**: the part grows along the average shape of the surface in R mm, so it wraps the
    form like a thick sticker. Higher R on uneven surfaces.
  - **Stretch over gaps** and **Stretch slope**: stretches the part like an elastic where the surface jumps
    in depth, instead of leaving wedges.
  - **Min thickness** (default 0.42 mm): where the surface is seen from the side, the part is thickened along
    the surface so the slicer doesn't drop it as a sliver.
- **Freeze** (snowflake in the list): keeps those Clay parts as they are and counts them as part of the
  object, so the Clay of other layers grows on top of them. Unfreezing asks first.
- **X-ray engrave**: shows the negative parts in see-through red while you paint.
- **Repair parts** (off by default): rebuilds each part with voxels, as a safety net when one comes out odd.
- **Living Clay**: parts rebuild by themselves when you move or edit the decal (after you let go of the mouse), in the
  background, with **Cancel**.
- **Detach** turns them into normal parts.
- **Paint under** (off by default): also paints the decal colour on the object under the part. It can help
  the part stick when the raised area is very thin. Leave it off if the decal will move, since the old paint
  stays where it was.
- **Tip for hollows and complex shapes**: Clay can only raise what the decal sees. For a decal that crosses a
  hollow, paint it first in Vector with Depth Through and Through depth 15 to 20 mm, then build the Clay with
  a small Stretch and a high Follow surface. The paint covers what the Clay can't reach.

### 30d. Draw on surface and Wrap (experimental)

**Where**: Vector, **Draw on surface**, and Vector Brush, Tool **Wrap**.

Draw point by point **on** the object instead of on the screen, and turn the view between clicks. The line
wraps round the object.

- Click = corner. Click and drag = curve (Alt: only the way out). Drag a point to slide it along the surface.
- Draw on surface: click the first point for a closed shape, or Enter for an open line with a Width.
- Wrap: an open line whose width is the brush Size, in mm. The preview turns red under 0.4 mm.
- Its Clay grows piece by piece round the object, not from one view.
- For now it is for Clay: **Apply** paints it as seen from its middle.

---

## 31. Surface Effects (2.5.1) — texture, rust, smooth and colour where you choose

- **Surface Effects (Painter > Effects).** Change the surface of a part where you choose: give it a texture,
  pits or a smoother skin, then slice it like any other model. Two ways to say where:
  - **Painted** (default): paint the zone any way you like (brush, fill, a decal applied as paint), press
    **Pick area** and click it. Only that patch is used, not every patch of that colour, and any colour
    works, including painting the model already had. Drag a box to keep only part of it. Right click or
    Clear lets go of it.
    - **Color Picker** tells you which painted colour (of all the filaments) the picked area has, with a
      swatch and its number. If the area holds more than one colour, each one is listed with its share.
    - **Keep inside** and **Remove inside** refine the area with a temporary shape: hold the left button and
      drag around the zone, and only what is inside stays picked (Keep inside) or what is inside is taken
      out of it (Remove inside). Only the faces turned to you count, the ones you see lit up. Right click
      cancels the shape, and **Undo** brings back the area as it was before the last one.
    - **Save as Surface Area** keeps the picked area (trimmed or not) with the object and the project, as a
      mask you can bring back at any time with **Use**, and **Rename** or **Delete** later. When an effect
      changes that surface, the saved area follows the new one, so it keeps fitting after a texture.
    - **Colorize** (4th effect, next to Smooth, Texture and Rust) paints the active area with the filament
      you pick, and only that area, with the same progress bar and Cancel as the other effects.
      - **Gradient** (Colorize > Type): from filament A to filament B, made of real filaments only (no mixes,
        no Local Z needed): the share of B grows along the area as **Bands** (stripes across the direction;
        bottom to top this is A and B by layers) or **Dots** (a halftone). Direction: Bottom to top, Along
        the area, or Two points clicked on the model (an arrow on the model shows it, Flip swaps A and B).
        **Start / End** set where the change begins and ends, **Curve** is Linear, Ease in, Ease out or Ease
        in-out, and Band width / Dot size sets the pattern. The borders between A and B are cut as fine as
        Pro Mode > Precision, and no stripe is made thinner than a quarter band, so it stays printable.
    - Together they let you build a part in layers: pick and save the area, colour it, cut a piece out and
      colour the rest, texture it, load the saved area again to recolour it all or add a softer texture on
      top, then Keep inside a part of it and keep going. While in Effects the brush does not paint, and
      the mouse turns and pans the view as usual.

  ![Surface Area + Colorize in ten steps](docs/images/SurfaceEffects-251-surface-area-10-steps.webp)

  - **Surface shape**: inside a closed line drawn with Vector > Draw on surface.

  The effects:
  - **Texture**: relief from one of 18 built-in patterns or from your own grey image (white = highest), with
    Depth, Size, Tile and Invert. All of them cover the zone without seams.
    - The built-in patterns are adapted from [SculptForge](https://github.com/islandmed/SculptForge) (GPL-3.0):
      Cobblestone, Leather Grain, Hex Plates, Scales, Bark, Fabric Weave, Bolt...
    - **Rotate** turns the texture on the surface, so a knit or a weave can run along the part instead of across it.
    - **Wrap**: *Front* lays the texture from one direction, best for stamps and regular patterns.
      *All sides* lays it from the front, the side and the top, each part of the zone taking the one it
      faces most (triplanar), so it does not stretch around a head or a body.
    - **Show on zone**: the picked zone shows the texture in grey while you move Size, Wrap or the
      pattern, so you see scale and placement before anything changes. Turn it off on heavy models.
  - **Smooth**: evens out the zone. *Keep to the original surface* only takes away jagged bits (repair); off,
    it rounds the zone like a smooth brush.
  - **Rust**: random pits like corroded metal, with Depth, Pit size, Amount and Seed.
  - **Detail** splits the triangles in the zone first, so fine relief has something to move. **Round** makes
    that split follow a curve (Butterfly subdivision), so big flat facets of a low-poly model turn round.
    **Edge blend** fades the effect in from the outline, so there is no step at the edge.
  - **Preview** works the effect out quickly at a coarse Detail and shows it over the model without
    changing anything. **Apply** does the real one. Both show their progress and can be cancelled.
    Apply changes the part's mesh, keeps its painting, and Ctrl+Z undoes it. Meshes that come with unwelded
    seams (two copies of each vertex along a line) are welded first, so the seams do not tear open.

### 31a. Clean edges, here and in Clay (2.5.2)

Raised letters, engraved shapes and textures used to come out with a staircase on their edges, small teeth
on the ridges and loose hairs, like broken pixels. The triangles came from your model and knew nothing about
the drawing, so an edge that fell between two of them had to jump. A finer *Detail* gave four times the
triangles and almost the same steps.

![Clay letters and two Texture patterns, before and in 2.5.2](docs/images/CleanEdges-252-clay-effects.webp)

**Clay (decals and Draw on surface)**

- **The mesh now comes from your drawing:** its exact outline and the lines inside it at each height, laid on
  the surface. It works on flat and curved surfaces, raised or engraved, with the four edge profiles, and also
  with decals placed in perspective.
- **Much lighter.** The letters above, with *Dome* on a cylinder, go from 786,000 triangles to 10,000.
- **Nothing to turn on.** The edge of *Dome* is a bit more marked than before.
- It goes back to the previous method by itself when the surface jumps under the drawing, when you engrave
  several colours at once, when a raised colour sits over an engraved one, and with *Follow surface* or
  *Stretch over gaps*.

**Surface Effects (Texture and Rust)**

- **New *Clean edges* checkbox**, next to *Round*, on by default. The triangles are cut along the edges of
  the pattern, and get smaller only where the drawing needs it. Turn it off to get the previous result.
- **Fewer places where the surface crosses itself.** In our tests: 862 to 30 on a rough mesh like a 3D scan,
  160 to 0 with Rust.
- **A painted zone stays on its side.** On a cube, the effect no longer takes a sliver of the faces next to it.

Good to know:

- Apply takes a few seconds more (1 to 12 in our tests) and the part can get up to three times the
  triangles, depending on the pattern.
- Where a pattern rises straight up (Rivets, pure black and white images) you can still see teeth of about
  0.1 mm.
- The border of a painted zone stays as the brush left it. *Edge blend* hides it.

---

## 32. Primitive Generator (2.5.0) — shapes by their real sizes, and OpenSCAD

**Where**: the toolbar, last icon (a cube, a ring and a plus). For everyone, no LibreMode needed.

![The Primitive Generator panel next to a ring on the plate: as the inside diameter, band width, height, comfort dome and fillet sliders move, the ring on the bed and the small preview in the panel change with them](docs/images/Primitive-Generator.gif)

- **12 shapes with real sizes**, not a cube you scale by eye: ring, tube, rounded box, capsule, cone and
  pyramid, wedge, the five platonic solids, geodesic ball, antiprism, star with twist, spring and
  superformula.
- **The ring is a real ring**: comfort fit (the inside is domed like a wedding band) or flat, its own
  outside and inside fillet, and the inside diameter measured where the finger goes.
- **A live preview** in the panel: drag it to turn it. Size, triangles and grams update as you move a
  slider.
- **Add as** object, part, negative part or modifier. New objects land on a free spot of the bed.
- **Change it later**: select a shape made here and the sliders edit it on the bed, one undo step per
  drag. The numbers are saved in the 3mf.
- **Vary** tries random numbers around yours; **My presets** keeps the ones you like.

### 32a. OpenSCAD scripts

**Where**: Primitive Generator, the **</>** tile.

![A two colour name tag made from an OpenSCAD script: the panel shows the script's numbers as sliders and its two pieces, Tag and Letters, each with its colour and the filament it went to; changing the text and sizes rebuilds the tag on the plate](docs/images/Primitive-Generator-OpenSCAD.gif)

- **Your own `.scad` files, with their Customizer numbers as sliders**: ranges and steps, check boxes,
  drop downs, text and `/* [Groups] */`, the same way the Customizer reads them.
- **Four examples** to start: box with lid, knurled knob, honeycomb coaster and a two colour name tag.
- **Import .scad**, **Folder** and **Edit**: Edit opens the script in OpenSCAD, and when you save it there
  the shape here updates by itself.
- **Multi colour pieces**: a script with a `part` choice (`part = "all"; // [all, tag, letters]`) is drawn
  piece by piece. Each piece becomes a part of the object, on the loaded filament closest to the colour
  the script gives it. Change it later in the object list, mixed filaments included.
- **The 3mf carries its own script.** Open a project made with a script you don't have and the shape can
  still be changed. A script that comes inside someone else's project waits for **Trust and run**.
- OpenSCAD itself is free (openscad.org). The panel finds it in the usual places or lets you point to it.

---

## 33. Walls on inner faces (2.5.2)

A hollow vase does not need the same walls inside and outside, and until now you had to choose one number for
both. **Walls on inner faces** sets the number for the inside.

- **Where:** Strength › Walls, right below *Wall loops*. Also per object and per part. Classic walls only.
- **0** (default) means the same as *Wall loops*, so nothing changes until you touch it.
- Where the wall is too thin for all of them, the extra ones stop next to the walls of the other side, with no
  odd pieces in between.

On one bowl, 3 and 3 walls take 9 h 35 min and 173 g; 3 outside and 1 inside, 8 h 45 min and 137 g.

"Inside" means every hole of the layer, screw holes too. A cup sliced as one solid with no infill has no inside
face, and an opening through the side joins inside and outside, so there it does nothing.

---

## 34. The painting survives every edit

### 34a. Booleans and Split (2.4.8)

**Where**: the **Mesh boolean** tool, **Mesh boolean** in the right-click menu of an assembled object, **Split**
> **To Parts** and **Split** > **To Objects**, and the Boolean of **Align & Construct**.

Until now all of these threw the painting away. You painted a model, merged two parts or split it in pieces,
and it came out in one plain colour. Now it stays:

- Every stroke stays where it was: colour, fuzzy skin, support and seam painting.
- When you merge parts, the skin you never painted keeps the filament of its own part, mixed filaments too. The
  merged object looks like the parts did.
- **Part 1 (or #1) gives the base filament of the result**, the one that fills the inside. In a Union, pick the
  big part as Part 1. If you pick a small part with another filament, the whole inside prints with that one.
- In a **Difference**, the walls of the cut take the base filament.
- **Split** copies the painting of each piece triangle by triangle, so it comes out exactly as you painted it.

On a big painted model it can take a few seconds, and a small window says **Keeping the painting...** while it
works. Measured on my Mac: a 218k triangle sea slug with all its skin painted merges in about 9 s, and a dragon
of 32 pieces splits in 1.4 s, about what the split alone takes. The merged sea slug slices to the same G-code as
the assembled one: same tool changes, 0.06 g apart.

ColorStitch recipes, Texture Bump zones and stickers do not carry over yet.

Radu asked for this one. It is also up as clean commits for FullSpectrum and for Snapmaker Orca 2.4.0, in case
they want it.

![Two painted cubes: today a Union comes out plain grey, with this change it keeps every stroke and the colour of each cube](docs/images/Boolean-keeps-paint.png)

### 34b. Cut (2.4.9)

**Where**: the **Cut** tool (plane, connectors, dowels, tongue and groove, Cut to parts).

Cutting a painted model used to throw all the painting away. Now every piece keeps it: colour, fuzzy skin,
support and seam painting. The new face of the cut comes out unpainted, with the filament of the part.

- It's fast: a painted skull of 1 million triangles cuts in under half a second of painting work, because
  everything the plane doesn't touch is copied as it is.
- The pink/blue part view (right click while cutting) keeps it too.
- A **Keeping the painting...** notice shows while it works, as in Booleans and Split.
- On Windows, **Fix model** (also the one offered right after a cut) keeps the painting now. ⚠️ Not tested:
  I only have a Mac.

### 34c. Recipes, bump zones and stickers too (2.5.2)

Filament colours, supports, seams and fuzzy skin already survived a cut or a boolean. **Sandwich and
ColorStitch recipes, Texture Bump zones and some stickers did not:** they were dropped, or ended up on the
wrong triangles. Now they go along with the rest.

- **Cut, Split to Parts, Split to Objects, booleans, Surface Effects, Remesh and Subdivide** keep the six kinds
  of painting.
- **Split to Objects** gives each sticker to its piece, so the "will be lost" warnings are gone.
- **Two objects that used the same number for different recipes** can be joined: each keeps its own.
- **Simplify** keeps the painting. It used to remove it.
- **Replace with STL** looks for the painting on the nearest surface, so an edited file keeps it where it was.
- **The part keeps its own settings and its place in the list** after Effects, Apply engrave, or a boolean or
  Remesh of a single part.

---

## 35. Print order and stacked objects

### 35a. Print order (2.4.9, experimental)

**Where**: the new **Print order** button in the left toolbar (three numbered dots joined by arrows). Needs
LibreMode on. Works with **By layer** printing.

Orca picks the order of the objects in each layer by itself, by distance, and it can't be changed. Now you can
set it:

- **Click an object**: it takes the next number (1, 2, 3...). **Right click** or **Option + click** puts it back
  to **Free**.
- Every layer prints the numbered objects in that order. Objects that already finished, or haven't started yet,
  are skipped and the rest keep their order. Free objects go after the numbered ones, the way Orca does it.
- **Several filaments**: each filament is printed whole, in your order, and then the next one. Which filament
  goes first in a layer is still Orca's choice (the one that purges least).
- In the 3D view every object shows its number (or **F**) and arrows on the plate go 1 → 2 → 3, so you can read
  the route before slicing.

**Inside an object** (an assembly of several parts): click a numbered assembly again, or use the pencil in its
row, and you are inside it. Its parts get **2.1, 2.2...** and inside the object's turn they print in that order.
**< Back to objects**, or a click outside, takes you out.

- Parts that touch each other in a layer are one piece for the slicer, so in that layer they print together, in
  the turn of the first of them.
- Parts on different filaments already print in their own filament pass.

**The panel**: the list in order, with ▲ ▼ to move a row, the eraser to set it Free and **+** to give the next
number. Hovering a row lights that object or part in the 3D view, and hovering a piece in the 3D view lights its
row. The **lock** at the top stops clicks on the scene from changing anything (no numbering, no leaving an
assembly), handy on a crowded plate; the list keeps working. Every change can be undone with Ctrl+Z.

Changing the order only redoes the G-code, nothing is sliced again. The numbers are saved in the 3mf. With
LibreMode off, or with every object Free, the G-code is the same as before.

### 35b. Stacked objects: real layers (2.4.8)

**Where**: **Prime tower**, with **Tower type** NeoTower and **Variable layer height** ticked. It
also needs **LibreMode: On**, with parts resting on other parts (right-click → **Snap & Drag** puts them there).

A slicer lays every object on one grid of layers that starts at the bed. That is fine for a part on the bed. A
part resting on top of another one starts wherever the grid happens to fall, which can be up to half a layer
above or below the surface it sits on. Above, you get an air gap and the first layer comes out as a bridge.
Below, it digs into the part underneath. And the part underneath has the same problem at its top: a 2.3 mm
part at 0.2 stops at 2.25, so whatever sits on it hangs 0.05 in the air.

The usual workaround was nudging the layer height by a few hundredths (0.21 instead of 0.2) until a layer
boundary landed on the right height. It worked until you moved or resized anything.

With **Stacked objects: real layers** ticked:

- A part that does not touch the bed starts its layers at its own base. The empty stretch between the first
  layer and that base is split into equal layers that end exactly there. Nothing prints in it, so nothing is
  distorted.
- From its base up, the part uses its real layer height. 0.2 stays 0.2.
- A part with another object resting on its top prints up to its real height. Its last five layers change by
  a few hundredths to get there. The first layer is never touched.
- It follows the scene. Put a part on top, take it off or move it, and the parts involved are sliced again.

So you can stack parts with different layer heights, move them, change their size, and they still meet. A real
case from this release: a keyring with a 2.3 mm base at 0.2, a 0.05 mm sheet of white over its stickers, and
the frame and the lettering on top at 0.2. Every part lands on the one below, no gap, no bridge, no decimals,
and nothing to set by hand: the sheet between two parts even takes its own 0.05 without touching its layer
height.

We think a slicer should print what you built, where you put it. This is one more step in that direction.

Things to know:

- It is off by default, and it only shows with NeoTower and **Variable layer height**. Those two are
  what lets the tower follow objects whose layers are at different heights.
- It adjusts the top of a part, its highest point. Something resting on a lower step of the part is not
  covered yet.
- A sheet with nothing on top of it still needs its own **Layer height**.
- **"Conflicts of G-code paths"** can show up when stacked parts use different layer heights. The check
  assumes every part shares the same layers and compares two that are not at the same height. If the G-code
  preview looks right, it is right.

With the box off, with the Classic tower, or with a raft, layers are placed as before.

---

## 36. Hotends that switch off, and Extra Energy Save (2.4.5)

**Where**: the new **Bed and Nozzle Extras** button in the sidebar, right under Bed type. Off by
default.

On a tool changer a hotend that has done its part stays hot until the print ends. Print something
where three tools work through the first hour of a twenty hour job, and those three sit there
holding temperature for the remaining nineteen, heating nothing and printing nothing.

With this on, once the Gcode shows a tool has no extrusion left, its standby command is set to 0 °C
and it stops heating for the rest of the job.

The reason that matters day to day is **the filament**. The length parked inside a hot nozzle keeps
cooking for every hour it waits, and that is where the scorched first centimetres after a long idle
come from. The heater is a wear part as well, and hours spent holding a temperature nobody asked for
are hours off its life.

Then there is the power. On one machine it is a small number, easy to shrug off. Multiply it by every
tool changer in the world running long multicolour jobs and it stops being small. What settles it
either way is that those watts buy nothing: a hotend that will not print again for hours contributes
nothing to the part by staying hot, and switching it off costs no print time at all.

**A tool is only switched off when nothing later in the file uses it again**, so this never makes a
print wait for a reheat. The decision is taken on the finished Gcode rather than on the plan, so the
tool visits added by the wipe tower are counted too. Tools that are never used at all are
already left cold by the printer's own start Gcode and are not affected.

### 36a. Extra Energy Save

**Where**: the second checkbox in the same dialog, under the first. Also off by default, and it only
does anything with the one above turned on.

The rule above waits until a tool is finished for good. This one also switches a tool off **while it
waits**. A tool that prints on layer 2 and is not needed again until layer 200 holds idle temperature
for that entire stretch, which on a tall plate is hours.

**It costs no print time**, and that comes out of how the mechanism works rather than out of a
promise. Orca already schedules the preheat of the next tool ahead of the toolchange, and it already
removes an earlier cooldown when it finds one inside that window. So a tool coming back too soon to
be worth cooling simply keeps its heat, the shutdown is taken back out, and nothing changes. Past
that window the shutdown stands, and preheating starts far enough ahead that the tool is at
temperature when it is picked up: on the U1 that is 30 seconds of lead against a ramp measured at 22,
so **eight seconds of margin**. The print measured below confirms it holds in practice.

If you want more margin than those eight seconds, the knob is **Preheat time** in Print settings, and
raising it widens this rule with it. They are the same number.

**It needs Ooze prevention enabled** in Print settings, because what gets rewritten is the standby
temperature command that setting emits. The Snapmaker U1 profiles ship with it on. If your profile
has it off, the dialog says so before you tick anything, and the slice tells you again rather than
letting you believe hotends are being switched off when they are not.

### 36b. Spiral lift stays on the bed

**Where**: nothing to switch on. This one is always active.

A spiral lift is a full circle. When the nozzle lifts on a retract with this hop style, it does not
go straight up, it climbs a helix around a point set one radius to the side of where it started. The
radius comes out of the hop height and the travel slope, and on the U1 defaults (0.4 mm hop, 3 degree
slope) it is 1.22 mm. Since the circle is centred one radius away, the nozzle sweeps out to roughly
2.4 mm from the retract point, in whatever direction the next travel happened to be heading.

Nothing about that is a problem in the middle of the plate. It becomes one when a retract lands
within a couple of millimetres of the bed edge, because then part of the circle is outside the
printable area. The U1 halts the print on any out of bounds move, which is the right thing for a
machine to do and no comfort at all when it happens on layer 480 of a 27 cm tower.

The code that emits the spiral has carried a note about this since the Bambu Studio lineage, saying
the arc ought to be checked against the bed and the lift downgraded when it does not fit. The note
sat there and the check was never written. Upstream OrcaSlicer has since written it, as
`spiral_lift_fits_printable_area`, falling back to a straight lift for the arcs that do not fit. That
is upstream's patch and this build carries it, ported back onto the 2.3.x base Snapmaker Orca sits on
so you get it now rather than at the next rebase.

**What that means for you**: an arc that would leave the printable area is emitted as a straight
lift, which moves no X or Y at all and therefore cannot leave the bed under any geometry. The print
survives. Nothing needs configuring.

---

## Quick Reference — Where to find things

| Feature | Location in UI |
|---------|---------------|
| Sandwich (pass stack, ColorStitch, PathBlend) | ColorStitch Painter → **Pro** department *(the Sandwich Editor in Quality was removed in 2.4.6)* |
| Photo Mode (§22) | Prepare → **camera button** on the plate icon column *(Libre Mode only)* |
| ColorStitch pass pattern | Painter → Pro → a pass set to **ColorStitch** → **`Pattern…`** |
| Palette generators (was ColorStitch Studio) | Painter → **Generator** department |
| Colour match (inverse ΔE2000) | *Removed in 2.4.6 with the Studio. A browser version runs on the tour's TD page* |
| TD sliders | Painter → **Object & TD** department |
| Stripes in mm / Gradient scale | Painter → Pro → ColorStitch pass → **`Pattern…`** *(Line distribution mode was removed in 2.4.6, §1f)* |
| Top surface fill pattern (needed for ColorStitch) | Quality → **Top surface pattern → Monotonic Line** |
| Penultimate layers / density | Strength → Top/bottom shells |
| Neoweaving (WIP) | *Not wired in this build* |
| Overhang Shadow (§25) | Speed → Overhang speed → **Slow down inner walls next to overhangs** *(Libre Mode only)* |
| NeoStroke (§26) | Quality → **Wall generator → NeoStroke** *(needs the NeoStroke switch in Preferences)* |
| NeoStroke unlock switch | **Preferences → Enable NeoStroke wall generator (unstable)** *(or `ORCA_DEBUG_NEOSTROKE=1`)* |
| NeoStroke advanced controls + path viewer | Quality → NeoStroke → **Advanced options…** |
| Libre Mode master switch | **Preferences → Enable Neotko LibreMode (requires restart)** |
| Libre Mode toggle | Toolbar side button **"Neotko LM: On/Off"** |
| Assembled Boolean mode | Right-click an object (Libre Mode) |
| Per-volume XY compensation | Part settings inside an Assembled object (Libre Mode) |
| Copy / Paste Process Settings | Right-click object → Copy/Paste Process Settings (Libre Mode) |
| Assembled Parts full options | Part settings tab (Libre Mode) |
| Remove Slice Cache (force a full re-slice) | Right-click object(s) → **Remove Slice Cache** (always available) |
| PerObject Support (§16) | Support → Enable support → **PerObject Support** checkbox, per object |
| True Objects / Gravity (§17) | Toolbar side button **"True Objects: On/Off"** (independent from Libre Mode) |
| Snap & Drag (§17a) | **Magnet icon** in the plate icon column → **Snap & Drag** (requires True Objects on) |
| Snap to bed (§17a) | Magnet icon → **Snap to bed** (requires Snap & Drag on; was "Snap & Drag: Allow Bed" before 2.4.3) |
| Move selection as one block (§17a) | Magnet icon → **Move selection as one block** (requires Snap & Drag on) |
| World-space import (WIP) | Import with Libre Mode active *(recommend assembled → split)* |
| S3DFactory import | File → Import → Import 3D model → `.factory` *(loads assembled; split in Libre Mode)* |
| Save / manage profiles | Painter → **Save**, **Duplicate**, **Save all**; right-click a swatch for Duplicate / Save to palette / Delete |
| ColorStitch Painter | Left-side gizmo toolbar |
| Painter tools (Paint / Eraser / Pick) | Painter panel top row |
| Palette groups / Save all / Pin to palette | Painter panel |
| MixedFilament Object mode (Beta) | Painter panel → **Pro mode** → "MixedFilament Object" checkbox |
| Align & Construct, Remesh (§7) | Top toolbar → **Align & Construct** |
| SVG stickers (§6j) | Painter → **Stickers** tab |
| Force solid continuity (§4j) | Object settings → Strength → Advanced *(Libre Mode only)* |
| Surface Cut (§27) | Toolbar of the 3D view, last icon |
| NozzleAutoTune (§28) | Sidebar → Nozzle → Diameter |
| Vector mode, SVG decals (§29) | Multi-material painting → **Vector** (V) |
| Vector Brush, Clay (§30) | Multi-material painting → **Vector Brush** (P), **Clay** (K) |
| Surface Effects (§31) | Multi-material painting → **Effects** |
| Primitive Generator (§32) | Toolbar → **Primitive Generator** |
| Walls on inner faces (§33) | Strength → **Walls** |
| Print order (§35) | Left toolbar → **Print order** *(Libre Mode, By layer printing)* |
| NeoArachne (enable) | Libre Mode → Quality → **Wall generator → NeoArachne** |
| NeoArachne sources / line widths / Preview Lab | Quality → NeoArachne section |
| NeoTower (tower type) | Quality → Prime tower → **Tower type** |
| Zigurat / Sandwich purge compaction / Sandwich wipe reserve | Quality → Prime tower |
| Variable layer height (Experimental) | Quality → Prime tower → **Tower type** = NeoTower |
| PathBlend start/end zone + techo editor | PathBlend pass → **`Profile…`** (Painter Pro tray) |
| Bump Mapping Editor (All / Painter / Top) | Left-side gizmo toolbar *(expert gate: Libre Mode active **+** `ORCA_DEBUG_TEXTUREBUMP` set, **+** `ORCA_DEBUG_ZBUMP` for Top/ZBump — see `NEOTKOCM_RELEASE_2_35.md`)* |
| Precision Adaptive Layer Height | Left-side gizmo toolbar *(icon always visible, needs Libre Mode active to use — §11)* |
| Height Adaptive Effects (§23) | Left-side gizmo toolbar *(needs Libre Mode active)* |
| NeoWave Support (enable) | Libre Mode → Support → **Support type → NeoWave** |
| Wave roof (shape/order/reverse/hollow pillar) | Support → **Interface pattern → Wave** to reveal the controls (§12) |
| NeoWave contact layer (WIP, print-pending) | Support → Advanced → **Support neoweave contact** toggle (§12a) |
| Painter Pro Mode (Precision / Paint perimeters only / Extra walls / Rectangle & Polygon masks) | Left-side gizmo toolbar → **Color Painting** → **Pro Mode** section *(always available, no Libre Mode needed)* |
| NeoStitch Interlock (WIP, ⚠️ untested) | Strength → **NeoStitch Interlock** (§14) |
| Support Zones (§24) | Left-side gizmo toolbar *(needs Libre Mode active)* |
| Support Zones · edit a zone (§24) | Its card in the panel → **pencil** *(only while the padlock is on)* |
| Support Zones · roof filament (§24) | Select the zone in the panel → **Roof filament** chips |
| Font kerning / Typographic Spacing (§18) | Left-side gizmo toolbar → **Text** → Advanced → **Font kerning** |

---

## Frequently Asked Questions

**Q: ColorStitch doesn't apply on some layers — why?**

Confirm the top surface fill pattern is **Monotonic Line** (§1b) — the only pattern that works correctly on complex objects. Then check **ColorStitch min. line length** (short lines are skipped) and the **Zone** setting (*Topmost only* applies to just the top of the object).

**Q: Where did "MultiPass" go?**

It's now built from the pass stack: add **two or three Solid passes** to a zone and split the layer height between them with the dividers. That gives the cross-hatch / glaze / optical-blend effects the old MultiPass produced. See §1a.

**Q: My ColorStitch stripes look fragmented across holes.**

That was the old engine, which counted lines, and it is gone since 2.4.6: every line takes its colour from where it sits, so the two halves of a line cut by a hole get the same colour (§1f). If the top and the layer below do not line up, check that both have the same number of walls. If it still looks wrong, send the 3MF.

**Q: Where did the Sandwich Editor go?**

It was removed in 2.4.6. Build the stack in the Painter's **Pro** department, save it and paint it where you want it (§1, §6). A project that used the old editor opens with its recipe moved into the palette as **From Sandwich editor**; paint it again on the surfaces you want.

**Q: How do I turn on Libre Mode? I don't see the button.**

Enable the **master switch in Preferences** ("Enable Neotko LibreMode") and **restart**; the **"Neotko LM"** side button then appears. See §4a.

**Q: Do I need Libre Mode to print normally?**

No. It's off by default and the build behaves like stock. It only unlocks the §4 workflows and exposes NeoArachne (§8).

**Q: My `.factory` (or world-space) import put parts in the wrong place.**

A `.factory` always loads as one **Assembled** object; **split it in Libre Mode** to recover the parts in place. Same recommendation for world-space import while it's being finished. See §4g and §5.

**Q: In the Painter, why don't picked colours show in the Profiles list?**

By design — colours you paint are *working colours* (created on demand, cleaned up when unused). Only palettes you deliberately **Pin to palette** appear in the saved list; use **Save all** to promote every unsaved working colour at once. See §6c.

**Q: Can I use adaptive layer height with multiple tools and a Sandwich?**

Yes. Set **Tower type = NeoTower** and turn on **Variable layer height (Experimental)** (Quality → Prime tower). Since 2.4.8 it does not need Libre Mode. The wipe-tower "missing drawers" issue that made this rough is now fixed (§9e). It is still flagged Experimental, so review G-code before long runs.

**Q: My wipe tower uses more purge than expected.**

Check **Sandwich wipe reserve** (default 10 mm³) and **Sandwich purge compaction** (default 1.7) in **Quality → Prime tower** (§9). Lower the reserve for a thinner tower, or set compaction to 1.0 to disable it.

**Q: The "MixedFilament Object" checkbox is greyed out — why?**

The object's extruder isn't a MixedFilament. Assign one of your MixedFilament rows as the
object's extruder (same as assigning any normal filament), then reopen the Painter — the
checkbox and its colour swatch become active. See §6g.

**Q: Can I make a PathBlend gradient start or end somewhere other than the surface edges — or make it fully opaque at one end?**

Yes — open **`Profile…`** on the PathBlend pass (Painter Pro tray) and drag the two handles in the graph that opens. The low handle sets where the ramp starts rising (and its floor height); the high handle sets where it finishes (and its top height). Push the high handle all the way to the top for a full "techo" — zero of the cap colour in that zone. See §1c.

**Q: I want to try NeoArachne safely.**

Enable Libre Mode, set **Quality → Wall generator → NeoArachne**, leave the new controls at defaults (Neotko Hybrid v2), and slice. Switch back to Arachne/Classic anytime — the NeoArachne controls don't touch existing settings.

**Q: Is the "Color Painting" gizmo's Pro Mode the same thing as the ColorStitch Painter?**

No — different tools. **Color Painting** (§13) is Orca's own stock multi-material painter, and Pro Mode adds precision brushing/masking on top of it. The **ColorStitch Painter** (§6) is this pack's own gizmo for painting *Sandwich effect profiles* (pass stacks, gradients, patterns). Both live in the left-side toolbar as separate icons.

**Q: I turned on "Extra walls" but the painted area doesn't seem to have more walls.**

Check whether the colour you painted with is the **same** as the object's own filament — Extra Walls is skipped there by design, since it wouldn't be visible anyway (§13b). Paint with a genuinely different colour to see the extra walls take effect.

**Q: My Rectangle/Polygon mask painted something on the far side of the object too.**

It shouldn't — both tools only paint faces pointing toward the camera. Rotate the view to confirm what you're actually seeing is the front-facing paint, not a leak through the back.

---

*Snapmaker Orca — the Neotko feature pack*
*Features designed by Neotko · Implementation by Claude (Anthropic)*
