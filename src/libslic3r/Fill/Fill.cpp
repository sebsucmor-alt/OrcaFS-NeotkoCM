#include <assert.h>
#include "AABBTreeLines.hpp"
#include <stdio.h>
#include <memory>
#include <cmath>   // NEOTKO_PATHBLEND_TAG — s280e: atan2/cos/sin del eje medido del degradado

#include "../ClipperUtils.hpp"
#include "../Geometry.hpp"
#include "../Layer.hpp"
#include "../Print.hpp"
#include "../PrintConfig.hpp"
#include "../Surface.hpp"
#include "../NeoDebug.hpp" // NEOTKO_NEODEBUG_CONSOLE_TAG s285 — INFILL channel (path + live switch)
#include "../Model.hpp" // NEOTKO_STICKER_TAG — ModelObject::colorstitch_stickers direct access (Print.hpp only forward-declares ModelObject)

#include "ExtrusionEntity.hpp"
#include "FillBase.hpp"
#include "FillRectilinear.hpp"
#include "FillLightning.hpp"
#include "FillConcentricInternal.hpp"
#include "FillTpmsD.hpp"
#include "FillTpmsFK.hpp"
#include "FillConcentric.hpp"
#include "libslic3r.h"
// NEOTKO_COLORSTITCH_TAG_START
#include <cstdlib>   // getenv (sonda ORCA_STICKER_DUMP)
#include <mutex>                      // NEOTKO_PATHBLEND s282: std::call_once en el log PB_KNOBS
#include "../ColorStitch.hpp"
#include "../SVG.hpp"   // s348 — sonda ORCA_STICKER_DUMP
#include "../SurfaceEffectProfile.hpp" // NEOTKO_PROFILE_TAG — Fase F painter-mode MP override
#include "../Feature/ZBump/ZBump.hpp" // NEOTKO_ZBUMP_TAG — own module, see call site below
// NEOTKO_COLORSTITCH_TAG_END

namespace Slic3r {

// Calculate infill rotation angle (in radians) for a given layer from a rotation template.
// Grammar subset handled (rotation only):
//   [±]α[*Z or !][joint][-][N|B|T][length][* or !]
//   [±]α*                    sets an initial angle only (no layer processed)
// Where:
// - α: angle in degrees. Without a sign it's absolute; with +/− it's relative. α% means a percentage of 360°.
// - Runtime: *Z repeats the instruction Z times; bare * is a no-op used for initialization; ! runs once globally and then stops.
// - Solid signs (D,S,O,M,R) are not processed here; if present they are treated as invalid/non-rotation characters.
// - Joint signs (shape of the turn across a range):
//     / linear;
//     N,n vertical sinus (n = lazy/half amplitude);
//     Z,z horizontal sinus (z = lazy/half amplitude);
//     $ arcsin; L quarter circle H→V; l quarter circle V→H;
//     U,u squared; Q,q cubic; ~ random; ^ pseudorandom; | middle step; # vertical step at end.
// - Counting / range length:
//     After the joint (or after α) a count determines duration of the turn:
//       N = layer count, B = bottom_shell_layers, T = top_shell_layers.
//     Prefix '-' flips the joint (swap initial/final orientation).
// - Length modifiers convert the count to a Z range instead of a pure layer count:
//     mm, cm, m, ' (feet), " (inches), # (standard height of N layers), % (percent of model height).
//
// Behavior:
// - The template string is tokenized by commas/whitespace and evaluated cyclically with one or more "ranges" per token.
// - Absolute α resets the accumulated angle at the start of its range; relative α accumulates.
// - *Z and ! control repetition and one-time execution of tokens across layers.
// - If the template contains no metalanguage symbols, it is treated as a simple comma-separated list of angles repeated by modulo.
// - Returns angle in radians for the requested layer_id. 0° aligns with +X; fillers may internally rotate as needed.
double calculate_infill_rotation_angle(const PrintObject* object,
                                       size_t             layer_id,
                                       const double&      fixed_infill_angle,
                                       const std::string& template_string)
{
    if (template_string.empty()) {
        return Geometry::deg2rad(fixed_infill_angle);
    }
    double             angle = 0.0;
    ConfigOptionFloats rotate_angles;
    const std::string  search_string = "/NnZz$LlUuQq~^|#";
    if (regex_search(template_string, std::regex("[+\\-%*@\'\"cm" + search_string + "]"))) { // template metalanguage of rotating infill
        std::regex                 del("[\\s,]+");
        std::sregex_token_iterator it(template_string.begin(), template_string.end(), del, -1);
        std::vector<std::string>   tk;
        std::sregex_token_iterator end;
        while (it != end) {
            tk.push_back(*it++);
        }
        int    t            = 0;
        int    repeats      = 0;
        double angle_add    = 0;
        double angle_steps  = 1;
        double angle_start  = 0;
        double limit_fill_z = object->get_layer(0)->bottom_z();
        double start_fill_z = limit_fill_z;
        bool   _noop        = false;
        auto              fill_form = std::string::npos;
        bool              _absolute = false;
        bool              _negative = false;
        std::vector<bool> stop(tk.size(), false);

        for (int i = 0; i <= layer_id; i++) {
            double fill_z = object->get_layer(i)->bottom_z();

            if (limit_fill_z < object->get_layer(i)->slice_z) {
                if (repeats) { // if repeats >0 then restore parameters for new iteration
                    limit_fill_z += limit_fill_z - start_fill_z;
                    start_fill_z = fill_z;
                    repeats--;
                } else {
                    start_fill_z = fill_z;
                    limit_fill_z = object->get_layer(i)->print_z;
                    // Solid handling removed: this function only computes rotation.
                    fill_form    = std::string::npos;
                    do {
                        if (!stop[t]) {
                            _noop     = false;
                            _absolute = false;
                            _negative = false;
                            angle_start += angle_add;
                            angle_add   = 0;
                            angle_steps = 1;
                            repeats     = 1;
                            if (tk[t].find('!') != std::string::npos) // this is an one-time instruction
                                stop[t] = true;

                            char* cs = &tk[t][0];

                            if ((cs[0] >= '0' && cs[0] <= '9') && !(cs[0] == '+' || cs[0] == '-')) // absolute/relative
                                _absolute = true;

                            angle_add = strtod(cs, &cs); // read angle parameter

                            if (cs[0] == '%') { // percentage of angles
                                angle_add *= 3.6;
                                cs = &cs[1];
                            }

                            int tit = tk[t].find('*');
                            if (tit != std::string::npos) // overall angle_cycles
                                repeats = strtol(&tk[t][tit + 1], &cs, 0);

                            if (repeats) {                                // run if overall cycles greater than 0
                                // Solid signs (D,S,O,M,R) are not handled here; if present they behave as invalid characters.

                                if (cs[0] == 'B') {
                                    angle_steps = object->print()->default_region_config().bottom_shell_layers.value;
                                } else if (cs[0] == 'T') {
                                    angle_steps = object->print()->default_region_config().top_shell_layers.value;
                                } else {
                                    fill_form = search_string.find(cs[0]);
                                    if (fill_form != std::string::npos)
                                        cs = &cs[1];

                                    _negative   = (cs[0] == '-'); // negative parameter
                                    angle_steps = abs(strtod(cs, &cs));

                                    if (angle_steps && cs[0] != '\0' && cs[0] != '!') {
                                        if (cs[0] == '%') // value in the percents of fill_z
                                            limit_fill_z = angle_steps * object->height() * 1e-8;
                                        else if (cs[0] == '#') // value in the feet
                                            limit_fill_z = angle_steps * object->config().layer_height;
                                        else if (cs[0] == '\'') // value in the feet
                                            limit_fill_z = angle_steps * 12 * 25.4;
                                        else if (cs[0] == '\"') // value in the inches
                                            limit_fill_z = angle_steps * 25.4;
                                        else if (cs[0] == 'c') // value in centimeters
                                            limit_fill_z = angle_steps * 10.;
                                        else if (cs[0] == 'm') {
                                            if (cs[1] == 'm') { // value in the millimeters
                                                limit_fill_z = angle_steps * 1.;
                                            } else{
                                                limit_fill_z = angle_steps * 1000.;
                                            }
                                        }
                                        limit_fill_z += fill_z;
                                        angle_steps = 0; // limit_fill_z has already count
                                    }
                                }
                                if (angle_steps) { // if limit_fill_z does not setting by lenght method. Get count the layer id above model height
                                    if (fill_form == std::string::npos && !_absolute)
                                        angle_add *= (int) angle_steps;
                                    int idx      = i + std::max(angle_steps - 1, 0.);
                                    int sdx      = std::max(0, idx - (int) object->layers().size());
                                    idx          = std::min(idx, (int) object->layers().size() - 1);
                                    limit_fill_z = object->get_layer(idx)->print_z + sdx * object->config().layer_height;
                                }
                                repeats = std::max(--repeats, 0);
                            } else
                                _noop = true; // set the dumb cycle
                            if (_absolute) {  // is absolute
                                angle_start = angle_add;
                                angle_add   = 0;
                            }
                        }
                        if (++t >= tk.size())
                            t = 0;
                    } while (std::all_of(stop.begin(), stop.end(), [](bool v) { return v; }) ?
                                 false :
                                 (t ? _noop : false) || stop[t]); // if this is a dumb instruction which never reaprated twice
                }
            }
            double top_z    = object->get_layer(i)->print_z;
            double negvalue = (_negative ? limit_fill_z - top_z : top_z - start_fill_z) / (limit_fill_z - start_fill_z);

            switch (fill_form) {
            case 0: break;                                                  // /-joint, linear
            case 1: negvalue -= sin(negvalue * PI * 2.) / (PI * 2.); break; // N-joint, sinus, vertical start
            case 2: negvalue -= sin(negvalue * PI * 2.) / (PI * 4.); break; // n-joint, sinus, vertical start, lazy
            case 3: negvalue += sin(negvalue * PI * 2.) / (PI * 2.); break; // Z-joint, sinus, horizontal start
            case 4: negvalue += sin(negvalue * PI * 2.) / (PI * 4.); break; // z-joint, sinus, horizontal start, lazy
            case 5: negvalue = asin(negvalue * 2. - 1.) / PI + 0.5; break;  // $-joint, arcsin
            case 6: negvalue = sin(negvalue * PI / 2.); break;              // L-joint, quarter of circle, horizontal start
            case 7: negvalue = 1. - cos(negvalue * PI / 2.); break;         // l-joint, quarter of circle, vertical start
            case 8: negvalue = 1. - pow(1. - negvalue, 2); break;           // U-joint, squared, x2
            case 9: negvalue = pow(1 - negvalue, 2); break;                 // u-joint, squared, x2 inverse
            case 10: negvalue = 1. - pow(1. - negvalue, 3); break;          // Q-joint, cubic, x3
            case 11: negvalue = pow(1. - negvalue, 3); break;               // q-joint, cubic, x3 inverse
            case 12: negvalue = (double) rand() / RAND_MAX; break;          // ~-joint, random, fill the whole angle
            case 13: negvalue += (double) rand() / RAND_MAX - 0.5; break;   // ^-joint, pseudorandom, disperse at middle line
            case 14: negvalue = 0.5; break;                                 // |-joint, like #-joint but placed at middle angle
            case 15: negvalue = _negative ? 0. : 1.; break;                 // #-joint, vertical at the end angle
            }
            angle = Geometry::deg2rad(angle_start + angle_add * negvalue);
        }
    } else {
        rotate_angles.deserialize(template_string);
        auto rotate_angle_idx = layer_id % rotate_angles.size();
        angle                 = Geometry::deg2rad(rotate_angles.values[rotate_angle_idx]);
    }
    return angle;
}

struct SurfaceFillParams
{
	// Zero based extruder ID.
    unsigned int 	extruder = 0;
	// Infill pattern, adjusted for the density etc.
    InfillPattern  	pattern = InfillPattern(0);

    // FillBase
    // in unscaled coordinates
    coordf_t    	spacing = 0.;
    // infill / perimeter overlap, in unscaled coordinates
    coordf_t    	overlap = 0.;
    // Angle as provided by the region config, in radians.
    float       	angle = 0.f;
    // Orca: is_using_template_angle
    bool        is_using_template_angle = false;
    // Is bridging used for this fill? Bridging parameters may be used even if this->flow.bridge() is not set.
    bool 			bridge;
    // Non-negative for a bridge.
    float 			bridge_angle = 0.f;

    // FillParams
    float       	density = 0.f;
    // Infill line multiplier count.
    int   multiline = 1;
    // Don't adjust spacing to fill the space evenly.
//    bool        	dont_adjust = false;
    // Length of the infill anchor along the perimeter line.
    // 1000mm is roughly the maximum length line that fits into a 32bit coord_t.
    float 			anchor_length     = 1000.f;
    float 			anchor_length_max = 1000.f;

    // width, height of extrusion, nozzle diameter, is bridge
    // For the output, for fill generator.
    Flow 			flow;

	// For the output
    ExtrusionRole	extrusion_role = ExtrusionRole(0);

	// Various print settings?

	// Index of this entry in a linear vector.
    size_t 			idx = 0;
	// infill speed settings
	float			sparse_infill_speed = 0;
	float			top_surface_speed = 0;
	float			solid_infill_speed = 0;

    // Params for lattice infill angles
    float lateral_lattice_angle_1 = 0.f;
    float lateral_lattice_angle_2 = 0.f;
    float infill_lock_depth          = 0;
    float skin_infill_depth          = 0;
    bool symmetric_infill_y_axis = false;

    // Params for Lateral honeycomb
    float infill_overhang_angle = 60.f;

	bool operator<(const SurfaceFillParams &rhs) const {
#define RETURN_COMPARE_NON_EQUAL(KEY) if (this->KEY < rhs.KEY) return true; if (this->KEY > rhs.KEY) return false;
#define RETURN_COMPARE_NON_EQUAL_TYPED(TYPE, KEY) if (TYPE(this->KEY) < TYPE(rhs.KEY)) return true; if (TYPE(this->KEY) > TYPE(rhs.KEY)) return false;

		// Sort first by decreasing bridging angle, so that the bridges are processed with priority when trimming one layer by the other.
		if (this->bridge_angle > rhs.bridge_angle) return true;
		if (this->bridge_angle < rhs.bridge_angle) return false;

		RETURN_COMPARE_NON_EQUAL(extruder);
		RETURN_COMPARE_NON_EQUAL_TYPED(unsigned, pattern);
		RETURN_COMPARE_NON_EQUAL(spacing);
		RETURN_COMPARE_NON_EQUAL(overlap);
		RETURN_COMPARE_NON_EQUAL(angle);
		RETURN_COMPARE_NON_EQUAL(is_using_template_angle);
		RETURN_COMPARE_NON_EQUAL(density);
		RETURN_COMPARE_NON_EQUAL(multiline);
//		RETURN_COMPARE_NON_EQUAL_TYPED(unsigned, dont_adjust);
		RETURN_COMPARE_NON_EQUAL(anchor_length);
		RETURN_COMPARE_NON_EQUAL(anchor_length_max);
		RETURN_COMPARE_NON_EQUAL(flow.width());
		RETURN_COMPARE_NON_EQUAL(flow.height());
		RETURN_COMPARE_NON_EQUAL(flow.nozzle_diameter());
		RETURN_COMPARE_NON_EQUAL_TYPED(unsigned, bridge);
		RETURN_COMPARE_NON_EQUAL_TYPED(unsigned, extrusion_role);
		RETURN_COMPARE_NON_EQUAL(sparse_infill_speed);
		RETURN_COMPARE_NON_EQUAL(top_surface_speed);
		RETURN_COMPARE_NON_EQUAL(solid_infill_speed);
        RETURN_COMPARE_NON_EQUAL(lateral_lattice_angle_1);
		RETURN_COMPARE_NON_EQUAL(lateral_lattice_angle_2);
		RETURN_COMPARE_NON_EQUAL(symmetric_infill_y_axis);
		RETURN_COMPARE_NON_EQUAL(infill_lock_depth);
		RETURN_COMPARE_NON_EQUAL(skin_infill_depth);		RETURN_COMPARE_NON_EQUAL(infill_overhang_angle);

		return false;
	}

	bool operator==(const SurfaceFillParams &rhs) const {
		return  this->extruder 			== rhs.extruder 		&&
				this->pattern 			== rhs.pattern 			&&
				this->spacing 			== rhs.spacing 			&&
				this->overlap 			== rhs.overlap 			&&
				this->angle   			== rhs.angle   			&&
				this->is_using_template_angle == rhs.is_using_template_angle &&
				this->bridge   			== rhs.bridge   		&&
				this->bridge_angle 		== rhs.bridge_angle		&&
				this->density   		== rhs.density   		&&
				this->multiline             == rhs.multiline    &&
//				this->dont_adjust   	== rhs.dont_adjust 		&&
				this->anchor_length  	== rhs.anchor_length    &&
				this->anchor_length_max == rhs.anchor_length_max &&
				this->flow 				== rhs.flow 			&&
				this->extrusion_role	== rhs.extrusion_role	&&
				this->sparse_infill_speed	== rhs.sparse_infill_speed &&
				this->top_surface_speed		== rhs.top_surface_speed &&
				this->solid_infill_speed	== rhs.solid_infill_speed &&
                this->lateral_lattice_angle_1		== rhs.lateral_lattice_angle_1 &&
				this->lateral_lattice_angle_2	    == rhs.lateral_lattice_angle_2 &&
				this->infill_lock_depth      ==  rhs.infill_lock_depth &&
				this->skin_infill_depth      ==  rhs.skin_infill_depth &&
                this->infill_overhang_angle == rhs.infill_overhang_angle;
	}
};

struct SurfaceFill {
	SurfaceFill(const SurfaceFillParams& params) : region_id(size_t(-1)), surface(stCount, ExPolygon()), params(params) {}

	size_t 				region_id;
	Surface 			surface;
	ExPolygons       	expolygons;
	SurfaceFillParams	params;
    // BBS
    std::vector<size_t> region_id_group;
    ExPolygons          no_overlap_expolygons;
};


// Detect narrow infill regions
// Based on the anti-vibration algorithm from PrusaSlicer:
// https://github.com/prusa3d/PrusaSlicer/blob/5dc04b4e8f14f65bbcc5377d62cad3e86c2aea36/src/libslic3r/Fill/FillEnsuring.cpp#L37-L273

static coord_t _MAX_LINE_LENGTH_TO_FILTER() // 4 mm.
{
    return scaled<coord_t>(4.);
}
const constexpr size_t  MAX_SKIPS_ALLOWED           = 2; // Skip means propagation through long line.
const constexpr size_t  MIN_DEPTH_FOR_LINE_REMOVING = 5;

struct LineNode
{
    struct State
    {
        // The total number of long lines visited before this node was reached.
        // We just need the minimum number of all possible paths to decide whether we can remove the line or not.
        int min_skips_taken             = 0;
        // The total number of short lines visited before this node was reached.
        int total_short_lines           = 0;
        // Some initial line is touching some long line. This information is propagated to neighbors.
        bool initial_touches_long_lines = false;
        bool initialized                = false;

        void reset() {
            this->min_skips_taken            = 0;
            this->total_short_lines          = 0;
            this->initial_touches_long_lines = false;
            this->initialized                = false;
        }
    };

    explicit LineNode(const Line &line) : line(line) {}

    Line                   line;
    // Pointers to line nodes in the previous and the next section that overlap with this line.
    std::vector<LineNode*> next_section_overlapping_lines;
    std::vector<LineNode*> prev_section_overlapping_lines;

    bool                   is_removed = false;

    State                  state;

    // Return true if some initial line is touching some long line and this information was propagated into the current line.
    bool is_initial_line_touching_long_lines() const {
        if (prev_section_overlapping_lines.empty())
            return false;

        for (LineNode *line_node : prev_section_overlapping_lines) {
            if (line_node->state.initial_touches_long_lines)
                return true;
        }

        return false;
    }

    // Return true if the current line overlaps with some long line in the previous section.
    bool is_touching_long_lines_in_previous_layer() const {
        if (prev_section_overlapping_lines.empty())
            return false;

        const auto MAX_LINE_LENGTH_TO_FILTER = _MAX_LINE_LENGTH_TO_FILTER();
        for (LineNode *line_node : prev_section_overlapping_lines) {
            if (!line_node->is_removed && line_node->line.length() >= MAX_LINE_LENGTH_TO_FILTER)
                return true;
        }

        return false;
    }

