## Proud to announce that @Snapmaker is officially sponsoring this project!!

Development will be conducted in close collaboration with Snapmaker ecosystem and with Radoux/Radu, author of FullSpectrum the now official part of the Snapmaker team. So from v1.9 forward expect big things!
By Neotko — inventor of Ironing/Neosanding (Ultimaker Cura, PrusaSlicer)

# How does it work, what is this?

> ### 👉 **[Open the site](https://sebsucmor-alt.github.io/OrcaFS-NeotkoCM/)**
>
> NeotkoCM is a fork of SnapMaker Orca. Hi, I'm Neotko the inventor of Ironing (I called it Neosanding) that everyone uses on their forks
>
> I started this fork to make color mixes on top surfaces but it has grown with many features that I missed, that didn't exist, or that I wanted to work the way I work. Gravity, so an object knows what it is resting on. Snap, so pieces land in place by themselves while I drag them. Painting on the model almost like in ZBrush. And many more
>
> - **[The front page](https://sebsucmor-alt.github.io/OrcaFS-NeotkoCM/)** has every tool in seven groups, a search, what is new, and which
>   releases improved each tool. Each tool has its own page, with demos you can touch.
> - **[The Playground](https://sebsucmor-alt.github.io/OrcaFS-NeotkoCM/tour/play.html)** is where the simulators live full size. The colour maths
>   and the dither are the slicer's own code, so a recipe you land on there is a recipe you can type
>   into the app.
> - **[The video series](https://sebsucmor-alt.github.io/OrcaFS-NeotkoCM/beginners.html)** has seven short chapters and starts from zero.
> - **[The feature map](https://sebsucmor-alt.github.io/OrcaFS-NeotkoCM/tour/map.html)** lists every feature with the gate it needs, how finished
>   it is, and where the control lives.

# Download Last versión

> Check **[Releases](https://github.com/sebsucmor-alt/OrcaFS-NeotkoCM/releases)**

# Snapmaker Orca — the Neotko feature pack · User Guide

A pile of features living on top of Snapmaker Orca, built by one person who designs in 3D and reads
code. Everything new is off by default: leave the new settings alone and the build slices like stock
Snapmaker Orca, and every release is checked against that.

**The full manual is [WIKI.md](WIKI.md)**. What follows is the shortlist, so you can see what is in
here without reading all of it. Each title links to its section of the WIKI or to its page on
**[the site](https://sebsucmor-alt.github.io/OrcaFS-NeotkoCM/)**.

## Colour and paint

### [The ColorStitch Painter](WIKI.md#6-surface-effect-profiles--colorstitch-painter)

Save Sandwiches as profiles and flood fill them onto individual faces, so different parts of one
object each carry their own recipe. The weave is drawn live on the model.

![The Painter with a swatch chosen in Generator and the top face of a cube painted with it](docs/images/Painter-252-step-3.webp)

### [The Sandwich](WIKI.md#1-surface-colorstitch--the-sandwich)

Your top surface stops being one pass in one filament and becomes a stack of up to three, each with
its own tool, angle and share of the layer height. Order matters, because light goes down through
the stack and comes back up.

![Pro: a drawing of the zones and the Result on top, then Top, Penultimate and Bottom in printing order, each with its own passes](docs/images/painter-246-pro.png)

### [ColorStitch](WIKI.md#1b-colorstitch-pass--per-line-color-patterns)

A pass that picks the filament for every single fill line: dithered blends, exact stripes, textile
weaves, patterns you type by hand. The dither is Bresenham, so the same recipe gives the same result
every slice.

![A blend of three filaments with an S curve: the line strip and the square sample show how the surface will look](docs/images/ColorStitch-252-scurve.webp)

### [PathBlend](WIKI.md#1c-pathblend-pass--smooth-gradient)

A gradient made out of geometry. One filament climbs as a real ramp inside the layer, one print
height step per fill line, and a second one caps the rest. Nothing is dithered and nothing is mixed
in a nozzle.

![PathBlend with the fill angle exposed, showing the extrusion ramp climbing across the surface](docs/images/PathBlend-Angle-Extrusion.png)

### [SVG stickers](https://sebsucmor-alt.github.io/OrcaFS-NeotkoCM/tour/stickers.html)

Load a vector drawing onto the top or bottom face and every colour becomes a recipe from your four
filaments. Depth recipe builds each colour from whole layers below, the way HueForge does.

![Fifteen cloud keyrings printed in one plate with cyan, magenta, yellow and white](docs/images/Sticker-250-cloud-realprint.webp)

### [Painter Pro Mode](WIKI.md#13-painter-pro-mode--precision-tools-for-the-stock-color-painting-gizmo)

Precision brushing, rectangle and polygon masks, and a surface depth that projects what you painted
into the object instead of leaving it on the skin.

![A painted surface projected into the object with Surface depth, cut open so the painted volume is visible](docs/images/Paint-Depth.gif)

## Cut, build and repair

### [Surface Cut](https://sebsucmor-alt.github.io/OrcaFS-NeotkoCM/tour/cut.html)

Draw a line around a neck, an arm or a face and the model comes apart there. Each piece gets a flat
base to print lying down, and goes back together with pins, clips that click, or magnets. The clips
and the magnets are not print tested yet.

![A head cut along a line around the face, its flat base, the face lying down and one clip](docs/images/SurfaceCut-252-bust.webp)

### [Align & Construct](https://sebsucmor-alt.github.io/OrcaFS-NeotkoCM/tour/construct.html)

Place one object exactly against another, grow a face into a new solid, run booleans between objects
or parts.

![A face of an object being extruded into a new solid](docs/images/Align-Construct-Extrude.gif)

### [Remesh](https://sebsucmor-alt.github.io/OrcaFS-NeotkoCM/tour/construct.html#ac-remesh)

Rebuild a broken model from voxels as one closed solid, make it fatter or thinner, or hollow it.
Booleans, Split, Cut and Remesh keep the painting.

![A broken model repaired with Remesh](docs/images/Remesh-fix-after.webp)

### [Primitive Generator](https://sebsucmor-alt.github.io/OrcaFS-NeotkoCM/tour/primitives.html)

Twelve shapes by their real sizes, edits after you place them, and your own OpenSCAD scripts with
their numbers as sliders.

![A ring made in the Primitive Generator by its real sizes](docs/images/Primitive-Generator.gif)

## Sculpt and texture

### [Vector Brush and Clay](https://sebsucmor-alt.github.io/OrcaFS-NeotkoCM/tour/draw.html)

Draw free hand on the object with natural brushes, then raise the drawing as real parts in their own
filaments, or carve it in. Move the decal and the parts follow. Clay is experimental.

![A decal on a model and the raised parts that follow it when it moves](docs/images/Clay-living-crack.gif)

### [Surface Effects](https://sebsucmor-alt.github.io/OrcaFS-NeotkoCM/tour/surface.html)

Pick a zone and give it a texture, rust pits, a smoother skin or a colour. Save the zone and come
back to it. The painting stays.

![A tie coloured and textured in ten steps](docs/images/SurfaceEffects-251-surface-area-10-steps.webp)

### [Bump Mapping and ZBump](WIKI.md#10-bump-mapping-editor--texture-driven-wall--top-surface-relief)

A PNG becomes physical relief: it displaces wall centrelines around the object, per painted zone, or
modulates the Z of the top surface fill point by point into a real height field.

![Wall relief driven by a texture, the pattern visible on the printed walls](docs/images/Painter-Walls.webp)

## Arrange and support

### [Gravity, and Snap & Drag](WIKI.md#17a-snap--drag--auto-rest-on-the-real-surface-below-239-extended-240-and-243)

Drag an object and watch it land on the real surface below. With Gravity on, a face resting on another object prints as solid contact instead of a false
bridge over thin air.

![An object dragged across the plate and landing on the real surface of the object below it](docs/images/SnapANDDrag.gif)

### [Support Zones](WIKI.md#24-support-zones-244-rebuilt-in-251--supports-you-aim)

Point at the surface you want held up, then at where the column should land, and the pillar is built
between the two. **Square** shows the whole pillar before you click. **Choose** lets you brush the tip,
place the stump and lean the leg, and it prints as drawn.

![Choose, step by step: brush the tip, place the stump, lean the leg, and the sliced leg prints as drawn](docs/images/SupportZones-251-choose.webp)

### [PerObject Support](WIKI.md#16-perobject-support-239--support-that-avoids-the-other-objects-on-the-plate)

Support that routes around the other objects on the plate instead of growing through them, which
nothing else in this slicer family does.

![Support growing on a plate with several objects, going around them instead of through them](docs/images/Per-Object-Supports.gif)

## Walls, layers and infill

### [Height Adaptive Effects](WIKI.md#23-height-adaptive-effects-243--settings-that-change-with-height)

The layer height curve pointed at any other setting. The infill cell opens where nothing rests on it
and closes under the top surface, at the same density and the same grams. Fuzzy skin is born, lives
for a band, and dies again.

![Infill and fuzzy skin changing with height across a single object, driven by the curve](docs/images/Adaptive-Effects.gif)

### [Force solid continuity](https://sebsucmor-alt.github.io/OrcaFS-NeotkoCM/tour/libre.html#solid)

A solid layer printed as one solid, with no seams and no inner walls tracing what rests on top.

![The same solid layer with the switch off and on](docs/images/LibreMode-252-solid-continuity.webp)

### [Overhang Shadow](WIKI.md#25-overhang-shadow-245--the-wall-an-overhang-lands-on)

The inner wall that sits right behind an overhang inherits part of its slowdown, and the fan comes
along for free. The wall an overhang lands on is the one that has to hold it.

![The same steep steps sliced with Overhang Shadow off and on, and the printed parts underneath](docs/images/Inner-Slowdown.png)

### [Bridging infill extra expansion](WIKI.md#19-bridging-infill-extra-expansion-240--anchor-bridges-before-they-cross)

Bridges anchor on solid ground before they cross, instead of starting in mid air and hoping.

![A bridge anchored into the solid region around it before it crosses the gap](docs/images/Bridging%20Infill%20Extra%20Expansion.png)

## Nozzles, tower and G-code

### [NozzleAutoTune](https://sebsucmor-alt.github.io/OrcaFS-NeotkoCM/tour/nozzles.html)

A 0.2 on one head and 0.4 on the rest. Pick the size per head in the sidebar and every path of that
head follows the real nozzle, while the printer keeps the declared size. Experimental.

![Choosing a virtual nozzle for one head in the sidebar](docs/images/NozzleAutoTune-252-virtual-button.webp)

### [Expert G-code Reprocessor](WIKI.md#15-expert-g-code-reprocessor-238--layer-ranged-per-tool-g-code-post-processing)

A layer ranged, per tool G-code post processor you edit as a chart. Pick a band of layers, pick a
tool, and change what happens there without touching the profile.

![The G-code Reprocessor chart, with a layer range selected and its per tool rules underneath](docs/images/ReProcesor.png)

## See it before you print

### [RealColor View](WIKI.md#20-realcolor-view--see-the-colour-you-are-actually-going-to-print)

A striped G-code preview tells you almost nothing about how a Sandwich will look. RealColor
composites the toolpaths the way the eye resolves them, using the same optics the slicer uses.

![The same plate in the G-code preview with RealColor on, the passes resolving into the colour that will actually print](docs/images/RealColor-ON.png)

### [Photo Mode](WIKI.md#22-photo-mode-242--a-photo-studio-inside-prepare)

A photo studio inside Prepare and inside the G-code viewer. Light it like a product shot and export
a PNG whose shadow lives in the alpha channel.

![Photo Mode turning the plate view into a lit product shot](docs/images/RealColor-Photo.gif)

### [Real prints](WIKI.md#21-real-prints--what-this-actually-looks-like-off-the-bed)

The same recipes off the bed, photographed, so you can judge the gap between the preview and the
part yourself.

![A printed Sandwich part off the bed](docs/images/REALPRINTS/RealPrint-02.webp)

## Also in here

- **[NeoTower](WIKI.md#9-neotower--post-slice-wipe-tower)**, a wipe tower planned after slicing, when
  every toolchange is known, including the sub layer primes a Sandwich inserts inside one layer. It
  is what makes adaptive height, multi tool and Sandwich work together at all.
- **[Precision Adaptive Layer Height](WIKI.md#11-precision-adaptive-layer-height--point-based-layer-height-curve)**,
  layer height drawn as an exact curve with control points and per segment tension, over the
  object's real layer bands.
- **[NeoArachne](WIKI.md#8-neoarachne--alternative-wall-generator)**, pick which engine prints the
  outer wall, the inner walls and the gap fill, separately.
- **[Libre Mode](WIKI.md#4-libre-mode)**, the two key gate for the professional and experimental
  half: assemblies without a boolean union, per volume compensation, full part settings, Simplify3D
  import, realistic shading.
- **[Typographic Spacing](WIKI.md#18-typographic-spacing-239--real-kerning-for-embossed-text)**, real
  font kerning for embossed text.
- **[TD and the palette generators](WIKI.md#1g-palette-generators-the-old-colorstitch-studio)**, Transmission
  Density and ready made palettes from your four filaments. The search for a colour you name lives in
  the [Playground](https://sebsucmor-alt.github.io/OrcaFS-NeotkoCM/tour/play.html).
- **[Walls on inner faces](https://sebsucmor-alt.github.io/OrcaFS-NeotkoCM/tour/walls.html#innerfaces)**, three walls outside and one inside, for
  vases and tubes that print sooner.
- **[Hotends that switch off](https://sebsucmor-alt.github.io/OrcaFS-NeotkoCM/tour/extras.html#energy)** when their work is done.
- Work in progress, look but do not trust yet:
  **[NeoWave Support](WIKI.md#12-neowave-support-wip--wave-huygens-roof--hollow-pillar--contact-layer)** and
  **[NeoStitch Interlock](WIKI.md#14-neostitch-interlock-wip--untested--z-axis-layer-interlocking)**.

The **[feature map](https://sebsucmor-alt.github.io/OrcaFS-NeotkoCM/tour/map.html)** lists every
feature with the gate it needs, how finished it actually is, and where the control lives. Release
notes for the current version are in `NEOTKOCM_RELEASE_2_52.md`.

---

All of this work is open and free. Fork it, improve it, credit it.

-----

Now all the info from the Original SnapMaker 2.3.6 Readme

-----


<h1> <p "font-size:200px;"> Snapmaker Orca</p> </h1>

[![Build all](https://github.com/Snapmaker/OrcaSlicer/actions/workflows/build_all.yml/badge.svg?branch=main)](https://github.com/Snapmaker/OrcaSlicer/actions/workflows/build_all.yml)
<br>Snapmaker Orca is an open source slicer for FDM printers based on OrcaSlicer.
 


# Download

### Stable Release
📥 **Download the Latest Stable Release 
Visit our GitHub Releases page for the latest stable version of Snapmaker Slicer, recommended for most users.

# How to install
**Windows**: 
1.  Download the installer for your preferred version from the [releases page](https://github.com/Snapmaker/OrcaSlicer/releases).
    - *For convenience there is also a portable build available.*
    - *If you have troubles to run the build, you might need to install following runtimes:*
      - [MicrosoftEdgeWebView2RuntimeInstallerX64](https://github.com/SoftFever/OrcaSlicer/releases/download/v1.0.10-sf2/MicrosoftEdgeWebView2RuntimeInstallerX64.exe)
          - [Details of this runtime](https://aka.ms/webview2)
          - [Alternative Download Link Hosted by Microsoft](https://go.microsoft.com/fwlink/p/?LinkId=2124703)
      - [vcredist2019_x64](https://github.com/SoftFever/OrcaSlicer/releases/download/v1.0.10-sf2/vcredist2019_x64.exe)
          -  [Alternative Download Link Hosted by Microsoft](https://aka.ms/vs/17/release/vc_redist.x64.exe)
          -  This file may already be available on your computer if you've installed visual studio.  Check the following location: `%VCINSTALLDIR%Redist\MSVC\v142`

**Mac**:
1. Download the DMG for your computer: `arm64` version for Apple Silicon and `x86_64` for Intel CPU.  
2. Drag Snapmaker_Orca.app to Application folder. 
3. *If you want to run a build from a PR, you also need to follow the instructions below:*  
    <details quarantine>
    - Option 1 (You only need to do this once. After that the app can be opened normally.):
      - Step 1: Hold _cmd_ and right click the app, from the context menu choose **Open**.
      - Step 2: A warning window will pop up, click _Open_  
      
    - Option 2:  
      Execute this command in terminal: `xattr -dr com.apple.quarantine /Applications/Snapmaker_Orca.app`
      ```console
          softfever@mac:~$ xattr -dr com.apple.quarantine /Applications/Snapmaker_Orca.app
      ```
    - Option 3:  
        - Step 1: open the app, a warning window will pop up  
            ![image](./SoftFever_doc/mac_cant_open.png)  
        - Step 2: in `System Settings` -> `Privacy & Security`, click `Open Anyway`:  
            ![image](./SoftFever_doc/mac_security_setting.png)  
    </details>
    
**Linux (Ubuntu)**:
 1. If you run into trouble executing it, try this command in the terminal:  
    `chmod +x /path_to_appimage/Snapmaker_Orca_Linux.AppImage`
    
# How to compile
- Windows 64-bit  
  - Tools needed: Visual Studio 2019, Cmake, git, git-lfs, Strawberry Perl.
      - You will require cmake version 3.14 or later, which is available [on their website](https://cmake.org/download/).
      - Strawberry Perl is [available on their GitHub repository](https://github.com/StrawberryPerl/Perl-Dist-Strawberry/releases/).
  - Run `build_release.bat` in `x64 Native Tools Command Prompt for VS 2019`
  - Note: Don't forget to run `git lfs pull` after cloning the repository to download tools on Windows

- Mac 64-bit  
  - Tools needed: Xcode, Cmake, git, gettext, libtool, automake, autoconf, texinfo
      - You can install most of them by running `brew install cmake gettext libtool automake autoconf texinfo`
  - run `build_release_macos.sh`
  - To build and debug in Xcode:
      - run `Xcode.app`
      - open ``build_`arch`/Snapmaker_Orca.Xcodeproj``
      - menu bar: Product => Scheme => Snapmaker_Orca
      - menu bar: Product => Scheme => Edit Scheme...
          - Run => Info tab => Build Configuration: `RelWithDebInfo`
          - Run => Options tab => Document Versions: uncheck `Allow debugging when browsing versions`
      - menu bar: Product => Run

- Ubuntu 
  - Dependencies **Will be auto-installed with the shell script**: `libmspack-dev libgstreamerd-3-dev libsecret-1-dev libwebkit2gtk-4.0-dev libosmesa6-dev libssl-dev libcurl4-openssl-dev eglexternalplatform-dev libudev-dev libdbus-1-dev extra-cmake-modules libgtk2.0-dev libglew-dev libudev-dev libdbus-1-dev cmake git texinfo`
  - run 'sudo ./BuildLinux.sh -u'
  - run './BuildLinux.sh -dsir'


# Note: 
If you're running Klipper, it's recommended to add the following configuration to your `printer.cfg` file.
```
# Enable object exclusion
[exclude_object]

# Enable arcs support
[gcode_arcs]
resolution: 0.1
```


## Some background
Snapmaker Orca is originally forked from Snapmaker_Orca.

Snapmaker_Orca is originally forked from Bambu Studio, it was previously known as BambuStudio-SoftFever.
Bambu Studio is forked from [PrusaSlicer](https://github.com/prusa3d/PrusaSlicer) by Prusa Research, which is from [Slic3r](https://github.com/Slic3r/Slic3r) by Alessandro Ranellucci and the RepRap community. 
Orca Slicer incorporates a lot of features from SuperSlicer by @supermerill
Orca Slicer's logo is designed by community member Justin Levine(@freejstnalxndr)  


# License
Snapmaker Orca is licensed under the GNU Affero General Public License, version 3. Orca Slicer is based on Snapmaker_Orca by SoftFever

Orca Slicer is licensed under the GNU Affero General Public License, version 3. Orca Slicer is based on Bambu Studio by BambuLab.

Bambu Studio is licensed under the GNU Affero General Public License, version 3. Bambu Studio is based on PrusaSlicer by PrusaResearch.

PrusaSlicer is licensed under the GNU Affero General Public License, version 3. PrusaSlicer is owned by Prusa Research. PrusaSlicer is originally based on Slic3r by Alessandro Ranellucci.

Slic3r is licensed under the GNU Affero General Public License, version 3. Slic3r was created by Alessandro Ranellucci with the help of many other contributors.

The GNU Affero General Public License, version 3 ensures that if you use any part of this software in any way (even behind a web server), your software must be released under the same license.

Orca Slicer includes a pressure advance calibration pattern test adapted from Andrew Ellis' generator, which is licensed under GNU General Public License, version 3. Ellis' generator is itself adapted from a generator developed by Sineos for Marlin, which is licensed under GNU General Public License, version 3.

The Bambu networking plugin is based on non-free libraries from BambuLab. It is optional to the Orca Slicer and provides extended functionalities for Bambulab printer users.

# Feedback & Contribution
We greatly value feedback and contributions from our users. Your feedback will help us to further develop Snapmaker Orca for our community.
- To submit a bug or feature request, file an issue in GitHub Issues or email us at support@snapmaker.com.
- To contribute some code, make sure you have read and followed our guidelines for contributing.
