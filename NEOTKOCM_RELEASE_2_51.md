## Proud to announce that @Snapmaker is officially sponsoring this project!!

Development is conducted in close collaboration with the Snapmaker ecosystem and with Radoux/Radu, author of FullSpectrum and now part of the Snapmaker team.
By Neotko — inventor of Ironing/Neosanding (Ultimaker Cura, PrusaSlicer)

---

# Neotko 2.5.1 — on Snapmaker Orca 2.4.2 — Release Notes

> ⚠️ **Review your generated Gcode before long or production prints, especially if you
> turn on any of the features below.**

**2.5.1 is an incremental release on top of 2.5.0** (see `NEOTKOCM_RELEASE_2_50.md` and earlier
notes for the full feature set).

### In short

- **Support Zones, rebuilt.** Two footprints, Square and Choose, and what you draw is what prints: columns
  start with the shape you drew, keep clear of the part, and tips, hair and spikes get their own legs. You see
  every leg before slicing, even with the tool closed. Much more stable, cleaner and more useful than before.
- **Surface Effects.** Pick a zone of the model and give it a texture (18 built in, or your own grey image),
  rust pits or a smoother skin, then slice it like any other model. The painting stays.
- **Save a surface and come back to it.** *Save as Surface Area* keeps a picked zone with the project, so you
  can paint it, texture it, recolour it or trim it later, in as many rounds as you like.
- **Simple painted gradients.** *Colorize > Gradient* fades one filament into another across a zone, as
  bands or dots, with real filaments only: no mixes, no Local Z.
- **Now on Snapmaker Orca 2.4.2**, with its profiles, tower, supports and fixes, and the painting kept
  through Cut, dovetails and mesh subdivision.

---

## What's new in 2.5.1

- **Now on Snapmaker Orca 2.4.2.** Everything from Snapmaker's 2.4.1 and 2.4.2 that changes how a print
  comes out is in, except the new render, Snapmaker Connect and the GPU viewer:
  - **Snapmaker profiles 02.03.09.** U1 filaments are now named per nozzle (`Generic PLA @U1 0.4 nozzle`);
    projects that use the old names still find them. Tool change and end lift on the U1 now stay under
    the maximum print height when printing by object.
  - **Classic prime tower = Snapmaker's 2.4.2 tower**, plus a fix of ours: in layers printed in Local-Z
    passes the Classic tower could stop early and leave tool changes without purge. It now runs to the
    last layer that needs it.
  - **Local-Z:** "Use direct multicolor Local-Z solver" is on by default, as in Snapmaker's build.
  - **Paint penetration** (Strength > Top/bottom shells): painted top and bottom colours now reach
    *Top/Bottom paint penetration layers* into the object (4 and 3 by default) instead of the shell
    count. In the painter, the per-colour table splits **Depth** into **Top** and **Bottom**;
    0 = use the global value. Older projects open with the same value in both.
  - **Brim:** each object's brim prints with the filament of that object's first-layer walls, so
    several objects can have brims in different colours.
  - **Supports:** Snapmaker's tree support fixes, support transition layers (2 by default), and
    *Minimum Support Contact Area*.
  - **First layer travel** acceleration and jerk (100 % of travel by default), PLA/PETG on the same plate
    warning, multiple dovetails in Cut, mesh subdivision, and many connection and web page fixes.
- **Subdivision mesh (keep painting).** Next to Snapmaker's *Subdivision mesh*, which drops the painting,
  a second entry smooths the mesh and carries the painting over to the new triangles.
- **Top and bottom surface anchoring follows LibreMode.** Snapmaker 2.4.2 moved to Orca's anchoring of
  top/bottom surfaces into the infill (*Anchor solid infill by X mm*). It leaves small strips of top
  surface and gap fill inside the part that can curl up and catch the nozzle. **With LibreMode on, the
  previous anchoring is kept** (fixed 3 mm, no fringes); without LibreMode you get Snapmaker's.

- **Sticker depth recipes, new system.** Recipes are picked with a better colour model and never go thinner
  than 1 mm. New option **Fine top passes**: the top layer and the one below it can be split into
  0.08 mm passes of two filaments, for finer colour steps. Clearly better in our tests so far, pending
  user feedback.
- **Align & Construct, reorganised in three tabs.** The gizmo had grown into one long list, so it is now
  split by what you want to do:
  - **Align**: place #2 against #1 (beside, on top, lined up, on a face).
  - **Construct**: change the shape on purpose. Extrude from a face, booleans, and a new **Shape**
    section with Offset (thicken or thin) and Hollow, which used to live inside Remesh.
  - **Fix**: a **Check** of #1 at the top (closed, faces the right way, one piece, solid inside). A sound
    mesh just says *Ready to slice*. Otherwise it offers the one button that cures it.
- **Quick repair (Fix tab).** Repairs without voxels, keeping every triangle: joins loose vertices, turns
  flipped faces (and whole pieces that are inside out), closes small holes, removes tiny loose bits on
  unpainted parts. New faces go at the end, so painting stays where it was. One undo step.
