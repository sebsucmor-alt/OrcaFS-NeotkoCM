## Proud to announce that @Snapmaker is officially sponsoring this project!!

Development is conducted in close collaboration with the Snapmaker ecosystem and with Radoux/Radu, author of FullSpectrum and now part of the Snapmaker team.
By Neotko — inventor of Ironing/Neosanding (Ultimaker Cura, PrusaSlicer)

---

# Neotko 2.5.2 — on Snapmaker Orca 2.4.2 — Release Notes

> ⚠️ **Review your generated Gcode before long or production prints, especially if you
> turn on any of the features below.**

**2.5.2 is an incremental release on top of 2.5.1** (see `NEOTKOCM_RELEASE_2_51.md` and earlier
notes for the full feature set).

### In short

- **Surface Cut: split a model along a curve, and print each piece lying flat.** Draw a line around a neck, an
  arm or a face. The cut finds a flat base for the piece, so it needs little or no support, and joins it back
  with pins, clips that click, or magnets.
- **Walls on inner faces.** Three walls outside and one inside, for vases and tubes that print sooner.
- **No more surprise solid infill in LibreMode.** New switch *Disable minimum sparse infill threshold*.
- **A solid layer is printed as one solid.** New switch *Force solid continuity*: no seams and no inner
  walls tracing what rests on top, in assemblies and in single parts.
- **NozzleAutoTune: mix nozzle sizes on the U1.** Pick 0.2 on one head in the sidebar, choose *Use as
  virtual nozzle*, and every path of that head follows the real nozzle by itself. The printer keeps 0.4.
- **Support Zones improved, and no longer slow.** Creating a pillar on a 914,000 triangle model went from 4 seconds
  to 0.05. Every tip you paint finds its own way to the stump, and Square is simpler (no more *cut*).
- **Clean edges in Clay and Surface Effects.** No more broken pixels on raised letters, engraved shapes and
  textures: straight sides are straight and round dots are round.
- **Recipes, bump zones and stickers survive too.** Cut, Split, booleans, Effects, Simplify and repairs keep
  everything you painted, not only the filament colours.
- **Booleans you can trust, and faster.** Several parts, one part inside another, hollow parts: all correct in
  15,000 tests.
- **Fewer random crashes on Apple silicon Macs** (a bug in GMP, the math library the booleans use).
- **No more loop around the prime tower after every tool change** (a 2.4.1/2.4.2 bug, fewer strings).
- **3MF files from Snapmaker Orca 2.4.2 open without the "Invalid values" warning.**
- **Sticker-only objects slice again with very thin layers** (they now use NeoTower).
- **NeoTower no longer wipes your head's calibrated pressure advance** (fix by LixNix).

---

## Surface Cut: pieces that print lying flat, and click together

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

## Walls on inner faces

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

## LibreMode: Disable minimum sparse infill threshold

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

## LibreMode: Force solid continuity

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

---

## NozzleAutoTune: mix nozzle sizes on the U1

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

## Support Zones: improved

Support Zones got a round of fixes after testing on a big assembled model full of bumps.
It is clearly more stable now. Still room to improve, see the end of this section.

**Square**

- **No more *cut / cover*.** The zone always covers. *Cut* trimmed the square against the surface you
  picked, and on textured surfaces it could take minutes or leave nothing to build. The slicer already
  removes the support wherever it would be inside the model, layer by layer, so the zone can be rough.
- **You can create a pillar that passes through the part.** *Passes through the part* is now a notice,
  not a block. That stretch of the pillar is simply not printed.
- **Clean roof.** The roof is a flat plane tilted like the surface you picked, instead of copying every
  bump. On bumpy surfaces this was a wedge several mm tall that looked twisted.
- **No more twisted previews.** Changing *foot* or *expand* could rotate the pillar a quarter turn.

**Painting (Choose)**

- **Every tip reaches the stump.** Each patch you paint travels on its own at your lean angle, and they join when
  they meet. Tips that were far apart could be left floating before. No gap under the head, no plate.
- **The column closes while it travels**, so a support that leans far uses less filament. With the stump
  straight below it uses a little more than before. Thin branches grow to about 3 mm where there is room.
- **A wall in the way?** The column slides down next to it to the bed instead of ending in the air.
- **The stump starts in the centre of everything you painted**, wherever you began.