    // Return true if the current line overlaps with some line in the next section.
    bool has_next_layer_neighbours() const {
        if (next_section_overlapping_lines.empty())
            return false;

        for (LineNode *line_node : next_section_overlapping_lines) {
            if (!line_node->is_removed)
                return true;
        }

        return false;
    }
};

using LineNodes = std::vector<LineNode>;

inline bool are_lines_overlapping_in_y_axes(const Line &first_line, const Line &second_line) {
    return (second_line.a.y() <= first_line.a.y() && first_line.a.y() <= second_line.b.y())
        || (second_line.a.y() <= first_line.b.y() && first_line.b.y() <= second_line.b.y())
        || (first_line.a.y() <= second_line.a.y() && second_line.a.y() <= first_line.b.y())
        || (first_line.a.y() <= second_line.b.y() && second_line.b.y() <= first_line.b.y());
}

bool can_line_note_be_removed(const LineNode &line_node) {
    const auto MAX_LINE_LENGTH_TO_FILTER = _MAX_LINE_LENGTH_TO_FILTER();
    return (line_node.line.length() < MAX_LINE_LENGTH_TO_FILTER)
        && (line_node.state.total_short_lines > int(MIN_DEPTH_FOR_LINE_REMOVING)
            || (!line_node.is_initial_line_touching_long_lines() && !line_node.has_next_layer_neighbours()));
}

// Remove the node and propagate its removal to the previous sections.
void propagate_line_node_remove(const LineNode &line_node) {
    std::queue<LineNode *> line_node_queue;
    for (LineNode *prev_line : line_node.prev_section_overlapping_lines) {
        if (prev_line->is_removed)
            continue;

        line_node_queue.emplace(prev_line);
    }

    for (; !line_node_queue.empty(); line_node_queue.pop()) {
        LineNode &line_to_check = *line_node_queue.front();

        if (can_line_note_be_removed(line_to_check)) {
            line_to_check.is_removed = true;

            for (LineNode *prev_line : line_to_check.prev_section_overlapping_lines) {
                if (prev_line->is_removed)
                    continue;

                line_node_queue.emplace(prev_line);
            }
        }
    }
}

// Filter out short extrusions that could create vibrations.
static std::vector<Lines> filter_vibrating_extrusions(const std::vector<Lines> &lines_sections) {
    // Initialize all line nodes.
    std::vector<LineNodes> line_nodes_sections(lines_sections.size());
    for (const Lines &lines_section : lines_sections) {
        const size_t section_idx = &lines_section - lines_sections.data();

        line_nodes_sections[section_idx].reserve(lines_section.size());
        for (const Line &line : lines_section) {
            line_nodes_sections[section_idx].emplace_back(line);
        }
    }

    // Precalculate for each line node which line nodes in the previous and next section this line node overlaps.
    for (auto curr_lines_section_it = line_nodes_sections.begin(); curr_lines_section_it != line_nodes_sections.end(); ++curr_lines_section_it) {
        if (curr_lines_section_it != line_nodes_sections.begin()) {
            const auto prev_lines_section_it = std::prev(curr_lines_section_it);
            for (LineNode &curr_line : *curr_lines_section_it) {
                for (LineNode &prev_line : *prev_lines_section_it) {
                    if (are_lines_overlapping_in_y_axes(curr_line.line, prev_line.line)) {
                        curr_line.prev_section_overlapping_lines.emplace_back(&prev_line);
                    }
                }
            }
        }

        if (std::next(curr_lines_section_it) != line_nodes_sections.end()) {
            const auto next_lines_section_it = std::next(curr_lines_section_it);
            for (LineNode &curr_line : *curr_lines_section_it) {
                for (LineNode &next_line : *next_lines_section_it) {
                    if (are_lines_overlapping_in_y_axes(curr_line.line, next_line.line)) {
                        curr_line.next_section_overlapping_lines.emplace_back(&next_line);
                    }
                }
            }
        }
    }

    const auto MAX_LINE_LENGTH_TO_FILTER = _MAX_LINE_LENGTH_TO_FILTER();
    // Select each section as the initial lines section and propagate line node states from this initial lines section to the last lines section.
    // During this propagation, we remove those lines that meet the conditions for its removal.
    // When some line is removed, we propagate this removal to previous layers.
    for (size_t initial_line_section_idx = 0; initial_line_section_idx < line_nodes_sections.size(); ++initial_line_section_idx) {
        // Stars from non-removed short lines.
        for (LineNode &initial_line : line_nodes_sections[initial_line_section_idx]) {
            if (initial_line.is_removed || initial_line.line.length() >= MAX_LINE_LENGTH_TO_FILTER)
                continue;

            initial_line.state.reset();
            initial_line.state.total_short_lines          = 1;
            initial_line.state.initial_touches_long_lines = initial_line.is_touching_long_lines_in_previous_layer();
            initial_line.state.initialized                = true;
        }

        // Iterate from the initial lines section until the last lines section.
        for (size_t propagation_line_section_idx = initial_line_section_idx; propagation_line_section_idx < line_nodes_sections.size(); ++propagation_line_section_idx) {
            // Before we propagate node states into next lines sections, we reset the state of all line nodes in the next line section.
            if (propagation_line_section_idx + 1 < line_nodes_sections.size()) {
                for (LineNode &propagation_line : line_nodes_sections[propagation_line_section_idx + 1]) {
                    propagation_line.state.reset();
                }
            }

            for (LineNode &propagation_line : line_nodes_sections[propagation_line_section_idx]) {
                if (propagation_line.is_removed || !propagation_line.state.initialized)
                    continue;

                for (LineNode *neighbour_line : propagation_line.next_section_overlapping_lines) {
                    if (neighbour_line->is_removed)
                        continue;

                    const bool is_short_line   = neighbour_line->line.length() < MAX_LINE_LENGTH_TO_FILTER;
                    const bool is_skip_allowed = propagation_line.state.min_skips_taken < int(MAX_SKIPS_ALLOWED);

                    if (!is_short_line && !is_skip_allowed)
                        continue;

                    const int neighbour_total_short_lines = propagation_line.state.total_short_lines + int(is_short_line);
                    const int neighbour_min_skips_taken   = propagation_line.state.min_skips_taken + int(!is_short_line);

                    if (neighbour_line->state.initialized) {
                        // When the state of the node was previously filled, then we need to update data in such a way
                        // that will maximize the possibility of removing this node.
                        neighbour_line->state.min_skips_taken = std::max(neighbour_line->state.min_skips_taken, neighbour_total_short_lines);
                        neighbour_line->state.min_skips_taken = std::min(neighbour_line->state.min_skips_taken, neighbour_min_skips_taken);

                        // We will keep updating neighbor initial_touches_long_lines until it is equal to false.
                        if (neighbour_line->state.initial_touches_long_lines) {
                            neighbour_line->state.initial_touches_long_lines = propagation_line.state.initial_touches_long_lines;
                        }
                    } else {
                        neighbour_line->state.total_short_lines          = neighbour_total_short_lines;
                        neighbour_line->state.min_skips_taken            = neighbour_min_skips_taken;
                        neighbour_line->state.initial_touches_long_lines = propagation_line.state.initial_touches_long_lines;
                        neighbour_line->state.initialized                = true;
                    }
                }

                if (can_line_note_be_removed(propagation_line)) {
                    // Remove the current node and propagate its removal to the previous sections.
                    propagation_line.is_removed = true;
                    propagate_line_node_remove(propagation_line);
                }
            }
        }
    }

    // Create lines sections without filtered-out lines.
    std::vector<Lines> lines_sections_out(line_nodes_sections.size());
    for (const std::vector<LineNode> &line_nodes_section : line_nodes_sections) {
        const size_t section_idx = &line_nodes_section - line_nodes_sections.data();

        for (const LineNode &line_node : line_nodes_section) {
            if (!line_node.is_removed) {
                lines_sections_out[section_idx].emplace_back(line_node.line);
            }
        }
    }

    return lines_sections_out;
}

void split_solid_surface(size_t layer_id, const SurfaceFill &fill, ExPolygons &normal_infill, ExPolygons &narrow_infill)
{
    assert(fill.surface.surface_type == stInternalSolid);

	switch (fill.params.pattern) {
    case ipRectilinear:
    case ipMonotonic:
    case ipMonotonicLine:
    case ipAlignedRectilinear:
        // Only support straight line based infill
        break;

    default:
        // For all other types, don't split
        return;
    }

    Polygons normal_fill_areas;  // Areas that filled with normal infill

    constexpr double connect_extrusions = true;

    const coord_t scaled_spacing                      = scaled<coord_t>(fill.params.spacing);
    double        distance_limit_reconnection         = 2.0 * double(scaled_spacing);
    double        squared_distance_limit_reconnection = distance_limit_reconnection * distance_limit_reconnection;
    // Calculate infill direction, see Fill::_infill_direction
    double        base_angle                          = fill.params.angle + float(M_PI / 2.);
    // For pattern other than ipAlignedRectilinear, the angle are alternated
    if (fill.params.pattern != ipAlignedRectilinear) {
        size_t idx = layer_id / fill.surface.thickness_layers;
        base_angle += (idx & 1) ? float(M_PI / 2.) : 0;
    }
    const double aligning_angle = -base_angle + PI;

	for (const ExPolygon &expolygon : fill.expolygons) {
        Polygons filled_area = to_polygons(expolygon);
        polygons_rotate(filled_area, aligning_angle);
        BoundingBox bb = get_extents(filled_area);

        Polygons inner_area = intersection(filled_area, opening(filled_area, 2 * scaled_spacing, 3 * scaled_spacing));

        inner_area = shrink(inner_area, scaled_spacing * 0.5 - scaled<double>(fill.params.overlap));

        AABBTreeLines::LinesDistancer<Line> area_walls{to_lines(inner_area)};

        const size_t  n_vlines = (bb.max.x() - bb.min.x() + scaled_spacing - 1) / scaled_spacing;
        const coord_t y_min    = bb.min.y();
        const coord_t y_max    = bb.max.y();
        Lines         vertical_lines(n_vlines);
        for (size_t i = 0; i < n_vlines; i++) {
            coord_t x           = bb.min.x() + i * double(scaled_spacing);
            vertical_lines[i].a = Point{x, y_min};
            vertical_lines[i].b = Point{x, y_max};
        }

        if (!vertical_lines.empty()) {
            vertical_lines.push_back(vertical_lines.back());
            vertical_lines.back().a = Point{coord_t(bb.min.x() + n_vlines * double(scaled_spacing) + scaled_spacing * 0.5), y_min};
            vertical_lines.back().b = Point{vertical_lines.back().a.x(), y_max};
        }

        std::vector<Lines> polygon_sections(n_vlines);

        for (size_t i = 0; i < n_vlines; i++) {
            const auto intersections = area_walls.intersections_with_line<true>(vertical_lines[i]);

            for (int intersection_idx = 0; intersection_idx < int(intersections.size()) - 1; intersection_idx++) {
                const auto &a = intersections[intersection_idx];
                const auto &b = intersections[intersection_idx + 1];
                if (area_walls.outside((a.first + b.first) / 2) < 0) {
                    if (std::abs(a.first.y() - b.first.y()) > scaled_spacing) {
                        polygon_sections[i].emplace_back(a.first, b.first);
                    }
                }
            }
        }

        polygon_sections = filter_vibrating_extrusions(polygon_sections);

        Polygons reconstructed_area{};
        // reconstruct polygon from polygon sections
        {
            struct TracedPoly
            {
                Points lows;
                Points highs;
            };

            std::vector<std::vector<Line>> polygon_sections_w_width = polygon_sections;
            for (auto &slice : polygon_sections_w_width) {
                for (Line &l : slice) {
                    l.a -= Point{0.0, 0.5 * scaled_spacing};
                    l.b += Point{0.0, 0.5 * scaled_spacing};
                }
            }

            std::vector<TracedPoly> current_traced_polys;
            for (const auto &polygon_slice : polygon_sections_w_width) {
                std::unordered_set<const Line *> used_segments;
                for (TracedPoly &traced_poly : current_traced_polys) {
                    auto candidates_begin = std::upper_bound(polygon_slice.begin(), polygon_slice.end(), traced_poly.lows.back(),
                                                             [](const Point &low, const Line &seg) { return seg.b.y() > low.y(); });
                    auto candidates_end   = std::upper_bound(polygon_slice.begin(), polygon_slice.end(), traced_poly.highs.back(),
                                                             [](const Point &high, const Line &seg) { return seg.a.y() > high.y(); });

                    bool segment_added = false;
                    for (auto candidate = candidates_begin; candidate != candidates_end && !segment_added; candidate++) {
                        if (used_segments.find(&(*candidate)) != used_segments.end()) {
                            continue;
                        }
                        if (connect_extrusions && (traced_poly.lows.back() - candidates_begin->a).cast<double>().squaredNorm() <
                                                      squared_distance_limit_reconnection) {
                            traced_poly.lows.push_back(candidates_begin->a);
                        } else {
                            traced_poly.lows.push_back(traced_poly.lows.back() + Point{scaled_spacing / 2, coord_t(0)});
                            traced_poly.lows.push_back(candidates_begin->a - Point{scaled_spacing / 2, 0});
                            traced_poly.lows.push_back(candidates_begin->a);
                        }

                        if (connect_extrusions && (traced_poly.highs.back() - candidates_begin->b).cast<double>().squaredNorm() <
                                                      squared_distance_limit_reconnection) {
                            traced_poly.highs.push_back(candidates_begin->b);
                        } else {
                            traced_poly.highs.push_back(traced_poly.highs.back() + Point{scaled_spacing / 2, 0});
                            traced_poly.highs.push_back(candidates_begin->b - Point{scaled_spacing / 2, 0});
                            traced_poly.highs.push_back(candidates_begin->b);
                        }
                        segment_added = true;
                        used_segments.insert(&(*candidates_begin));
                    }

                    if (!segment_added) {
                        // Zero or multiple overlapping segments. Resolving this is nontrivial,
                        // so we just close this polygon and maybe open several new. This will hopefully happen much less often
                        traced_poly.lows.push_back(traced_poly.lows.back() + Point{scaled_spacing / 2, 0});
                        traced_poly.highs.push_back(traced_poly.highs.back() + Point{scaled_spacing / 2, 0});
                        Polygon &new_poly = reconstructed_area.emplace_back(std::move(traced_poly.lows));
                        new_poly.points.insert(new_poly.points.end(), traced_poly.highs.rbegin(), traced_poly.highs.rend());
                        traced_poly.lows.clear();
                        traced_poly.highs.clear();
                    }
                }

                current_traced_polys.erase(std::remove_if(current_traced_polys.begin(), current_traced_polys.end(),
                                                          [](const TracedPoly &tp) { return tp.lows.empty(); }),
                                           current_traced_polys.end());

                for (const auto &segment : polygon_slice) {
                    if (used_segments.find(&segment) == used_segments.end()) {
                        TracedPoly &new_tp = current_traced_polys.emplace_back();
                        new_tp.lows.push_back(segment.a - Point{scaled_spacing / 2, 0});
                        new_tp.lows.push_back(segment.a);
                        new_tp.highs.push_back(segment.b - Point{scaled_spacing / 2, 0});
                        new_tp.highs.push_back(segment.b);
                    }
                }
            }

            // add not closed polys
            for (TracedPoly &traced_poly : current_traced_polys) {
                Polygon &new_poly = reconstructed_area.emplace_back(std::move(traced_poly.lows));
                new_poly.points.insert(new_poly.points.end(), traced_poly.highs.rbegin(), traced_poly.highs.rend());
            }
        }

        polygons_append(normal_fill_areas, reconstructed_area);
    }

    polygons_rotate(normal_fill_areas, -aligning_angle);

    // Do the split
    ExPolygons normal_fill_areas_ex = union_safety_offset_ex(normal_fill_areas);
    ExPolygons narrow_fill_areas    = diff_ex(fill.expolygons, normal_fill_areas_ex);

    // Merge very small areas that is smaller than a single line width to the normal infill if they touches
    for (auto iter = narrow_fill_areas.begin(); iter != narrow_fill_areas.end();) {
        auto shrinked_expoly = offset_ex(*iter, -scaled_spacing * 0.5);
        if (shrinked_expoly.empty()) {
            // Too small! Check if it touches any normal infills
            auto     expanede_exploy          = offset_ex(*iter, scaled_spacing * 0.3);
            Polygons normal_fill_area_clipped = ClipperUtils::clip_clipper_polygons_with_subject_bbox(normal_fill_areas_ex, get_extents(expanede_exploy));
            auto     touch_check              = intersection_ex(normal_fill_area_clipped, expanede_exploy);
            if (!touch_check.empty()) {
                normal_fill_areas_ex.emplace_back(*iter);
                iter = narrow_fill_areas.erase(iter);
                continue;
            }
        }
        iter++;
    }

    if (narrow_fill_areas.empty()) {
        // No split needed
        return;
    }

    // Expand the normal infills a little bit to avoid gaps between normal and narrow infills
    normal_infill = intersection_ex(offset_ex(normal_fill_areas_ex, scaled_spacing * 0.1), fill.expolygons);
    narrow_infill = narrow_fill_areas;

#ifdef DEBUG_SURFACE_SPLIT
    {
        BoundingBox bbox   = get_extents(fill.expolygons);
        bbox.offset(scale_(1.));
        ::Slic3r::SVG svg(debug_out_path("surface_split_%d.svg", layer_id), bbox);
        svg.draw(to_lines(fill.expolygons), "red", scale_(0.1));
        svg.draw(normal_infill, "blue", 0.5);
        svg.draw(narrow_infill, "green", 0.5);
        svg.Close();
    }
#endif
}

std::vector<SurfaceFill> group_fills(const Layer &layer, LockRegionParam &lock_param)
{
	std::vector<SurfaceFill> surface_fills;
	// Fill in a map of a region & surface to SurfaceFillParams.
	std::set<SurfaceFillParams> 						set_surface_params;
	std::vector<std::vector<const SurfaceFillParams*>> 	region_to_surface_params(layer.regions().size(), std::vector<const SurfaceFillParams*>());
    SurfaceFillParams									params;
    bool 												has_internal_voids = false;
	const PrintObjectConfig&							object_config = layer.object()->config();

	auto append_flow_param = [](std::map<Flow, ExPolygons> &flow_params, Flow flow, const ExPolygon &exp) {
        auto it = flow_params.find(flow);
        if (it == flow_params.end())
            flow_params.insert({flow, {exp}});
        else
            it->second.push_back(exp);
    };

	auto append_density_param = [](std::map<float, ExPolygons> &density_params, float density, const ExPolygon &exp) {
        auto it = density_params.find(density);
        if (it == density_params.end())
            density_params.insert({density, {exp}});
        else
            it->second.push_back(exp);
    };

	for (size_t region_id = 0; region_id < layer.regions().size(); ++ region_id) {
		const LayerRegion  &layerm = *layer.regions()[region_id];
		region_to_surface_params[region_id].assign(layerm.fill_surfaces.size(), nullptr);
	    for (const Surface &surface : layerm.fill_surfaces.surfaces)
	        if (surface.surface_type == stInternalVoid)
	        	has_internal_voids = true;
	        else {
		        const PrintRegionConfig &region_config = layerm.region().config();
		        FlowRole extrusion_role = surface.is_top() ? frTopSolidInfill : (surface.is_solid() ? frSolidInfill : frInfill);
		        bool     is_bridge 	    = layer.id() > 0 && surface.is_bridge();
                const unsigned int effective_extruder = layerm.extruder(extrusion_role);
		        params.extruder 	 = effective_extruder;
		        params.pattern 		 = region_config.sparse_infill_pattern.value;
		        params.density       = float(region_config.sparse_infill_density);
                params.lateral_lattice_angle_1 = region_config.lateral_lattice_angle_1;
                params.lateral_lattice_angle_2 = region_config.lateral_lattice_angle_2;
                params.infill_overhang_angle = region_config.infill_overhang_angle;
                if (params.pattern == ipLockedZag) {
                    params.infill_lock_depth = scale_(region_config.infill_lock_depth);
                    params.skin_infill_depth = scale_(region_config.skin_infill_depth);
                }
                if (params.pattern == ipCrossZag || params.pattern == ipLockedZag) {
                    params.symmetric_infill_y_axis = region_config.symmetric_infill_y_axis;
                } else if (params.pattern == ipZigZag) {
                    params.symmetric_infill_y_axis = region_config.symmetric_infill_y_axis;
                }

                if (surface.is_solid()) {
                    if (surface.is_external() && !is_bridge) {
                        if (surface.is_top()) {
                            params.pattern = region_config.top_surface_pattern.value;
                            params.density = float(region_config.top_surface_density);
                        } else { // Surface is bottom
                            params.pattern = region_config.bottom_surface_pattern.value;
                            params.density = float(region_config.bottom_surface_density);
                        }
                    // NEOTKO_MULTIPASS_TAG (port s129) — penultimate solid surface has its own pattern
                    // (default Monotonic Line, required by PathBlend/ColorStitch) and its own density.
                    // internal_solid_infill_pattern then governs only the remaining internal solid.
                    } else if (surface.surface_type == stPenultimateInternalSolid) {
                        // penu keys live in PrintObjectConfig (not region) → object_config.
                        params.pattern = object_config.penultimate_solid_infill_pattern.value;
                        params.density = float(object_config.penultimate_solid_infill_density);
                    } else if (surface.is_solid_infill()) {
                        params.pattern = region_config.internal_solid_infill_pattern.value;
                        params.density = 100.f;
                    } else {
                        if (region_config.top_surface_pattern == ipMonotonic || region_config.top_surface_pattern == ipMonotonicLine)
                            params.pattern = ipMonotonic;
                        else
                            params.pattern = ipRectilinear;
                        params.density = 100.f;
                    }
                } else if (params.density <= 0)
                    continue;

				params.extrusion_role = erInternalInfill;
                if (is_bridge) {
                    if (surface.is_internal_bridge())
                        params.extrusion_role = erInternalBridgeInfill;
                    else
                        params.extrusion_role = erBridgeInfill;
                } else if (surface.is_solid()) {
                    if (surface.is_top()) {
                        params.extrusion_role = erTopSolidInfill;
                    } else if (surface.is_bottom()) {
                        params.extrusion_role = erBottomSurface;
                    // NEOTKO_MULTIPASS_TAG (port s129): penultimate layers get dedicated role.
                    } else if (surface.surface_type == stPenultimateInternalSolid) {
                        params.extrusion_role = erPenultimateInfill;
                    } else {
                        params.extrusion_role = erSolidInfill;
                    }
                }
                // Orca: apply fill multiline only for sparse infill
                params.multiline = params.extrusion_role == erInternalInfill ? int(region_config.fill_multiline) : 1;

                if (params.extrusion_role == erInternalInfill) {
                    params.angle = calculate_infill_rotation_angle(layer.object(), layer.id(), region_config.infill_direction.value,
                                                                   region_config.sparse_infill_rotate_template.value);
                    params.is_using_template_angle = !region_config.sparse_infill_rotate_template.value.empty();
                } else {
                    params.angle = calculate_infill_rotation_angle(layer.object(), layer.id(), region_config.solid_infill_direction.value,
                                                                   region_config.solid_infill_rotate_template.value);
                    params.is_using_template_angle = !region_config.solid_infill_rotate_template.value.empty();
                }
                params.bridge_angle = float(surface.bridge_angle);
                
                if (region_config.align_infill_direction_to_model) {
                    auto m = layer.object()->trafo().matrix();
                    params.angle += atan2((float) m(1, 0), (float) m(0, 0));
                }

                // Calculate the actual flow we'll be using for this infill.
		        params.bridge = is_bridge || Fill::use_bridge_flow(params.pattern);
                const bool is_thick_bridge = surface.is_bridge() && (surface.is_internal_bridge() ? object_config.thick_internal_bridges : object_config.thick_bridges);
				params.flow   = params.bridge ?
					//Orca: enable thick bridge based on config
					layerm.bridging_flow(extrusion_role, is_thick_bridge) :
					layerm.flow(extrusion_role, (surface.thickness == -1) ? layer.height : surface.thickness);
				// record speed params
                if (!params.bridge) {
                    const PrintConfig  &print_config = layer.object()->print()->config();
                    const unsigned int  filament_id  = params.extruder > 0 ? params.extruder - 1 : 0;
                    if (params.extrusion_role == erInternalInfill)
                        params.sparse_infill_speed = get_value_at(print_config, region_config.sparse_infill_speed, ConfigFlowDomain::Process, filament_id);
                    else if (params.extrusion_role == erTopSolidInfill) {
                        params.top_surface_speed = get_value_at(print_config, region_config.top_surface_speed, ConfigFlowDomain::Process, filament_id);
                    } else if (params.extrusion_role == erSolidInfill)
                        params.solid_infill_speed = get_value_at(print_config, region_config.internal_solid_infill_speed, ConfigFlowDomain::Process, filament_id);
                }
				// Calculate flow spacing for infill pattern generation.
		        if (surface.is_solid() || is_bridge) {
		            params.spacing = params.flow.spacing();
		            // Don't limit anchor length for solid or bridging infill.
		            params.anchor_length = 1000.f;
					params.anchor_length_max = 1000.f;
		        } else {
					// Internal infill pattern spacing must stay independent of the current layer height and first-layer line width,
					// so sparse infill stays aligned over all layers of the current region.
		            params.spacing = layerm.flow(frInfill, layer.object()->config().layer_height, false).spacing();
		            // Anchor a sparse infill to inner perimeters with the following anchor length:
		        	params.anchor_length = float(region_config.infill_anchor);
					if (region_config.infill_anchor.percent)
						params.anchor_length = float(params.anchor_length * 0.01 * params.spacing);
					params.anchor_length_max = float(region_config.infill_anchor_max);
					if (region_config.infill_anchor_max.percent)
						params.anchor_length_max = float(params.anchor_length_max * 0.01 * params.spacing);
					params.anchor_length = std::min(params.anchor_length, params.anchor_length_max);
				}

				//get locked region param
				if (params.pattern == ipLockedZag){
					const PrintObject *object = layerm.layer()->object();
					auto nozzle_diameter = float(object->print()->config().nozzle_diameter.get_at(effective_extruder - 1));
					Flow skin_flow = params.bridge ? params.flow : Flow::new_from_config_width(extrusion_role, region_config.skin_infill_line_width, nozzle_diameter, float((surface.thickness == -1) ? layer.height : surface.thickness));
					//add skin flow
					append_flow_param(lock_param.skin_flow_params, skin_flow, surface.expolygon);

					Flow skeleton_flow = params.bridge ? params.flow : Flow::new_from_config_width(extrusion_role, region_config.skeleton_infill_line_width, nozzle_diameter, float((surface.thickness == -1) ? layer.height : surface.thickness)) ;
					// add skeleton flow
					append_flow_param(lock_param.skeleton_flow_params, skeleton_flow, surface.expolygon);

					// add skin density
					append_density_param(lock_param.skin_density_params, float(0.01 * region_config.skin_infill_density), surface.expolygon);

					// add skin density
					append_density_param(lock_param.skeleton_density_params, float(0.01 * region_config.skeleton_infill_density), surface.expolygon);

				}

                auto it_params = set_surface_params.find(params);

		        if (it_params == set_surface_params.end())
		        	it_params = set_surface_params.insert(it_params, params);
		        region_to_surface_params[region_id][&surface - &layerm.fill_surfaces.surfaces.front()] = &(*it_params);
		    }
	}

	surface_fills.reserve(set_surface_params.size());
	for (const SurfaceFillParams &params : set_surface_params) {
		const_cast<SurfaceFillParams&>(params).idx = surface_fills.size();
		surface_fills.emplace_back(params);
	}

	for (size_t region_id = 0; region_id < layer.regions().size(); ++ region_id) {
		const LayerRegion &layerm = *layer.regions()[region_id];
	    for (const Surface &surface : layerm.fill_surfaces.surfaces)
	        if (surface.surface_type != stInternalVoid) {
	        	const SurfaceFillParams *params = region_to_surface_params[region_id][&surface - &layerm.fill_surfaces.surfaces.front()];
				if (params != nullptr) {
	        		SurfaceFill &fill = surface_fills[params->idx];
                    if (fill.region_id == size_t(-1)) {
	        			fill.region_id = region_id;
	        			fill.surface = surface;
	        			fill.expolygons.emplace_back(std::move(fill.surface.expolygon));
						//BBS
						fill.region_id_group.push_back(region_id);
						fill.no_overlap_expolygons = layerm.fill_no_overlap_expolygons;
					} else {
						fill.expolygons.emplace_back(surface.expolygon);
						//BBS
						auto t = find(fill.region_id_group.begin(), fill.region_id_group.end(), region_id);
						if (t == fill.region_id_group.end()) {
							fill.region_id_group.push_back(region_id);
							fill.no_overlap_expolygons = union_ex(fill.no_overlap_expolygons, layerm.fill_no_overlap_expolygons);
						}
					}
				}
	        }
	}

	{
		Polygons all_polygons;
		for (SurfaceFill &fill : surface_fills)
			if (! fill.expolygons.empty()) {
				if (fill.expolygons.size() > 1 || ! all_polygons.empty()) {
					Polygons polys = to_polygons(std::move(fill.expolygons));
		            // Make a union of polygons, use a safety offset, subtract the preceding polygons.
				    // Bridges are processed first (see SurfaceFill::operator<())
		            fill.expolygons = all_polygons.empty() ? union_safety_offset_ex(polys) : diff_ex(polys, all_polygons, ApplySafetyOffset::Yes);
					append(all_polygons, std::move(polys));
				} else if (&fill != &surface_fills.back())
					append(all_polygons, to_polygons(fill.expolygons));
	        }
	}

    // we need to detect any narrow surfaces that might collapse
    // when adding spacing below
    // such narrow surfaces are often generated in sloping walls
    // by bridge_over_infill() and combine_infill() as a result of the
    // subtraction of the combinable area from the layer infill area,
    // which leaves small areas near the perimeters
    // we are going to grow such regions by overlapping them with the void (if any)
    // TODO: detect and investigate whether there could be narrow regions without
    // any void neighbors
    if (has_internal_voids) {
    	// Internal voids are generated only if "infill_only_where_needed" or "infill_every_layers" are active.
        coord_t  distance_between_surfaces = 0;
        Polygons surfaces_polygons;
        Polygons voids;
		int      region_internal_infill = -1;
		int		 region_solid_infill = -1;
		int		 region_some_infill = -1;
    	for (SurfaceFill &surface_fill : surface_fills)
			if (! surface_fill.expolygons.empty()) {
    			distance_between_surfaces = std::max(distance_between_surfaces, surface_fill.params.flow.scaled_spacing());
				append((surface_fill.surface.surface_type == stInternalVoid) ? voids : surfaces_polygons, to_polygons(surface_fill.expolygons));
				if (surface_fill.surface.surface_type == stInternalSolid)
					region_internal_infill = (int)surface_fill.region_id;
				if (surface_fill.surface.is_solid())
					region_solid_infill = (int)surface_fill.region_id;
				if (surface_fill.surface.surface_type != stInternalVoid)
					region_some_infill = (int)surface_fill.region_id;
			}
    	if (! voids.empty() && ! surfaces_polygons.empty()) {
    		// First clip voids by the printing polygons, as the voids were ignored by the loop above during mutual clipping.
    		voids = diff(voids, surfaces_polygons);
	        // Corners of infill regions, which would not be filled with an extrusion path with a radius of distance_between_surfaces/2
	        Polygons collapsed = diff(
	            surfaces_polygons,
				opening(surfaces_polygons, float(distance_between_surfaces /2), float(distance_between_surfaces / 2 + ClipperSafetyOffset)));
	        //FIXME why the voids are added to collapsed here? First it is expensive, second the result may lead to some unwanted regions being
	        // added if two offsetted void regions merge.
	        // polygons_append(voids, collapsed);
	        ExPolygons extensions = intersection_ex(expand(collapsed, float(distance_between_surfaces)), voids, ApplySafetyOffset::Yes);
	        // Now find an internal infill SurfaceFill to add these extrusions to.
	        SurfaceFill *internal_solid_fill = nullptr;
			unsigned int region_id = 0;
			if (region_internal_infill != -1)
				region_id = region_internal_infill;
			else if (region_solid_infill != -1)
				region_id = region_solid_infill;
			else if (region_some_infill != -1)
				region_id = region_some_infill;
			const LayerRegion& layerm = *layer.regions()[region_id];
	        for (SurfaceFill &surface_fill : surface_fills)
	        	if (surface_fill.surface.surface_type == stInternalSolid && std::abs(layer.height - surface_fill.params.flow.height()) < EPSILON) {
	        		internal_solid_fill = &surface_fill;
	        		break;
	        	}
	        if (internal_solid_fill == nullptr) {
	        	// Produce another solid fill.
		        params.extruder 	 = layerm.extruder(frSolidInfill);
                const auto top_pattern = layerm.region().config().top_surface_pattern;
                if(top_pattern == ipMonotonic || top_pattern == ipMonotonicLine)
                    params.pattern = top_pattern;
                else
                    params.pattern 		 = ipRectilinear;
	            params.density 		 = 100.f;
		        params.extrusion_role = erSolidInfill;
		        const PrintRegionConfig &region_config = layerm.region().config();
                params.angle = calculate_infill_rotation_angle(layer.object(), layer.id(), region_config.solid_infill_direction.value,
                                                               region_config.solid_infill_rotate_template.value);
                params.is_using_template_angle = !region_config.solid_infill_rotate_template.value.empty();

                // calculate the actual flow we'll be using for this infill
				params.flow = layerm.flow(frSolidInfill);
		        params.spacing = params.flow.spacing();
				surface_fills.emplace_back(params);
				surface_fills.back().surface.surface_type = stInternalSolid;
				surface_fills.back().surface.thickness = layer.height;
				surface_fills.back().expolygons = std::move(extensions);
	        } else {
	        	append(extensions, std::move(internal_solid_fill->expolygons));
	        	internal_solid_fill->expolygons = union_ex(extensions);
	        }
		}
    }

	// BBS: detect narrow internal solid infill area and use ipConcentricInternal pattern instead
	if (layer.object()->config().detect_narrow_internal_solid_infill) {
		size_t surface_fills_size = surface_fills.size();
		for (size_t i = 0; i < surface_fills_size; i++) {
			if (surface_fills[i].surface.surface_type != stInternalSolid)
				continue;

			ExPolygons normal_infill;
            ExPolygons narrow_infill;
            split_solid_surface(layer.id(), surface_fills[i], normal_infill, narrow_infill);

			if (narrow_infill.empty()) {
				// BBS: has no narrow expolygon
				continue;
			} else if (normal_infill.empty()) {
				// BBS: all expolygons are narrow, directly change the fill pattern
				surface_fills[i].params.pattern = ipConcentricInternal;
			}
			else {
				// BBS: some expolygons are narrow, spilit surface_fills[i] and rearrange the expolygons
				params = surface_fills[i].params;
				params.pattern = ipConcentricInternal;
				surface_fills.emplace_back(params);
				surface_fills.back().region_id = surface_fills[i].region_id;
				surface_fills.back().surface.surface_type = stInternalSolid;
				surface_fills.back().surface.thickness = surface_fills[i].surface.thickness;
                surface_fills.back().region_id_group       = surface_fills[i].region_id_group;
                surface_fills.back().no_overlap_expolygons = surface_fills[i].no_overlap_expolygons;
			    // BBS: move the narrow expolygons to new surface_fills.back();
			    surface_fills.back().expolygons = std::move(narrow_infill);
			    // BBS: delete the narrow expolygons from old surface_fills
                surface_fills[i].expolygons = std::move(normal_infill);
			}
		}
	}

	return surface_fills;
}

#ifdef SLIC3R_DEBUG_SLICE_PROCESSING
void export_group_fills_to_svg(const char *path, const std::vector<SurfaceFill> &fills)
{
    BoundingBox bbox;
    for (const auto &fill : fills)
        for (const auto &expoly : fill.expolygons)
            bbox.merge(get_extents(expoly));
    Point legend_size = export_surface_type_legend_to_svg_box_size();
    Point legend_pos(bbox.min(0), bbox.max(1));
    bbox.merge(Point(std::max(bbox.min(0) + legend_size(0), bbox.max(0)), bbox.max(1) + legend_size(1)));

    SVG svg(path, bbox);
    const float transparency = 0.5f;
    for (const auto &fill : fills)
        for (const auto &expoly : fill.expolygons)
            svg.draw(expoly, surface_type_to_color_name(fill.surface.surface_type), transparency);
    export_surface_type_legend_to_svg(svg, legend_pos);
    svg.Close();
}
#endif

// NEOTKO_MULTIPASS_TAG_START — helper: recursively scale mm3_per_mm + height by ratio
// Used by perimeter override to match the Beer-Lambert stadium correction applied to fills.
static void neotko_mp_scale_perim(ExtrusionEntity* e, double ratio, double k_mp)
{
    if (auto* path = dynamic_cast<ExtrusionPath*>(e)) {
        const double W = path->width, H = path->height, H_sub = H * ratio;
        const double A_orig = H     * (W - k_mp * H);
        const double A_sub  = H_sub * (W - k_mp * H_sub);
        path->mm3_per_mm = float(path->mm3_per_mm *
            ((A_orig > 1e-9 && W > H + 1e-6) ? (A_sub / A_orig) : ratio));
        path->height = float(H_sub);
    } else if (auto* loop = dynamic_cast<ExtrusionLoop*>(e)) {
        for (ExtrusionPath& p : loop->paths) {
            const double W = p.width, H = p.height, H_sub = H * ratio;
            const double A_orig = H     * (W - k_mp * H);
            const double A_sub  = H_sub * (W - k_mp * H_sub);
            p.mm3_per_mm = float(p.mm3_per_mm *
                ((A_orig > 1e-9 && W > H + 1e-6) ? (A_sub / A_orig) : ratio));
            p.height = float(H_sub);
        }
    } else if (auto* coll = dynamic_cast<ExtrusionEntityCollection*>(e)) {
        for (ExtrusionEntity* ee : coll->entities)
            neotko_mp_scale_perim(ee, ratio, k_mp);
    }
}
// NEOTKO_MULTIPASS_TAG_END

// NEOTKO_VNOZZLE_TAG — perimeter override: the layer's walls as the PASS tool lays them, appended to
// `dst` (owned). A tool with another physical nozzle gets them rebuilt for that nozzle
// (Layer::neotko_walls_for_tool); otherwise they are clones of the walls already built, as before.
// scale: stadium-correct to the band height (ratio), like the pass fills.
static void neotko_mp_take_walls(Layer &layer, int tool, ExtrusionEntityCollection &dst, bool scale, double ratio, double k_mp)
{
    ExtrusionEntityCollection walls;
    layer.neotko_walls_for_tool(size_t(std::max(0, tool)), walls);
    for (ExtrusionEntity *e : walls.entities) {
        if (scale)
            neotko_mp_scale_perim(e, ratio, k_mp);
        dst.entities.push_back(e);
    }
    walls.entities.clear();   // ownership moved to dst
}

// friend to Layer
bool Layer::make_fills(FillAdaptive::Octree* adaptive_fill_octree, FillAdaptive::Octree* support_fill_octree, FillLightning::Generator* lightning_generator)
{
	for (LayerRegion *layerm : m_regions)
		layerm->fills.clear();


#ifdef SLIC3R_DEBUG_SLICE_PROCESSING
//	this->export_region_fill_surfaces_to_svg_debug("10_fill-initial");
#endif /* SLIC3R_DEBUG_SLICE_PROCESSING */
    LockRegionParam lock_param;
    std::vector<SurfaceFill>     surface_fills = group_fills(*this, lock_param);
	const Slic3r::BoundingBox bbox 			= this->object()->bounding_box();
	const auto                resolution 	= this->object()->print()->config().resolution.value;

#ifdef SLIC3R_DEBUG_SLICE_PROCESSING
	{
		static int iRun = 0;
		export_group_fills_to_svg(debug_out_path("Layer-fill_surfaces-10_fill-final-%d.svg", iRun ++).c_str(), surface_fills);
	}
#endif /* SLIC3R_DEBUG_SLICE_PROCESSING */

    // NeotkoLIBRE_DBG s133 — pre-fill summary (env ORCA_DEBUG_INFILL / ORCA_DEBUG_ALL): list every
    // grouped SurfaceFill (type/role/pattern/density/area) so we can tell whether a missing-infill
    // zone was dropped BEFORE the fill loop (absent here) vs filled empty (PRELIST present, entities=0).
    // NEOTKO_NEODEBUG_CONSOLE_TAG s285 — INFILL is a real NeoDebug channel now, so the console
    // can switch it, size it and clear it like the rest. The fopen/fprintf body below is left
    // alone on purpose: it works and NeoDebug owns the path, not the formatting.
    if (NeoDebug::enabled(NeoDebug::INFILL)) {
        if (FILE* _lf = fopen(NeoDebug::log_path(NeoDebug::INFILL).c_str(), "a")) {
            // NeotkoLIBRE_DBG s134 — echo the slice-time LibreMode flag as the engine sees it
            // (PrintObjectConfig). If libre=0 here, the s134 bridge gate cannot fire: LibreMode was
            // not active at slice time (or the cfg injection didn't reach this object).
            fprintf(_lf, "LIBREFLAG z=%.3f neotko_libre_mode=%d\n",
                this->print_z, this->object()->config().neotko_libre_mode.value ? 1 : 0);
            for (const SurfaceFill& _sf : surface_fills) {
                double _a = 0.0; for (const auto& _e : _sf.expolygons) _a += _e.area();
                fprintf(_lf, "PRELIST z=%.3f region=%d type=%d role=%d pattern=%d density=%.0f bridge=%d pieces=%zu area_mm2=%.3f\n",
                    this->print_z, (int)_sf.region_id, (int)_sf.surface.surface_type, (int)_sf.params.extrusion_role,
                    (int)_sf.params.pattern, (double)_sf.params.density, _sf.params.bridge ? 1 : 0,
                    _sf.expolygons.size(), _a * SCALING_FACTOR * SCALING_FACTOR);
            }
            fclose(_lf);
        }
    }

    // NEOTKO_MMU_COEXIST_TAG_START — s235c, CUELGUE del slice al 35%.
    //
    // El reparto MMU×Sandwich de s234 pedía la huella MMU de la banda DENTRO del bucle de
    // piezas de abajo, así que se reconstruía entera una vez POR PIEZA y POR CAPA. Con un
    // objeto normal daba igual (`mmu_painted_footprint_in_z_range` sale por `any_mm` en la
    // primera línea si no hay pintura MMU: coste cero, que es lo que se midió en s234).
    //
    // Al ensamblar 4 objetos y pintar una línea MMU que los cruza, esa salida rápida deja
    // de aplicar y el coste real aparece de golpe: la capa tenía 23+12 piezas y la huella
    // MMU medía 43885 segmentos (log MMU_COEXIST → CONFLICT). Reconstruirla ~35 veces por
    // capa —cada una con su `union_ex` de decenas de miles de triángulos— es lo que dejó el
    // slice clavado. No era un bucle infinito: era coste cuadrático.
    //
    // La banda (`_zlo/_zhi/_downward6c`) sale de la CAPA y del rol, no de la pieza, así que
    // todas las piezas del mismo rol comparten máscara. Un memo de una entrada basta para
    // colapsar las ~35 llamadas en 1 (las piezas del mismo rol llegan consecutivas). Es
    // local a esta función: nada de `static`, que aquí se slicea con TBB en paralelo.
    struct _MmuBandMemo {
        bool      valid = false;
        double    zlo = 0, zhi = 0;
        bool      down = false;
        ExPolygons mask;
        bool hits(double a, double b, bool d) const {
            return valid && down == d && a == zlo && b == zhi;
        }
    } _mmu_memo;
    // Gemelo para el log de observación: log_coexist_band() recalcula las DOS huellas, así
    // que sin esto el canal de debug encendido duplicaba el coste que estamos quitando.
    struct _CoexistLogMemo {
        bool   valid = false;
        double zlo = 0, zhi = 0;
        bool   down = false;
        bool hits(double a, double b, bool d) const {
            return valid && down == d && a == zlo && b == zhi;
        }
    } _coexist_logged;
    // NEOTKO_MMU_COEXIST_TAG_END

    for (SurfaceFill &surface_fill : surface_fills) {
        // NEOTKO_BOTTOM_TAG — Fase 1 §5.2 OVERLAY model (s152 plan OVERLAY).
        // Gate ENABLED for the overlay-per-pass bottom sandwich. Unlike the s151
        // overstep, we do NOT reclassify the surface_type and do NOT fight the bridge
        // role: pass 0 KEEPS the base treatment Orca assigned (a real bridge stays
        // erBridgeInfill → bridge flow/speed/fan/90°). The painted footprint just gets
        // a co-planar ColorStitch tool split (speed_pct=100, role=_sub_role=base), so the
        // bridge prints as a bridge, multi-colour where painted. Z-stacked control of
        // passes ≥1 lands in §5.3; per-profile knobs in §5.4. Invariant: an object with
        // object_painter_wants_bottom==false never enters (_is_bottom / _gate_is_bottom
        // both require it) → byte-identical to stock. Painted objects' unpainted regions
        // fall to the natural remainder (stock). To park the whole branch again, flip
        // this back to false (single switch, restores stock bridge).
        constexpr bool _bottom_sandwich_gate_enabled = true;
        // Create the filler object.
        std::unique_ptr<Fill> f = std::unique_ptr<Fill>(Fill::new_from_type(surface_fill.params.pattern));
        f->set_bounding_box(bbox);
        f->layer_id = this->id();
        f->z 		= this->print_z;
        f->angle 	= surface_fill.params.angle;
        f->is_using_template_angle = surface_fill.params.is_using_template_angle;
        // Whether the layer above (same region) carries top surfaces, so that
        // internal solid infill of this layer sits directly below a top surface.
        if (this->id() + 1 < this->object()->layers().size()) {
            LayerRegion *layerm_above = this->object()->layers()[this->id() + 1]->regions()[surface_fill.region_id];
            for (const Surface &s : layerm_above->fill_surfaces.surfaces)
                if (s.surface_type == stTop) {
                    f->solid_under_top = true;
                    break;
                }
        }
        f->adapt_fill_octree   = (surface_fill.params.pattern == ipSupportCubic) ? support_fill_octree : adaptive_fill_octree;
        f->print_config        = &this->object()->print()->config();
        f->print_object_config = &this->object()->config();
        // NEOTKO_NEOWEAVING_TAG_START — provide region config for angle lock in _infill_direction
        // SurfaceFillParams has no .config member in this codebase; retrieve via region_id.
        f->print_region_config  = (surface_fill.region_id != size_t(-1))
            ? &this->regions()[surface_fill.region_id]->region().config()
            : nullptr;
        // NEOTKO_NEOWEAVING_TAG_END
		if (surface_fill.params.pattern == ipConcentricInternal) {
            FillConcentricInternal *fill_concentric = dynamic_cast<FillConcentricInternal *>(f.get());
            assert(fill_concentric != nullptr);
            fill_concentric->print_config        = &this->object()->print()->config();
            fill_concentric->print_object_config = &this->object()->config();
        } else if (surface_fill.params.pattern == ipConcentric) {
            FillConcentric *fill_concentric = dynamic_cast<FillConcentric *>(f.get());
            assert(fill_concentric != nullptr);
            fill_concentric->print_config = &this->object()->print()->config();
            fill_concentric->print_object_config = &this->object()->config();
        } else if (surface_fill.params.pattern == ipLightning)
            dynamic_cast<FillLightning::Filler*>(f.get())->generator = lightning_generator;
        // calculate flow spacing for infill pattern generation
        bool using_internal_flow = ! surface_fill.surface.is_solid() && ! surface_fill.params.bridge;
        double link_max_length = 0.;
        if (! surface_fill.params.bridge) {
#if 0
            link_max_length = layerm.region()->config().get_abs_value(surface.is_external() ? "external_fill_link_max_length" : "fill_link_max_length", flow.spacing());
//            printf("flow spacing: %f,  is_external: %d, link_max_length: %lf\n", flow.spacing(), int(surface.is_external()), link_max_length);
#else
            if (surface_fill.params.density > 80.) // 80%
                link_max_length = 3. * f->spacing;
#endif
        }

        LayerRegion* layerm = this->m_regions[surface_fill.region_id];

        // Maximum length of the perimeter segment linking two infill lines.
        f->link_max_length = (coord_t)scale_(link_max_length);
        // Used by the concentric infill pattern to clip the loops to create extrusion paths.
        f->loop_clipping = coord_t(scale_(layerm->region().config().seam_gap.get_abs_value(surface_fill.params.flow.nozzle_diameter())));

        // apply half spacing using this flow's own spacing and generate infill
        FillParams params;
        params.density 		     = float(0.01 * surface_fill.params.density);
        params.multiline         = surface_fill.params.multiline;
		params.dont_adjust		 = false; //  surface_fill.params.dont_adjust;
        params.anchor_length     = surface_fill.params.anchor_length;
		params.anchor_length_max = surface_fill.params.anchor_length_max;
		params.resolution        = resolution;
        params.use_arachne       = surface_fill.params.pattern == ipConcentric || surface_fill.params.pattern == ipConcentricInternal;
        params.layer_height      = layerm->layer()->height;
        params.lateral_lattice_angle_1   = surface_fill.params.lateral_lattice_angle_1;
        params.lateral_lattice_angle_2   = surface_fill.params.lateral_lattice_angle_2;
        params.infill_overhang_angle   = surface_fill.params.infill_overhang_angle;

		// BBS
		params.flow = surface_fill.params.flow;
		params.extrusion_role = surface_fill.params.extrusion_role;
		params.using_internal_flow = using_internal_flow;
		params.no_extrusion_overlap = surface_fill.params.overlap;
        auto &region_config = layerm->region().config();
        params.config               = &region_config;
        params.pattern              = surface_fill.params.pattern;

        if( surface_fill.params.pattern == ipLockedZag ) {
			params.locked_zag = true;
            params.infill_lock_depth = surface_fill.params.infill_lock_depth;
            params.skin_infill_depth = surface_fill.params.skin_infill_depth;
            f->set_lock_region_param(lock_param);
		}
        if (surface_fill.params.pattern == ipCrossZag || surface_fill.params.pattern == ipLockedZag) {
            if (f->layer_id % 2 == 0) {
                params.horiz_move -= scale_(region_config.infill_shift_step) * (f->layer_id / 2);
            } else {
                params.horiz_move += scale_(region_config.infill_shift_step) * (f->layer_id / 2);
            }

            params.symmetric_infill_y_axis = surface_fill.params.symmetric_infill_y_axis;

        }
		if (surface_fill.params.pattern == ipGrid)
			params.can_reverse = false;

        // NEOTKO_PROFILE_TAG_START — Fase 6c v2: painter footprint masking,
        // MULTI-SLOT. A painted profile must apply ONLY to the XY area the user
        // actually painted; AND when multiple painted profiles share the same Z
        // (twin islands of a staircase painted with different profiles), EACH
        // slot's footprint gets its own sandwich. v1 used dominant_slot → only
        // one side got the effect, the other fell through to natural — that's
        // the test case the user hit. v2 enumerates every painted slot in the
        // band, builds its mask, and tags each piece with its slot id (0 =
        // natural remainder). The wipe tower is untouched: sublayer tools still
        // come from sub.tool_id, just more sublayers per layer.
        std::vector<int> _fp_tag;   // slot id per expoly (0 = natural, -1 = no pre-split)
        // NEOTKO_XVOL_CLIP_TAG (s212, bug #4) — slot id → owning ModelVolume index
        // for the painted slots split this layer/role. Keyed by slot (NOT piece
        // index) so it survives the sticker rebuild below untouched (which
        // preserves each piece's slot in _fp_tag/_grp_tag). Consulted at the
        // recipe/angle resolution downstream to pick the OWNER volume's profile
        // instead of first-volume-wins. Empty ⇒ nothing to disambiguate (single
        // volume or no paint) ⇒ resolution falls back to profile_id_for_slot.
        std::map<int,int> _fp_slot_owner;
        // NEOTKO_STICKER_TAG — Fase 4: sticker pile index per expoly (-1 = no
        // sticker covers this piece — resolve via _fp_tag/slot as before).
        // MUST be consulted BEFORE _fp_tag downstream: a sticker OCCLUDES
        // whatever painted slot/natural remainder used to be under it.
        std::vector<int> _fp_sticker_tag;
        // s348 — colour entry of that sticker (-1 = 1-colour sticker / no sticker). 1:1 with _fp_sticker_tag.
        std::vector<int> _fp_sticker_col;
        // s348 — área COMPLETA de cada (sticker, color) en esta capa, para que el degradado se
        // ajuste al sticker entero y no a cada trozo (ver ColorStitch::field_fit_extent_tls).
        std::map<std::pair<int,int>, Polygons> _stk_full_area;
        // s349 — (sticker, color) con DEGRADADO del SVG: sus extremos en el frame de laminado.
        std::map<std::pair<int,int>, FieldGradient> _stk_grad;
        {
            const ModelObject* _mo6c = (this->object() != nullptr)
                ? this->object()->model_object() : nullptr;
            const ExtrusionRole _role6c = surface_fill.params.extrusion_role;
            const bool _is_tp = (_role6c == erTopSolidInfill ||
                                 _role6c == erPenultimateInfill);
            // NEOTKO_BOTTOM_TAG — Fase 1 (§4.3): bottom-surface pre-split (cat.2/3).
            // Mirror of the top/penu path but scanning the UNDERSIDE (downward) over
            // the band BELOW this layer. Gated by object_painter_wants_bottom so an
            // unpainted object never enters here → byte-identical.
            const bool _is_bottom = _bottom_sandwich_gate_enabled
                                    && (_role6c == erBottomSurface || _role6c == erBridgeInfill)
                                    && _mo6c
                                    && ColorStitch::object_painter_wants_bottom(_mo6c);
            // NEOTKO_STICKER_TAG — s350: top/penu Y bottom (stickers que miran hacia abajo; la
            // enumeración filtra por lado, ver enumerate_stickers_in_z_range).
            const bool _has_stickers6c = (_is_tp || _is_bottom) && _mo6c
                                        && ColorStitch::object_has_any_colorstitch_stickers(_mo6c);
            // NEOTKO_PAINT_COEXIST_TAG s91 — removed `!is_mm_painted()` gate.
            // Allow painter pre-split even on MMU-painted objects: the per-piece
            // MMU governance check downstream skips pieces whose XY is owned by
            // MMU, while colorstitch-painter pieces on non-MMU regions emit normally.
            if ((_is_tp || _is_bottom) && _mo6c
                && (ColorStitch::object_has_any_colorstitch_paint(_mo6c) || _has_stickers6c)
                && !surface_fill.expolygons.empty()) {
                const PrintObject* _po6c = this->object();
                const bool _downward6c = _is_bottom;
                // NEOTKO_COLORSTITCH_TAG — s112 fix: el tope REAL de la malla puede
                // quedar hasta ~1 altura de capa POR ENCIMA del print_z de la última
                // rebanada (cuando la altura del objeto no es múltiplo limpio de la
                // capa). La pintura del top vive ahí, así que extendemos el límite
                // superior +1 capa (top) / +2 capas (penu, que ancla 1 capa más abajo)
                // para alcanzarla. Sin esto, objetos cuyo tope cae entre capas no
                // resuelven slot y no slicean (duplicar+escalar lo "arreglaba" por
                // alineación accidental).
                // Bottom anchors the band BELOW the layer ([z-2h, z], underside);
                // the extra layer down mirrors the s112 top slack (the mesh's true
                // bottom can sit up to ~1 layer below this slab). Top/penu keep the
                // legacy band above.
                const double _zlo = _is_bottom
                    ? this->print_z - 2.0 * this->height
                    : ((_role6c == erTopSolidInfill)
                        ? this->print_z - this->height : this->print_z);
                const double _zhi = _is_bottom
                    ? this->print_z
                    : ((_role6c == erTopSolidInfill)
                        ? this->print_z + this->height
                        : this->print_z + 2.0 * this->height);
                // NEOTKO_MMU_COEXIST_TAG s234 F1 — observación pura: con la banda
                // ya decidida (_zlo/_zhi/_downward6c), pedir a la fuente única las
                // DOS huellas y registrar áreas + intersección + segmentos del
                // borde. No consume nada todavía; es el número que hay que mirar
                // antes de tocar geometría en F2/F3 (plan §3 F1).
                // NEOTKO_MMU_COEXIST_TAG s235c — una vez por BANDA, no por pieza: recalcula
                // las dos huellas y con pintura MMU real eso costaba tanto como el reparto.
                if (!_coexist_logged.hits(_zlo, _zhi, _downward6c)) {
                    _coexist_logged.valid = true;
                    _coexist_logged.zlo   = _zlo;
                    _coexist_logged.zhi   = _zhi;
                    _coexist_logged.down  = _downward6c;
                    ColorStitch::log_coexist_band(_po6c, _zlo, _zhi, _downward6c,
                                                      (_role6c == erTopSolidInfill) ? "top"
                                                      : (_is_bottom ? "bottom" : "penu"));
                }
                // Enumerate every painted slot present in the Z band, then keep
                // only the ones whose profile has a non-empty stack for this role.
                std::vector<int> _slots = ColorStitch::enumerate_painted_slots_in_z_range(
                    _po6c, _zlo, _zhi, _downward6c);
                std::vector<int>        _useful_slots;
                std::vector<ExPolygons> _useful_masks;
                std::vector<int>        _useful_owner;   // NEOTKO_XVOL_CLIP_TAG (s212) — owning volume index per useful slot
                for (int _slot6c : _slots) {
                    // NEOTKO_XVOL_CLIP_TAG (s212, bug #4) — resolve the OWNER volume of
                    // this slot's paint in the band up front, and gate "useful" on the
                    // OWNER's recipe (not first-volume-wins). A merged object where two
                    // pieces reuse slot N for different recipes was resolving both to
                    // the first piece's profile; the owner-aware lookup fixes it. -1
                    // (owner not found) → profile_id_for_slot_in_volume falls back to
                    // the legacy scan, so single-volume objects are byte-identical.
                    const int _owner6c = ColorStitch::painted_slot_owner_volume_index_in_z_range(
                                             _po6c, _slot6c, _zlo, _zhi, _downward6c);
                    const int _pid = ColorStitch::profile_id_for_slot_in_volume(_po6c, _slot6c, _owner6c);
                    const auto* _p = Slic3r::SurfaceEffectProfileManager::get().find(_pid);
                    if (!_p) continue;
                    const std::string& _js = _is_bottom
                        ? _p->stack_bottom_json
                        : ((_role6c == erTopSolidInfill)
                            ? _p->stack_top_json : _p->stack_penu_json);
                    if (SurfacePassStack::from_json(_js).passes.empty()) continue;
                    ExPolygons _mask = ColorStitch::painted_footprint_in_z_range(
                        _po6c, _slot6c, _zlo, _zhi, _downward6c);
                    if (_mask.empty()) continue;
                    _useful_slots.push_back(_slot6c);
                    _useful_masks.push_back(std::move(_mask));
                    _useful_owner.push_back(_owner6c);
                    _fp_slot_owner[_slot6c] = _owner6c;   // survives the sticker rebuild (keyed by slot); read at recipe/angle resolution
                }
                if (!_useful_slots.empty()) {
                    // NEOTKO_XVOL_CLIP_TAG (s210) — order painted zones from
                    // DIFFERENT ModelVolumes by merge/assemble priority before
                    // peeling: higher mo->volumes index (later-merged piece)
                    // claims its painted area FIRST, mirroring both the
                    // sticker peel just below and the plain-geometry clip's
                    // own precedent (PrintObjectSlice.cpp "Clip every
                    // non-zero region preceding it" — later volume survives).
                    // Two painted slots from the SAME volume (twin islands,
                    // s112) tie here and keep their relative order
                    // (stable_sort) — no behaviour change for that case.
                    std::vector<size_t> _peel_order(_useful_slots.size());
                    for (size_t k = 0; k < _peel_order.size(); ++k) _peel_order[k] = k;
                    std::stable_sort(_peel_order.begin(), _peel_order.end(),
                        [&](size_t a, size_t b) {
                            // NEOTKO_XVOL_CLIP_TAG (s212) — owner indices precomputed
                            // into _useful_owner above (this was an O(n·log n) re-scan
                            // of painted_slot_owner_volume_index_in_z_range).
                            return _useful_owner[a] > _useful_owner[b];
                        });

                    // Split: per-slot painted pieces (peeled in volume-priority
                    // order, so a later-merged volume's recipe wins wherever two
                    // volumes' painted zones physically collide) + natural
                    // remainder = surface minus the union of all painted masks
                    // (`_remaining` after the loop IS that remainder — diffing
                    // masks out one at a time from `_orig` equals diffing their
                    // union in one shot). Byte-identical to the previous
                    // independent-intersection behaviour whenever masks don't
                    // actually overlap: diffing a disjoint mask out of
                    // `_remaining` removes nothing relevant to the next one.
                    ExPolygons _orig = std::move(surface_fill.expolygons);
                    surface_fill.expolygons.clear();

                    // NEOTKO_MMU_COEXIST_TAG s234 F2c — the MMU peel, for real.
                    //
                    // The MMU footprint of this band comes from the SAME source F1
                    // established, and is peeled with MAXIMUM priority: BEFORE every
                    // sandwich slot. Where the user painted MMU, the sandwich simply
                    // never sees the surface — precedence "donde hay MMU, manda MMU"
                    // (plan §2), which is the opposite of the s136 default.
                    //
                    // s234 F2b measured this on real objects first: an MMU-painted
                    // object arrives here ALREADY split by the MMU segmentation (one
                    // surface_fill piece for the painted circle, one for the rest),
                    // so on most pieces this peel takes nothing, and on the MMU piece
                    // it takes everything. The general case (a footprint straddling
                    // two pieces) is handled by the same code without a special case.
                    //
                    // What the MMU claims is NOT dropped — it is emitted as a natural
                    // piece (tag 0): flat, its own extruder, no effect. The sandwich
                    // losing that area is the whole point; the surface still prints.
                    //
                    // NOTE the s136 switch `_sandwich_always_governs` is untouched:
                    // this reparto is geometric, so the three governance callsites
                    // keep agreeing (and ToolOrdering reads the tools from the
                    // sublayers Fill actually emits — plan == emisión by construction).
                    // NEOTKO_MMU_COEXIST_TAG s235c — memo por BANDA (ver la nota grande
                    // antes del bucle). Esta llamada era el cuello de botella que colgaba
                    // el slice: se hacía una vez por PIEZA aunque la máscara sea la misma
                    // para todas las piezas del mismo rol en la misma capa.
                    if (!_mmu_memo.hits(_zlo, _zhi, _downward6c)) {
                        _mmu_memo.valid = true;
                        _mmu_memo.zlo   = _zlo;
                        _mmu_memo.zhi   = _zhi;
                        _mmu_memo.down  = _downward6c;
                        _mmu_memo.mask  = ColorStitch::mmu_painted_footprint_in_z_range(
                            _po6c, _zlo, _zhi, _downward6c);
                        NEOTKO_LOG(COLORSTITCH, "MMU_MASK_BUILD z=" << this->print_z
                            << " band=[" << _zlo << "," << _zhi << "]"
                            << (_downward6c ? " dir=down" : " dir=up")
                            << " pieces=" << _mmu_memo.mask.size()
                            << " (memo miss — 1 por banda; si esto sale una vez POR PIEZA,"
                               " el memo no está funcionando)");
                    }
                    const ExPolygons& _mmu_mask = _mmu_memo.mask;
                    // Clipper leaves float residue where a mask fully covers a piece
                    // (F2b saw 5.19e-08 mm² left of an 84.6 mm² piece). Emitting that
                    // as a piece would hand the filler a degenerate polygon, so any
                    // crumb below a floor 20x smaller than a single extrusion dab is
                    // dropped. Real geometry is never anywhere near this.
                    const double _sliver_thr = scaled<double>(0.1) * scaled<double>(0.1); // 0.01 mm²
                    auto _drop_slivers = [_sliver_thr](ExPolygons& v) {
                        v.erase(std::remove_if(v.begin(), v.end(),
                                    [_sliver_thr](const ExPolygon& e) {
                                        return std::abs(e.area()) < _sliver_thr; }),
                                v.end());
                    };
                    ExPolygons _mmu_part;              // area this piece cedes to MMU
                    ExPolygons _sandwich_area = _orig; // what the sandwich slots may claim
                    if (!_mmu_mask.empty()) {
                        _mmu_part = intersection_ex(_orig, _mmu_mask);
                        _drop_slivers(_mmu_part);
                        if (!_mmu_part.empty()) {
                            _sandwich_area = diff_ex(_orig, _mmu_mask);
                            _drop_slivers(_sandwich_area);
                        }
                    }
                    if (!_mmu_part.empty()) {
                        const double _s2 = SCALING_FACTOR * SCALING_FACTOR;
                        double _ma = 0.0, _sa = 0.0;
                        for (const auto& e : _mmu_part)      _ma += std::abs(e.area()) * _s2;
                        for (const auto& e : _sandwich_area) _sa += std::abs(e.area()) * _s2;
                        NEOTKO_LOG(COLORSTITCH, "MMU_PEEL z=" << this->print_z
                            << " role=" << (int)_role6c
                            << (_downward6c ? " dir=down" : " dir=up")
                            // The MMU's vertical reach (how many layers its colour is
                            // forced solid into the object) next to the band the
                            // sandwich works on. If these two ever stop overlapping,
                            // the reparto goes out of sync — it shows here first.
                            << " mmu_surface_depth="
                            << _po6c->config().mmu_segmented_region_surface_depth.value
                            << " band=[" << _zlo << "," << _zhi << "]"
                            << " → mmu_keeps=" << _mmu_part.size() << "/" << _ma << "mm2"
                            << " sandwich_left=" << _sandwich_area.size() << "/" << _sa << "mm2"
                            << (_sandwich_area.empty() ? " (piece is fully MMU — no sandwich here)" : ""));
                    }

                    std::ostringstream _clip_log;
                    _clip_log << "FOOTPRINT_CLIP z=" << this->print_z
                              << " role=" << (int)_role6c << " slots=[";
                    ExPolygons _remaining = _sandwich_area;
                    for (size_t oi = 0; oi < _peel_order.size(); ++oi) {
                        const size_t k = _peel_order[oi];
                        ExPolygons _painted = intersection_ex(_remaining, _useful_masks[k]);
                        const size_t _np = _painted.size();
                        if (oi > 0) {
                            // A higher-priority volume already claimed part of
                            // this slot's footprint iff what it actually got
                            // (against the shrunk `_remaining`) is smaller than
                            // what it would have gotten alone.
                            // NEOTKO_MMU_COEXIST_TAG s234 F2c — baseline is
                            // `_sandwich_area`, NOT `_orig`: area ceded to the MMU
                            // must not read as "another recipe overwrote yours",
                            // which is a GUI warning about assembled parts colliding.
                            // The user hears about the MMU reparto in the painter
                            // (F5), not through a warning that names a wrong culprit.
                            ExPolygons _full = intersection_ex(_sandwich_area, _useful_masks[k]);
                            double _full_area = 0.0;
                            for (const auto& e : _full) _full_area += e.area();
                            double _got_area = 0.0;
                            for (const auto& e : _painted) _got_area += e.area();
                            if (_got_area + SCALED_EPSILON < _full_area) {
                                const size_t _winner_k = _peel_order[0];
                                const int _winner_pid = ColorStitch::profile_id_for_slot_in_volume(_po6c, _useful_slots[_winner_k], _useful_owner[_winner_k]);
                                const int _loser_pid  = ColorStitch::profile_id_for_slot_in_volume(_po6c, _useful_slots[k], _useful_owner[k]);
                                const auto* _winner_p = Slic3r::SurfaceEffectProfileManager::get().find(_winner_pid);
                                const auto* _loser_p  = Slic3r::SurfaceEffectProfileManager::get().find(_loser_pid);
                                std::ostringstream _warn;
                                _warn << "Recipe \"" << (_winner_p ? _winner_p->name : "?")
                                      << "\" overwrote recipe \"" << (_loser_p ? _loser_p->name : "?")
                                      << "\" in an area where assembled parts overlap.";
                                if (this->object())
                                    this->object()->push_gcode_overlap_warning(_warn.str());
                            }
                        }
                        for (auto& e : _painted) {
                            surface_fill.expolygons.push_back(std::move(e));
                            _fp_tag.push_back(_useful_slots[k]);
                        }
                        _remaining = diff_ex(_remaining, _useful_masks[k]);
                        if (oi) _clip_log << ",";
                        _clip_log << _useful_slots[k] << ":" << _np;
                    }
                    const size_t _nn = _remaining.size();
                    for (auto& e : _remaining) {
                        surface_fill.expolygons.push_back(std::move(e));
                        _fp_tag.push_back(0);
                    }
                    // NEOTKO_MMU_COEXIST_TAG s234 F2c — the MMU's share, emitted
                    // as natural (tag 0). Same tag as the remainder because the
                    // outcome is the same downstream: no painted recipe applies,
                    // the surface prints flat with whatever extruder the MMU
                    // segmentation already assigned to this region.
                    const size_t _nm = _mmu_part.size();
                    for (auto& e : _mmu_part) {
                        surface_fill.expolygons.push_back(std::move(e));
                        _fp_tag.push_back(0);
                    }
                    _clip_log << "] natural=" << _nn << " mmu=" << _nm;
                    NEOTKO_LOG(PROFILE, _clip_log.str());
                }

                // NEOTKO_STICKER_TAG — Fase 4: sticker peel, TOP-DOWN, over
                // whatever surface_fill.expolygons holds right now (either the
                // painted-slot split above, or the untouched original surface
                // if this object has no paint — only stickers). A sticker
                // occludes whatever is underneath (paint or natural) in its
                // footprint, so it must run AFTER the painted split, not
                // instead of it. `_fp_tag`/`_fp_sticker_tag` stay 1:1 aligned
                // with the rebuilt `surface_fill.expolygons`.
                if (_has_stickers6c) {
                    std::vector<size_t> _stk_idx =
                        ColorStitch::enumerate_stickers_in_z_range(_po6c, _zlo, _zhi, /*downward=*/_is_bottom);
                    // s348 — una entrada por (sticker, color): el sticker multicolor aporta una
                    // máscara por color (ya ocluidas DENTRO del sticker, disjuntas), en el
                    // mismo orden de pila TOP-DOWN. Un sticker monocolor = una sola, col -1.
                    std::vector<size_t>     _useful_stk;
                    std::vector<int>        _useful_stk_col;
                    std::vector<ExPolygons> _useful_stk_masks;
                    for (size_t _si : _stk_idx) {
                        const ColorStitchSticker& _stk = _mo6c->colorstitch_stickers[_si];
                        for (ColorStitch::StickerColorMask& _cm : ColorStitch::sticker_color_masks_slice_frame(_stk, _po6c)) {
                            const auto* _p = Slic3r::SurfaceEffectProfileManager::get().find(
                                ColorStitch::sticker_profile_for(_stk, _cm.color_idx));
                            if (!_p) continue;
                            const std::string& _js = _is_bottom ? _p->stack_bottom_json   // s350
                                : ((_role6c == erTopSolidInfill) ? _p->stack_top_json : _p->stack_penu_json);
                            // s349 (auditoría #2): la MISMA prueba que la resolución
                            // (STICKER_STACK_OVERRIDE). Con `passes.empty()` una receta con
                            // pasadas sin efecto reclamaba el área y luego no la pintaba.
                            if (!SurfacePassStack::from_json(_js).any_effect()) continue;
                            if (_cm.mask.empty()) continue;
                            _useful_stk.push_back(_si);
                            _useful_stk_col.push_back(_cm.color_idx);
                            _stk_full_area[{ int(_si), _cm.color_idx }] = to_polygons(_cm.mask);
                            if (_cm.grad) {
                                _stk_grad[{ int(_si), _cm.color_idx }] = FieldGradient{ _cm.g0.x(), _cm.g0.y(), _cm.g1.x(), _cm.g1.y() };
                                NEOTKO_LOG(PROFILE, "STICKER_GRAD z=" << this->print_z << " sticker=" << _si
                                    << " color=" << _cm.color_idx << " p0=(" << _cm.g0.x() << "," << _cm.g0.y()
                                    << ") p1=(" << _cm.g1.x() << "," << _cm.g1.y() << ")");
                            }
                            _useful_stk_masks.push_back(std::move(_cm.mask));
                        }
                    }
                    if (!_useful_stk.empty()) {
                        // Group the CURRENT pieces by their pre-sticker tag (the
                        // natural granularity from the painted split above, or a
                        // single -1 group if that split didn't run/apply) so each
                        // boolean op below works on the right provenance instead
                        // of a flat per-triangulation-piece list.
                        ExPolygons       _pre_stk_polys = std::move(surface_fill.expolygons);
                        std::vector<int> _pre_stk_tag   = _fp_tag; // copy: index-aligned, may be shorter/empty
                        surface_fill.expolygons.clear();
                        _fp_tag.clear();
                        _fp_sticker_tag.clear();
                        _fp_sticker_col.clear();

                        std::map<int, ExPolygons> _tag_groups;
                        for (size_t i = 0; i < _pre_stk_polys.size(); ++i) {
                            const int _t = (i < _pre_stk_tag.size()) ? _pre_stk_tag[i] : -1;
                            _tag_groups[_t].push_back(std::move(_pre_stk_polys[i]));
                        }

                        std::ostringstream _stk_log;
                        _stk_log << "STICKER_CLIP z=" << this->print_z
                                 << " role=" << (int)_role6c << " stickers=[";
                        for (size_t si = 0; si < _useful_stk.size(); ++si) {
                            if (si) _stk_log << ",";
                            _stk_log << _useful_stk[si];
                            if (_useful_stk_col[si] >= 0) _stk_log << "c" << _useful_stk_col[si];
                        }
                        _stk_log << "] groups=" << _tag_groups.size();

                        for (auto& _kv : _tag_groups) {
                            const int  _grp_tag = _kv.first;
                            ExPolygons _remaining = std::move(_kv.second);
                            // Highest pile index = topmost = peeled FIRST, so it
                            // claims area before any sticker below it can.
                            for (size_t si = 0; si < _useful_stk.size() && !_remaining.empty(); ++si) {
                                ExPolygons _covered = intersection_ex(_remaining, _useful_stk_masks[si]);
                                for (auto& e : _covered) {
                                    surface_fill.expolygons.push_back(std::move(e));
                                    _fp_tag.push_back(_grp_tag);
                                    _fp_sticker_tag.push_back(static_cast<int>(_useful_stk[si]));
                                    _fp_sticker_col.push_back(_useful_stk_col[si]);
                                }
                                _remaining = diff_ex(_remaining, _useful_stk_masks[si]);
                            }
                            for (auto& e : _remaining) {
                                surface_fill.expolygons.push_back(std::move(e));
                                _fp_tag.push_back(_grp_tag);
                                _fp_sticker_tag.push_back(-1);
                                _fp_sticker_col.push_back(-1);
                            }
                        }
                        // s348 — ASTILLAS: los bordes de stickers solapados dejan tiras más finas
                        // que una línea; cada una se rellenaba sola y no salía NADA (EMPTY-ZONE)
                        // ⇒ agujeros. Cada pieza menor que ~1 línea² se funde con la vecina con la
                        // que más contacto tiene (hereda su receta); las de área 0 se tiran.
                        // 🚨 s348b: una pasada FIJA sobre la lista original y sólo se funde si la
                        // unión sale en UNA pieza. Antes, una unión partida re-añadía la astilla
                        // al final y el bucle volvía a por ella para siempre (slice colgado al 35 %).
                        {
                            const double _sp_mm  = std::max(0.1, double(surface_fill.params.spacing));
                            const double _min_a  = scale_(_sp_mm) * scale_(_sp_mm);
                            const float  _touch  = float(scale_(_sp_mm * 0.5));
                            const size_t _n      = surface_fill.expolygons.size();
                            std::vector<double>      _area(_n);
                            std::vector<BoundingBox> _bb(_n);
                            for (size_t i = 0; i < _n; ++i) {
                                _area[i] = std::abs(surface_fill.expolygons[i].area());
                                _bb[i]   = get_extents(surface_fill.expolygons[i].contour);
                            }
                            std::vector<char> _dead(_n, 0);
                            int _merged = 0, _dropped = 0, _kept = 0;
                            for (size_t i = 0; i < _n; ++i) {
                                if (_area[i] >= _min_a) continue;
                                if (_area[i] < SCALED_EPSILON) { _dead[i] = 1; ++_dropped; continue; }
                                const ExPolygons grown = offset_ex(surface_fill.expolygons[i], _touch);
                                if (grown.empty()) { ++_kept; continue; }
                                const BoundingBox gbb = get_extents(grown);
                                size_t best = size_t(-1); double best_a = 0.0;
                                for (size_t j = 0; j < _n; ++j) {
                                    if (j == i || _dead[j] || _area[j] < _min_a) continue;
                                    if (!gbb.overlap(_bb[j])) continue;
                                    const double ia = area(intersection_ex(grown, ExPolygons{ surface_fill.expolygons[j] }));
                                    if (ia > best_a) { best_a = ia; best = j; }
                                }
                                if (best == size_t(-1)) { ++_kept; continue; }   // aislada: se queda
                                ExPolygons u = union_ex(ExPolygons{ surface_fill.expolygons[best], surface_fill.expolygons[i] });
                                if (u.size() != 1) { ++_kept; continue; }         // no se tocan de verdad
                                surface_fill.expolygons[best] = std::move(u.front());
                                _area[best] = std::abs(surface_fill.expolygons[best].area());
                                _bb[best]   = get_extents(surface_fill.expolygons[best].contour);
                                _dead[i] = 1;
                                ++_merged;
                            }
                            if (_merged || _dropped) {
                                ExPolygons ne; std::vector<int> nt, ns, nc;
                                for (size_t i = 0; i < _n; ++i) {
                                    if (_dead[i]) continue;
                                    ne.push_back(std::move(surface_fill.expolygons[i]));
                                    nt.push_back(_fp_tag[i]); ns.push_back(_fp_sticker_tag[i]); nc.push_back(_fp_sticker_col[i]);
                                }
                                surface_fill.expolygons = std::move(ne);
                                _fp_tag = std::move(nt); _fp_sticker_tag = std::move(ns); _fp_sticker_col = std::move(nc);
                            }
                            _stk_log << " slivers_merged=" << _merged << " dropped=" << _dropped
                                     << " kept=" << _kept << " pieces=" << surface_fill.expolygons.size();
                        }
                        // s348 — SONDA (sólo con ORCA_STICKER_DUMP=1): dibuja el corte de esta capa
                        // en /tmp/neotko_logs/sticker_clip_z<z>_r<rol>.svg. Relleno = de qué sticker
                        // es cada pieza (gris = natural), borde rojo grueso = pieza más pequeña que
                        // una línea (no se imprimirá), trazo de color = la máscara COMPLETA de cada
                        // (sticker, color) antes de cortar. Sirve para ver de un vistazo si lo que no
                        // sale es una astilla, un recorte entre stickers o una forma que ni llega.
                        if (const char* _dump = std::getenv("ORCA_STICKER_DUMP"); _dump && *_dump == '1') {
                            static const char* _pal[] = { "#e6194b", "#3cb44b", "#ffe119", "#4363d8", "#f58231",
                                                          "#911eb4", "#46f0f0", "#f032e6", "#bcf60c", "#008080" };
                            BoundingBox _bb;
                            for (const ExPolygon& e : surface_fill.expolygons) _bb.merge(get_extents(e.contour));
                            if (_bb.defined) {
                                char _fn[256];
                                std::snprintf(_fn, sizeof(_fn), "/tmp/neotko_logs/sticker_clip_z%.2f_r%d.svg",
                                              this->print_z, int(_role6c));
                                SVG _svg(_fn, _bb);
                                const double _sp_mm2 = std::max(0.1, double(surface_fill.params.spacing));
                                const double _min_a2 = scale_(_sp_mm2) * scale_(_sp_mm2);
                                for (size_t i = 0; i < surface_fill.expolygons.size(); ++i) {
                                    const int st = (i < _fp_sticker_tag.size()) ? _fp_sticker_tag[i] : -1;
                                    const int co = (i < _fp_sticker_col.size()) ? _fp_sticker_col[i] : -1;
                                    const char* fill = st < 0 ? "#cccccc" : _pal[(st * 3 + std::max(0, co)) % 10];
                                    _svg.draw(surface_fill.expolygons[i], fill, 0.85f);
                                    const bool tiny = std::abs(surface_fill.expolygons[i].area()) < _min_a2;
                                    _svg.draw_outline(surface_fill.expolygons[i], tiny ? "red" : "black", tiny ? "red" : "blue",
                                                      scale_(tiny ? 0.15 : 0.02));
                                }
                                for (size_t k = 0; k < _useful_stk.size(); ++k)
                                    _svg.draw_outline(_useful_stk_masks[k], _pal[(int(_useful_stk[k]) * 3 + std::max(0, _useful_stk_col[k])) % 10],
                                                      "#666666", scale_(0.05));
                                _svg.Close();
                                NEOTKO_LOG(PROFILE, "STICKER_DUMP " << _fn << " pieces=" << surface_fill.expolygons.size());
                            }
                        }
                        NEOTKO_LOG(PROFILE, _stk_log.str());
                    }
                }
            }
        }
        size_t _fp_idx = 0;
        // NEOTKO_PROFILE_TAG_END

		for (ExPolygon& expoly : surface_fill.expolygons) {
            // NEOTKO_PROFILE_TAG — Fase 6c v2: slot id of this piece (-1 = no
            // pre-split ran, 0 = natural remainder, >0 = painted with that slot).
            const int _fp_slot_tag = (_fp_idx < _fp_tag.size()) ? _fp_tag[_fp_idx] : -1;
            // NEOTKO_STICKER_TAG — Fase 4: sticker pile index of this piece
            // (-1 = no sticker here — resolve via _fp_slot_tag as before).
            const int _fp_sticker_idx = (_fp_idx < _fp_sticker_tag.size()) ? _fp_sticker_tag[_fp_idx] : -1;
            const int _fp_sticker_c   = (_fp_idx < _fp_sticker_col.size()) ? _fp_sticker_col[_fp_idx] : -1;   // s348
            ++_fp_idx;

      f->no_overlap_expolygons = intersection_ex(surface_fill.no_overlap_expolygons, ExPolygons() = {expoly}, ApplySafetyOffset::Yes);
            if (params.symmetric_infill_y_axis) {
                params.symmetric_y_axis = f->extended_object_bounding_box().center().x();
                expoly.symmetric_y(params.symmetric_y_axis);
            }

			// Spacing is modified by the filler to indicate adjustments. Reset it for each expolygon.
			f->spacing = surface_fill.params.spacing;
			surface_fill.surface.expolygon = std::move(expoly);

			if(surface_fill.params.bridge && surface_fill.surface.is_external() && surface_fill.params.density > 99.0){
				params.density = layerm->region().config().bridge_density.get_abs_value(1.0);
				params.dont_adjust = true;
				// Snapmaker: >= 100% bridges switch to per-surface edge anchoring (only set site).
				params.bridge_edge_anchor = params.density >= 0.999f;
			}
            if(surface_fill.surface.is_internal_bridge()){
                params.density = f->print_object_config->internal_bridge_density.get_abs_value(1.0);
                params.dont_adjust = true;
            }
			// NEOTKO_MULTIPASS_TAG_START — FASE 2: per-pass fill generation (Z stacking)
            // For MultiPass top/penultimate surfaces: call fill_surface_extrusion() N times,
            // once per active pass, each with its own fill angle (spacing unchanged).
            {
                const auto& mp_cfg   = layerm->region().config();
                MultiPassConfig     mp;
                SurfacePassStack    mp_stack;  // NEOTKO_SANDWICH_TAG — drives the FASE 2 loop
                bool                is_mp_fill = false;
                // NEOTKO_PROFILE_TAG_START — Fase F: painter-mode MP override.
                // If any model_part volume of this object has painted facets,
                // the painter is authoritative (Q1=A absoluto): preset MP is
                // suppressed and only profile.multipass payloads apply, per
                // dominant painted slot at this Z range.
                const ModelObject* _mp_mo = (this->object() != nullptr)
                    ? this->object()->model_object() : nullptr;
                // NEOTKO_MIXEDFIL_SANDWICH_TAG — object-wide mode also forces painter-mode
                // takeover (mirrors the analogous OR in ColorStitch.cpp::assign_and_group_tools;
                // divergence between the two would desync ToolOrdering, same class of bug s112 warns about).
                const bool _mp_mixed_filament_mode = (this->object() != nullptr)
                    && this->object()->config().mixed_filament_sandwich_mode.value;
                // NEOTKO_STICKER_TAG — a sticker-only object (no painted facets)
                // must also take the painter-mode branch below, else it falls
                // through to preset mode and the sticker's stack is ignored.
                const bool _mp_painter_mode = ColorStitch::object_has_any_colorstitch_paint(_mp_mo)
                    || ColorStitch::object_has_any_colorstitch_stickers(_mp_mo)
                    || _mp_mixed_filament_mode;
                // NEOTKO_PAINT_COEXIST_TAG s91 — per-piece MMU governance.
                // Was: global is_mm_painted() short-circuit on the whole object.
                // Now: object-flag fast path + per-surface_piece XY check against
                // the MMU footprint at the role's vertical slab. Each piece in
                // surface_fill.expolygons (already pre-split per painted slot by
                // Fase 6c v2 via _fp_tag) is evaluated independently. MMU-owned
                // pieces are skipped; sandwich-eligible pieces emit normally.
                const bool _mp_mm_painted_obj =
                    (_mp_mo != nullptr && _mp_mo->is_mm_painted());
                bool _mp_mm_painted = false; // recomputed PER piece below
                if (_mp_mm_painted_obj &&
                    (surface_fill.params.extrusion_role == erTopSolidInfill ||
                     surface_fill.params.extrusion_role == erPenultimateInfill)) {
                    const double _z_lo =
                        (surface_fill.params.extrusion_role == erTopSolidInfill)
                            ? this->print_z - this->height : this->print_z;
                    const double _z_hi =
                        (surface_fill.params.extrusion_role == erTopSolidInfill)
                            ? this->print_z : this->print_z + this->height;
                    ExPolygons _one; _one.push_back(surface_fill.surface.expolygon);
                    _mp_mm_painted = ColorStitch::mmu_governs_xy(
                        this->object(), _one, _z_lo, _z_hi);
                    if (_mp_mm_painted)
                        NEOTKO_LOG(MULTIPASS, "s91/coexist MMU_GOVERNS site=FILL"
                            << " z=" << this->print_z
                            << " role=" << (int)surface_fill.params.extrusion_role
                            << " fp_slot_tag=" << _fp_slot_tag
                            << " z_slab=[" << _z_lo << "," << _z_hi << "]"
                            << " → suppress sandwich for this piece (MMU owns)");
                    else
                        NEOTKO_LOG(MULTIPASS, "s91/coexist MMU_FREE site=FILL"
                            << " z=" << this->print_z
                            << " role=" << (int)surface_fill.params.extrusion_role
                            << " fp_slot_tag=" << _fp_slot_tag
                            << " → sandwich keeps applying (no MMU on this XY)");
                }
                // NEOTKO_PROFILE_TAG_END
                // NEOTKO_BOTTOM_TAG — Fase 1 (§4.3) instrumentation. Trace the bottom
                // candidates and whether the sandwich gate now ACCEPTS them:
                //   erBottomSurface = true bottom (bed first layer / fully-supported face)
                //   erBridgeInfill  = bottom over a support gap (the NeoWeaving target)
                // sandwich_eligible reflects the real gate (painter + wants_bottom);
                // the layer-0 hardlock still vetoes cat.1 downstream.
                if (NeoDebug::enabled(NeoDebug::BOTTOM) &&
                    (surface_fill.params.extrusion_role == erBottomSurface ||
                     surface_fill.params.extrusion_role == erBridgeInfill)) {
                    const size_t _b_lidx = this->id() - this->object()->get_layer(0)->id();
                    const ModelObject* _b_mo = this->object()->model_object();
                    const bool _b_eligible = _bottom_sandwich_gate_enabled
                        && _mp_painter_mode
                        && ColorStitch::object_painter_wants_bottom(_mp_mo);
                    NEOTKO_LOG(BOTTOM, "BOTTOM_ROLE_GATE obj='"
                        << (_b_mo ? _b_mo->name : std::string("?")) << "'"
                        << " po=" << (const void*)this->object()
                        << " obj_base_z=" << this->object()->get_layer(0)->print_z
                        << " z=" << this->print_z
                        << " layer_idx_in_object=" << _b_lidx
                        << " role=" << (int)surface_fill.params.extrusion_role
                        << " (" << (surface_fill.params.extrusion_role == erBottomSurface
                                        ? "erBottomSurface" : "erBridgeInfill") << ")"
                        << " bridge=" << surface_fill.params.bridge
                        << " painter_mode=" << (_mp_painter_mode ? "1" : "0")
                        << " sandwich_eligible=" << (_b_eligible ? "1" : "0")
                        << " layer0_hardlock=" << (_b_lidx == 0 ? "1" : "0"));
                }
                // NEOTKO_MULTIPASS_SURFACES_TAG — bifurcate enabled check by role:
                // Top surface uses multipass_enabled; Penultimate uses its own key.
                // NEOTKO_BOTTOM_TAG — Fase 1 (§4.3): also admit bottom roles
                // (erBottomSurface, erBridgeInfill = cat.2/3) when the object carries
                // a painted Bottom WIP zone. Bottom bridges have bridge=1, so the
                // `!bridge` guard is bypassed ONLY on the bottom branch — top/penu
                // keep requiring !bridge. The layer-0 hardlock below still excludes
                // the bed first layer (cat.1, deferred).
                const ExtrusionRole _gate_role = surface_fill.params.extrusion_role;
                const bool _gate_is_tp = (_gate_role == erTopSolidInfill ||
                                          _gate_role == erPenultimateInfill);
                const bool _gate_is_bottom =
                    _bottom_sandwich_gate_enabled
                    && (_gate_role == erBottomSurface || _gate_role == erBridgeInfill)
                    && _mp_painter_mode
                    && ColorStitch::object_painter_wants_bottom(_mp_mo);
                if (!_mp_mm_painted &&
                    ((!surface_fill.params.bridge && _gate_is_tp) || _gate_is_bottom)) {
                    const ExtrusionRole _mp_role = surface_fill.params.extrusion_role;
                    // NEOTKO_COLORSTITCH_TAG — s112 diagnóstico: ¿llega un objeto
                    // pintado a la rama FASE-2 painter? Vuelca mo + painter_mode + rol.
                    NEOTKO_LOG(PROFILE, "FILL_MP z=" << this->print_z
                        << " role=" << (int)_mp_role
                        << " painter_mode=" << (_mp_painter_mode ? "1" : "0")
                        << " mo=" << (const void*)_mp_mo
                        << " obj='" << (_mp_mo ? _mp_mo->name : "<null>") << "'"
                        << " fp_slot_tag=" << _fp_slot_tag);
                    // NEOTKO_PROFILE_TAG_START — Fase 6b: painter = pure applicator
                    // of the authoritative SurfacePassStack. The painter no longer
                    // reads the legacy 3 payloads (multipass/pathblend/colorstitch);
                    // it resolves the stack the SandwichDialog/SCM dialog saved
                    // (stack_top_json / stack_penu_json) and feeds it to the SAME
                    // FASE-2 sublayer engine as preset mode. So a painted profile
                    // now applies a full multi-pass sandwich (Solid/ColorStitch/
                    // PathBlend, N passes, per-pass gradient via pass.colorstitch.kv),
                    // not just a single effect. CLEAN CUT: profiles with an empty
                    // stack (v1 3mf, or saved from a standalone MP/PB dialog that
                    // does not snapshot a stack) no longer apply until re-saved.
                    if (_mp_painter_mode) {
                        const PrintObject* _po = this->object();
                        // NEOTKO_PROFILE_TAG — Fase 6c v2: prefer the slot from the
                        // pre-split tag (multi-slot aware: each painted piece carries
                        // its OWN slot id). When pre-split didn't run (no paint in
                        // this surface's band), fall back to dominant_slot — and a
                        // 0 tag means natural remainder, no effect.
                        // NEOTKO_BOTTOM_TAG — Fase 1 (§4.3): bottom roles resolve the
                        // dominant slot from the UNDERSIDE band [z-h, z] (downward scan).
                        const bool _mp_is_bottom = (_mp_role == erBottomSurface ||
                                                    _mp_role == erBridgeInfill);

                        // NEOTKO_MIXEDFIL_SANDWICH_TAG — object-wide mode: same profile
                        // drives EVERY layer of the object. Resolved once, single-threaded,
                        // in Print::resolve_mixed_filament_sandwich_profiles(); here we only
                        // ever READ the resulting profile id.
                        // s230 — cayó el `&& !_mp_is_bottom`. El modo gobernaba solo top+penu
                        // mientras la UI grisaba el painter entero prometiendo que gobernaba
                        // el objeto: un bottom pintado se resolvía por su slot y el objeto
                        // acababa bajo DOS recetas a la vez (confirmado con BOTTOM_RESOLVE
                        // devolviendo el profile pintado en un role=10 mientras el role=7
                        // usaba el MixedFilament). Ahora el gate del motor y el de la UI
                        // dicen lo mismo. Requiere que el perfil auto traiga
                        // stack_bottom_json — lo rellena build_mixed_filament_recipe().
                        const SurfaceEffectProfile* _mixed_p = nullptr;
                        if (_mp_mixed_filament_mode) {
                            if (const int _mfpid = _po->print()->mixed_filament_sandwich_profile_id(_po); _mfpid)
                                _mixed_p = SurfaceEffectProfileManager::get().find(_mfpid);
                        }
                        // 4-nov-2026 — receta por PROFUNDIDAD del MixedFilament Object: la cara (top/penu/bottom)
                        // va entera con la herramienta de su zona, como el Depth recipe del sticker. Sin zona
                        // (receta vacía o fuera de profundidad) sigue la receta plana de abajo.
                        bool _mf_depth_done = false;
                        if (_mixed_p && _po->config().mixed_filament_depth_mode.value) {
                            const int _mdt = mixed_depth_tool_for(*_po, this->id(), surface_fill.surface.expolygon);
                            if (_mdt >= 0) {
                                SurfacePass _dp;
                                _dp.kind       = SurfacePassKind::Solid;
                                _dp.ratio      = 1.0;
                                _dp.solid_tool = _mdt;
                                SurfacePassStack _dst;
                                _dst.passes.push_back(_dp);
                                mp_stack       = std::move(_dst);
                                is_mp_fill     = true;
                                _mf_depth_done = true;
                                NEOTKO_LOG(PROFILE, "MF_DEPTH_OVERRIDE layer=" << f->layer_id
                                    << " z=" << this->print_z << " role=" << (int)_mp_role << " T" << _mdt);
                            }
                        }
                        if (_mixed_p && !_mf_depth_done) {
                            const std::string& _mfjs = _mp_is_bottom
                                ? _mixed_p->stack_bottom_json
                                : ((_mp_role == erTopSolidInfill)
                                       ? _mixed_p->stack_top_json : _mixed_p->stack_penu_json);
                            SurfacePassStack _mfst = SurfacePassStack::from_json(_mfjs);
                            if (_mfst.any_effect()) {
                                mp_stack   = std::move(_mfst);
                                is_mp_fill = true;
                                NEOTKO_LOG(PROFILE, "MIXEDFIL_STACK_OVERRIDE layer=" << f->layer_id
                                    << " z=" << this->print_z << " role=" << (int)_mp_role
                                    << " profile='" << _mixed_p->name << "'"
                                    << " passes=" << mp_stack.passes.size());
                            }
                        }

                        // NEOTKO_STICKER_TAG — Fase 4: a sticker OCCLUDES whatever
                        // painted slot/natural remainder used to be under it, so
                        // it resolves BEFORE (and instead of) the painted-slot
                        // lookup below. Object-wide MixedFilament mode (_mixed_p)
                        // still wins over both — same precedence the pre-sticker
                        // code already gave it over painted slots.
                        bool _sticker_resolved = false;
                        if (!_mixed_p && _fp_sticker_idx >= 0 && _mp_mo
                            && _fp_sticker_idx < (int)_mp_mo->colorstitch_stickers.size()) {
                            const ColorStitchSticker& _stk = _mp_mo->colorstitch_stickers[_fp_sticker_idx];
                            // 22-oct-2026 — receta por profundidad (StickerDepth.cpp): la capa entera con la
                            // herramienta de esa profundidad, en vez de la receta plana del perfil.
                            // 22-oct-2026 — también en el bottom (stickers que miran abajo, capa 0 incluida).
                            const int _dtool = optional_depth_tool_at(*this->object(), _stk, _fp_sticker_c, this->print_z, this->height);
                            // 15-nov-2026 — Depth + Multipass: si la receta parte ESTA capa en pases finos, la pila
                            // lleva un pase Solid por trozo (abajo → arriba), como un Sandwich. Antes salía la capa
                            // entera con la herramienta del centro (los rojos con 0,08 de magenta salían amarillos).
                            const std::vector<std::pair<int, double>> _dparts =
                                optional_depth_passes_at(*this->object(), _stk, _fp_sticker_c, this->print_z, this->height);
                            if (_dparts.size() >= 2) {
                                double _tot = 0.;
                                for (const auto& _p : _dparts) _tot += _p.second;
                                SurfacePassStack _dst;
                                std::ostringstream _dos;
                                for (const auto& [_t, _mm] : _dparts) {
                                    SurfacePass _dp;
                                    _dp.kind       = SurfacePassKind::Solid;
                                    _dp.ratio      = _tot > 1e-9 ? _mm / _tot : 1.0;
                                    _dp.solid_tool = _t;
                                    _dst.passes.push_back(_dp);
                                    _dos << " T" << _t << "=" << _dp.ratio;
                                }
                                mp_stack          = std::move(_dst);
                                is_mp_fill        = true;
                                _sticker_resolved = true;
                                NEOTKO_LOG(PROFILE, "STICKER_DEPTH_FINE layer=" << f->layer_id
                                    << " z=" << this->print_z << " role=" << (int)_mp_role
                                    << " sticker='" << _stk.name << "' color=" << _fp_sticker_c << _dos.str());
                            } else
                            if (_dtool >= 0) {
                                SurfacePass _dp;
                                _dp.kind       = SurfacePassKind::Solid;
                                _dp.ratio      = 1.0;
                                _dp.solid_tool = _dtool;
                                SurfacePassStack _dst;
                                _dst.passes.push_back(_dp);
                                mp_stack          = std::move(_dst);
                                is_mp_fill        = true;
                                _sticker_resolved = true;
                                NEOTKO_LOG(PROFILE, "STICKER_DEPTH_OVERRIDE layer=" << f->layer_id
                                    << " z=" << this->print_z << " role=" << (int)_mp_role
                                    << " sticker='" << _stk.name << "' color=" << _fp_sticker_c << " T" << _dtool);
                            } else
                            if (const auto* _sp = SurfaceEffectProfileManager::get().find(
                                    ColorStitch::sticker_profile_for(_stk, _fp_sticker_c))) {   // s348
                                const std::string& _sjs = _mp_is_bottom ? _sp->stack_bottom_json   // s350
                                    : ((_mp_role == erTopSolidInfill) ? _sp->stack_top_json : _sp->stack_penu_json);
                                SurfacePassStack _sst = SurfacePassStack::from_json(_sjs);
                                if (_sst.any_effect()) {
                                    // s349 (auditoría #1): hasta la fase 2b (robar SÓLO el
                                    // trozo de muro), el override de muro en un sticker
                                    // re-coloreaba el anillo ENTERO del objeto. Se ignora aquí
                                    // y en el prepass de ToolOrdering (ColorStitch.cpp,
                                    // Plan == Emisión == TCR).
                                    _sst.perimeter_override = false;
                                    mp_stack          = std::move(_sst);
                                    is_mp_fill        = true;
                                    _sticker_resolved = true;
                                    NEOTKO_LOG(PROFILE, "STICKER_STACK_OVERRIDE layer=" << f->layer_id
                                        << " z=" << this->print_z << " role=" << (int)_mp_role
                                        << " sticker='" << _stk.name << "'"
                                        << " passes=" << mp_stack.passes.size());
                                }
                            }
                        }

                        const int _slot = (_fp_slot_tag > 0)
                            ? _fp_slot_tag
                            : (_fp_slot_tag == 0 ? 0
                                : (_mp_is_bottom
                                    ? ColorStitch::dominant_painted_slot_in_z_range(
                                          _po, this->print_z - 2.0 * this->height, this->print_z, /*downward=*/true)
                                    : ((_mp_role == erTopSolidInfill)
                                        // NEOTKO_COLORSTITCH_TAG — s112 fix: +1 capa arriba
                                        // (top) para alcanzar el tope de malla entre capas.
                                        ? ColorStitch::dominant_painted_slot_in_z_range(
                                              _po, this->print_z - this->height, this->print_z + this->height)
                                        // penu ancla 1 capa más abajo → +2 capas arriba.
                                        : ColorStitch::dominant_painted_slot_in_z_range(
                                              _po, this->print_z, this->print_z + 2.0 * this->height))));
                        // NEOTKO_XVOL_CLIP_TAG (s212, bug #4) — owner volume of this
                        // slot's paint, recorded by the FASE 6c peel above (keyed by
                        // slot, so it's still valid after the sticker rebuild). Absent
                        // (fallback slot from dominant_*, or single-volume object) → -1
                        // → profile_id_for_slot_in_volume falls back to first-wins.
                        const int _slot_owner = (_slot > 0 && _fp_slot_owner.count(_slot))
                            ? _fp_slot_owner.at(_slot) : -1;
                        // NEOTKO_BOTTOM_TAG — Fase 1 (§4.3) probe: pinpoint where the
                        // bottom sandwich dies (slot resolution / empty stack).
                        if (_mp_is_bottom && NeoDebug::enabled(NeoDebug::BOTTOM)) {
                            const int _bpid = (_slot > 0)
                                ? ColorStitch::profile_id_for_slot_in_volume(_po, _slot, _slot_owner) : 0;
                            const auto* _bp = _bpid
                                ? Slic3r::SurfaceEffectProfileManager::get().find(_bpid) : nullptr;
                            const std::string _bjs = _bp ? _bp->stack_bottom_json : std::string();
                            const SurfacePassStack _bst = SurfacePassStack::from_json(_bjs);
                            NEOTKO_LOG(BOTTOM, "BOTTOM_RESOLVE z=" << this->print_z
                                << " role=" << (int)_mp_role
                                << " fp_slot_tag=" << _fp_slot_tag
                                << " slot=" << _slot
                                << " profile_id=" << _bpid
                                << " bottom_json_empty=" << (_bjs.empty() ? "1" : "0")
                                << " passes=" << _bst.passes.size()
                                << " any_effect=" << (_bst.any_effect() ? "1" : "0"));
                        }
                        if (!_mixed_p && !_sticker_resolved && _slot > 0) {
                            const int _pid = ColorStitch::profile_id_for_slot_in_volume(_po, _slot, _slot_owner);
                            const auto* _p = Slic3r::SurfaceEffectProfileManager::get().find(_pid);
                            if (_p) {
                                const std::string& _js = _mp_is_bottom
                                    ? _p->stack_bottom_json
                                    : ((_mp_role == erTopSolidInfill)
                                        ? _p->stack_top_json : _p->stack_penu_json);
                                SurfacePassStack _st = SurfacePassStack::from_json(_js);
                                // NEOTKO_SANDWICH_TAG s119 (EMPTY model): the painted
                                // CONTENT is the only source of truth. Engage iff the
                                // zone has a real effect (any non-None pass) — NOT the
                                // legacy `enabled` gate. A [None] (Empty) zone suppresses
                                // → vanilla. This removes the gate that made two regions
                                // painted identically diverge (one enabled, one not).
                                if (_st.any_effect()) {
                                    mp_stack    = std::move(_st);
                                    is_mp_fill  = true;
                                    NEOTKO_LOG(PROFILE, "STACK_OVERRIDE layer=" << f->layer_id
                                        << " z=" << this->print_z
                                        << " role=" << (int)_mp_role
                                        << " profile='" << _p->name << "'"
                                        << " passes=" << mp_stack.passes.size());
                                } else {
                                    NEOTKO_LOG(PROFILE, "STACK_SUPPRESS layer=" << f->layer_id
                                        << " role=" << (int)_mp_role
                                        << " profile='" << _p->name << "'"
                                        << " (empty/disabled stack for this role)");
                                }
                            }
                        }
                        // else: unpainted area of a painted object → painter
                        // absoluto says no effect here. is_mp_fill stays false.
                    } else {
                        // NEOTKO_SANDWICH_TAG_START — preset mode: resolve the
                        // pass stack (blob, or synthesize_from_legacy if empty).
                        // Fase 2: a Solid/ColorStitch/PathBlend stack drives FASE-2
                        // sublayers (the loop dispatches per pass kind).
                        // NEOTKO_PATHBLEND_TAG — Fase 5 s77 migración: PathBlend
                        // passes NO longer fall through to the legacy GCode engine.
                        // A PathBlend pass is compiled into ramp(+cap) sublayers in
                        // the band loop below, exactly like Solid/ColorStitch passes —
                        // so its scheduling joins the proven single-tool-per-sublayer
                        // model and the legacy ToolOrdering/extrude_path PB special
                        // cases are deleted (no more "append_tcr unexpected" crashes).
                        const SurfacePassStack _stack =
                            SurfacePassStack::resolve(mp_cfg, _mp_role);
                        // NEOTKO_SANDWICH_TAG s119 (EMPTY model): drive by content, not
                        // the legacy `enabled` gate. A [None] (Empty) zone → vanilla.
                        if (_stack.any_effect()) {
                            mp_stack   = _stack;
                            is_mp_fill = true;
                        }
                        // NEOTKO_SANDWICH_TAG_END
                    }
                    // NEOTKO_PROFILE_TAG_END
                }
                // NEOTKO_COLORSTITCH_TAG_START — Zone + filament filter (FASE2 MultiPass)
                // NEOTKO_PROFILE_TAG — Fase F: zone+filter gates are preset-mode only.
                // In painter mode the painted slot lookup already encodes "which area"
                // (Q1=A absoluto) so preset zone/filter must not double-gate.
                if (is_mp_fill && !_mp_painter_mode) {
                    const ExtrusionRole _role = surface_fill.params.extrusion_role;
                    const int _zone = (_role == erTopSolidInfill)
                        ? mp_cfg.interlayer_colormix_top_zone.value
                        : mp_cfg.interlayer_colormix_penu_zone.value;
                    if (_zone == 1) {
                        const bool _in_zone = (_role == erTopSolidInfill)
                            ? (this->upper_layer == nullptr)
                            : (this->upper_layer != nullptr && this->upper_layer->upper_layer == nullptr);
                        if (!_in_zone) is_mp_fill = false;
                    }
                    if (is_mp_fill) {
                        const int _ff = mp_cfg.interlayer_colormix_filament_filter.value;
                        if (_ff > 0 && mp_cfg.solid_infill_filament.value != _ff)
                            is_mp_fill = false;
                    }
                }
                // NEOTKO_COLORSTITCH_TAG_END

                // NEOTKO_MULTIPASS_MINLAYER_TAG — MultiPass forbidden on first object layer.
                // Guarantees at least one real layer has called next_layer() before sublayer
                // handler runs → m_layer_idx is valid for Local-Z prime slot lookup.
                if (is_mp_fill) {
                    const size_t layer_idx_in_object =
                        this->id() - this->object()->get_layer(0)->id();
                    // NEOTKO_BOTTOM_TAG — §7: the layer-0 hardlock historically killed ALL
                    // MultiPass on the first object layer. Cat.1 (the bed-contact bottom,
                    // erBottomSurface/erBridgeInfill) ONLY exists on layer 0, so the hardlock
                    // vetoed it entirely (BOTTOM_RESOLVE any_effect=1 but never a BOTTOM_EMIT).
                    // Carve it out: a PAINTED bottom overlay is allowed through on layer 0 —
                    // the _gate_is_bottom gate above already vetted painter-wants-bottom, so
                    // is_mp_fill is only true here for an authored bottom. Top/penu and preset
                    // MultiPass stay hardlocked on layer 0 (unchanged). NOTE: this is the first
                    // path that can introduce TOOLCHANGES on layer 0 → wipe-tower-sensitive;
                    // inspect the layer-0 tower in the gcode.
                    const bool _l0_bottom_overlay =
                        (surface_fill.params.extrusion_role == erBottomSurface ||
                         surface_fill.params.extrusion_role == erBridgeInfill);
                    if (layer_idx_in_object == 0 && !_l0_bottom_overlay) {
                        is_mp_fill = false;
                        BOOST_LOG_TRIVIAL(warning)
                            << "[MultiPass] Disabled on first object layer (layer_height="
                            << this->height << " mm). MultiPass starts from layer 2.";
                        NEOTKO_LOG(MULTIPASS, "FASE2_CHECK: is_mp_fill forced=false (first layer hardlock)");
                    } else if (layer_idx_in_object == 0 && _l0_bottom_overlay) {
                        NEOTKO_LOG(BOTTOM, "L0_BOTTOM_UNLOCK z=" << this->print_z
                            << " role=" << (int)surface_fill.params.extrusion_role
                            << " (cat.1 bed bottom allowed on layer 0 — §7)");
                    }
                }

                // NEOTKO_LOCALZ_TAG s356 — Sandwich x "Subdivide Mix Layer" (FS Local-Z) on the SAME
                // layer: not compatible for now. Each system splits the layer its own way and the
                // Sandwich group is emitted first, up to the layer Z; the lower Local-Z pass of the
                // rest of the layer then runs 0.1 mm below it, next to it (FSFD_stairs_multipass:
                // 1 396 moves under printed material, on every step top). On a layer the Local-Z
                // plan splits, the recipe is NOT applied: the surface goes through the normal fill
                // path and Local-Z prints it like the rest of the object. One aggregated warning per
                // object (PrintObject::infill), collected as a -1 in minlayer_collapsed_slots().
                if (is_mp_fill && this->object() != nullptr) {
                    const auto&  _lzi = this->object()->local_z_intervals();
                    const size_t _lid = size_t(this->id());
                    const auto   _it  = std::find_if(_lzi.begin(), _lzi.end(),
                        [_lid](const LocalZInterval& iv) { return iv.layer_id == _lid; });
                    if (_it != _lzi.end() && _it->has_mixed_paint && _it->sublayer_count > 1) {
                        is_mp_fill = false;
                        auto& _cs = this->object()->minlayer_collapsed_slots();
                        if (this->id() < _cs.size()) _cs[this->id()].push_back(-1);
                        NEOTKO_LOG(MULTIPASS, "FASE2_CHECK: is_mp_fill forced=false (Subdivide Mix Layer splits this layer)"
                            << " layer=" << f->layer_id << " print_z=" << this->print_z
                            << " local_z_passes=" << _it->sublayer_count);
                    }
                }

                // NEOTKO_SANDWICH_TAG — the painter branch (legacy bridge) builds
                // a MultiPassConfig; convert it to an all-Solid stack so the loop
                // below always iterates a SurfacePassStack.
                if (is_mp_fill && mp_stack.passes.empty())
                    mp_stack = SurfacePassStack::from_multipass_config(mp);

                NEOTKO_LOG(MULTIPASS, "FASE2_CHECK layer=" << f->layer_id
                    << " print_z=" << this->print_z
                    << " role=" << (int)surface_fill.params.extrusion_role
                    << " bridge=" << surface_fill.params.bridge
                    << " mp_enabled=" << mp_cfg.multipass_enabled.value
                    << " is_mp_fill=" << is_mp_fill);

                // NEOTKO_BOTTOM_TAG — Fase 1 (§4.3) probe: did a bottom surface reach
                // the FASE-2 emission, and how many sublayers did it produce?
                size_t _bottom_subs_before = 0;
                const bool _bottom_trace =
                    NeoDebug::enabled(NeoDebug::BOTTOM) &&
                    (surface_fill.params.extrusion_role == erBottomSurface ||
                     surface_fill.params.extrusion_role == erBridgeInfill);
                if (_bottom_trace)
                    _bottom_subs_before = this->object()->multipass_sublayers()[this->id()].size();

                if (is_mp_fill) {
                    // NEOTKO_SANDWICH_TAG_START — Fase 2: the FASE 2 loop iterates
                    // the SurfacePassStack and compiles each band into sublayers:
                    //   Solid / None → one mono-tool sublayer (None = passthrough,
                    //                  prints with the object's natural surface tool)
                    //   ColorStitch     → assign_and_group_tools encodes tools, then
                    //                  eec_to_tool_buckets splits the lámina into N
                    //                  per-tool buckets — each emitted as its own
                    //                  single-tool sublayer (shaped like a MultiPass
                    //                  pass: distinct print_z, monotonic pass_idx) so
                    //                  NeoTower / ToolOrdering / the GCode handler
                    //                  schedule them with zero changes.
                    //   PathBlend    → compilado a ramp(+cap) más abajo, SALVO sobre un
                    //                  bridge real, donde se degrada a Solid (ver justo aquí).

                    // NEOTKO_PATHBLEND_TAG — s230: PathBlend no sobrevive a un puente real
                    // CUANDO el bridge se imprime con el modelo de hilo redondo. Su escalera
                    // ramp/cap subdivide la altura de capa en hasta 32 bandas (kTargetK); con
                    // thick_bridges=true el bridge es un hilo REDONDO (Flow::bridging_flow,
                    // W==H), la corrección Beer-Lambert cae a su rama `else` y cada banda recibe
                    // `mm3_per_mm *= ratio` → hilos de sección ridícula cruzando el vano.
                    // Geometría malformada, no un acabado feo.
                    //
                    // ⚠️ El gate lleva thick_bridges A PROPÓSITO, no solo el rol. Con
                    // thick_bridges=FALSE (default de Orca, y lo que usan de hecho los perfiles
                    // en uso) el bridge es una LÁMINA normal: `flow(role).with_flow_ratio(...)`,
                    // altura de capa corriente, y subdividirlo es geométricamente idéntico a
                    // subdividir cualquier sólido. Ahí PathBlend funciona bien y degradarlo sería
                    // quitarle al usuario una feature buena por un problema que no tiene.
                    //
                    // Cuando sí aplica, en vez de prohibirlo o de emitirlo roto, se DEGRADA a
                    // MultiPass con los MISMOS colores: la rampa se sustituye por sus tools en
                    // sólido, repartiendo el ratio del pase original. Full (2 tools) → 2 pasadas
                    // Solid; Half (1 tool) → 1. El usuario obtiene los colores que pidió,
                    // apilados en vez de mezclados en rampa.
                    //
                    // Solo erBridgeInfill: un bed bottom o una cara apoyada NO son puentes y
                    // conservan PathBlend íntegro. Top/penu, intactos.
                    const bool _pb_bridge_degrade =
                        surface_fill.params.extrusion_role == erBridgeInfill
                        && f->print_object_config != nullptr
                        && f->print_object_config->thick_bridges.value;
                    if (_pb_bridge_degrade) {
                        std::vector<SurfacePass> _degraded;
                        bool _did_degrade = false;
                        for (const SurfacePass& _p : mp_stack.passes) {
                            if (_p.kind != SurfacePassKind::PathBlend) { _degraded.push_back(_p); continue; }
                            const std::string _blob = _p.pathblend.kv.count("blob")
                                ? _p.pathblend.kv.at("blob") : std::string();
                            const PathBlendPassConfig _pb = PathBlendPassConfig::from_blob_json(_blob);
                            const bool _full = (_pb.mode == PathBlendPassConfig::Mode::Full)
                                            && _pb.tool_top >= 0;
                            const int  _nsub = _full ? 2 : 1;
                            // Orden físico: [0] = abajo = tool_bottom (la rampa), [1] = arriba =
                            // tool_top (el cap). Mismo orden que emite la escalera PathBlend.
                            for (int _k = 0; _k < _nsub; ++_k) {
                                SurfacePass _s = _p;               // hereda angle/fan/speed_pct
                                _s.kind       = SurfacePassKind::Solid;
                                _s.solid_tool = (_k == 0) ? std::max(0, _pb.tool_bottom)
                                                          : std::max(0, _pb.tool_top);
                                _s.ratio      = _p.ratio / double(_nsub);
                                _s.pathblend  = {};                // sin payload PB residual
                                _degraded.push_back(std::move(_s));
                            }
                            _did_degrade = true;
                        }
                        if (_did_degrade) {
                            NEOTKO_LOG(MULTIPASS, "PB_BRIDGE_DEGRADE z=" << this->print_z
                                << " passes_before=" << mp_stack.passes.size()
                                << " passes_after=" << _degraded.size());
                            mp_stack.passes = std::move(_degraded);
                        }
                    }

                    const int   _n_raw     = std::min<int>(3, (int)mp_stack.passes.size());
                    // NEOTKO_BOTTOM_TAG — Fase 1 §5.3 (s152 OVERLAY): bottom pass clamp.
                    // A bottom overlay is a SINGLE full-height pass (paint-only; a real
                    // bridge stays a bridge) UNLESS the painted zone opts into supported
                    // control (bottom_supported_control). Top/penu are never clamped.
                    const bool _is_bottom_overlay =
                        (surface_fill.params.extrusion_role == erBottomSurface ||
                         surface_fill.params.extrusion_role == erBridgeInfill);
                    // s230 — CLAMP RETIRADO. La zona Bottom usa la pila autorada COMPLETA,
                    // sea cara apoyada o puente real. Decisión de producto explícita del
                    // usuario: los puentes ya son terreno de calibración (velocidad,
                    // temperatura, flow, tests dedicados) y quien los toca lo sabe; el
                    // slicer no gana nada prohibiendo lo que el usuario ha pedido a mano.
                    //
                    // Historia, porque el gate ha cambiado dos veces en la misma sesión:
                    //   original → clamp a 1 salvo checkbox bottom_supported_control ON
                    //   intermedio → clamp a 1 solo en erBridgeInfill (checkbox retirado)
                    //   ahora → sin clamp
                    //
                    // Lo que SIGUE protegido, y no es negociable: la pasada 0 conserva el rol
                    // base (ver _band_role abajo), así que la lámina que cruza el aire mantiene
                    // flow/velocidad/fan/ángulo de puente. Solo las pasadas ≥1, que van encima
                    // de ella y ya no están sobre vacío, se emiten como sólido controlado.
                    //
                    // ⚠️ Riesgo conocido y aceptado, relevante SOLO con thick_bridges=true
                    // (el perfil de la U1 lo trae ON): ahí el bridge es un hilo REDONDO
                    // (Flow::bridging_flow, W==H) y la corrección Beer-Lambert de más abajo cae
                    // a su rama `else` (`W > H` es falso) → cada pasada recibe `mm3_per_mm *=
                    // ratio`. Repartir en 3 deja el hilo que cruza el vano a 1/3 de sección.
                    // Con thick_bridges=false el bridge es una lámina normal y subdividirlo es
                    // geométricamente idéntico a subdividir cualquier sólido, sin pega.
                    const bool _bottom_supported = _is_bottom_overlay;
                    const int   n                = _n_raw;
                    const float base_angle = surface_fill.params.angle;
                    // Beer-Lambert stadium model: A(W,H) = H*(W - H*(1-π/4)) [matches Flow.cpp]
                    constexpr double k_mp  = 1.0 - 0.25 * M_PI;
                    auto& sublayer_slot    = this->object()->multipass_sublayers()[this->id()];
                    const ExtrusionRole _sub_role = surface_fill.params.extrusion_role;
                    // Natural surface tool (0-based): used by None passes (passthrough)
                    // and as the ColorStitch unencoded-path fallback bucket.
                    const int natural_tool = std::max(0, mp_cfg.solid_infill_filament.value - 1);
                    // NEOTKO_SANDWICH_TAG — monotonic sublayer index across the
                    // whole layer. NeoTower chains sublayers by (obj,layer,pass_idx);
                    // a ColorStitch band emits several sublayers, so pass_idx must be
                    // a running counter, not the band index.
                    int global_pass = 0;

                    // NEOTKO_COLORSTITCH_TAG — remember the region's template-angle flag so we can
                    // FORCE-lock it per-band for a fixed ColorStitch angle (and restore it for the
                    // other bands), without leaking the lock across passes.
                    const bool _orig_is_template_angle = f->is_using_template_angle;

                    // NEOTKO_MULTIPASS_MINLAYER_TAG — s276 ROOT FIX (bug de zonas de Sandwich
                    // que no se generan con altura de capa VARIABLE).
                    //
                    // ANTES: una banda más fina que la altura mínima imprimible se tiraba a
                    // mitad del bucle con un `continue` pelado (+ un BOOST_LOG_TRIVIAL que nadie
                    // lee). La banda superviviente conservaba su ratio autorado, así que imprimía
                    // solo una fracción de la capa y dejaba un HUECO encima: la zona pintada
                    // desaparecía del gcode en silencio. Con altura de capa ADAPTATIVA las capas
                    // finas de arriba meten las bandas del gradiente por debajo del suelo, y por
                    // eso BIGTEST (rejilla fija) rebanaba bien y BIGTEST-ADAPTIVE no.
                    //
                    // AHORA la decisión se toma UNA VEZ, ANTES del bucle, y la receta se COLAPSA
                    // en vez de agujerearse:
                    //   1. sobreviven las bandas que llegan al suelo;
                    //   2. si NO sobrevive ninguna, se queda la más gruesa (empate → la última,
                    //      que es la de arriba y la que más se ve);
                    //   3. se renormalizan los supervivientes para que sus ratios sumen 1.0 → la
                    //      capa se llena SIEMPRE a altura completa, nunca hueca.
                    // Renormalizar solo puede ENGORDAR un ratio, así que ningún superviviente
                    // puede recaer por debajo del suelo y no hace falta una segunda pasada.
                    //
                    // 🔑 Por qué colapsar y no bajar el suelo: así toda sublayer emitida sigue
                    // siendo >= kMinBandHeight, que es justo el invariante del que depende el
                    // dimensionado de la NeoTower (NeoTower.cpp:1856 clampea el sizing a
                    // m_min_layer_height >= 0.04, y la profundidad de purga es INVERSAMENTE
                    // proporcional a la altura de ranura). Emitir bandas más finas infra-reservaría
                    // la torre y resucitaría el desbordamiento de purga de s78. Esta corrección
                    // NO toca la torre a propósito.
                    //
                    // Al usuario se le dice qué slots se han colapsado (un único aviso agregado de
                    // slice, ver PrintObject::infill()); actuar o no es decisión suya.
                    constexpr double kMinBandHeight = 0.04;  // mm — debe coincidir con el suelo de NeoTower
                    std::vector<double> _eff_ratio((size_t)n, 0.0);
                    int _last_eff = -1;
                    {
                        // PathBlend queda FUERA: su rama emite sublayers a `this->height` COMPLETO
                        // (nunca una fracción), así que jamás cruza el suelo y no hay nada que
                        // colapsar. Se le dejan los ratios crudos para que su camino sea idéntico.
                        bool _has_pb = false;
                        for (int i = 0; i < n; ++i)
                            if (mp_stack.passes[i].kind == SurfacePassKind::PathBlend) _has_pb = true;

                        auto _raw_ratio = [&](int i) -> double {
                            return (_is_bottom_overlay && !_bottom_supported)
                                       ? 1.0 : mp_stack.passes[i].ratio;
                        };

                        double _sum_alive = 0.0;
                        int    _n_alive   = 0;
                        for (int i = 0; i < n; ++i) {
                            const double _r = _raw_ratio(i);
                            if (_has_pb || double(this->height) * _r >= kMinBandHeight) {
                                _eff_ratio[i] = _r;
                                _sum_alive   += _r;
                                ++_n_alive;
                            }
                        }

                        if (_n_alive == 0) {
                            // Todas demasiado finas: se queda la DOMINANTE. Con Beer-Lambert el
                            // color percibido lo manda la banda más gruesa (la fina es translúcida
                            // y deja pasar la de debajo), así que es la aproximación de error
                            // mínimo a un solo tool de la receta autorada. El `>=` hace que un
                            // empate se quede con la ÚLTIMA (la de arriba).
                            int    _best_i = -1;
                            double _best_r = -1.0;
                            for (int i = 0; i < n; ++i) {
                                const double _r = _raw_ratio(i);
                                if (_r >= _best_r) { _best_r = _r; _best_i = i; }
                            }
                            if (_best_i >= 0) {
                                _eff_ratio[_best_i] = 1.0;
                                _n_alive = 1;
                            }
                        } else if (_n_alive < n && _sum_alive > 1e-9) {
                            // Reparto de la altura de las descartadas entre las que quedan.
                            for (int i = 0; i < n; ++i) _eff_ratio[i] /= _sum_alive;
                        }
                        // OJO: si _n_alive == n NO se renormaliza, para que el caso sano quede
                        // byte-idéntico (los ratios crudos pueden sumar 1.001 por redondeo, y de
                        // eso ya se encarga el bypass de `is_last_band` más abajo).

                        for (int i = 0; i < n; ++i)
                            if (_eff_ratio[i] > 0.0) _last_eff = i;

                        // Parte de arriba: apuntar el slot para el aviso agregado. Cada hilo de
                        // fill escribe SOLO en el vector de SU capa → sin carrera y sin mutex.
                        if (_n_alive < n && !_has_pb && _fp_slot_tag > 0) {
                            auto& _cs = this->object()->minlayer_collapsed_slots();
                            if (this->id() < _cs.size()) _cs[this->id()].push_back(_fp_slot_tag);
                        }

                        // Traza INCONDICIONAL para toda pila de >1 banda (lección de sesiones
                        // anteriores: un log que solo escribe cuando el código actúa no descarta
                        // nada). Greppable: "MINBAND".
                        if (n > 1 && !_has_pb) {
                            std::ostringstream _bh;
                            for (int i = 0; i < n; ++i) {
                                if (i) _bh << ' ';
                                _bh << 'b' << i << '=' << (double(this->height) * _raw_ratio(i))
                                    << (_eff_ratio[i] > 0.0 ? "" : "(DROP)");
                            }
                            NEOTKO_LOG(MULTIPASS, "  MINBAND layer=" << f->layer_id
                                << " slot_tag=" << _fp_slot_tag
                                << " h=" << this->height
                                << " floor=" << kMinBandHeight
                                << " alive=" << _n_alive << "/" << n
                                << " [" << _bh.str() << "]"
                                << (_n_alive < n ? " → COLLAPSED" : ""));
                        }
                    }

                    for (int i = 0; i < n; ++i) {
                        const SurfacePass&    pass = mp_stack.passes[i];
                        const SurfacePassKind kind = pass.kind;
                        // NEOTKO_BOTTOM_TAG — Fase 1 §5.3 (s152 OVERLAY): per-band role.
                        // Pass 0 (the lowest band) keeps the BASE role Orca assigned — a
                        // real bridge stays erBridgeInfill (bridge flow/speed/90°/over air).
                        // For a SUPPORTED bottom, passes ≥1 are stacked ABOVE pass 0 (inside
                        // the object, no longer over air) → give them erSolidInfill so they
                        // print as controlled internal solid (45°, flow 100%, solid speed),
                        // not bridge. Outside the supported-bottom case _band_role == _sub_role
                        // (top/penu and single-pass bottom unchanged → byte-identical).
                        const ExtrusionRole _band_role =
                            (_bottom_supported && i >= 1) ? erSolidInfill : _sub_role;
                        // reset each band; the ColorStitch fixed-angle branch re-locks below.
                        f->is_using_template_angle = _orig_is_template_angle;

                        // NEOTKO_PATHBLEND_TAG — Fase 5 s77 migración: compile a
                        // PathBlend pass into ramp(+cap) single-tool sublayers.
                        // Geometry is UNCHANGED — the GCode handler routes each
                        // sublayer's fills through PathBlendEngine::apply_path
                        // (variable-Z ramp / flat complementary cap) exactly as the
                        // legacy engine did. Only the SCHEDULING changes: one tool
                        // per sublayer with its own print_z → wipe-tower sync is
                        // structural (no has_pathblend_chain / body_equals_cap /
                        // body_needs_return / std::rotate special cases).
                        if (kind == SurfacePassKind::PathBlend) {
                            const std::string _blob = pass.pathblend.kv.count("blob")
                                ? pass.pathblend.kv.at("blob") : std::string();
                            const PathBlendPassConfig pb = PathBlendPassConfig::from_blob_json(_blob);
                            // NEOTKO_PATHBLEND_TAG — Fase 5 s78 fix: do NOT gate on
                            // pb.enabled here. `enabled` is a shared scope key
                            // (multipass_path_gradient) intentionally NOT serialized
                            // into the per-zone blob (see to_blob_json /
                            // from_region_config). from_blob_json() therefore always
                            // returns enabled=false, so `!pb.enabled` was ALWAYS true
                            // → every PathBlend pass skipped → empty top layer → empty
                            // wipe tower → EXC_BAD_ACCESS in
                            // update_print_stats_and_format_filament_stats
                            // (used_filament[id] on an empty vector). Reaching this
                            // branch with kind==PathBlend already proves PB is enabled
                            // (synthesize_from_legacy / the painter only emit a
                            // PathBlend pass when the enable flag is set).
                            if (pb.num_passes < 1 || pb.tool_bottom < 0) continue;

                            // Fill angle: PathBlend override or the natural surface angle.
                            f->angle = (pb.fill_angle >= 0)
                                ? Geometry::deg2rad(static_cast<float>(pb.fill_angle))
                                : base_angle;
                            // NEOTKO_PATHBLEND_TAG — s280b BUGFIX: a esta rama le faltaba el
                            // candado que la rama Solid/ColorStitch sí tiene. Sin
                            // `is_using_template_angle`, _infill_direction() (FillBase.cpp:326)
                            // suma +90° en las capas impares SIEMPRE, también sobre un ángulo
                            // puesto a mano ⇒ el control de ángulo de PathBlend del painter
                            // (s172) se veía, se guardaba... y no hacía NADA: ponías 45 y salía
                            // 45/135 alternando igual que en auto.
                            // 🚨 En PathBlend esto NO es cosmético: `_t_of()` (abajo) saca la
                            // altura de rampa de cada línea de su posición sobre el eje del
                            // degradado, y ese eje es PERPENDICULAR a las líneas (s280e), así que
                            // el ángulo decide el degradado entero, no sólo el acabado. Alternar
                            // 45/135 lo hace GIRAR de una capa a la siguiente.
                            // 📌 s280e — antes el eje estaba clavado a Y y unas líneas paralelas
                            // a Y colapsaban el efecto (todas a t≈0.5). Eso ya no pasa.
                            // Un ángulo autorado es ABSOLUTO: se bloquea la alternancia.
                            if (pb.fill_angle >= 0) f->is_using_template_angle = true;
                            // s230 BUGFIX — a esta rama le faltaba el antídoto que la rama
                            // Solid/ColorStitch sí tiene (ver _surf_for_fill más abajo):
                            // _infill_direction() (FillBase.cpp:299) PISA f->angle con
                            // surface->bridge_angle cuando la superficie es bridge, así que sobre
                            // un puente el ángulo autorado de PathBlend nunca llegaba al slice.
                            // El efecto seguía "medio funcionando" (la partición de la rampa es por
                            // centroide proyectado, así que salían bandas y colores) pero sobre líneas
                            // orientadas al ángulo del PUENTE, no al del usuario — de ahí el
                            // síntoma "recoge los colores y hace las pasadas pero no sale el
                            // degradado". Marcamos aquí el override; se aplica en la copia de la
                            // superficie que usan las llamadas de relleno de esta rama.
                            const bool _pb_overrides_bridge = (pb.fill_angle >= 0);

                            // NEOTKO_PATHBLEND_TAG_START — s87 B-bands gate.
                            // When ON, discretise the PB pass into K real
                            // micro-layers (ramp) + matching cap-bands. Each
                            // band is masked by its t-strip in Y world coords
                            // (matches the surface_t Y-bbox convention used by
                            // extrude_path in GCode.cpp), regenerated with a
                            // Flow.with_height(h_step) — its own respaced infill
                            // — and emitted as a regular single-tool sublayer
                            // (pathblend_pass = -1 → dispatcher takes the plain
                            // Solid branch, no apply_path scaling). When OFF or
                            // when compute_pb_bands returns empty (band thinner
                            // than min_band_h) the LEGACY single-Fill ramp/cap
                            // path below runs unchanged.
                            static constexpr bool kEnablePBBands = true;
                            // NEOTKO_PATHBLEND_TAG s282 — kMinBandH used to mean two
                            // things at once and the two pulled in opposite directions:
                            // it quantised the ramp (small ⇒ many bands ⇒ smooth
                            // gradient) AND floored the bead (large ⇒ printable). It was
                            // pinned at 0.01 for the gradient, which left the cap free to
                            // fall to ~0.013 mm. compute_pb_bands now takes them apart.
                            //
                            // QUANTISATION only. K_natural = range / kMinBandH, then
                            // capped by kTargetK. Left at 0.01, deliberately: h_step is
                            // range/K, so lowering this to buy back the bands the shorter
                            // range costs would make each ramp band thinner than the floor
                            // we just imposed on the cap. K goes 18 -> 13 for a 0.20 layer;
                            // that is the honest price of the ceiling, not a bug.
                            static constexpr double kMinBandH    = 0.01;
                            // PHYSICAL floor (mm) for every bead a PB pass emits: the
                            // ramp floor, the mid_end clamp and the cap height. Owned by
                            // ColorStitch.hpp — the measurements behind the number live
                            // there, and the two legacy ramp/cap sites further down read
                            // the same constant.
                            const double kMinPrintableH = Slic3r::pb_min_printable_h();
                            // Target band count. 0 = let compute_pb_bands decide from
                            // min_band_h. >0 = explicit number of staircase steps for
                            // visual fidelity vs printability tests. Set 2-3 for "real"
                            // staircase, 32 to approximate the legacy 32-path look.
                            static constexpr int    kTargetK     = 32;
                            // NEOTKO_PATHBLEND_TAG s282 — INCONDICIONAL y una sola vez.
                            // Va DESPUÉS de kTargetK a propósito: imprime los cuatro knobs
                            // y no compila si alguno aún no existe.
                            // Un test sólo vale si consta qué valores estaban puestos:
                            // el 2026-08-24 se leyó ORCA_PB_MIN_H=0.01 como "pre-parche"
                            // cuando el pre-parche era SIN techo, y el resultado nulo se
                            // dio por bueno. Esto lo hace imposible de repetir.
                            {
                                static std::once_flag _pb_knobs_once;
                                std::call_once(_pb_knobs_once, [&] {
                                    NEOTKO_LOG(MULTIPASS, "PB_KNOBS min_printable_h=" << kMinPrintableH
                                        << " (0 = SIN techo, mid_end=H, geometria pre-s282)"
                                        << " chain_max_xy_mm=" << Slic3r::pb_chain_max_xy_default()
                                        << " min_band_h=" << kMinBandH
                                        << " target_k=" << kTargetK);
                                });
                            }
                            std::vector<PBBand> _bands;
                            if (kEnablePBBands) {
                                _bands = compute_pb_bands(
                                    pb, this->bottom_z(), double(this->height),
                                    kMinBandH, /*want_cap=*/(pb.tool_top >= 0 && pb.num_passes >= 2),
                                    /*target_k=*/kTargetK,
                                    /*min_printable_h=*/kMinPrintableH);
                            }
                            // NEOTKO_PATHBLEND_TAG — s87 OPCIÓN B: partición por Y-centroide.
                            //
                            // Arquitectura del modelo B (final):
                            //
                            // RAMPA:
                            //   - UN único Fill global sobre el ExPolygon ENTERO de la
                            //     superficie, con Flow.with_height(h_step). El infill se
                            //     genera coherente (un solo bbox, una sola fase).
                            //   - Los paths resultantes se PARTICIONAN por su Y-centroide
                            //     en K subconjuntos. Cada subconjunto pertenece a UNA
                            //     banda rampa.
                            //   - Cada banda → un sublayer real a su z_top con sus paths.
                            //     Sin masking, sin sub-Fills independientes, sin artefactos
                            //     de fase (que es lo que el viejo strip-masking producía y
                            //     ahora vive separado como FillMicroStitch).
                            //
                            // TAPA (Full mode):
                            //   - UN único Fill global con la Flow nominal (W,H).
                            //   - Por cada path, calcular h_cap_at_t = H - ramp(t) según
                            //     su Y-centroide, y escalar path.mm3_per_mm * (h_cap/H).
                            //   - Todos los paths → UN solo sublayer a Z=nominal con tool
                            //     pb.tool_top. La "cuña residual" se cubre con flow por path
                            //     que varía con la posición.
                            //
                            // El resultado: K escalones reales ascendentes (rampa) + una
                            // tapa única que rellena el residual variable. Sin gaps por
                            // mask-induced phase mismatch.
                            if (!_bands.empty()) {
                                // NEOTKO_MULTIPASS_TAG — Perimeter Override anchor: record
                                // the sublayer count before this PB band so the cloned
                                // perimeter can attach to the last PB sublayer pushed here
                                // (cap for Full, topmost ramp for Half). Additive only —
                                // does NOT touch the ramp/cap staircase geometry.
                                const size_t _pb_slot_base = sublayer_slot.size();
                                const ExPolygon  _src_exp = surface_fill.surface.expolygon;
                                // NEOTKO_PATHBLEND_TAG — s280e: EJE DEL DEGRADADO.
                                //
                                // Hasta s280e este eje estaba clavado a Y: `t` salía del centroide
                                // Y de cada línea, normalizado sobre el bbox. Consecuencia, medida
                                // por el usuario con bloques a 45/90/135/180/225: el degradado NO
                                // giraba con el ángulo (siempre corría por Y) y a un ángulo COLAPSA
                                // — con las líneas paralelas a Y todas comparten el mismo centroide
                                // Y (el punto medio), así que todas reciben la misma altura: sin
                                // escalera y sin efecto. El ángulo decidía qué líneas existen pero
                                // no por dónde progresa la rampa, y eso es incoherente: PathBlend
                                // es un degradado, y un degradado tiene dirección.
                                //
                                // 🚨 EL EJE SE MIDE, NO SE DEDUCE DEL ÁNGULO. Tentación descartada:
                                // proyectar con `f->angle`. No vale, porque `f->angle` NO es la
                                // dirección de las líneas impresas — `_infill_direction()`
                                // (FillBase.cpp) le suma el flip de paridad `_layer_angle()` y
                                // ADEMÁS un +90° incondicional al final. Deducirlo daría el
                                // degradado girado 90°, o sea el colapso justo en el ángulo
                                // contrario. Aquí se mide sobre las líneas YA GENERADAS, así que
                                // la convención, el flip de paridad y el antídoto del bridge
                                // entran solos y no hay nada que mantener sincronizado.
                                //
                                // Se puede medir porque el fix de s231 garantiza UNA scanline por
                                // path (`anchor_length_max = 0`). ⚠️ s316c: lo que se mide es la
                                // DIRECCIÓN de esas líneas, y el eje es su normal. Hasta s316 se
                                // medía la PCA de sus centroides, que NO es la normal salvo en
                                // piezas redondas — ver la nota larga en _pb_measure_axis.
                                //
                                // 🔑 Byte-idéntico EXACTAMENTE en los casos que hoy funcionan: si
                                // las líneas corren por X, los centroides se reparten por Y, el eje
                                // medido sale (0,1) y `proj = y` con los mismos extremos que
                                // `_ymin/_ymax`. Se generaliza el camino bueno; sólo cambia donde
                                // hoy está roto.
                                //
                                // Arranca en el eje Y (el comportamiento anterior) para que, si la
                                // medida no fuera concluyente, se degrade a lo de siempre.
                                double _pb_ux = 0.0, _pb_uy = 1.0;
                                auto _pb_proj = [&](const Point& pt) -> double {
                                    return double(pt.x()) * _pb_ux + double(pt.y()) * _pb_uy;
                                };
                                double _pmin = 0.0, _pmax = 0.0, _pspan = 0.0;
                                // NEOTKO_PATHBLEND_TAG — s316 F2b: RUTA DE CAMPO.
                                // pb.span_mm < 0 ⇒ legacy (normalizar contra el bbox
                                // proyectado). ⚠️ s316d: desde from_blob_json ya NO llega
                                // ningún −1 (se sube a 0), así que en la práctica PathBlend
                                // siempre entra por el campo. La rama legacy se deja sólo
                                // como red si alguien construye el struct a mano con −1. >= 0 ⇒ la rampa se muestrea sobre una rejilla
                                // de carriles en mm, igual que el degradado de ColorStitch.
                                //
                                // 🚨 EL EJE SIGUE SIENDO EL MEDIDO (normal a las líneas, s316c). Lo único
                                // que entra del motor de campo es la aritmética carril→t;
                                // el eje NO se toma del ángulo autorado, por la razón larga
                                // de la nota de s280e de arriba (`f->angle` no es la
                                // dirección de las líneas impresas).
                                const bool _pb_field = (pb.span_mm >= 0.f);
                                FieldSampler _pb_smp;
                                {
                                    // Separación REAL entre líneas (NO el ancho): es el
                                    // tamaño del carril. No se recalcula con la fórmula: se
                                    // toma la MISMA que se le da al relleno unas líneas más
                                    // abajo (`f->spacing = _nominal_flow.spacing()`), que es
                                    // literalmente la que colocó estas líneas. `_nominal_flow`
                                    // aún no existe aquí y es `params.flow` sin tocar.
                                    _pb_smp.sp     = std::max(1e-3, double(params.flow.spacing()));
                                    _pb_smp.period = double(pb.span_mm);
                                    _pb_smp.invert = false;
                                }
                                // Ancla en el origen del OBJETO, igual que el degradado: sin
                                // ella dos piezas del mismo plato no comparten fase ni con
                                // periodo físico.
                                double _pb_anchor_x = 0.0, _pb_anchor_y = 0.0;
                                if (this->object()) {
                                    const Vec3d _o = this->object()->trafo_centered() * Vec3d(0.0, 0.0, 0.0);
                                    _pb_anchor_x = _o.x(); _pb_anchor_y = _o.y();
                                }
                                // Extremos de la superficie sobre el eje vigente. Del CONTORNO, no
                                // del bbox alineado a ejes: con el eje girado el bbox sobra por las
                                // esquinas y comprimiría el degradado contra los extremos reales.
                                // Los agujeros no hacen falta, el contorno exterior los acota.
                                auto _pb_renorm = [&]() {
                                    bool _first = true;
                                    for (const Point& pt : _src_exp.contour.points) {
                                        const double q = _pb_proj(pt);
                                        if (_first) { _pmin = _pmax = q; _first = false; }
                                        else { _pmin = std::min(_pmin, q); _pmax = std::max(_pmax, q); }
                                    }
                                    _pspan = _pmax - _pmin;
                                    // El ancla y los extremos observados dependen del eje
                                    // vigente, así que se rehacen aquí — este lambda ya se
                                    // vuelve a llamar cada vez que el eje cambia.
                                    _pb_smp.anchor = _pb_anchor_x * _pb_ux + _pb_anchor_y * _pb_uy;
                                    _pb_smp.k0 = _pb_smp.lane_of(_pmin * SCALING_FACTOR);
                                    _pb_smp.k1 = _pb_smp.lane_of(_pmax * SCALING_FACTOR);
                                };
                                _pb_renorm();
                                // Mide el eje sobre una colección de paths ya rellenada y renormaliza.
                                // La rampa la llama en cuanto tiene sus líneas; la TAPA reutiliza el
                                // mismo eje a propósito — su `t` tiene que ser el mismo que el de la
                                // rampa para que se conserve el volumen (rampa(h_p)+tapa(H−h_p)=H).
                                // NEOTKO_PATHBLEND_TAG — s316c: EL EJE ES LA NORMAL A LA DIRECCIÓN DE
                                // LAS LÍNEAS, no la PCA de sus centroides.
                                //
                                // Lo que se medía hasta s316 (PCA de los centroides, s280e) es hacia
                                // dónde se reparten los PUNTOS MEDIOS de las líneas. Y los puntos
                                // medios de cuerdas paralelas caen sobre el DIÁMETRO CONJUGADO, que
                                // sólo es perpendicular a las cuerdas en un círculo. Medido en s316
                                // con líneas a 45° (normal real 135°): pieza casi redonda → 3,5° de
                                // error; tapa 42×95 → 38°; llavero alargado → 80,5°, o sea la rampa
                                // corría casi PARALELA a las líneas. s280e se validó con bloques
                                // cuadrados, que es justo el caso donde las dos cosas coinciden.
                                //
                                // 🔑 Sigue siendo MEDIDO, así que la nota de s280e sigue en pie: nada
                                // se deduce de `f->angle`. Se mide la dirección de los segmentos YA
                                // GENERADOS (media de ángulos DOBLES ponderada por longitud: una línea
                                // y su vuelta en sentido contrario suman, no se anulan) y se gira 90°.
                                // Con líneas por X da (0,1), el eje Y de siempre: el caso que ya
                                // funcionaba no cambia.
                                auto _pb_measure_axis = [&](const ExtrusionEntityCollection& coll) {
                                    double s2x = 0.0, s2y = 0.0;
                                    std::function<void(const ExtrusionEntity*)> walk = [&](const ExtrusionEntity* e) {
                                        if (!e) return;
                                        if (const auto* c = dynamic_cast<const ExtrusionEntityCollection*>(e)) {
                                            for (const ExtrusionEntity* ee : c->entities) walk(ee);
                                        } else if (const auto* pp = dynamic_cast<const ExtrusionPath*>(e)) {
                                            const Points& pts = pp->polyline.points;
                                            for (size_t k = 1; k < pts.size(); ++k) {
                                                const double dx = double(pts[k].x() - pts[k - 1].x());
                                                const double dy = double(pts[k].y() - pts[k - 1].y());
                                                const double L  = std::sqrt(dx * dx + dy * dy);
                                                if (L <= 0.0) continue;
                                                const double th = std::atan2(dy, dx);
                                                s2x += L * std::cos(2.0 * th);
                                                s2y += L * std::sin(2.0 * th);
                                            }
                                        }
                                    };
                                    for (const ExtrusionEntity* e : coll.entities) walk(e);
                                    if (s2x * s2x + s2y * s2y <= 0.0) return;   // sin dirección: se queda en Y
                                    const double line_ang = 0.5 * std::atan2(s2y, s2x);
                                    // Normal a las líneas.
                                    double ux = -std::sin(line_ang), uy = std::cos(line_ang);
                                    // El signo decide el SENTIDO del degradado y no puede quedar al
                                    // azar. Mismo criterio que la PCA a la que sustituye: apuntando a
                                    // +Y (y a +X cuando el eje es horizontal).
                                    if (uy < 0.0 || (std::abs(uy) <= 1e-12 && ux < 0.0)) { ux = -ux; uy = -uy; }
                                    if (std::abs(ux) <= 1e-12) ux = 0.0;
                                    if (std::abs(uy) <= 1e-12) uy = 0.0;
                                    _pb_ux = ux; _pb_uy = uy;
                                    _pb_renorm();
                                    NEOTKO_LOG(MULTIPASS, "PB_AXIS lines=" << (line_ang * 180.0 / M_PI)
                                        << "deg axis=(" << ux << "," << uy << ")"
                                        << " span_mm=" << pb.span_mm
                                        << " field=" << (_pb_field ? 1 : 0)
                                        << " sp=" << _pb_smp.sp
                                        << " extent_mm=" << (_pspan * SCALING_FACTOR));
                                };
                                const Flow    _nominal_flow = params.flow;
                                // NEOTKO_VNOZZLE_TAG — the ramp is laid by tool_bottom and the cap by
                                // tool_top: each gets its own tool's line (neotko_vnozzle_pass_flow).
                                // The gradient lanes (_pb_smp.sp) stay on the region's pitch, so ramp
                                // and cap still read the same t at the same place and the per-Y volume
                                // (ramp h + cap H-h = H) holds. Off, or same line => _nominal_flow.
                                const PrintConfig& _pb_pc   = this->object()->print()->config();
                                const FlowRole     _pb_role = params.extrusion_role == erTopSolidInfill ? frTopSolidInfill : frSolidInfill;
                                const Flow _ramp_flow = pb.tool_bottom >= 0
                                    ? neotko_vnozzle_pass_flow(_pb_pc, _nominal_flow, _pb_role, size_t(pb.tool_bottom)) : _nominal_flow;
                                const Flow _cap_flow  = pb.tool_top >= 0
                                    ? neotko_vnozzle_pass_flow(_pb_pc, _nominal_flow, _pb_role, size_t(pb.tool_top)) : _nominal_flow;
                                const double  _pb_band_top_sched = this->bottom_z() + this->height - 2.0 * EPSILON;
                                int _band_local_idx = 0;

                                // Helper: centroide del path proyectado sobre el eje del
                                // degradado (perpendicular a las líneas), como t∈[0,1] del tramo
                                // que ocupa la superficie en ese eje. Ver la nota de s280e arriba.
                                auto _t_of = [&](const ExtrusionEntity* e) -> double {
                                    const auto* p = dynamic_cast<const ExtrusionPath*>(e);
                                    if (!p || p->polyline.points.empty() || _pspan <= 0.0) return 0.5;
                                    double sum = 0.0;
                                    for (const auto& pt : p->polyline.points) sum += _pb_proj(pt);
                                    const double cq = sum / double(p->polyline.points.size());
                                    // s316 F2b — ruta de campo. La rampa y la TAPA llaman a
                                    // este mismo lambda con el mismo muestreador, así que
                                    // siguen recibiendo la MISMA `t` y el volumen se conserva
                                    // (rampa(h_p) + tapa(H−h_p) = H). Romper eso aquí sería
                                    // invisible en pantalla y visible en la pieza.
                                    if (_pb_field) return _pb_smp.t_of(cq * SCALING_FACTOR);
                                    return std::clamp((cq - _pmin) / _pspan, 0.0, 1.0);
                                };
                                // Helper: walk nested EECs, calling visit() on each leaf ExtrusionPath.
                                std::function<void(const ExtrusionEntity*, const std::function<void(const ExtrusionPath*)>&)>
                                    _walk_paths = [&](const ExtrusionEntity* e,
                                                      const std::function<void(const ExtrusionPath*)>& visit) {
                                    if (!e) return;
                                    if (const auto* coll = dynamic_cast<const ExtrusionEntityCollection*>(e)) {
                                        for (const ExtrusionEntity* ee : coll->entities) _walk_paths(ee, visit);
                                    } else if (const auto* p = dynamic_cast<const ExtrusionPath*>(e)) {
                                        visit(p);
                                    }
                                };

                                // Separa bandas rampa de bandas tapa (preservando orden de emisión).
                                std::vector<const PBBand*> _ramp_bands, _cap_bands;
                                for (const PBBand& b : _bands)
                                    (b.is_cap ? _cap_bands : _ramp_bands).push_back(&b);

                                // ============ RAMPA (per-scanline staircase) ============
                                // NEOTKO_PATHBLEND_TAG — s88 rewrite. Modelo simétrico a la
                                // tapa: en lugar de UN Z y per-path flow variable (tapa),
                                // aquí UN bead Z propio por scanline y per-path flow
                                // variable. Cada path es su propio sublayer (o agrupado con
                                // sus simétricos al mismo Z):
                                //   h_p = floor + t_p · (mid_end − floor)   espesor propio
                                //   z_p = bottom_z + h_p                    nozzle Z = techo
                                //   mm3_per_mm *= h_p / H                   flow proporcional
                                // El bead se apoya en la capa previa (bottom_z) y crece hasta
                                // z_p; los beads adyacentes en Y forman un staircase real.
                                // Volumen rampa(h_p)+tapa(H−h_p)=H ⇒ conservación per Y.
                                // Orden: ascendente por t → empieza en el punto más bajo y
                                // termina en el más alto, como pidió el usuario.
                                if (pb.tool_bottom >= 0) {
                                    FillParams _ramp_params = params;
                                    _ramp_params.flow = _ramp_flow;
                                    // NEOTKO_PATHBLEND_TAG — s231 BUGFIX (reportado por el usuario:
                                    // "el PathBlend de bottom no hace cambio de Z en la primera
                                    // pasada; el de top sí, misma receta").
                                    //
                                    // El staircase per-scanline de s88 asigna UN Z por PATH: cada
                                    // ExtrusionPath aporta su centroide proyectado (_t_of) → h_p.
                                    // Eso da por supuesto que el relleno devuelve UNA polilínea POR
                                    // LÍNEA de barrido, y ese supuesto depende del PATRÓN de relleno
                                    // de la región, que PathBlend nunca controló:
                                    //   · `monotonicline` (FillMonotonicLine) fuerza
                                    //     anchor_length_max=0 → líneas SUELTAS → N paths → rampa real.
                                    //   · `monotonic` (FillMonotonic) hereda anchor_length_max=1000
                                    //     (solid ⇒ "don't limit anchor length", Fill.cpp:954) → las
                                    //     líneas se CONECTAN en un zigzag → 1 path → 1 solo t → 1
                                    //     sola altura → rampa PLANA, sin efecto.
                                    // El caso del usuario: top_surface_pattern=monotonicline (bien) y
                                    // bottom_surface_pattern=monotonic (plano). No es un problema del
                                    // Bottom: con top_surface_pattern=monotonic el TOP se rompería
                                    // igual. Latente desde s88, sólo que los defaults lo tapaban.
                                    //
                                    // Arreglo: para los rellenos de PathBlend pedimos explícitamente
                                    // líneas sin conectar. `dont_connect()` es `anchor_length_max <
                                    // 0.05`, y se propaga porque FillMonotonic COPIA los params y sólo
                                    // fuerza `monotonic=true` (FillRectilinear.cpp:3081) — con esto se
                                    // comporta igual que FillMonotonicLine. NO se toca la matemática
                                    // del staircase (modelo canónico s88+s89 intacto): sólo se
                                    // garantiza que le llegue una scanline por path, que es lo que
                                    // siempre asumió.
                                    _ramp_params.anchor_length     = 0.f;
                                    _ramp_params.anchor_length_max = 0.f;
                                    f->spacing = _ramp_flow.spacing();

                                    ExtrusionEntityCollection _ramp_global;
                                    Surface _ms = surface_fill.surface;
                                    _ms.expolygon = _src_exp;
                                    // s230 BUGFIX — ver _pb_overrides_bridge arriba.
                                    if (_pb_overrides_bridge) _ms.bridge_angle = -1.0;
                                    f->fill_surface_extrusion(&_ms, _ramp_params, _ramp_global.entities);
                                    // NEOTKO_PATHBLEND_TAG — s280e: aquí, y no antes, porque el eje
                                    // del degradado se MIDE sobre las líneas que acaban de salir
                                    // (ver la nota larga arriba). Antes de esta llamada no existen.
                                    // La tapa NO vuelve a medir: reutiliza este eje para que su `t`
                                    // sea el mismo y se conserve el volumen.
                                    _pb_measure_axis(_ramp_global);

                                    const double _H_d = double(this->height);
                                    // NEOTKO_PATHBLEND_TAG s282 — ramp floor on the physical limit.
                                    const float _floor_pb = std::max(static_cast<float>(Slic3r::pb_min_printable_h()),
                                                                     std::max(0.01f, pb.floor_mm));
                                    // mid_end_mm <0 ⇒ auto: resolve to the tallest legal ramp
                                    // before the min-clamp (else a default PB yields a negative
                                    // range and the staircase collapses flat).
                                    const float _mid_pref_pb = (pb.mid_end_mm < 0.f)
                                        ? ((pb.mode == PathBlendPassConfig::Mode::Full)
                                               ? static_cast<float>(_H_d - Slic3r::pb_min_printable_h())
                                               : static_cast<float>(_H_d))
                                        : pb.mid_end_mm;
                                    // NEOTKO_PATHBLEND_TAG s282 — the ceiling is BACK. s191 set this to
                                    // plain H ("0.04 cap reserve removed"); with no reserve the cap thins
                                    // toward zero and starves. Reserve PB_MIN_PRINTABLE_H again so the
                                    // closing bead always has something to extrude.
                                    const float _mid_end_pb = std::min(_mid_pref_pb,
                                        static_cast<float>(_H_d - Slic3r::pb_min_printable_h()));
                                    const double _range_pb = double(_mid_end_pb) - double(_floor_pb);
                                    const double _base_z = this->bottom_z();

                                    struct ScanPath { double t; double z; double h; ExtrusionPath* p; };
                                    std::vector<ScanPath> _scans;
                                    auto _collect_ramp = [&](const ExtrusionPath* p) {
                                        const double t   = _t_of(p);
                                        // NEOTKO_PATHBLEND_TAG — s190 profile (Img 2/3):
                                        // start/end zone remap. profile_u==t when
                                        // in_t=0,out_t=1 ⇒ s88 linear ramp untouched.
                                        const double h_p = double(_floor_pb) + pb.profile_u(t) * _range_pb;
                                        const double z_p = _base_z + h_p;
                                        const double ratio = (_H_d > 0.0) ? (h_p / _H_d) : 1.0;
                                        ExtrusionPath* cl = dynamic_cast<ExtrusionPath*>(p->clone());
                                        if (!cl) return;
                                        cl->mm3_per_mm = float(cl->mm3_per_mm * ratio);
                                        cl->height     = float(h_p);
                                        _scans.push_back({t, z_p, h_p, cl});
                                    };
                                    for (const ExtrusionEntity* e : _ramp_global.entities) _walk_paths(e, _collect_ramp);

                                    std::sort(_scans.begin(), _scans.end(),
                                              [](const ScanPath& a, const ScanPath& b){ return a.t < b.t; });

                                    // Agrupa paths con Z prácticamente idéntico (par ida/vuelta
                                    // del rectilinear cae al mismo t) en un solo sublayer.
                                    constexpr double Z_QUANT = 1e-4; // 0.1 µm
                                    const size_t _total = _scans.size();
                                    size_t i = 0;
                                    while (i < _total) {
                                        size_t j = i + 1;
                                        const double z_ref = _scans[i].z;
                                        while (j < _total && std::abs(_scans[j].z - z_ref) < Z_QUANT) ++j;

                                        MultiPassSubLayer _sub;
                                        // NEOTKO_MPSCHEDULER_TAG s282b — isla = slot pintado. Sin esto, con
                                        // Assemble las 5 letras caen en UNA cadena y el scheduler no tiene
                                        // más salida legal que alternar herramienta en cada sublayer.
                                        _sub.island_key = _fp_slot_tag;
                                        // print_z monotonic ascendente — wipe tower/ToolOrdering
                                        // necesita orden estricto; los sublayers reales se
                                        // distinguen por real_extrude_z (Z física del nozzle).
                                        // NEOTKO_PATHBLEND_TAG — s88. Step compressed from 1e-6
                                        // to 1e-7 so that 32 scanlines + cap span < NT_WT_EPS
                                        // (1e-5). Otherwise NeoTower splits the PB chain into
                                        // multiple wt2_li groups and generate() can't match
                                        // the cap's plan slot to raw_result. Span at i=0 is
                                        // (_total + 1) * 1e-7 ≈ 3.3e-6 mm, well below EPS.
                                        _sub.print_z        = _pb_band_top_sched - double(_total - i) * 1e-7;
                                        _sub.height         = _scans[i].h;
                                        _sub.real_extrude_z = z_ref;
                                        _sub.pass_idx       = global_pass++;
                                        _sub.role           = _sub_role;
                                        _sub.effect         = SurfacePassKind::PathBlend;
                                        _sub.tool_id        = pb.tool_bottom;
                                        _sub.speed_pct      = 100;
                                        _sub.pathblend_pass = -1;
                                        _sub.pathblend_blob.clear();
                                        for (size_t k = i; k < j; ++k)
                                            _sub.fills.entities.push_back(_scans[k].p);
                                        sublayer_slot.push_back(std::move(_sub));
                                        ++_band_local_idx;
                                        NEOTKO_LOG(MULTIPASS, "  EMIT_PB_RAMP_SCAN layer=" << f->layer_id
                                            << " idx=" << i << "-" << (j-1)
                                            << " t=" << _scans[i].t
                                            << " real_z=" << z_ref
                                            << " h=" << _scans[i].h
                                            << " tool=T" << pb.tool_bottom
                                            << " pass=" << (global_pass - 1)
                                            << " paths=" << (j - i));
                                        i = j;
                                    }
                                }

                                // ============ TAPA (Full mode) ============
                                if (!_cap_bands.empty() && pb.tool_top >= 0) {
                                    FillParams _cap_params = params;
                                    _cap_params.flow = _cap_flow;
                                    // NEOTKO_PATHBLEND_TAG — s231: MISMO motivo que la rampa (ver el
                                    // comentario largo allí). La tapa reparte h_cap = H − rampa(t)
                                    // path a path, así que con las líneas conectadas también
                                    // colapsaría a un único grosor. Y sobre todo: rampa y tapa DEBEN
                                    // partir de la misma descomposición en scanlines o la
                                    // conservación de volumen per-Y (rampa(h)+tapa(H−h)=H) deja de
                                    // cuadrar punto por punto.
                                    _cap_params.anchor_length     = 0.f;
                                    _cap_params.anchor_length_max = 0.f;
                                    f->spacing = _cap_flow.spacing();

                                    ExtrusionEntityCollection _cap_global;
                                    Surface _ms = surface_fill.surface;
                                    _ms.expolygon = _src_exp;
                                    // s230 BUGFIX — ver _pb_overrides_bridge arriba.
                                    if (_pb_overrides_bridge) _ms.bridge_angle = -1.0;
                                    f->fill_surface_extrusion(&_ms, _cap_params, _cap_global.entities);

                                    const double _H_d = double(this->height);
                                    // NEOTKO_PATHBLEND_TAG s282 — MUST stay identical to the ramp
                                    // block above. cap = H - ramp(t) only conserves volume while both
                                    // sides evaluate the same floor and the same ceiling; if these two
                                    // clamps ever drift apart the cap over/under-extrudes silently.
                                    const float _floor_pb   = std::max(static_cast<float>(Slic3r::pb_min_printable_h()),
                                                                       std::max(0.01f, pb.floor_mm));
                                    // mid_end_mm <0 ⇒ auto: resolve to tallest legal ramp first.
                                    const float _mid_pref_pb = (pb.mid_end_mm < 0.f)
                                        ? ((pb.mode == PathBlendPassConfig::Mode::Full)
                                               ? static_cast<float>(_H_d - Slic3r::pb_min_printable_h())
                                               : static_cast<float>(_H_d))
                                        : pb.mid_end_mm;
                                    const float _mid_end_pb = std::min(_mid_pref_pb,
                                        static_cast<float>(_H_d - Slic3r::pb_min_printable_h()));

                                    ExtrusionEntityCollection _cap_collected;
                                    auto _scale_and_collect = [&](const ExtrusionPath* p) {
                                        const double t = _t_of(p);
                                        // NEOTKO_PATHBLEND_TAG — s190 profile: SAME profile_u as
                                        // the ramp so cap(H-ramp) keeps volume conservation exact.
                                        const double ramp_t = double(_floor_pb) + pb.profile_u(t) * double(_mid_end_pb - _floor_pb);
                                        // NEOTKO_PATHBLEND_TAG — s191/s192: 0.04 reserve gone. The cap
                                        // thins toward 0 where the ramp reaches the ceiling (H). Any
                                        // closing line under 0.01 mm is killed: it would be a ~0.001 mm
                                        // sliver over an already-solid top, and hotend drip turns that
                                        // into an over-extrusion mismatch (user s192). Ramp floor is
                                        // already ≥0.01, so this only affects the cap.
                                        const double h_cap  = _H_d - ramp_t;
                                        // NEOTKO_PATHBLEND_TAG s282 — was 0.01. With the ceiling
                                        // restored above, h_cap can no longer come in under
                                        // PB_MIN_PRINTABLE_H by construction, so this is a belt-and-
                                        // braces guard rather than the live gate it used to be. Kept
                                        // on the same constant so a future ceiling change cannot
                                        // reopen the 0.01 hole behind our back.
                                        if (h_cap < Slic3r::pb_min_printable_h()) return;
                                        const double ratio  = h_cap / _H_d;
                                        ExtrusionPath* cl = dynamic_cast<ExtrusionPath*>(p->clone());
                                        if (!cl) return;
                                        cl->mm3_per_mm = float(cl->mm3_per_mm * ratio);
                                        cl->height     = float(h_cap);
                                        _cap_collected.entities.push_back(cl);
                                    };
                                    for (const ExtrusionEntity* e : _cap_global.entities) _walk_paths(e, _scale_and_collect);

                                    if (!_cap_collected.entities.empty()) {
                                        // s231 — el log de abajo imprimía _sub.fills.entities.size()
                                        // DESPUÉS del std::move, así que siempre decía paths=0 y hacía
                                        // parecer que la tapa no generaba nada. Se captura antes.
                                        const size_t _cap_paths = _cap_collected.entities.size();
                                        MultiPassSubLayer _sub;
                                        // NEOTKO_MPSCHEDULER_TAG s282b — isla = slot pintado. Sin esto, con
                                        // Assemble las 5 letras caen en UNA cadena y el scheduler no tiene
                                        // más salida legal que alternar herramienta en cada sublayer.
                                        _sub.island_key = _fp_slot_tag;
                                        // Cap is always the LAST sublayer of the PB pass —
                                        // anchor at _pb_band_top_sched, ramp sublayers fall
                                        // strictly below (their print_z uses _total-i > 0).
                                        _sub.print_z        = _pb_band_top_sched;
                                        _sub.height         = double(this->height);
                                        _sub.real_extrude_z = this->bottom_z() + _H_d; // Z=nominal
                                        _sub.pass_idx       = global_pass++;
                                        _sub.role           = _sub_role;
                                        _sub.effect         = SurfacePassKind::PathBlend;
                                        _sub.tool_id        = pb.tool_top;
                                        _sub.speed_pct      = 100;
                                        _sub.pathblend_pass = -1;
                                        _sub.pathblend_blob.clear();
                                        _sub.fills          = std::move(_cap_collected);
                                        sublayer_slot.push_back(std::move(_sub));
                                        ++_band_local_idx;
                                        NEOTKO_LOG(MULTIPASS, "  EMIT_PB_CAP layer=" << f->layer_id
                                            << " real_z=" << _sub.real_extrude_z
                                            << " tool=T" << pb.tool_top
                                            << " pass=" << (global_pass - 1)
                                            << " spacing=" << _cap_flow.spacing()
                                            << " paths=" << _cap_paths);
                                    }
                                }

                                // NEOTKO_MULTIPASS_TAG — Perimeter Override for PathBlend.
                                // perimeter_override suppresses the real-layer perimeter
                                // (GCode MP_PERIM_SUPPRESS); without a replacement the PB
                                // surface loses its contour. The perimeter is a structural
                                // wall → debe construirse a la altura REAL de la zona (Z
                                // NOMINAL, full height), NO a la altura del path-half.
                                //   Full: el cap ya imprime a Z nominal → adjuntar ahí.
                                //   Half: NO hay cap; el último sublayer es el tope de rampa
                                //   (real_extrude_z = ramp_end, sub-nominal). Adjuntar ahí
                                //   dejaría el perímetro corto. → sintetizamos un sublayer
                                //   PORTADOR de SOLO perímetro a Z nominal (tool_bottom),
                                //   sin fills, para que el contorno cierre la capa.
                                const bool _pb_perim = _mp_painter_mode
                                    ? mp_stack.perimeter_override
                                    : mp_cfg.multipass_perimeter_override.value;
                                if (_pb_perim && i == n - 1 && sublayer_slot.size() > _pb_slot_base) {
                                    const double _nominal_z = this->bottom_z() + double(this->height);
                                    const bool _back_at_nominal =
                                        sublayer_slot.back().real_extrude_z >= _nominal_z - 1e-4;
                                    if (_back_at_nominal) {
                                        // Full (cap a Z nominal) — adjuntar al cap.
                                        MultiPassSubLayer& _anchor = sublayer_slot.back();
                                        neotko_mp_take_walls(*this, _anchor.tool_id, _anchor.perimeters, false, 1.0, k_mp);
                                        NEOTKO_LOG(MULTIPASS, "  SUBLAYER PB perimeters cloned (cap@nominal): "
                                            << _anchor.perimeters.entities.size()
                                            << " → tool T" << _anchor.tool_id << " z=" << _anchor.print_z);
                                    } else {
                                        // Half (sin cap) — sublayer portador a Z nominal.
                                        MultiPassSubLayer _psub;
                                        _psub.print_z        = _pb_band_top_sched; // tras todas las rampas
                                        _psub.height         = double(this->height);
                                        _psub.real_extrude_z = _nominal_z;         // perímetro a altura real
                                        _psub.pass_idx       = global_pass++;
                                        _psub.role           = _sub_role;
                                        _psub.effect         = SurfacePassKind::PathBlend;
                                        _psub.tool_id        = pb.tool_bottom;     // color de la superficie
                                        _psub.speed_pct      = 100;
                                        _psub.pathblend_pass = -1;                 // plain dispatch, sin apply_path
                                        _psub.pathblend_blob.clear();
                                        neotko_mp_take_walls(*this, _psub.tool_id, _psub.perimeters, false, 1.0, k_mp);
                                        NEOTKO_LOG(MULTIPASS, "  SUBLAYER PB perimeters carrier (half@nominal): "
                                            << _psub.perimeters.entities.size()
                                            << " → tool T" << _psub.tool_id << " real_z=" << _psub.real_extrude_z);
                                        sublayer_slot.push_back(std::move(_psub));
                                        ++_band_local_idx;
                                    }
                                }

                                // Restore surface_fill.surface state.
                                surface_fill.surface.expolygon = _src_exp;
                                continue;
                            }
                            // NEOTKO_PATHBLEND_TAG_END — fall through to legacy.

                            // Generate the surface fill once (NO Beer-Lambert ratio
                            // scaling — apply_path derives flow from ramp_thickness/H,
                            // overriding the path's mm3_per_mm).
                            ExtrusionEntityCollection pb_src;
                            // s230 BUGFIX — ver _pb_overrides_bridge arriba. Camino LEGACY
                            // (single-Fill ramp/cap, cuando compute_pb_bands no devuelve bandas):
                            // se rellena desde una COPIA, mismo patrón que _surf_for_fill en la
                            // rama Solid/ColorStitch, para no mutar surface_fill.surface.
                            Surface _pb_surf_for_fill = surface_fill.surface;
                            if (_pb_overrides_bridge) _pb_surf_for_fill.bridge_angle = -1.0;
                            // NEOTKO_PATHBLEND_TAG — s231: idéntico al de la rampa de arriba. Este
                            // camino legacy no escala aquí, pero apply_path (GCode.cpp) reparte el
                            // grosor de rampa/tapa PATH A PATH exactamente igual, así que con las
                            // líneas conectadas sale el mismo degradado plano. Copia local de los
                            // params: `params` lo siguen usando otras ramas más abajo y no debe
                            // salir mutado de aquí.
                            FillParams _pb_legacy_params = params;
                            _pb_legacy_params.anchor_length     = 0.f;
                            _pb_legacy_params.anchor_length_max = 0.f;
                            f->fill_surface_extrusion(&_pb_surf_for_fill, _pb_legacy_params, pb_src.entities);
                            if (pb_src.entities.empty()) continue;

                            auto _clone_into = [](const ExtrusionEntityCollection& s,
                                                  ExtrusionEntityCollection& d) {
                                for (const ExtrusionEntity* e : s.entities)
                                    if (e) d.entities.push_back(e->clone());
                            };

                            // Scheduling Z: ramp/cap as two co-planar buckets just
                            // below nominal (mirror the ColorStitch 1 µm bucket step).
                            // apply_path sets the REAL extrusion Z (ramp variable, cap
                            // nominal); print_z here is only the LayerTools key + the
                            // ramp-before-cap ordering.
                            const double pb_band_top = this->bottom_z() + this->height - 2.0 * EPSILON;
                            const float  pb_height   = float(this->height);
                            const int    pb_npasses  = (pb.tool_top >= 0 && pb.num_passes >= 2) ? 2 : 1;

                            for (int pp = 0; pp < pb_npasses; ++pp) {
                                const int pb_tool = (pp == 0) ? pb.tool_bottom : pb.tool_top;
                                if (pb_tool < 0) continue;
                                MultiPassSubLayer sub;
                                // NEOTKO_MPSCHEDULER_TAG s282b — isla = slot pintado. Sin esto, con
                                // Assemble las 5 letras caen en UNA cadena y el scheduler no tiene
                                // más salida legal que alternar herramienta en cada sublayer.
                                sub.island_key = _fp_slot_tag;
                                sub.print_z        = (pp == 0) ? (pb_band_top - 1e-3) : pb_band_top;
                                sub.height         = pb_height;
                                sub.pass_idx       = global_pass++;
                                sub.role           = _sub_role;
                                sub.effect         = SurfacePassKind::PathBlend;
                                sub.tool_id        = pb_tool;
                                sub.speed_pct      = 100;
                                sub.pathblend_pass = pp;     // 0 = ramp, 1 = cap
                                sub.pathblend_blob = _blob;  // decoded back into pb at dispatch
                                // NEOTKO_VNOZZLE_TAG — a pass whose tool lays another line is filled
                                // again with it (same surface, same unconnected lines). Off => as before.
                                const Flow _pp_flow = neotko_vnozzle_pass_flow(this->object()->print()->config(), params.flow,
                                    params.extrusion_role == erTopSolidInfill ? frTopSolidInfill : frSolidInfill, size_t(pb_tool));
                                if (_pp_flow.width() != params.flow.width() || _pp_flow.nozzle_diameter() != params.flow.nozzle_diameter()) {
                                    FillParams _pp_params = _pb_legacy_params;
                                    _pp_params.flow       = _pp_flow;
                                    const auto _sp_keep   = f->spacing;
                                    f->spacing            = _pp_flow.spacing();
                                    f->fill_surface_extrusion(&_pb_surf_for_fill, _pp_params, sub.fills.entities);
                                    f->spacing            = _sp_keep;
                                } else if (pp == pb_npasses - 1)
                                    sub.fills = std::move(pb_src);   // last takes ownership
                                else
                                    _clone_into(pb_src, sub.fills);
                                sublayer_slot.push_back(std::move(sub));
                            }
                            // NEOTKO_MULTIPASS_TAG — Perimeter Override (legacy PB path):
                            // attach the suppressed perimeter to the last pass pushed
                            // (cap for Full, ramp for Half). Mirrors the staircase block.
                            {
                                const bool _pb_perim = _mp_painter_mode
                                    ? mp_stack.perimeter_override
                                    : mp_cfg.multipass_perimeter_override.value;
                                if (_pb_perim && i == n - 1 && !sublayer_slot.empty()
                                    && sublayer_slot.back().effect == SurfacePassKind::PathBlend) {
                                    MultiPassSubLayer& _anchor = sublayer_slot.back();
                                    neotko_mp_take_walls(*this, _anchor.tool_id, _anchor.perimeters, true, 1.0, k_mp);
                                }
                            }
                            NEOTKO_LOG(MULTIPASS, "  SANDWICH PathBlend z=" << pb_band_top
                                << " mode=" << (pb_npasses == 2 ? "full" : "half")
                                << " tools=[T" << pb.tool_bottom
                                << (pb_npasses == 2 ? ",T" + std::to_string(pb.tool_top) : "")
                                << "] pass_idx=" << (global_pass - pb_npasses)
                                << ".." << (global_pass - 1)
                                << " slot_tag=" << _fp_slot_tag);
                            // NEOTKO_SANDWICH_DEBUG — per-sublayer trace (s79j+): one line per
                            // pushed sublayer so we can see EXACTLY what landed in the queue
                            // before the coalescer. Greppable: "EMIT_SUB".
                            for (int _pp = 0; _pp < pb_npasses; ++_pp) {
                                const MultiPassSubLayer& _ss = sublayer_slot[sublayer_slot.size() - pb_npasses + _pp];
                                NEOTKO_LOG(MULTIPASS, "  EMIT_SUB layer=" << f->layer_id
                                    << " z=" << _ss.print_z
                                    << " tool=T" << _ss.tool_id
                                    << " pass=" << _ss.pass_idx
                                    << " role=" << (int)_ss.role
                                    << " effect=PB pb_pass=" << _ss.pathblend_pass
                                    << " slot_tag=" << _fp_slot_tag
                                    << " fills=" << _ss.fills.entities.size());
                            }
                            continue;
                        }

                        const bool is_cm   = (kind == SurfacePassKind::ColorStitch);
                        const bool is_none = (kind == SurfacePassKind::None);
                        // None prints with the object's natural surface tool.
                        const int  solid_tool = is_none ? natural_tool : pass.solid_tool;
                        // Disabled Solid pass (tool<0): skip generation — its ratio
                        // still counts in the cumulative Z sum (byte-equivalent to
                        // a classic MultiPass run with a disabled middle pass).
                        if (!is_cm && solid_tool < 0) continue;

                        // NEOTKO_BOTTOM_TAG — Fase 1 §5.3: OFF clamp must fill the FULL
                        // layer height. When a >1-pass profile is clamped to a single
                        // bottom pass (n==1, !supported), the surviving pass keeps its
                        // authored ratio (<1 for a gradient) → it would print only a
                        // fraction of the layer, leaving a void above. Force ratio=1.0 so
                        // the single OFF pass is full height. No-op for native 1-pass
                        // profiles (their ratio is already 1.0) → byte-identical.
                        // s230 — con el clamp retirado (_bottom_supported == _is_bottom_overlay)
                        // esta condición es SIEMPRE falsa: toda zona bottom usa el ratio autorado
                        // de cada pasada, igual que top/penu. Se deja la expresión en vez de
                        // simplificarla a `pass.ratio` para que el forzado a 1.0 siga localizado
                        // si algún día vuelve a hacer falta (p.ej. un clamp condicionado a
                        // thick_bridges).
                        // ⚠️ s276 — esa expresión YA NO VIVE AQUÍ: se mudó al lambda `_raw_ratio`
                        // de la pre-pasada de colapso, arriba, que es ahora el único sitio que lee
                        // `pass.ratio` en crudo. Si hay que resucitar el clamp, es allí.
                        // NEOTKO_MULTIPASS_MINLAYER_TAG — s276: el ratio EFECTIVO lo decide la
                        // pre-pasada de arriba (colapso de receta + renormalización). Para una
                        // pila sana es exactamente el ratio autorado → byte-idéntico. El forzado
                        // a 1.0 del overlay bottom viaja ya dentro de _eff_ratio.
                        const double ratio = _eff_ratio[i];
                        // Banda descartada por el colapso: su altura ya se repartió entre las
                        // supervivientes, así que saltarla NO deja hueco.
                        if (ratio <= 0.0) continue;
                        // NEOTKO_MULTIPASS_MINLAYER_TAG

                        // NEOTKO_SANDWICH_TAG_START — per-lámina ColorStitch gradient.
                        // Each ColorStitch pass may carry its own gradient config in
                        // pass.colorstitch.kv (interlayer_colormix_* keys, same names
                        // as the region config). When present we apply it over a
                        // COPY of the region config so two ColorStitch láminas in the
                        // same zone can differ. Empty kv → fall back to the shared
                        // region config (byte-equivalent to the old behaviour).
                        // The override only affects this band's bucketing/angle;
                        // the buckets it yields become sub.tool_id, which is the
                        // single source ToolOrdering/NeoTower read → wipe-tower
                        // stays in sync with zero extra plumbing.
                        PrintRegionConfig          cm_cfg_override;
                        const PrintRegionConfig*   cm_eff = &mp_cfg;
                        if (is_cm && pass.colorstitch.present && !pass.colorstitch.kv.empty()) {
                            cm_cfg_override = mp_cfg;  // copy the region config
                            int _ok = 0, _skip = 0;
                            for (const auto& _kvp : pass.colorstitch.kv) {
                                try {
                                    cm_cfg_override.set_deserialize_strict(_kvp.first, _kvp.second);
                                    ++_ok;
                                } catch (const std::exception& _e) {
                                    ++_skip;
                                    NEOTKO_LOG(MULTIPASS, "  CM_OVERRIDE_SKIP band" << i
                                        << " key=" << _kvp.first << " val=" << _kvp.second
                                        << " err=" << _e.what());
                                }
                            }
                            // A ColorStitch pass is enabled by definition (it sits in
                            // the stack as ColorStitch); ensure assign_and_group_tools
                            // doesn't early-return on a stale legacy enable flag.
                            cm_cfg_override.interlayer_colormix_enabled.value = true;
                            cm_eff = &cm_cfg_override;
                            NEOTKO_LOG(MULTIPASS, "  CM_OVERRIDE band" << i
                                << " role=" << (int)_sub_role
                                << " applied=" << _ok << " skipped=" << _skip);
                        }
                        // NEOTKO_SANDWICH_TAG_END

                        // Fill angle. ColorStitch needs a consistent direction (its
                        // dither runs perpendicular to the lines, MonotonicLine);
                        // Solid alternates perpendicular per pass for bonding.
                        // NEOTKO_BOTTOM_TAG — Fase 1 §5.4: set true below when an authored
                        // angle is in effect. A painted bottom is a BRIDGE surface, and
                        // _infill_direction() (FillBase.cpp) forces surface->bridge_angle
                        // over f->angle for bridges — so without clearing it at the fill
                        // call no authored angle (solid OR colorstitch) ever took effect.
                        bool _angle_overrides_bridge = false;
                        // NEOTKO_BOTTOM_TAG — §7: the OFF "safe" angle suppression is meant
                        // for REAL bridges (erBridgeInfill, over air) — there OFF keeps Orca's
                        // planned bridge angle. The bed / fully-supported bottom (erBottomSurface,
                        // cat.1) is NOT a bridge, so its authored angle must apply regardless of
                        // the supported-control switch — else the painted ColorStitch/Solid angle
                        // silently does nothing on the bed bottom.
                        // s230 — la distinción bridge/no-bridge dejó de hacer falta AQUÍ: el
                        // ángulo autorado se honra en las tres zonas y también sobre un puente,
                        // así que `_bottom_is_bridge` se quedó sin usar y se retiró. El rol sigue
                        // decidiendo el número de pasadas (ver el clamp arriba) y el flow/speed/fan.
                        if (is_cm) {
                            // NEOTKO_BOTTOM_TAG — Fase 1 §5.4 (s152 OVERLAY): the Bottom zone is
                            // authored with penu=false (draw_zone_editor .../*penu=*/false), so a
                            // painted bottom carries the TOP key family (interlayer_colormix_angle),
                            // NOT the penu key. Read the matching key for bottom too, else the
                            // painted angle never reaches the slice (bug: bottom stuck at the bridge
                            // angle, unchanged even ON). Top/penu key selection is unchanged.
                            const bool _bottom_cm = _is_bottom_overlay;
                            const int cm_angle = (_sub_role == erTopSolidInfill || _bottom_cm)
                                ? cm_eff->interlayer_colormix_angle.value
                                : cm_eff->interlayer_colormix_penu_angle.value;
                            // OFF (safe / non-supported bottom) ALWAYS uses Orca's base (bridge)
                            // angle, ignoring the authored cm_angle. ON (supported overlay, user's
                            // own risk) and top/penu honor it. Byte-identical for top/penu
                            // (_is_bottom_overlay=0 → _respect_cm_angle=1, same as before).
                            // s230 — el ángulo autorado se honra SIEMPRE, también en un puente
                            // real. Cambiar el ángulo altera solo la DIRECCIÓN de las líneas; el
                            // flow / velocidad / fan de puente los sigue mandando el rol
                            // erBridgeInfill, que no se toca. La supresión anterior era política,
                            // no física (la maquinaria _angle_overrides_bridge ya existía y
                            // funcionaba — solo estaba apagada para bridges).
                            // ⚠️ Riesgo asumido y avisado en el UI: Orca planea el ángulo del
                            // puente para cruzar PERPENDICULAR a los anclajes; girarlo puede
                            // dejar líneas sin apoyo en los extremos. Decisión del usuario.
                            const bool _use_cm_angle = cm_angle >= 0;
                            f->angle = _use_cm_angle
                                ? Geometry::deg2rad(static_cast<float>(cm_angle))
                                : base_angle;
                            // NEOTKO_COLORSTITCH_TAG — a FIXED ColorStitch angle is ABSOLUTE: lock
                            // out the per-layer _layer_angle alternation (idx&1?90:0) that solid
                            // infill adds, so every layer keeps the painted angle = matches the 3D
                            // weave. Auto (-1) keeps the natural per-layer rotation (good finish).
                            if (_use_cm_angle) f->is_using_template_angle = true;
                            _angle_overrides_bridge = _use_cm_angle;
                            // NEOTKO_COLORSTITCH_TAG (debug) — angle resolution trace. If cm_angle=-1
                            // here, the painted pass kv did NOT carry interlayer_colormix_angle →
                            // falls to the alternating base_angle (the "slice doesn't match" bug).
                            NEOTKO_LOG(COLORSTITCH, "ANGLE_MP layer=" << f->layer_id
                                << " role=" << (int)_sub_role
                                << " painter=" << (int)_mp_painter_mode
                                << " cm_eff_override=" << (int)(cm_eff == &cm_cfg_override)
                                << " cm_angle=" << cm_angle
                                << " base_deg=" << (int)Geometry::rad2deg(base_angle)
                                << " final_deg=" << (int)Geometry::rad2deg(f->angle));
                        } else {
                            // NEOTKO_BOTTOM_TAG — Fase 1 §5.4 (s152 OVERLAY): angle policy.
                            // OFF (safe / non-supported bottom) ALWAYS respects Orca's base
                            // angle (the bridge direction it planned) — an authored pass.angle
                            // is ignored, so the OFF clamp prints exactly like vanilla Orca.
                            // ON (supported overlay, user's own risk) and top/penu honor the
                            // authored pass.angle (>=0); -1 keeps the default base_angle
                            // alternation. Byte-identical for top/penu (_is_bottom_overlay=0).
                            // s230 — igual que la rama ColorStitch de arriba: el ángulo autorado
                            // se honra siempre, también sobre un puente. Ver comentario allí.
                            const bool _use_pass_angle = pass.angle >= 0;
                            f->angle = _use_pass_angle
                                ? Geometry::deg2rad(static_cast<float>(pass.angle))
                                : base_angle + float(i % 2) * float(M_PI / 2);
                            _angle_overrides_bridge = _use_pass_angle;
                        }

                        ExtrusionEntityCollection temp;
                        // NEOTKO_BOTTOM_TAG — Fase 1 §5.4: a painted bottom is a bridge surface,
                        // so _infill_direction() (FillBase.cpp) overrides f->angle with
                        // surface->bridge_angle. When an authored angle is in effect, fill from a
                        // COPY with bridge_angle cleared so f->angle wins (DIRECTION only — the
                        // role-driven bridge flow/speed/fan are untouched). No-op for top/penu and
                        // OFF bottom (non-bridge or _angle_overrides_bridge=0) → byte-identical.
                        Surface _surf_for_fill = surface_fill.surface;
                        if (_angle_overrides_bridge) _surf_for_fill.bridge_angle = -1.0;
                        // NEOTKO_VNOZZLE_TAG — a pass is laid by ITS tool: line width and pitch of that
                        // tool (neotko_vnozzle_pass_flow). _fill_band fills this band with tool `tool`'s
                        // line and applies the stadium correction to the band height. A ColorStitch
                        // lámina is split between tools only after it is filled: it is filled for the
                        // object's own tool here and rebuilt per tool below. Off => `params` as is.
                        const PrintConfig& _pc        = this->object()->print()->config();
                        const FlowRole     _pass_role = params.extrusion_role == erTopSolidInfill ? frTopSolidInfill :
                                                        params.extrusion_role == erInternalInfill ? frInfill : frSolidInfill;
                        auto _pass_flow = [&](int tool) {
                            return tool < 0 ? params.flow : neotko_vnozzle_pass_flow(_pc, params.flow, _pass_role, size_t(tool));
                        };
                        auto _fill_band = [&](int tool, ExtrusionEntityCollection& out) {
                            FillParams _fp         = params;
                            const auto _sp_keep    = f->spacing;
                            const Flow _fl         = _pass_flow(tool);
                            const bool _retargeted = _fl.width() != params.flow.width() || _fl.nozzle_diameter() != params.flow.nozzle_diameter();
                            if (_retargeted) {
                                _fp.flow   = _fl;
                                f->spacing = _fl.spacing();
                            }
                            f->fill_surface_extrusion(&_surf_for_fill, _fp, out.entities);
                            if (_retargeted)
                                f->spacing = _sp_keep;
                            // Beer-Lambert stadium correction to the sublayer height.
                            for (auto* e : out.entities) {
                                auto* coll = dynamic_cast<ExtrusionEntityCollection*>(e);
                                if (!coll) continue;
                                for (auto* ee : coll->entities) {
                                    if (auto* path = dynamic_cast<ExtrusionPath*>(ee)) {
                                        const double W      = path->width;
                                        const double H      = path->height;
                                        const double H_sub  = H * ratio;
                                        const double A_orig = H     * (W - k_mp * H);
                                        const double A_sub  = H_sub * (W - k_mp * H_sub);
                                        if (A_orig > 1e-9 && W > H + 1e-6)
                                            path->mm3_per_mm = float(path->mm3_per_mm * (A_sub / A_orig));
                                        else
                                            path->mm3_per_mm = float(path->mm3_per_mm * ratio);
                                        path->height = float(H_sub);
                                    }
                                }
                            }
                        };
                        const int _fill_tool = is_cm ? natural_tool : solid_tool;
                        _fill_band(_fill_tool, temp);

                        // Z: the band top — where the nozzle prints a band of
                        // height ratio*H whose bottom is the cumulative Z below.
                        double cumsum = 0.0;
                        // NEOTKO_MULTIPASS_MINLAYER_TAG — s276: sobre los ratios EFECTIVOS. Una
                        // banda descartada aporta 0 y su altura ya está repartida entre las
                        // supervivientes, así que la Z de banda sigue saliendo continua.
                        for (int pi = 0; pi <= i; ++pi) cumsum += _eff_ratio[pi];
                        // "Última banda" = la última que SOBREVIVE, no la última autorada: si la
                        // de arriba se cayó en el colapso, el bypass anti-redondeo de abajo tiene
                        // que aplicarse a la que ahora cierra la capa.
                        const bool   is_last_band = (i == _last_eff);
                        // Float rounding in ratios (e.g. 0.396+0.417+0.188=1.001) makes
                        // cumsum slightly >1 → bottom_z + cumsum*h - 2ε = nominal_z exactly.
                        // Fix: last band always uses nominal_z-2ε directly, bypassing cumsum.
                        const double band_top_z = is_last_band
                            ? (this->bottom_z() + this->height - 2.0 * EPSILON)
                            : (this->bottom_z() + cumsum * this->height);
                        const float  band_height = float(this->height * ratio);

                        if (is_cm) {
                            // NEOTKO_SANDWICH_TAG — ColorStitch lámina: encode the tools,
                            // decode into per-tool buckets, and emit ONE single-tool
                            // sublayer per bucket. Each bucket is shaped exactly like
                            // a MultiPass pass → NeoTower / ToolOrdering / the GCode
                            // handler schedule them with zero changes (their pass-chain
                            // + cross-product machinery already plans the toolchanges).
                            // s348 — pieza de sticker: el degradado se ajusta al área COMPLETA de
                            // su (sticker, color), no a este trozo.
                            const Polygons* _fit_ext = nullptr;
                            if (_fp_sticker_idx >= 0) {
                                auto _it = _stk_full_area.find({ _fp_sticker_idx, _fp_sticker_c });
                                if (_it != _stk_full_area.end()) _fit_ext = &_it->second;
                            }
                            FieldFitExtentScope _fit_scope(_fit_ext);
                            // s349 — y si ese color es un degradado del SVG, la rampa es la SUYA.
                            const FieldGradient* _svg_grad = nullptr;
                            if (_fp_sticker_idx >= 0) {
                                auto _git = _stk_grad.find({ _fp_sticker_idx, _fp_sticker_c });
                                if (_git != _stk_grad.end()) _svg_grad = &_git->second;
                            }
                            FieldGradientScope _grad_scope(_svg_grad);
                            // Split a filled lámina between the recipe's tools (encoded in the paths).
                            auto _cm_split = [&](ExtrusionEntityCollection& lamina) {
                                last_tool_order_tls().clear();   // s354
                                ColorStitch::assign_and_group_tools(
                                    lamina, *cm_eff, _sub_role, int(f->layer_id),
                                    /*allow_top=*/true, /*allow_penu=*/true,
                                    // NEOTKO_SANDWICH_TAG s119 — ROOT FIX for "painted penu
                                    // colorstitch doesn't slice unless the SandwichDialog penu
                                    // 'Enabled' is checked". This FASE2 call omitted
                                    // print_object + Z, so assign_and_group_tools could NOT
                                    // detect PAINTER MODE and fell into PRESET mode, where
                                    // should_process_role(Penultimate, surface) gates on the
                                    // preset's interlayer_colormix_surface — which the penu
                                    // 'Enabled' checkbox writes (top-only when disabled) →
                                    // penu skipped → 1 bucket (no mix). Passing these (as the
                                    // LayerRegion call site already does) enables painter
                                    // mode → the painted profile drives the penu, ignoring
                                    // the legacy preset surface gate.
                                    /*mgr=*/nullptr, /*num_physical=*/0,
                                    this->object(), this->print_z, this->height,
                                    // NEOTKO_COLORSTITCH_TAG — cm_eff ya lleva el override
                                    // per-pase (cuando se construyó cm_cfg_override); avisa a
                                    // assign_and_group_tools para que NO lo pise con el payload
                                    // colapsado del profile (tools del último pase del rol).
                                    /*config_has_pass_override=*/(cm_eff == &cm_cfg_override));
                            };
                            _cm_split(temp);
                            // s348 — las líneas que ColorStitch NO pudo repartir (pieza con todas
                            // las líneas < min_len, o < 2 líneas: RAW_LINES collected=0) quedan sin
                            // codificar. Antes caían al extrusor NATURAL del objeto ⇒ en un sticker
                            // o zona pintada con ColorStitch, los trozos pequeños salían del color
                            // del objeto ("partes que no salen"; con Plano no pasa porque cada
                            // pasada lleva su extrusor). Ahora caen al tool A de ESTA receta, igual
                            // que DITHER_MIN_LINES_FALLBACK hace con las de pocas líneas.
                            const int _cm_fallback_tool = std::clamp(
                                (_sub_role == erPenultimateInfill)
                                    ? cm_eff->interlayer_colormix_penu_tool_a.value
                                    : cm_eff->interlayer_colormix_tool_a.value, 0, 3);
                            auto buckets =
                                ColorStitch::eec_to_tool_buckets(temp, _cm_fallback_tool);
                            // NEOTKO_VNOZZLE_TAG — a bucket whose tool lays another line than the one the
                            // lámina was filled with (another nozzle, or another %) is rebuilt: the lámina
                            // is filled again with that tool's line, split again, and that tool's lines
                            // replace the first ones (stickers / painted zones on a different nozzle).
                            // Off, or every tool lays the same line => nothing happens.
                            if (_pc.neotko_vnozzle_enabled.value) {
                                const float            _w0     = _pass_flow(_fill_tool).width();
                                const std::vector<int> _order0 = last_tool_order_tls();
                                for (auto& _bk : buckets) {
                                    if (std::abs(_pass_flow(_bk.first).width() - _w0) < 1e-4f) continue;
                                    ExtrusionEntityCollection _again;
                                    _fill_band(_bk.first, _again);
                                    _cm_split(_again);
                                    ExtrusionEntityCollection _mine;
                                    for (auto& _rb : ColorStitch::eec_to_tool_buckets(_again, _cm_fallback_tool))
                                        if (_rb.first == _bk.first) _mine = std::move(_rb.second);
                                    _bk.second = std::move(_mine);
                                }
                                // A tool left with no lines after its rebuild prints nothing: no empty pass
                                // (it would still cost a tool change).
                                buckets.erase(std::remove_if(buckets.begin(), buckets.end(),
                                                             [](const auto& b) { return b.second.entities.empty(); }),
                                              buckets.end());
                                last_tool_order_tls() = _order0;   // the pass order below reads it
                            }
                            // NEOTKO_COLORSTITCH_TAG s354 — orden de pasadas DETERMINISTA.
                            // eec_to_tool_buckets devuelve los buckets por primera aparición
                            // espacial: qué color iba primero dependía de qué línea caía antes en
                            // cada isla. Con islas gemelas en el mismo Z una empezaba en T0 y otra
                            // en T2 ⇒ el coalescer (clave con tool_id) no las fundía y salía
                            // T0,T2,T2,T0 (COLOR-02). Ahora manda la secuencia de la receta: su
                            // primer color es la primera pasada. Lo que no esté en ella (fallback)
                            // va detrás, por id.
                            {
                                const std::vector<int> _order = last_tool_order_tls();
                                auto _rank = [&_order](int t) {
                                    const auto it = std::find(_order.begin(), _order.end(), t);
                                    return it == _order.end() ? int(_order.size()) + t
                                                              : int(it - _order.begin());
                                };
                                std::stable_sort(buckets.begin(), buckets.end(),
                                    [&_rank](const auto& a, const auto& b) {
                                        return _rank(a.first) < _rank(b.first);
                                    });
                                if (NeoDebug::enabled(NeoDebug::MULTIPASS)) {
                                    std::ostringstream _o;
                                    _o << "  CM_PASS_ORDER layer=" << f->layer_id << " recipe=[";
                                    for (size_t _q = 0; _q < _order.size(); ++_q) _o << (_q ? "," : "") << "T" << _order[_q];
                                    _o << "] passes=[";
                                    for (size_t _q = 0; _q < buckets.size(); ++_q) _o << (_q ? "," : "") << "T" << buckets[_q].first;
                                    _o << "]";
                                    NeoDebug::write(NeoDebug::MULTIPASS, _o.str());
                                }
                            }
                            const int NB = (int)buckets.size();
                            // Buckets are co-planar (one lámina). Step print_z by 1 µm
                            // so each gets a distinct LayerTools entry / z_um key; the
                            // last bucket sits at the band top.
                            constexpr double kBucketZStep = 1e-3; // 1 µm
                            const int _pass0 = global_pass;
                            for (int k = 0; k < NB; ++k) {
                                MultiPassSubLayer sub;
                                // NEOTKO_MPSCHEDULER_TAG s282b — isla = slot pintado. Sin esto, con
                                // Assemble las 5 letras caen en UNA cadena y el scheduler no tiene
                                // más salida legal que alternar herramienta en cada sublayer.
                                sub.island_key = _fp_slot_tag;
                                sub.print_z   = band_top_z
                                    - double(NB - 1 - k) * kBucketZStep;
                                sub.height    = band_height;
                                sub.pass_idx  = global_pass++;
                                sub.role      = _band_role;   // §5.3: i≥1 supported → erSolidInfill
                                sub.effect    = SurfacePassKind::ColorStitch;
                                sub.tool_id   = buckets[k].first;
                                sub.speed_pct = 100;
                                sub.fills     = std::move(buckets[k].second);
                                sublayer_slot.push_back(std::move(sub));
                            }

                            // NEOTKO_MULTIPASS_TAG — Perimeter Override for ColorStitch.
                            // s109 fix: emit the perimeter ONCE at FULL layer height on
                            // the topmost band's last bucket (≈ nominal Z) so the wall
                            // closes the layer. Scaling it to the band height (old bug)
                            // left Penultimate/partial bands short → open perimeter.
                            // Only the colour (the last bucket's tool) is overridden.
                            {
                                const bool _cm_perim = _mp_painter_mode
                                    ? mp_stack.perimeter_override
                                    : mp_cfg.multipass_perimeter_override.value;
                                if (_cm_perim && i == n - 1 && !sublayer_slot.empty()) {
                                    MultiPassSubLayer& _anchor = sublayer_slot.back();
                                    neotko_mp_take_walls(*this, _anchor.tool_id, _anchor.perimeters, false, 1.0, k_mp);
                                    NEOTKO_LOG(MULTIPASS, "  SUBLAYER CM perimeters cloned (full-h): "
                                        << _anchor.perimeters.entities.size()
                                        << " entities → tool T" << _anchor.tool_id << " top band " << i);
                                }
                            }
                            NEOTKO_LOG(MULTIPASS, "  SANDWICH ColorMix band" << i
                                << " z=" << band_top_z << " buckets=" << NB
                                << " pass_idx=" << _pass0 << ".." << (global_pass - 1)
                                << " slot_tag=" << _fp_slot_tag);
                            // NEOTKO_SANDWICH_DEBUG — per-bucket trace (s79j+). Greppable: "EMIT_SUB".
                            for (int _kk = 0; _kk < NB; ++_kk) {
                                const MultiPassSubLayer& _ss = sublayer_slot[sublayer_slot.size() - NB + _kk];
                                NEOTKO_LOG(MULTIPASS, "  EMIT_SUB layer=" << f->layer_id
                                    << " z=" << _ss.print_z
                                    << " tool=T" << _ss.tool_id
                                    << " pass=" << _ss.pass_idx
                                    << " role=" << (int)_ss.role
                                    << " effect=CM bucket=" << _kk << "/" << NB
                                    << " slot_tag=" << _fp_slot_tag
                                    << " fills=" << _ss.fills.entities.size());
                            }
                        } else {
                            // Solid / None — one mono-tool sublayer at the band top.
                            MultiPassSubLayer sub;
                            // NEOTKO_MPSCHEDULER_TAG s282b — isla = slot pintado. Sin esto, con
                            // Assemble las 5 letras caen en UNA cadena y el scheduler no tiene
                            // más salida legal que alternar herramienta en cada sublayer.
                            sub.island_key = _fp_slot_tag;
                            sub.print_z     = band_top_z;
                            sub.height      = band_height;
                            sub.pass_idx    = global_pass++;
                            sub.role        = _band_role;   // §5.3: i≥1 supported → erSolidInfill
                            sub.effect      = SurfacePassKind::Solid;
                            sub.tool_id     = solid_tool;
                            sub.speed_pct   = is_none ? 100 : pass.speed_pct;
                            sub.gcode_start = is_none ? std::string() : pass.gcode_start;
                            sub.gcode_end   = is_none ? std::string() : pass.gcode_end;
                            sub.fills       = std::move(temp);

                            // NEOTKO_MULTIPASS_TAG — Perimeter Override (Solid only).
                            // NEOTKO_PROFILE_TAG — Fase 6b: in painter mode the flag
                            // travels in the resolved stack (mp_stack.perimeter_override),
                            // not the legacy MP payload (no longer populated).
                            const bool _mp_perim = _mp_painter_mode
                                ? mp_stack.perimeter_override
                                : mp_cfg.multipass_perimeter_override.value;
                            if (_mp_perim) {
                                neotko_mp_take_walls(*this, sub.tool_id, sub.perimeters, true, ratio, k_mp);
                                NEOTKO_LOG(MULTIPASS, "  SUBLAYER perimeters cloned: "
                                    << sub.perimeters.entities.size() << " entities for band " << i);
                            }

                            sublayer_slot.push_back(std::move(sub));

                            NEOTKO_LOG(MULTIPASS, "  SUBLAYER band" << i
                                << " kind=" << (int)kind << " print_z=" << band_top_z
                                << " T" << solid_tool
                                << " pass_idx=" << (global_pass - 1)
                                << " slot_tag=" << _fp_slot_tag);
                            // NEOTKO_SANDWICH_DEBUG — per-sublayer trace (s79j+). Greppable: "EMIT_SUB".
                            {
                                const MultiPassSubLayer& _ss = sublayer_slot.back();
                                NEOTKO_LOG(MULTIPASS, "  EMIT_SUB layer=" << f->layer_id
                                    << " z=" << _ss.print_z
                                    << " tool=T" << _ss.tool_id
                                    << " pass=" << _ss.pass_idx
                                    << " role=" << (int)_ss.role
                                    << " effect=" << (is_none ? "None" : "Solid")
                                    << " slot_tag=" << _fp_slot_tag
                                    << " fills=" << _ss.fills.entities.size()
                                    << " perims=" << _ss.perimeters.entities.size());
                            }
                        }
                    }
                    // NEOTKO_SANDWICH_TAG_END

                    f->angle = base_angle;

                    // NEOTKO_BOTTOM_TAG — Fase 1 (§4.3) probe: sublayers produced by a
                    // bottom surface in this FASE-2 pass (delta vs before the block).
                    if (_bottom_trace) {
                        const size_t _after =
                            this->object()->multipass_sublayers()[this->id()].size();
                        // NEOTKO_BOTTOM_TAG — Fase 1: evidence of the BRIDGE treatment the
                        // painted bottom inherits because §4.3 (premature) reused
                        // erBridgeInfill instead of a dedicated bottom role (§4.1 skipped).
                        // role=10/bridge=1 → bridge_speed (GCode.cpp:8691) + overhang/bridge
                        // fan (CoolingBuffer.cpp:981) + bridge_acceleration + density~80/flow0.8.
                        NEOTKO_LOG(BOTTOM, "BOTTOM_EMIT z=" << this->print_z
                            << " role=" << (int)surface_fill.params.extrusion_role
                            << " bridge=" << surface_fill.params.bridge
                            << " density=" << surface_fill.params.density
                            << " → INHERITS bridge speed/fan/accel/flow (role-driven)"
                            << " is_mp_fill=1 sublayers_added=" << (_after - _bottom_subs_before));
                        // NEOTKO_BOTTOM_TAG — Fase 1 §5.1 (s152 OVERLAY model): per-pass dump.
                        // Read-only instrumentation, NO behavior change. Validates the future
                        // per-pass treatment policy (§4): pass 0 must keep BASE treatment
                        // (bridge stays bridge), passes ≥1 are controllable. base_is_bridge
                        // marks whether the surface Orca handed us is a real bridge (over air);
                        // for those, pass 0 must stay base. Today (gate dormant) this loop runs
                        // 0 times for bottom — its absence in the log confirms §0 dormancy.
                        const auto& _bslot = this->object()->multipass_sublayers()[this->id()];
                        for (size_t _bi = _bottom_subs_before; _bi < _after; ++_bi) {
                            const MultiPassSubLayer& _bsub = _bslot[_bi];
                            const bool _is_pass0 = (_bi == _bottom_subs_before);
                            NEOTKO_LOG(BOTTOM, "BOTTOM_PASS z=" << this->print_z
                                << " pass_idx=" << _bsub.pass_idx
                                << " slot_local=" << (_bi - _bottom_subs_before)
                                << " is_pass0=" << (_is_pass0 ? "1" : "0")
                                << " base_role=" << (int)surface_fill.params.extrusion_role
                                << " sub_role=" << (int)_bsub.role
                                << " base_is_bridge=" << surface_fill.params.bridge
                                << " base_density=" << surface_fill.params.density
                                << " supported_control=" << (_bottom_supported ? "1" : "0")
                                << " n_passes=" << n
                                << " tool_id=" << _bsub.tool_id
                                << " speed_pct=" << _bsub.speed_pct
                                << " height=" << _bsub.height);
                        }
                    }
                } else {
                    // NEOTKO_PATHBLEND_TAG_START — angle override for PathBlend surfaces
                    // If PathBlend is active and pathblend_fill_angle >= 0, use that angle
                    // instead of the top surface fill angle.
                    // NEOTKO_PROFILE_TAG — Fase G: in painter mode, read the
                    // fill_angle from the painted profile's PathBlend payload
                    // (preset's multipass_path_gradient flag is suppressed).
                    if (!surface_fill.params.bridge && !_mp_mm_painted &&
                        (surface_fill.params.extrusion_role == erTopSolidInfill ||
                         surface_fill.params.extrusion_role == erPenultimateInfill)) {
                        if (_mp_painter_mode && _fp_slot_tag != 0) {   // NEOTKO_PROFILE_TAG — Fase 6c v2: natural remainder (tag==0) keeps natural angle
                            const ExtrusionRole _role = surface_fill.params.extrusion_role;
                            const PrintObject* _po = this->object();
                            const int _slot = (_role == erTopSolidInfill)
                                ? ColorStitch::dominant_painted_slot_in_z_range(
                                      _po, this->print_z - this->height, this->print_z)
                                : ColorStitch::dominant_painted_slot_in_z_range(
                                      _po, this->print_z, this->print_z + this->height);
                            if (_slot > 0) {
                                // NEOTKO_XVOL_CLIP_TAG (s212) — owner-aware so the angle
                                // tracks the SAME recipe the STACK_OVERRIDE emitted.
                                const int _slot_owner = _fp_slot_owner.count(_slot) ? _fp_slot_owner.at(_slot) : -1;
                                const int _pid = ColorStitch::profile_id_for_slot_in_volume(_po, _slot, _slot_owner);
                                const auto* _p = Slic3r::SurfaceEffectProfileManager::get().find(_pid);
                                if (_p && _p->pathblend.present) {
                                    const PathBlendPassConfig pb_ang =
                                        ColorStitch::pathblend_from_profile_payload(_p->pathblend);
                                    if (pb_ang.enabled && pb_ang.fill_angle >= 0)
                                        f->angle = Geometry::deg2rad(static_cast<float>(pb_ang.fill_angle));
                                }
                            }
                        } else if (layerm->region().config().multipass_path_gradient.value) {
                            const PathBlendPassConfig pb_ang =
                                PathBlendPassConfig::from_region_config(
                                    layerm->region().config(),
                                    surface_fill.params.extrusion_role);
                            if (ColorStitch::should_process_role(
                                    surface_fill.params.extrusion_role, pb_ang.surface) &&
                                pb_ang.fill_angle >= 0) {
                                f->angle = Geometry::deg2rad(static_cast<float>(pb_ang.fill_angle));
                            }
                        }
                    }
                    // NEOTKO_PATHBLEND_TAG_END
                    // NEOTKO_COLORSTITCH_TAG_START — angle override for ColorStitch surfaces
                    // When interlayer_colormix_angle (Top) or interlayer_colormix_penu_angle
                    // (Penultimate) is >= 0 AND ColorStitch is active for this layer/role,
                    // override f->angle completely — bypassing solid_infill_direction and
                    // solid_infill_rotate_template on these layers only.
                    if (!surface_fill.params.bridge && !_mp_mm_painted &&
                        (surface_fill.params.extrusion_role == erTopSolidInfill ||
                         surface_fill.params.extrusion_role == erPenultimateInfill)) {
                        const auto& _cm_cfg_angle = layerm->region().config();
                        const bool  _angle_is_penu = (surface_fill.params.extrusion_role == erPenultimateInfill);
                        bool _cm_angle_active  = false;
                        int  _painter_slot     = 0;   // >0 → painter mode resolved a painted slot here
                        int  _sticker_angle_pid = 0;  // NEOTKO_STICKER_TAG — >0 → resolved via a sticker's profile
                        if (_mp_painter_mode && _fp_sticker_idx >= 0) {
                            // NEOTKO_STICKER_TAG — a sticker occludes whatever slot tag
                            // was underneath (even a "natural" 0), so it must bypass the
                            // `_fp_slot_tag != 0` gate below, not fall through it.
                            const ModelObject* _smo = this->object() ? this->object()->model_object() : nullptr;
                            if (_smo && _fp_sticker_idx < (int)_smo->colorstitch_stickers.size())
                                _sticker_angle_pid = ColorStitch::sticker_profile_for(
                                    _smo->colorstitch_stickers[_fp_sticker_idx], _fp_sticker_c);   // s348
                            _cm_angle_active = (_sticker_angle_pid > 0);
                        } else if (_mp_painter_mode && _fp_slot_tag != 0) {   // NEOTKO_PROFILE_TAG — Fase 6c v2: natural remainder (tag==0) keeps natural angle
                            // Painter mode: active if a painted profile resolves at this layer/role
                            const PrintObject* _po = this->object();
                            _painter_slot = (!_angle_is_penu)
                                ? ColorStitch::dominant_painted_slot_in_z_range(
                                      _po, this->print_z - this->height, this->print_z)
                                : ColorStitch::dominant_painted_slot_in_z_range(
                                      _po, this->print_z, this->print_z + this->height);
                            if (_painter_slot > 0) {
                                // NEOTKO_XVOL_CLIP_TAG (s212) — owner-aware for consistency
                                // with the angle-value resolution below (same recipe).
                                const int _slot_owner = _fp_slot_owner.count(_painter_slot) ? _fp_slot_owner.at(_painter_slot) : -1;
                                const int _pid = ColorStitch::profile_id_for_slot_in_volume(_po, _painter_slot, _slot_owner);
                                _cm_angle_active = (_pid > 0);
                            }
                        } else if (_cm_cfg_angle.interlayer_colormix_enabled.value) {
                            // Preset mode: apply zone + filament filter identical to assign_and_group_tools
                            const int _ff = _cm_cfg_angle.interlayer_colormix_filament_filter.value;
                            const bool _ff_ok = (_ff <= 0) || (_cm_cfg_angle.solid_infill_filament.value == _ff);
                            if (_ff_ok) {
                                if (surface_fill.params.extrusion_role == erTopSolidInfill) {
                                    _cm_angle_active = (_cm_cfg_angle.interlayer_colormix_top_zone.value == 0) ||
                                                       (this->upper_layer == nullptr);
                                } else {
                                    _cm_angle_active = (_cm_cfg_angle.interlayer_colormix_penu_zone.value == 0) ||
                                                       (this->upper_layer != nullptr &&
                                                        this->upper_layer->upper_layer == nullptr);
                                }
                            }
                        }
                        if (_cm_angle_active) {
                            // NEOTKO_COLORSTITCH_TAG — in painter mode the fixed angle lives in the
                            // PAINTED profile, not the region preset (which is auto=-1 there); reading
                            // the preset made the angle fall back to the per-layer alternating base_angle.
                            const int _cm_angle = (_sticker_angle_pid > 0)
                                ? ColorStitch::colorstitch_angle_for_profile_id(_sticker_angle_pid, _angle_is_penu)
                                : (_painter_slot > 0)
                                    // NEOTKO_XVOL_CLIP_TAG (s212, bug #4) — resolve the OWNER
                                    // volume's profile (not first-wins), then reuse the shared
                                    // angle reader. Byte-identical for single-volume objects.
                                    ? ColorStitch::colorstitch_angle_for_profile_id(
                                          ColorStitch::profile_id_for_slot_in_volume(this->object(), _painter_slot,
                                              _fp_slot_owner.count(_painter_slot) ? _fp_slot_owner.at(_painter_slot) : -1),
                                          _angle_is_penu)
                                    : (!_angle_is_penu ? _cm_cfg_angle.interlayer_colormix_angle.value
                                                       : _cm_cfg_angle.interlayer_colormix_penu_angle.value);
                            // s349 — pieza de sticker con degradado del SVG: las líneas van
                            // PERPENDICULARES a la rampa (cada línea, un solo color), sea cual sea
                            // el ángulo de la receta. Gira con el sticker.
                            int _cm_angle_eff = _cm_angle;
                            // s349b — SÓLO si la receta de esta pieza es un degradado ColorStitch
                            // (modo 1/2 en alguna pasada): una receta plana o de patrón sobre un
                            // color con degradado conserva su ángulo.
                            bool _rcp_is_grad = false;
                            if (_sticker_angle_pid > 0)
                                if (const auto* _gp = SurfaceEffectProfileManager::get().find(_sticker_angle_pid)) {
                                    const SurfacePassStack _gst = SurfacePassStack::from_json(
                                        _angle_is_penu ? _gp->stack_penu_json : _gp->stack_top_json);
                                    for (const SurfacePass& _p : _gst.passes) {
                                        if (_p.kind != SurfacePassKind::ColorStitch) continue;
                                        for (const char* _k : { "interlayer_colormix_mode", "interlayer_colormix_penu_mode" }) {
                                            auto _it = _p.colorstitch.kv.find(_k);
                                            if (_it != _p.colorstitch.kv.end() && (_it->second == "1" || _it->second == "2"))
                                                _rcp_is_grad = true;
                                        }
                                    }
                                }
                            if (_sticker_angle_pid > 0 && _rcp_is_grad) {
                                auto _git = _stk_grad.find({ _fp_sticker_idx, _fp_sticker_c });
                                if (_git != _stk_grad.end()) {
                                    const FieldGradient& _g = _git->second;
                                    double _deg = std::atan2(_g.p1y - _g.p0y, _g.p1x - _g.p0x) * 180.0 / M_PI + 90.0;
                                    _deg = std::fmod(_deg, 180.0);
                                    if (_deg < 0.0) _deg += 180.0;
                                    _cm_angle_eff = int(std::lround(_deg)) % 180;
                                }
                            }
                            if (_cm_angle_eff >= 0) {
                                f->angle = Geometry::deg2rad(static_cast<float>(_cm_angle_eff));
                                // NEOTKO_COLORSTITCH_TAG — fixed angle is absolute: kill the per-layer
                                // alternation so the slice keeps the painted angle every layer.
                                f->is_using_template_angle = true;
                            }
                        }
                    }
                    // NEOTKO_COLORSTITCH_TAG_END
                    // BBS: make fill
                    // NeotkoLIBRE_DBG s133 — infill coverage probe (env ORCA_DEBUG_INFILL / ORCA_DEBUG_ALL).
                    // Logs, per filled piece, the input region area vs the extrusion entities produced, to
                    // catch "region has area but the fill is empty" (the empty-zone bug). No behaviour change.
                    const bool _dbg_inf = NeoDebug::enabled(NeoDebug::INFILL); // s285: live switch
                    const size_t _dbg_before = m_regions[surface_fill.region_id]->fills.entities.size();
                    f->fill_surface_extrusion(&surface_fill.surface,
                        params,
                        m_regions[surface_fill.region_id]->fills.entities);
                    if (_dbg_inf) {
                        const size_t _added = m_regions[surface_fill.region_id]->fills.entities.size() - _dbg_before;
                        const double _a_mm2 = surface_fill.surface.expolygon.area() * SCALING_FACTOR * SCALING_FACTOR;
                        if (FILE* _lf = fopen(NeoDebug::log_path(NeoDebug::INFILL).c_str(), "a")) {
                            fprintf(_lf, "z=%.3f region=%d type=%d role=%d pattern=%d density=%.0f bridge=%d angle=%.1f area_mm2=%.3f entities=%zu%s\n",
                                this->print_z, (int)surface_fill.region_id, (int)surface_fill.surface.surface_type,
                                (int)surface_fill.params.extrusion_role, (int)surface_fill.params.pattern,
                                (double)surface_fill.params.density, surface_fill.params.bridge ? 1 : 0,
                                surface_fill.params.angle * 57.29578, _a_mm2, _added,
                                (_a_mm2 > 0.05 && _added == 0) ? "  <<< EMPTY-ZONE" : "");
                            fclose(_lf);
                        }
                    }
                    // NEOTKO_ZBUMP_TAG_START — Top Surface Z relief (own module, Feature/ZBump/,
                    // zero shared code with PathBlend above — see docs/WIP/ZBUMP_TOP_SURFACE_PLAN.md
                    // and docs/ATTRIBUTION_TEXTURE_BUMP.md for the unrelated wall/XY feature this is
                    // NOT sharing code with either). Runs only in this non-Sandwich fallback branch,
                    // on genuine top surfaces, behind its own hidden WIP gate.
                    {
                        const bool zbump_wip_gate_open = this->object()->config().neotko_libre_mode.value
                            && NeoDebug::enabled(NeoDebug::ZBUMP);
                        const Feature::ZBump::ZBumpConfig zbump_cfg =
                            Feature::ZBump::resolve_zbump_config(layerm->region().config());
                        const bool zbump_first_layer_ok = (this->id() != 0) || zbump_cfg.first_layer;
                        if (zbump_wip_gate_open && zbump_cfg.enabled && zbump_first_layer_ok
                            && surface_fill.surface.surface_type == stTop) {
                            const Vec3crd& zbump_obj_size = this->object()->size();
                            BoundingBoxf3  zbump_bounds;
                            zbump_bounds.min = Vec3d(-unscale_(zbump_obj_size.x()) / 2.0, -unscale_(zbump_obj_size.y()) / 2.0, 0.0);
                            zbump_bounds.max = Vec3d( unscale_(zbump_obj_size.x()) / 2.0,  unscale_(zbump_obj_size.y()) / 2.0, unscale_(zbump_obj_size.z()));
                            const Feature::ZBump::ZBumpHeightMap& zbump_map =
                                Feature::ZBump::get_or_build_height_map(this->object(), zbump_cfg, zbump_bounds);

                            if (!zbump_map.empty()) {
                                // Isolate just the entities THIS surface_fill's call added above
                                // (from _dbg_before to the end) into a temp collection -- the
                                // region's fills accumulate across every surface_fill of this
                                // layer, so scanning the whole thing would sample the height map
                                // for OTHER top surfaces' paths against THIS surface's edge-ramp
                                // distance/expolygon, which would be wrong. Point-to-point relief
                                // mutates each path in place (no MultiPassSubLayer, nothing moved
                                // or erased) so everything put into zbump_tmp goes back unchanged
                                // in identity, just possibly with zbump_z_offset populated.
                                ExtrusionEntityCollection* zbump_target = &m_regions[surface_fill.region_id]->fills;
                                ExtrusionEntityCollection  zbump_tmp;
                                zbump_tmp.entities.assign(zbump_target->entities.begin() + long(_dbg_before), zbump_target->entities.end());
                                zbump_target->entities.resize(_dbg_before); // ownership moved to zbump_tmp, nothing deleted here

                                const int    zbump_extruder    = std::max(0, layerm->region().config().solid_infill_filament.value - 1);
                                const double zbump_nozzle_mm    = this->object()->print()->config().nozzle_diameter.get_at(zbump_extruder);
                                const double zbump_pass_cap_mm  = Feature::ZBump::compute_pass_cap_mm(zbump_nozzle_mm, double(this->height));

                                Feature::ZBump::apply_zbump_to_top_fill(
                                    surface_fill.surface.expolygon, zbump_tmp, zbump_map, zbump_cfg, zbump_pass_cap_mm);

                                // Reinforcement passes (Pass 2+, only if configured): read the
                                // paths Pass 1 just bumped above and stack more height on top,
                                // scheduled as real MultiPassSubLayers -- see
                                // apply_zbump_reinforcement_passes() for why this needs actual
                                // sublayer scheduling while Pass 1 itself does not.
                                if (zbump_cfg.max_passes > 1) {
                                    int zbump_pass_counter = 0;
                                    std::vector<MultiPassSubLayer>& zbump_sub_slot = this->object()->multipass_sublayers()[this->id()];
                                    Feature::ZBump::apply_zbump_reinforcement_passes(
                                        surface_fill.surface.expolygon, zbump_tmp, this->print_z, zbump_extruder,
                                        surface_fill.params.extrusion_role, zbump_map, zbump_cfg, zbump_pass_cap_mm,
                                        zbump_pass_counter, zbump_sub_slot);
                                }

                                zbump_target->entities.insert(zbump_target->entities.end(),
                                    zbump_tmp.entities.begin(), zbump_tmp.entities.end());
                                zbump_tmp.entities.clear(); // ownership already transferred back, avoid double-delete on scope exit
                            }
                        }
                    }
                    // NEOTKO_ZBUMP_TAG_END
                }
            }
            // NEOTKO_MULTIPASS_TAG_END
		}
    }

    // NEOTKO_PATHBLEND_TAG — Fase 5 s77 migración: the legacy PathBlend FASE2
    // "path duplication" block (clone-per-pass + mm3 tool encoding, decoded by
    // COLORSTITCH_HOOK at GCode time) was DELETED. PathBlend now compiles into
    // ramp(+cap) single-tool sublayers in the FASE 2 band loop above, scheduled
    // exactly like MultiPass/ColorStitch. See the SurfacePassKind::PathBlend branch.


    // NEOTKO_COLORSTITCH_TAG_START — Apply Surface ColorStitch to top/penultimate layers
    // assign_and_group_tools() splits each zig-zag path into individual lines,
    // assigns tools cyclically, and reorders by tool group.
    // allow_top / allow_penu carry the zone filter so each role is gated independently.
    // Returns COLORSTITCH_FLAG_UNSPLITTABLE if monotonic pattern prevents line splitting.
    bool any_unsplittable = false;
    // NEOTKO_PROFILE_TAG — Fase 6c: the legacy real-layer ColorStitch route must NOT
    // run for painter-mode objects. The painter applies ColorStitch through FASE-2
    // sublayers (painted footprint only); the unpainted remainder is now a normal
    // top fill sitting in layerm->fills, and this route's painted_override path
    // would re-dither it — flooding exactly the area 6c masking just protected.
    // Painter objects are fully handled above; skip them here.
    const ModelObject* _cm_mo = (this->object() != nullptr)
        ? this->object()->model_object() : nullptr;
    // NEOTKO_STICKER_TAG — a sticker-only object must ALSO disable this legacy
    // route, else it re-dithers the WHOLE surface with the preset (this object
    // "looks" unpainted to the paint-only check), flooding right over the
    // sticker's FASE-2 masked subalyers — same flooding bug the comment above
    // describes for painted objects.
    const bool _cm_painter_obj = ColorStitch::object_has_any_colorstitch_paint(_cm_mo)
        || ColorStitch::object_has_any_colorstitch_stickers(_cm_mo);
    for (LayerRegion *layerm : m_regions) {
        if (_cm_painter_obj) break;   // painter mode → real-layer route disabled
        if (layerm->fills.entities.empty()) continue;
        const auto& _cm_cfg = layerm->region().config();
        // Filament filter
        const int _ff_cm = _cm_cfg.interlayer_colormix_filament_filter.value;
        if (_ff_cm > 0 && _cm_cfg.solid_infill_filament.value != _ff_cm) continue;
        // Zone filter per role
        const bool _cm_top_ok  = (_cm_cfg.interlayer_colormix_top_zone.value  == 0) || (this->upper_layer == nullptr);
        const bool _cm_penu_ok = (_cm_cfg.interlayer_colormix_penu_zone.value == 0) ||
            (this->upper_layer != nullptr && this->upper_layer->upper_layer == nullptr);
        if (!_cm_top_ok && !_cm_penu_ok) continue;
        // Pass MixedFilamentManager for virtual-digit recipe expansion (use_virtual gate).
        // When OFF, mgr stays null → build_tool_list_from_pattern uses only '1'-'4'.
        const MixedFilamentManager* _cm_mgr = nullptr;
        size_t _cm_num_phys = 0;
        if (_cm_cfg.interlayer_colormix_use_virtual.value) {
            const Print* _print = this->object()->print();
            _cm_mgr      = &_print->mixed_filament_manager();
            _cm_num_phys = _print->config().filament_colour.size();
        }
        int flags = ColorStitch::assign_and_group_tools(
            layerm->fills, _cm_cfg, erNone, (int)this->id(), _cm_top_ok, _cm_penu_ok,
            _cm_mgr, _cm_num_phys,
            // NEOTKO_PROFILE_TAG — Fase D: enable painted-profile lookup.
            this->object(), this->print_z, this->height);
        if (flags & COLORSTITCH_FLAG_UNSPLITTABLE)
            any_unsplittable = true;
    }
    // NEOTKO_COLORSTITCH_TAG_END

    // add thin fill regions
    // Unpacks the collection, creates multiple collections per path.
    // The path type could be ExtrusionPath, ExtrusionLoop or ExtrusionEntityCollection.
    // Why the paths are unpacked?
	for (LayerRegion *layerm : m_regions)
	    for (const ExtrusionEntity *thin_fill : layerm->thin_fills.entities) {
	        ExtrusionEntityCollection &collection = *(new ExtrusionEntityCollection());
	        layerm->fills.entities.push_back(&collection);
	        collection.entities.push_back(thin_fill->clone());
	    }

#ifndef NDEBUG
	for (LayerRegion *layerm : m_regions)
	    for (size_t i = 0; i < layerm->fills.entities.size(); ++ i)
    	    assert(dynamic_cast<ExtrusionEntityCollection*>(layerm->fills.entities[i]) != nullptr);
#endif

    // 22-oct-2026 — Depth recipe (StickerDepth.cpp): mueve parte del relleno sólido de esta capa a subcapas de otra
    // herramienta (sin la extensión no hace nada). Antes del coalescer, que ya sabe de subcapas.
    optional_extra_sublayers(*this);

    // NEOTKO_SANDWICH_TAG_START — coalesce twin islands at the same Z.
    // A single object with two top/penu surfaces at the EXACT same print_z
    // (e.g. the twin steps of a double staircase modeled as ONE object) emits a
    // separate sublayer per island. The per-fill pass counter resets for each
    // island, so the twins end up with an IDENTICAL scheduling key
    // (print_z, pass_idx, tool_id, role, effect, pathblend_pass).
    // collect_layers_to_print() (GCode.cpp) keeps only ONE LayerToPrint per
    // (object, print_z), so the second island silently loses its sandwich
    // (visible as only one of the twin steps getting the effect). Two SEPARATE
    // objects don't hit this — each object has its own slot in that merge.
    // Fix: merge sublayers identical in that key by concatenating their fills/
    // perimeters → the wipe tower sees the same sublayer count as a single
    // island would (no extra toolchanges, no plan divergence).
    // LIMITATION: twins resolving to DIFFERENT tools at the same Z (different
    // per-island config / painter profiles) are NOT merged — that needs
    // per-sublayer unique keys (deferred; see docs/GIZMO_SANDWICH_PAINTER.md).
    if (this->object() != nullptr &&
        this->id() < this->object()->multipass_sublayers().size()) {
        auto& subs = this->object()->multipass_sublayers()[this->id()];
        for (size_t a = 0; a < subs.size(); ++a) {
            for (size_t b = subs.size(); b-- > a + 1; ) {
                // NEOTKO_MPSCHEDULER_TAG s283 — la isla ENTRA en la clave. Sin
                // esto el coalescer funde sublayers de LETRAS distintas que
                // coinciden en (tool, pass_idx, role, effect, pb_pass, z): las
                // rampas T1 de tres letras (76+94+106 sublayers) se soldaban en
                // una sola de 106, y la TAPA de una letra acababa absorbida
                // dentro de un sublayer de RAMPA de otra (medido: cap paths=123
                // → survivor fills=125). Al perder su última posición en la
                // cadena desaparece la única dependencia que obligaba a
                // rampa→tapa, y la tapa se imprimía antes que su propia rampa.
                // island_key==0 = "sin info de isla" → las gemelas sin pintar
                // (el caso original de este coalescer) siguen fundiéndose igual.
                if (subs[a].island_key     == subs[b].island_key     &&
                    subs[a].tool_id        == subs[b].tool_id        &&
                    subs[a].pass_idx       == subs[b].pass_idx       &&
                    subs[a].role           == subs[b].role           &&
                    subs[a].effect         == subs[b].effect         &&
                    subs[a].pathblend_pass == subs[b].pathblend_pass &&
                    std::abs(subs[a].print_z - subs[b].print_z) < EPSILON) {
                    MultiPassSubLayer& A = subs[a];
                    MultiPassSubLayer& B = subs[b];
                    A.fills.entities.insert(A.fills.entities.end(),
                        B.fills.entities.begin(), B.fills.entities.end());
                    B.fills.entities.clear(); // ownership moved to A — no double free
                    A.perimeters.entities.insert(A.perimeters.entities.end(),
                        B.perimeters.entities.begin(), B.perimeters.entities.end());
                    B.perimeters.entities.clear();
                    subs.erase(subs.begin() + b);
                }
            }
        }
        // NEOTKO_SANDWICH_DEBUG — survivors snapshot (s79j+). One line per
        // sublayer that made it past the coalescer, in stored order. Greppable:
        // "POST_COALESCE_SUB". If your "missing letter" sublayer doesn't appear
        // here but did EMIT_SUB upstream, the coalescer ate it. If it appears
        // here but never DISPATCH_SUB downstream, the GCode dispatcher dropped it.
        {
            const auto& _subs_final = this->object()->multipass_sublayers()[this->id()];
            NEOTKO_LOG(MULTIPASS, "POST_COALESCE layer=" << this->id()
                << " print_z=" << this->print_z
                << " survivors=" << _subs_final.size());
            for (size_t _q = 0; _q < _subs_final.size(); ++_q) {
                const MultiPassSubLayer& _ss = _subs_final[_q];
                NEOTKO_LOG(MULTIPASS, "  POST_COALESCE_SUB idx=" << _q
                    << " z=" << _ss.print_z
                    << " island=" << _ss.island_key
                    << " tool=T" << _ss.tool_id
                    << " pass=" << _ss.pass_idx
                    << " role=" << (int)_ss.role
                    << " effect=" << (int)_ss.effect
                    << " pb_pass=" << _ss.pathblend_pass
                    << " fills=" << _ss.fills.entities.size()
                    << " perims=" << _ss.perimeters.entities.size());
            }
        }
    }
    // NEOTKO_SANDWICH_TAG_END

    // NEOTKO_COLORSTITCH_TAG_START
    return any_unsplittable;
    // NEOTKO_COLORSTITCH_TAG_END
}
/**
 * Generate sparse-infill polylines for anchoring/analysis purposes.
 *
 * This produces the geometric polylines of internal sparse infill for the current
 * layer (using the same infill pattern, angle, rotation template, and spacing that
 * normal slicing would use), but it does not create extrusion entities.
 *
 * The returned polylines are consumed by internal-bridge detection on the next
 * layer to derive anchor lines and compute the bridge direction over sparse infill.
 *
 * Notes:
 * - Only `stInternal` surfaces are considered.
 * - Rotation templates (e.g. `sparse_infill_rotate_template`) are applied so the
 *   anchors reflect the actual infill orientation.
 * - For lightning/adaptive patterns, the respective generators are wired so their
 *   polylines match the final infill layout.
 */
Polylines Layer::generate_sparse_infill_polylines_for_anchoring(FillAdaptive::Octree* adaptive_fill_octree, FillAdaptive::Octree* support_fill_octree,  FillLightning::Generator* lightning_generator) const
{
    LockRegionParam skin_inner_param;
    std::vector<SurfaceFill> surface_fills = group_fills(*this, skin_inner_param);
	const Slic3r::BoundingBox bbox = this->object()->bounding_box();
	const auto                resolution = this->object()->print()->config().resolution.value;

    Polylines sparse_infill_polylines{};

    for (SurfaceFill &surface_fill : surface_fills) {
		if (surface_fill.surface.surface_type != stInternal) {
			continue;
		}

        switch (surface_fill.params.pattern) {
        case ipCount: continue; break;
        case ipSupportBase: continue; break;
        case ipConcentricInternal: continue; break;
        case ipLightning:
		case ipAdaptiveCubic:
        case ipSupportCubic:
        case ipRectilinear:
        case ipMonotonic:
        case ipMonotonicLine:
        case ipAlignedRectilinear:
        case ipGrid:
        case ipLateralLattice:
        case ipTriangles:
        case ipStars:
        case ipCubic:
        case ipLine:
        case ipConcentric:
        case ipHoneycomb:
        case ipLateralHoneycomb:
        case ip3DHoneycomb:
        case ipGyroid:
        case ipTpmsD:
        case ipTpmsFK:
        case ipHilbertCurve:
        case ipArchimedeanChords:
        case ipOctagramSpiral:
        case ipZigZag:
        case ipCrossZag:
		case ipLockedZag: break;
        }

        // Create the filler object.
        std::unique_ptr<Fill> f = std::unique_ptr<Fill>(Fill::new_from_type(surface_fill.params.pattern));
        f->set_bounding_box(bbox);
        f->layer_id = this->id() - this->object()->get_layer(0)->id(); // We need to subtract raft layers.
        f->z        = this->print_z;
        f->angle    = surface_fill.params.angle;
        f->is_using_template_angle = surface_fill.params.is_using_template_angle;
        f->adapt_fill_octree   = (surface_fill.params.pattern == ipSupportCubic) ? support_fill_octree : adaptive_fill_octree;
        f->print_config        = &this->object()->print()->config();
        f->print_object_config = &this->object()->config();

        if (surface_fill.params.pattern == ipLightning)
            dynamic_cast<FillLightning::Filler *>(f.get())->generator = lightning_generator;

        // calculate flow spacing for infill pattern generation
        double link_max_length = 0.;
        if (!surface_fill.params.bridge) {
#if 0
            link_max_length = layerm.region()->config().get_abs_value(surface.is_external() ? "external_fill_link_max_length" : "fill_link_max_length", flow.spacing());
//            printf("flow spacing: %f,  is_external: %d, link_max_length: %lf\n", flow.spacing(), int(surface.is_external()), link_max_length);
#else
            if (surface_fill.params.density > 80.) // 80%
                link_max_length = 3. * f->spacing;
#endif
        }

        LayerRegion &layerm = *m_regions[surface_fill.region_id];

        // Maximum length of the perimeter segment linking two infill lines.
        f->link_max_length = (coord_t) scale_(link_max_length);
        // Used by the concentric infill pattern to clip the loops to create extrusion paths.
        f->loop_clipping = coord_t(scale_(layerm.region().config().seam_gap.get_abs_value(surface_fill.params.flow.nozzle_diameter())));

        // apply half spacing using this flow's own spacing and generate infill
        FillParams params;
        params.density           = float(0.01 * surface_fill.params.density);
        params.dont_adjust       = false; //  surface_fill.params.dont_adjust;
        params.anchor_length     = surface_fill.params.anchor_length;
        params.anchor_length_max = surface_fill.params.anchor_length_max;
        params.resolution        = resolution;
        params.use_arachne       = false;
        params.layer_height      = layerm.layer()->height;
        params.lateral_lattice_angle_1   = surface_fill.params.lateral_lattice_angle_1;
        params.lateral_lattice_angle_2   = surface_fill.params.lateral_lattice_angle_2;
        params.infill_overhang_angle   = surface_fill.params.infill_overhang_angle;
        params.multiline         = surface_fill.params.multiline;

        for (ExPolygon &expoly : surface_fill.expolygons) {
            // Spacing is modified by the filler to indicate adjustments. Reset it for each expolygon.
            f->spacing                     = surface_fill.params.spacing;
            surface_fill.surface.expolygon = std::move(expoly);
            try {
                Polylines polylines = f->fill_surface(&surface_fill.surface, params);
                sparse_infill_polylines.insert(sparse_infill_polylines.end(), polylines.begin(), polylines.end());
            } catch (InfillFailedException &) {}
        }
    }

    return sparse_infill_polylines;
}

// Create ironing extrusions over top surfaces.
void Layer::make_ironing()
{
	// LayerRegion::slices contains surfaces marked with SurfaceType.
	// Here we want to collect top surfaces extruded with the same extruder.
	// A surface will be ironed with the same extruder to not contaminate the print with another material leaking from the nozzle.

	// First classify regions based on the extruder used.
	struct IroningParams {
		InfillPattern pattern;
		int 		extruder 	= -1;
		bool 		just_infill = false;
		// Spacing of the ironing lines, also to calculate the extrusion flow from.
		double 		line_spacing;
		// Height of the extrusion, to calculate the extrusion flow from.
		double 		height;
		double 		speed;
		double 		angle;
        double 		inset;

		bool operator<(const IroningParams &rhs) const {
			if (this->extruder < rhs.extruder)
				return true;
			if (this->extruder > rhs.extruder)
				return false;
			if (int(this->just_infill) < int(rhs.just_infill))
				return true;
			if (int(this->just_infill) > int(rhs.just_infill))
				return false;
			if (this->line_spacing < rhs.line_spacing)
				return true;
			if (this->line_spacing > rhs.line_spacing)
				return false;
			if (this->height < rhs.height)
				return true;
			if (this->height > rhs.height)
				return false;
			if (this->speed < rhs.speed)
				return true;
			if (this->speed > rhs.speed)
				return false;
			if (this->angle < rhs.angle)
				return true;
			if (this->angle > rhs.angle)
				return false;
            if (this->inset < rhs.inset)
                return true;
            if (this->inset > rhs.inset)
                return false;
			return false;
		}

		bool operator==(const IroningParams &rhs) const {
			return this->extruder == rhs.extruder && this->just_infill == rhs.just_infill &&
				   this->line_spacing == rhs.line_spacing && this->height == rhs.height && this->speed == rhs.speed && this->angle == rhs.angle && this->pattern == rhs.pattern && this->inset == rhs.inset;
		}

		LayerRegion *layerm		= nullptr;

		// IdeaMaker: ironing
		// ironing flowrate (5% percent)
		// ironing speed (10 mm/sec)

		// Kisslicer:
		// iron off, Sweep, Group
		// ironing speed: 15 mm/sec

		// Cura:
		// Pattern (zig-zag / concentric)
		// line spacing (0.1mm)
		// flow: from normal layer height. 10%
		// speed: 20 mm/sec
	};

	std::vector<IroningParams> by_extruder;
    double default_layer_height = this->object()->config().layer_height;

	for (LayerRegion *layerm : m_regions)
		if (! layerm->slices.empty()) {
			IroningParams ironing_params;
			const PrintRegionConfig &config = layerm->region().config();
			if (config.ironing_type != IroningType::NoIroning &&
			    (config.ironing_type == IroningType::AllSolid ||
				    ((config.top_shell_layers > 0 || (this->object()->print()->config().spiral_mode && config.bottom_shell_layers > 1)) &&
					    (config.ironing_type == IroningType::TopSurfaces ||
					        (config.ironing_type == IroningType::TopmostOnly && layerm->layer()->upper_layer == nullptr))))) {
				if (config.wall_filament == config.solid_infill_filament || config.wall_loops == 0) {
					// Iron the whole face.
					ironing_params.extruder = config.solid_infill_filament;
				} else {
					// Iron just the infill.
					ironing_params.extruder = config.solid_infill_filament;
				}
			}
			if (ironing_params.extruder != -1) {
				//TODO just_infill is currently not used.
				ironing_params.just_infill 	= false;
				ironing_params.line_spacing = config.ironing_spacing;
                ironing_params.inset 		= config.ironing_inset;
				ironing_params.height 		= default_layer_height * 0.01 * config.ironing_flow;
				ironing_params.speed 		= config.ironing_speed.values.front();
                ironing_params.angle        = (config.ironing_angle >= 0 ? config.ironing_angle : config.infill_direction) * M_PI / 180.;
				ironing_params.pattern      = config.ironing_pattern;
				ironing_params.layerm 		= layerm;
				by_extruder.emplace_back(ironing_params);
			}
		}
	std::sort(by_extruder.begin(), by_extruder.end());

    FillParams 			fill_params;
    fill_params.density 	 = 1.;
    fill_params.monotonic    = true;
    InfillPattern         f_pattern = ipRectilinear;
    std::unique_ptr<Fill> f         = std::unique_ptr<Fill>(Fill::new_from_type(f_pattern));
    f->set_bounding_box(this->object()->bounding_box());
    f->layer_id = this->id();
    f->z        = this->print_z;
    f->overlap  = 0;
	for (size_t i = 0; i < by_extruder.size();) {
		// Find span of regions equivalent to the ironing operation.
		IroningParams &ironing_params = by_extruder[i];
		// Create the filler object.
		if( f_pattern != ironing_params.pattern )
		{
            f_pattern               = ironing_params.pattern;
            f = std::unique_ptr<Fill>(Fill::new_from_type(f_pattern));
            f->set_bounding_box(this->object()->bounding_box());
            f->layer_id = this->id();
            f->z        = this->print_z;
            f->overlap  = 0;
		}

		size_t j = i;
		for (++ j; j < by_extruder.size() && ironing_params == by_extruder[j]; ++ j) ;

		// Create the ironing extrusions for regions <i, j)
		ExPolygons ironing_areas;
		double nozzle_dmr = this->object()->print()->config().nozzle_diameter.get_at(ironing_params.extruder - 1);
		if (ironing_params.just_infill) {
			//TODO just_infill is currently not used.
			// Just infill.
		} else {
			// Infill and perimeter.
			// Merge top surfaces with the same ironing parameters.
			Polygons polys;
			Polygons infills;
			for (size_t k = i; k < j; ++ k) {
				const IroningParams		 &ironing_params  = by_extruder[k];
				const PrintRegionConfig  &region_config   = ironing_params.layerm->region().config();
				bool					  iron_everything = region_config.ironing_type == IroningType::AllSolid;
				bool					  iron_completely = iron_everything;
				if (iron_everything) {
					// Check whether there is any non-solid hole in the regions.
					bool internal_infill_solid = region_config.sparse_infill_density.value > 95.;
					for (const Surface &surface : ironing_params.layerm->fill_surfaces.surfaces)
						if ((!internal_infill_solid && surface.surface_type == stInternal) || surface.surface_type == stInternalBridge || surface.surface_type == stInternalVoid) {
							// Some fill region is not quite solid. Don't iron over the whole surface.
							iron_completely = false;
							break;
						}
				}
				if (iron_completely) {
					// Iron everything. This is likely only good for solid transparent objects.
					for (const Surface &surface : ironing_params.layerm->slices.surfaces)
						polygons_append(polys, surface.expolygon);
				} else {
					for (const Surface &surface : ironing_params.layerm->slices.surfaces)
						if ((surface.surface_type == stTop && (region_config.top_shell_layers > 0 || this->object()->print()->config().spiral_mode)) || (iron_everything && surface.surface_type == stBottom && region_config.bottom_shell_layers > 0))
							// stBottomBridge is not being ironed on purpose, as it would likely destroy the bridges.
							polygons_append(polys, surface.expolygon);
				}
				if (iron_everything && ! iron_completely) {
					// Add solid fill surfaces. This may not be ideal, as one will not iron perimeters touching these
					// solid fill surfaces, but it is likely better than nothing.
					for (const Surface &surface : ironing_params.layerm->fill_surfaces.surfaces)
						if (surface.surface_type == stInternalSolid)
							polygons_append(infills, surface.expolygon);
				}
			}

			if (! infills.empty() || j > i + 1) {
				// Ironing over more than a single region or over solid internal infill.
				if (! infills.empty())
					// For IroningType::AllSolid only:
					// Add solid infill areas for layers, that contain some non-ironable infil (sparse infill, bridge infill).
					append(polys, std::move(infills));
				polys = union_safety_offset(polys);
			}
			// Trim the top surfaces with half the nozzle diameter.
            // BBS: ironing inset
            double ironing_areas_offset = ironing_params.inset == 0 ? float(scale_(0.5 * nozzle_dmr)) : scale_(ironing_params.inset);
			ironing_areas = intersection_ex(polys, offset(this->lslices, - ironing_areas_offset));
		}

        // Create the filler object.
        f->spacing = ironing_params.line_spacing;
        f->angle = float(ironing_params.angle);
        f->link_max_length = (coord_t) scale_(3. * f->spacing);
		double  extrusion_height = ironing_params.height * f->spacing / nozzle_dmr;
		float  extrusion_width  = Flow::rounded_rectangle_extrusion_width_from_spacing(float(nozzle_dmr), float(extrusion_height));
		double flow_mm3_per_mm = nozzle_dmr * extrusion_height;
        Surface surface_fill(stTop, ExPolygon());
        for (ExPolygon &expoly : ironing_areas) {
			surface_fill.expolygon = std::move(expoly);
			Polylines polylines;
			try {
				polylines = f->fill_surface(&surface_fill, fill_params);
			} catch (InfillFailedException &) {
			}
	        if (! polylines.empty()) {
		        // Save into layer.
				ExtrusionEntityCollection *eec = nullptr;
		        ironing_params.layerm->fills.entities.push_back(eec = new ExtrusionEntityCollection());
		        // Don't sort the ironing infill lines as they are monotonicly ordered.
				eec->no_sort = true;
		        extrusion_entities_append_paths(
		            eec->entities, std::move(polylines),
		            erIroning,
		            flow_mm3_per_mm, extrusion_width, float(extrusion_height));
		    }
		}

		// Regions up to j were processed.
		i = j;
	}
}


} // namespace Slic3r