- **Fill inside and Close gaps (Fix > Rebuild).** For models whose skin comes doubled: they slice as a thin
  shell with nothing inside. Fill inside makes closed pockets solid; Close gaps first shuts slits up to
  about twice its value, so pockets that leak through them get filled too. The Check flags these models
  (*Solid inside* in amber) and turns Fill inside on by itself.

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

- **Support Zones, rebuilt around two footprints: Square and Choose.** Whole patch, Round and Paint are gone
  from the tool (zones saved with them still open). What you draw is now what prints: the column starts with
  the shape you drew, not with a thin thread of contact, and it keeps clear of the part.
  - **Square** is the pillar you can see before you click. Hovering shows the whole pillar down to the bed,
    the new **roof** dial stops the top from climbing up a tip or a wall when you make the square bigger,
    and the printed column now widens towards the drawn shape at the lean angle instead of staying the same
    width all the way down.
  - **Choose** is for tips, hair and spikes, the places a surface pick could not hold. Brush over them with a
    circle on screen: what lights up yellow is what a click takes, even with the cursor in the air next to a
    tip, and only surface joined to the closest tip is taken, so the hair behind is left alone. Each tip gets
    its own roof at its own height. **tip** and **body** set how wide the support is where it touches and on
    its way down, like the tip/body widths of other slicers. With several stumps it goes down as **legs**, one
    per stump, like a tripod: each leg leans to its stump and then drops straight, opening at the lean angle
    where it meets it.
  - **You see the route.** A solid preview of every leg (cyan reaches, red does not) is drawn while you work
    and stays drawn with the tool closed, so you can check a zone without opening it. A new button in the
    view strip hides them.
  - Reopening a Choose zone brings back exactly what you picked.

  ![Square in three steps: pick the surface and the whole pillar is shown; open the foot and the base widens; sliced, the column follows the drawing](docs/images/SupportZones-251-square.webp)
  ![Choose in six steps: brush the tip (yellow is what you take); the stump goes straight below; move it and the leg leans at 45°; a lower lean gives a longer leg; a wider body; sliced, the leg prints as shown](docs/images/SupportZones-251-choose.webp)

## Fixes

- **Sliders in all the gizmos (painter, support zones, NeoStroke, Primitive Generator...):**
  - **Double click now opens the box to type a value.** Before, only Ctrl+click did (Cmd+click on Mac),
    so on Windows the box seemed not to exist.
  - **A single click no longer gets stuck in typing mode.** The app sometimes missed that Cmd or Ctrl had
    been let go (after Cmd+Tab or a menu shortcut). It kept acting as if the key were held, so every
    click opened the box until another Cmd press cleared it. The keys are now read again on every mouse
    move.

- **Far fewer retractions in Sandwich passes and Sticker depth recipes.** The lines of each Sandwich or
  Sticker pass were printed in the order they were stored, so the nozzle hopped from one colour block to
  another on almost every line and retracted each time. Each pass is now chained like normal infill:
  nearest line first, flipped when that saves a trip, so every block prints as one zigzag before moving on.
  Short hops (under 2.5 mm) inside solid infill, top and bottom surfaces no longer retract either; that
  fix had been lost along the way and is back. On a 19-colour sticker test: 21,160 retractions down to
  4,333 and print time from 3h39 to 2h26, same tool changes.