![Three cases, before and in 2.5.2: two tips that reach one stump, a leaning column that uses less filament, and a column that slides down a wall to the bed](docs/images/SupportZones-252-trunk.webp)

- **Assemblies:** the brush skips faces that rest on (or sit inside) another part, so no more supports
  inside the model.
- **One pillar per island:** new button under *Create the pillar*. Every separate painted patch gets its
  own pillar straight down, as its own zone, so you can lean it or move it later with *Move it again*.
- **Choosing *Landing* over an older zone** no longer selects it (you used to lose what you painted).

**Speed and panel**

- **No more freezes on dense models.** Measured on 914,000 triangles: opening the tool with 10 zones went from 1.9
  seconds to 0.013, duplicating a zone from 2.95 to 0.013, creating a pillar from 4.0 to 0.05.
- **The list of zones has a fixed height**, so many zones no longer push the buttons off the screen.
- *Catches nothing* no longer shows up on zones that do catch something.

**Tips and known limits**

- **Choose zones you saved in an earlier version will print with the new shape.** Slice and look before you
  print them. Square zones and automatic supports come out the same as before.
- Tested by slicing 30 difficult cases. This new shape has not been printed yet.
- *Square* grows in width and length at once (separate width/length would give more control).

---

## Clay and Surface Effects: clean edges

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

## Your painting survives, all of it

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

## Booleans: correct with any mix of parts

We compared the booleans of Align & Construct, Mesh Boolean and export with negative parts against another
engine. Two simple parts were nearly always right. Other cases were wrong with no warning:

- **Several parts in one object:** the union added the second object once per part, one over another.
- **One part inside another:** the union left both skins, and the intersection came out empty.
- **Hollow parts:** the inner wall was cut as if it were another part.

They are now worked out as whole solids and checked before you get them. 15,000 random tests: none wrong,
no crashes. About 4 times faster too (870,000 triangles: 3 seconds to 0.8).

A mesh that crosses itself can still give an odd result: use Remesh on it first.

---

## Fix: random crashes on Apple silicon Macs

GMP 6.2.1, the library behind the exact booleans, uses a processor register that macOS reserves for itself.
Every now and then a number came out wrong and the app closed later, somewhere else. In our test it crashed
15 times out of 16; with the fix, none. If you build it yourself, rebuild the dependencies.

---

## Fix: sticker-only objects now use NeoTower

An object with stickers and no painted zones stayed on the Classic tower, which cannot plan the sticker
sub-layers. With very thin layers it made a tower as big as the bed, and slicing stopped with
*append_tcr2 unexpected toolchange*. Those objects now switch to NeoTower like the rest of the sandwich
modes. The default *Sandwich purge compaction* is now 1 (no compaction).

---

## Fix: NeoTower keeps each head's pressure advance (by LixNix)

With *Change pressure when wiping* on, the tower sets the ramming pressure advance (0.02) on the head
that leaves, and nothing set it back. On the U1, with *Enable pressure advance* off in the filament (the
printer manages it), every head lost its calibrated K after its first tool change and printed at 0.02
until the end of the job. Now the ramming value is only sent when the filament has its own pressure
advance, and that value is restored right after the ram. When the printer manages it, the tower leaves it
alone. Fix written by **LixNix** in his fork
([LixNix-Swap-Org/Snapmaker-Orca](https://github.com/LixNix-Swap-Org/Snapmaker-Orca), fixes
[Snapmaker/OrcaSlicer#714](https://github.com/Snapmaker/OrcaSlicer/issues/714)), ported here to NeoTower.

---

## Prime tower: no more loop around the tower after a tool change

Since Snapmaker Orca 2.4.1, after almost every tool change the head walked around the whole prime tower
before purging: about 180 mm of travel instead of 45, with a loaded nozzle, which leaves strings around
the tower. It now goes straight to the purge start (the head is still lifted at that point, and the
tower layer is not printed yet). Same model: 509 loops → 0, three minutes less, no collisions.
Reported upstream as [Snapmaker/OrcaSlicer#1363](https://github.com/Snapmaker/OrcaSlicer/issues/1363).

---

## Fix: 3MF files from Snapmaker Orca 2.4.2

Projects made with the official 2.4.2 showed "Invalid values found in the 3mf" (*Initial layer
expansion* = -1, which means auto) and could not be sliced from the command line. -1 is accepted again.
