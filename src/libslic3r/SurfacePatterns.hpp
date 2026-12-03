// SPDX-License-Identifier: GPL-3.0-or-later
// NEOTKO_SURFACE_TAG — Surface Effects patterns (2_51). The 18 grey patterns are adapted from SculptForge
// (https://github.com/islandmed/SculptForge, src/core/BrushAlpha.cpp, GPL-3.0-or-later), made in code from
// noise and simple shapes. Changes here: evaluated straight at a point of the surface instead of baked into a
// 128 px stamp, and the continuous ones without the stamp's fading edge, so they cover a zone without seams.
// The personal build can add more patterns and families after these (private, not published).
#ifndef slic3r_SurfacePatterns_hpp_
#define slic3r_SurfacePatterns_hpp_

namespace Slic3r {
namespace SurfacePatterns {

int         count();
const char *name(int i);
const char *help(int i);
// A stamp is one figure (a bolt, a seam...): it is laid once, centred, `Size` wide. The others go on for ever.
bool        is_stamp(int i);
// Families, for the panel (Classic, and any others the build adds): which one pattern i is in, and their names.
int         family(int i);
int         family_count();
const char *family_name(int f);
const char *family_help(int f);
// 0..1 at (u, v); one motif spans -1..1 (SculptForge's units).
float       eval(int i, double u, double v);

} // namespace SurfacePatterns
} // namespace Slic3r

#endif