- **Clay and booleans are sturdier, aimed at the crashes some Windows users had on Apply engrave.**
  - The painter now checks that its paint list still matches the object's parts before drawing, painting
    or saving. Clay adds and removes parts while the painter is open, and a stale list could read memory
    that was already gone. That is why it crashed once and then worked after re-entering the painter.
  - A memory fault inside the boolean (mcut or CGAL) now fails the cut instead of closing the app (Windows).
    mcut does its work on a thread of its own, so the guard now sits inside that thread.
  - mcut (the boolean library) checks its own data in release builds too. Many of its checks only ran
    in debug builds, so a broken mesh could make it read outside its memory. Now it gives up with an
    error instead. In 6,000 random test cuts it crashed 3 times before and none now, with the same
    results everywhere else.
  - Two fixes from mcut's own author are in: an edge lying exactly on another edge no longer loses part
    of the cut, and the retry limit works (it never kicked in, so a bad mesh could hang the boolean).
  - A failed Difference no longer comes back as the uncut part: it tries CGAL, splits the part into
    loose pieces after every cut, and says so if nothing works. A tool wholly inside a part now leaves
    its hollow.
  - Meshes that are open or broken are no longer sent to CGAL, and loose vertices are cleaned first
    (fix from OrcaSlicer #17080). A thread wake-up fix from OrcaSlicer's mcut is in too.
  - If both booleans fail, Apply engrave tries a third time with the tool rebuilt through voxels.
  - If nothing works, it says so and changes nothing: skip Apply (the engrave already works as a Negative
    part), or repair the mesh with Remesh and try again.

## Known limits

- **Bridging infill extra expansion only works with LibreMode on.** It lives in the previous
  top/bottom anchoring, which only LibreMode keeps. It also did not always kick in. It will come back
  reworked in the next version.

- **Fill inside only fills what is really closed.** A model made by thickening an open surface (two skins
  joined at the edges, with big openings to the outside) has no inside to fill, and no automatic repair
  can guess where the lid should go. Close the surface in your modelling tool before thickening it.
- **Surface Effects:**
  - The painting along the edge of a deep texture can come out a little ragged (small teeth of the
    neighbouring colour).
  - Very high Depth on a small Size can make the surface cross itself; Apply warns when it happens. Use less
    Depth or more Edge blend.
  - A very fine Detail on a big zone stops early and says so: try a larger Detail.
  - A decal or a Surface shape only counts as a *Painted* zone once it is applied as paint.
- **Quick repair leaves non-manifold edges (one edge shared by four faces) alone**, and on a painted part
  turning flipped faces may disturb the painting on those faces.

## Reference commits

The boolean and Clay fixes are also ready as clean commits for other forks to take: same changes, without the
Neotko-only parts (no Sandwich, no ColorStitch, no debug logging). They go on top of the 2.5.0 ones.
Syntax-checked on macOS; **not compiled as a whole, not tested on Windows**.

- Snapmaker Orca 2.4.0: branch [neotko-2_51-sm240](https://github.com/sebsucmor-alt/OrcaFS-NeotkoCM/tree/neotko-2_51-sm240)
- FullSpectrum: branch [neotko-2_51-fullspectrum](https://github.com/sebsucmor-alt/OrcaFS-NeotkoCM/tree/neotko-2_51-fullspectrum)

| Change | Snapmaker Orca 2.4.0 | FullSpectrum |
|---|---|---|
| mcut: turn hard crashes into errors and port two upstream fixes | [`bd112d55a`](https://github.com/sebsucmor-alt/OrcaFS-NeotkoCM/commit/bd112d55a121ab5a760a1146859327f7465f2481) | [`caeecc185`](https://github.com/sebsucmor-alt/OrcaFS-NeotkoCM/commit/caeecc1857ae0f4b5f821e97351796444a82ca4b) |
| Clay and booleans are sturdier (Windows crashes on Apply engrave) | [`ec9536d20`](https://github.com/sebsucmor-alt/OrcaFS-NeotkoCM/commit/ec9536d2077ccfc186a740bc7e80f777f3b29b93) | [`71b89b939`](https://github.com/sebsucmor-alt/OrcaFS-NeotkoCM/commit/71b89b9393b0f28eddd5de0a9d174b01c34a65f2) |

On **Snapmaker Orca 2.4.2**, branch [neotko-2_51-sm242](https://github.com/sebsucmor-alt/OrcaFS-NeotkoCM/tree/neotko-2_51-sm242) (on top of `v2.4.2`, `e8f1aa06d6`). Snapmaker 2.4.2 brought mesh subdivision and multiple dovetails in Cut, and both dropped the painting. This branch keeps it: the subdivision gets a second entry that keeps the painting, and Cut (dovetails included), Split and "Fix model" carry it over. Snapmaker only: FullSpectrum has neither the subdivision nor the dovetails. ✅ This branch is pushed.

| Change | Snapmaker Orca 2.4.2 |
|---|---|
| PaintTransfer: carry painting between meshes (on 2.4.2) | [`49a5c75ff`](https://github.com/sebsucmor-alt/OrcaFS-NeotkoCM/commit/49a5c75ff20dd2559ae171d2662f28c18b8491a9) |
| Subdivision mesh can keep the painting | [`c5acdb39c`](https://github.com/sebsucmor-alt/OrcaFS-NeotkoCM/commit/c5acdb39c3ed684257788d4356b36c622643ae33) |
| Split to parts and to objects keep the painting | [`68e0fdee9`](https://github.com/sebsucmor-alt/OrcaFS-NeotkoCM/commit/68e0fdee967eb21c4ffb48c3757e0f1d6e5ac0c8) |
| Cut keeps the painting on every piece, multiple dovetails included | [`478c7e6ed`](https://github.com/sebsucmor-alt/OrcaFS-NeotkoCM/commit/478c7e6ed3bea6183273b8842e330eaf23f66fc7) |
| Windows "Fix model" keeps the painting (not tried on Windows) | [`261f33dfd`](https://github.com/sebsucmor-alt/OrcaFS-NeotkoCM/commit/261f33dfdc8cfb1fed3766bccca6fd6982f1f61a) |
| Cut keeps the painting: no more hang on dense painted meshes | [`e323fab00`](https://github.com/sebsucmor-alt/OrcaFS-NeotkoCM/commit/e323fab0092e683e189e2aea21f20c81d320a1b3) |
| Cut: connectors are listed as parts, Cut to parts works with connectors | [`cecf96ac8`](https://github.com/sebsucmor-alt/OrcaFS-NeotkoCM/commit/cecf96ac810df76f1aab92a870523a9b69b3256b) |
