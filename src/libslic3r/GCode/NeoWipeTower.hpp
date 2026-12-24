// Orca: NeoWipeTower for all non bbl printers, support all MMU device and toolchanger

#ifndef NeoWipeTower_
#define NeoWipeTower_

#include <cmath>
#include <string>
#include <sstream>
#include <utility>
#include <algorithm>
#include <map> // NEOTKO_NEOTOWER_TAG — m_tool_overrides

#include "libslic3r/Point.hpp"
#include "libslic3r/Polygon.hpp"
#include "WipeTower.hpp"
namespace Slic3r
{

class NeoWipeTowerWriter;
class PrintRegionConfig;

class NeoWipeTower
{
public:
    static const std::string never_skip_tag() { return "_GCODE_WIPE_TOWER_NEVER_SKIP_TAG"; }
	static std::pair<double, double> get_wipe_tower_cone_base(double width, double height, double depth, double angle_deg);
	static std::vector<std::vector<float>> extract_wipe_volumes(const PrintConfig& config);

    
    // Construct ToolChangeResult from current state of NeoWipeTower and NeoWipeTowerWriter.
    // NeoWipeTowerWriter is moved from !
    WipeTower::ToolChangeResult construct_tcr(NeoWipeTowerWriter& writer,
                                   bool priming,
                                   size_t old_tool,
								   bool is_finish) const;

	// x			-- x coordinates of wipe tower in mm ( left bottom corner )
	// y			-- y coordinates of wipe tower in mm ( left bottom corner )
	// width		-- width of wipe tower in mm ( default 60 mm - leave as it is )
	// wipe_area	-- space available for one toolchange in mm
    // NEOTKO_GCODE_REPROCESSOR: neotko_libre_mode is PrintObjectConfig-only, not reachable from
    // PrintConfig here, so it's plumbed in as an explicit constructor param from the call site
    // (NeoTower.cpp) instead. Default false keeps stock behaviour (M220 S100 reset on every
    // toolchange/priming block) byte-identical when LibreMode is off.
    NeoWipeTower(const PrintConfig& config,
	          const PrintRegionConfig& default_region_config,
			  int plate_idx, Vec3d plate_origin,
			  const std::vector<std::vector<float>>& wiping_matrix,
			  size_t initial_tool,
			  bool neotko_libre_mode = false);

	// Set the extruder properties.
    void set_extruder(size_t idx, const PrintConfig& config);

	// Appends into internal structure m_plan containing info about the future wipe tower
	// to be used before building begins. The entries must be added ordered in z.
    // NEOTKO_NEOTOWER_TAG — extra args used by NeoTower's planner: skip_ramming
    // (sandwich sublayer TC visits the tower but skips the ramming deposit),
    // synthetic (this entry is a NeoTower synthetic sublayer event), same_plane
    // (synthetic entry sits on the canonical real layer's physical plane = lámina).
    // The NeoTower-specific depth/width/compaction consumption of these flags is
    // ported with the planner wiring; for now they are captured on the plan entry.
    void plan_toolchange(float z_par, float layer_height_par, unsigned int old_tool, unsigned int new_tool, float wipe_volume = 0.f, bool skip_ramming = false, bool synthetic = false, bool same_plane = false);
    void plan_local_z_toolchange(float z_par, float layer_height_par, unsigned int old_tool, unsigned int new_tool, float wipe_volume = 0.f);
    void plan_local_z_reserve(float z_par, float layer_height_par, size_t reserve_slot_count, float wipe_volume = 0.f);

	// Iterates through prepared m_plan, generates ToolChangeResults and appends them to "result"
	void generate(std::vector<std::vector<WipeTower::ToolChangeResult>> &result,
                  std::vector<std::vector<WipeTower::ToolChangeResult>> &local_z_result);

    // NEOTKO_NEOTOWER_TAG s236 — the Z of every plan layer that plan_toolchange()
    // ACTUALLY created, in order. NeoTower used to keep its own parallel layer
    // counter (wt2_li) while feeding; whenever its z-grouping epsilon
    // (Z_EPS_GROUP = 1e-5) split two events that plan_toolchange then merged
    // (WT_LAYER_Z_EPS = Z_EPS_PLAN = 1e-4), the two counters drifted and every
    // event past the drift pointed at a plan layer that does not exist —
    // no TCR, no index entry, and a silent missing purge at emission
    // (PathBlend staircase, repro lancuak3-A34.3mf). Exposing the real list lets
    // NeoTower map onto what wt2 built instead of predicting it.
    std::vector<float> plan_layer_zs() const {
        std::vector<float> zs;
        zs.reserve(m_plan.size());
        for (const WipeTowerInfo& li : m_plan) zs.push_back(li.z);
        return zs;
    }

    // NEOTKO_NEOTOWER_TAG s236 F1 — DENSE per-plan-layer depth, one entry per
    // layer, indexed the same way as generate()'s result (li). Note this is NOT
    // get_z_and_depth_pairs(): that one is the SPARSE tapered silhouette (a pair
    // only where the depth steps down) and cannot be indexed by layer.
    std::vector<float> plan_layer_depths() const {
        std::vector<float> d;
        d.reserve(m_plan.size());
        for (const WipeTowerInfo& li : m_plan) d.push_back(li.depth);
        return d;
    }

    float get_depth() const { return m_wipe_tower_depth; }
	std::vector<std::pair<float, float>> get_z_and_depth_pairs() const;
    std::vector<std::vector<WipeTower::box_coordinates>> get_local_z_reserve_boxes() const;
    float get_brim_width() const { return m_wipe_tower_brim_width_real; }
	float get_wipe_tower_height() const { return m_wipe_tower_height; }





	// Switch to a next layer.
	void set_layer(
		// Print height of this layer.
		float print_z,
		// Layer height, used to calculate extrusion the rate.
		float layer_height,
		// Maximum number of tool changes on this layer or the layers below.
		size_t max_tool_changes,
		// Is this the first layer of the print? In that case print the brim first. (OBSOLETE)
		bool /*is_first_layer*/,
		// Is this the last layer of the waste tower?
		bool is_last_layer)
	{
		m_z_pos 				= print_z;
		m_layer_height			= layer_height;
		m_depth_traversed  = 0.f;
        m_current_layer_finished = false;

		
        // Advance m_layer_info iterator, making sure we got it right
		while (!m_plan.empty() && m_layer_info->z < print_z - WT_EPSILON && m_layer_info+1 != m_plan.end())
			++m_layer_info;

		//m_current_shape = (! this->is_first_layer() && m_current_shape == SHAPE_NORMAL) ? SHAPE_REVERSED : SHAPE_NORMAL;
        m_current_shape = SHAPE_NORMAL;
		if (this->is_first_layer()) {
            m_num_layer_changes = 0;
            m_num_tool_changes 	= 0;
        } else
            ++ m_num_layer_changes;
		
		// Calculate extrusion flow from desired line width, nozzle diameter, filament diameter and layer_height:
		m_extrusion_flow = extrusion_flow(layer_height);
	}

	// Return the wipe tower position.
	const Vec2f& 		 position() const { return m_wipe_tower_pos; }
	// Return the wipe tower width.
	float     		 width()    const { return m_wipe_tower_width; }
	// The wipe tower is finished, there should be no more tool changes or wipe tower prints.
	bool 	  		 finished() const { return m_max_color_changes == 0; }

	// Returns gcode to prime the nozzles at the front edge of the print bed.
	std::vector<WipeTower::ToolChangeResult> prime(
		// print_z of the first layer.
		float 						first_layer_height, 
		// Extruder indices, in the order to be primed. The last extruder will later print the wipe tower brim, print brim and the object.
		const std::vector<unsigned int> &tools,
		// If true, the last priming are will be the same as the other priming areas, and the rest of the wipe will be performed inside the wipe tower.
		// If false, the last priming are will be large enough to wipe the last extruder sufficiently.
		bool 						last_wipe_inside_wipe_tower);

	// Returns gcode for a toolchange and a final print head position.
	// On the first layer, extrude a brim around the future wipe tower first.
    WipeTower::ToolChangeResult tool_change(size_t new_tool);
    WipeTower::ToolChangeResult local_z_tool_change(size_t new_tool, const WipeTower::box_coordinates& cleaning_box, float wipe_volume);
    void set_current_tool(size_t tool) { m_current_tool = tool; }

    // NEOTKO_NEOTOWER_TAG s103-bd — "box-in-drawer": grow the REAL tower box by
    // one perimeter width per side, so NeoTower's synthetic sublayer wipes (which
    // inset 1 bead/side) recover exactly the pre-growth usable width.
    void neo_grow_box_drawer() { m_wipe_tower_width += 2.f * m_perimeter_width; }
    // NEOTKO_NEOTOWER_TAG — per-plan-layer m_current_tool override, set by NeoTower
    // when the entering tool of a plan layer differs from the chain state.
    void set_tool_override(size_t plan_li, unsigned int tool) { m_tool_overrides[plan_li] = tool; }

    // NEOTKO_NEOTOWER_TAG s127 — disable the 2.3.4 gap_wall (wipe_tower_wall_gap) for
    // NeoTower-driven towers. gap_wall routes the toolchange to an OUTER wall ring
    // (margin = 5·pw + brim, OUTSIDE the reserved box) instead of the classic in-box
    // wipe → "wall/brim/muro" on return + footprint outside NeoTower's reservation. The
    // fork (2.3.2) has no gap_wall and does the classic wipe; NeoTower mirrors that.
    // Called once after construction; Classic 2.3.4 towers keep the config default (true).
    void set_use_gap_wall(bool v) { m_use_gap_wall = v; }

	// Fill the unfilled space with a sparse infill.
	// Call this method only if layer_finished() is false.
	WipeTower::ToolChangeResult finish_layer();

	// Is the current layer finished?
	bool 			 layer_finished() const {
        return m_current_layer_finished;
	}

    std::vector<float> get_used_filament() const { return m_used_filament_length; }
    std::vector<std::pair<float, std::vector<float>>> get_used_filament_until_layer() const { return m_used_filament_length_until_layer; }
    int get_number_of_toolchanges() const { return m_num_tool_changes; }

    struct FilamentParameters {
        std::string 	    material = "PLA";
        bool                is_soluble = false;
        int  			    temperature = 0;
        int  			    first_layer_temperature = 0;
        float               loading_speed = 0.f;
        float               loading_speed_start = 0.f;
        float               unloading_speed = 0.f;
        float               unloading_speed_start = 0.f;
        float               delay = 0.f ;

		float               filament_stamping_loading_speed = 0.f;
		float               filament_stamping_distance = 0.f;

        int                 cooling_moves = 0;
        float               cooling_initial_speed = 0.f;
        float               cooling_final_speed = 0.f;
        float               ramming_line_width_multiplicator = 1.f;
        float               ramming_step_multiplicator = 1.f;
        float               max_e_speed = std::numeric_limits<float>::max();
        std::vector<float>  ramming_speed;
        float               nozzle_diameter;
        float               filament_area;
		bool			    multitool_ramming;
		float               multitool_ramming_time = 0.f;
		float               multitool_ramming_volume = 0.f;
		float               filament_minimal_purge_on_wipe_tower = 0.f;
        // Pressure advance the slicer sets for this filament (enable_pressure_advance), restored
        // after the ramming override; negative when the firmware manages it. Fix by LixNix.
        float               pressure_advance = -1.f;
        float               retract_length;
        float               retract_speed;
        float               flat_iron_area;
    };

    const std::map<float, Polylines>& get_outer_wall() const { return m_outer_wall; }

private:
    struct WipeTowerInfo;

	enum wipe_shape // A fill-in direction
	{
		SHAPE_NORMAL = 1,
		SHAPE_REVERSED = -1
	};

    const float Width_To_Nozzle_Ratio = 1.25f; // desired line width (oval) in multiples of nozzle diameter - may not be actually neccessary to adjust
    const float WT_EPSILON            = 1e-3f;
    float filament_area() const {
        return m_filpar[0].filament_area; // all extruders are assumed to have the same filament diameter at this point
    }

	// NEOTKO_GCODE_REPROCESSOR: when true, skips the unconditional M220 S100 reset emitted at
	// every priming/toolchange block (see NeoWipeTower.cpp toolchange_* / tool_change / priming),
	// so a manual/reprocessor speed override can survive instead of being wiped every time.
	bool   m_neotko_libre_mode       = false;
	bool   m_change_pressure         = true;
    float  m_change_pressure_value   = 0.0;
    float  m_ramming_width_ratio     = 2.0;
	bool   m_semm               = true; // Are we using a single extruder multimaterial printer?
	bool   m_enable_filament_ramming = true;
	bool   m_is_mk4mmu3         = false;
	std::string m_printer_model;    // Printer model name (e.g., "Snapmaker U1")
    Vec2f  m_wipe_tower_pos; 			// Left front corner of the wipe tower in mm.
	float  m_wipe_tower_width; 			// Width of the wipe tower.
	float  m_wipe_tower_depth 	= 0.f; 	// Depth of the wipe tower
	float  m_wipe_tower_height  = 0.f;
	float  m_wipe_tower_cone_angle = 0.f;
    float  m_wipe_tower_brim_width      = 0.f; 	// Width of brim (mm) from config
    float  m_wipe_tower_brim_width_real = 0.f; 	// Width of brim (mm) after generation
    bool   m_prime_tower_brim_chamfer          = true;   // Enable/disable brim chamfer
    float  m_prime_tower_brim_chamfer_max_width = 4.f;   // Max chamfer width (mm)
	float  m_wipe_tower_rotation_angle = 0.f; // Wipe tower rotation angle in degrees (with respect to x axis)
    float  m_internal_rotation  = 0.f;
	float  m_y_shift			= 0.f;  // y shift passed to writer
	float  m_z_pos 				= 0.f;  // Current Z position.
	float  m_layer_height 		= 0.f; 	// Current layer height.
	size_t m_max_color_changes 	= 0; 	// Maximum number of color changes per layer.
    int    m_old_temperature    = -1;   // To keep track of what was the last temp that we set (so we don't issue the command when not neccessary)
    float  m_travel_speed       = 0.f;
	float  m_infill_speed       = 0.f;
    float  m_wipe_tower_max_purge_speed   = 90.f;
	float  m_perimeter_speed    = 0.f;
    float  m_first_layer_speed  = 0.f;
    size_t m_first_layer_idx    = size_t(-1);

	int m_wall_type;
    bool   m_used_fillet                  = true;
    bool   m_use_gap_wall                 = true;
    float  m_rib_width                    = 10;
    float  m_extra_rib_length             = 0;
    std::vector<std::vector<Vec2f>> m_wall_skip_points;
    float  m_rib_length                   = 0;

    bool   m_enable_arc_fitting           = false;
    std::map<float, Polylines> m_outer_wall; // for wipe tower out wall and brim

	// G-code generator parameters.
    float           m_cooling_tube_retraction   = 0.f;
    float           m_cooling_tube_length       = 0.f;
    float           m_parking_pos_retraction    = 0.f;
    float           m_extra_loading_move        = 0.f;
    float           m_bridging                  = 0.f;
    bool            m_no_sparse_layers          = false;
    bool            m_set_extruder_trimpot      = false;
    bool            m_adhesion                  = true;
    GCodeFlavor     m_gcode_flavor;

    // Bed properties
    enum {
        RectangularBed,
        CircularBed,
        CustomBed
    } m_bed_shape;
    float m_bed_width; // width of the bed bounding box
    Vec2f m_bed_bottom_left; // bottom-left corner coordinates (for rectangular beds)

	float m_perimeter_width = 0.4f * Width_To_Nozzle_Ratio; // Width of an extrusion line, also a perimeter spacing for 100% infill.

	bool  m_neotko_vn_width_set = false; // NEOTKO_VNOZZLE_TAG: widest tool for the structure
	bool  m_neotko_vn = false;           // NEOTKO_VNOZZLE_TAG: virtual nozzles on (per-tool purge width)
	float m_extrusion_flow = 0.038f; //0.029f;// Extrusion flow is derived from m_perimeter_width, layer height and filament diameter.

	// Extruder specific parameters.
    std::vector<FilamentParameters> m_filpar;

	// State of the wipe tower generator.
	unsigned int m_num_layer_changes = 0; // Layer change counter for the output statistics.
	unsigned int m_num_tool_changes  = 0; // Tool change change counter for the output statistics.

	// A fill-in direction (positive Y, negative Y) alternates with each layer.
	wipe_shape   	m_current_shape = SHAPE_NORMAL;
    size_t 	m_current_tool  = 0;
    // NEOTKO_NEOTOWER_TAG — per-plan-layer entering-tool overrides set by NeoTower.
    std::map<size_t, unsigned int> m_tool_overrides;
    const std::vector<std::vector<float>> wipe_volumes;

	float           m_depth_traversed = 0.f; // Current y position at the wipe tower.
    bool            m_current_layer_finished = false;
	bool 			m_left_to_right   = true;
	float			m_extra_flow      = 1.f;
	float			m_extra_spacing_wipe    = 1.f;
	float			m_extra_spacing_ramming = 1.f;
    float           m_local_z_wipe_tower_purge_lines = 3.f;
    // NEOTKO_NEOTOWER_TAG s104 — F1 purge compaction factor (from config
    // neotower_purge_compaction, 1 = off). See ToolChange::flow_mult.
    float           m_neo_purge_compaction = 1.f;
    // NEOTKO_NEOTOWER_TAG s104 — zigurat taper option (config neotower_zigurat,
    // default ON = wall-on-wall). Gated additionally by synthetic presence so the
    // stock tower stays bit-identical until NeoTower is wired (#4).
    bool            m_neo_zigurat = true;
    // NEOTKO_NEOTOWER_TAG s310 — global skip-ramming (config neotower_no_ramming).
    // ON: every toolchange still TRAVELS to the tower (drip control + the swap happens
    // over the tower, never over the part) but deposits zero ramming material and
    // reserves zero ramming depth. It is the per-print twin of the per-TC skip_ramming
    // flag s79b added for sandwich sublayers. Default OFF = bit-identical behaviour.
    bool            m_neo_no_ramming = false;

    bool is_first_layer() const { return size_t(m_layer_info - m_plan.begin()) == m_first_layer_idx; }

	// Calculates extrusion flow needed to produce required line width for given layer height
	float extrusion_flow(float layer_height = -1.f) const	// negative layer_height - return current m_extrusion_flow
	{
		if ( layer_height < 0 )
			return m_extrusion_flow;
		return layer_height * ( m_perimeter_width - layer_height * (1.f-float(M_PI)/4.f)) / filament_area();
	}


	// Calculates depth for all layers and propagates them downwards
	void plan_tower();
    // NEOTKO_NEOTOWER_TAG s104-F2 — Tetris Y allocator: assigns neo_y_shift_planned
    // to synthetic sub-layer entries so they pack inside their canonical window
    // instead of all centering on top of each other. No-op without synthetic entries.
    void neo_plan_group_y_offsets();

    // Goes through m_plan, calculates border and finish_layer extrusions and subtracts them from last wipe
    void save_on_last_wipe();

    // to store information about tool changes for a given layer
	struct WipeTowerInfo{
		struct ToolChange {
            size_t old_tool;
            size_t new_tool;
			float required_depth;
            float ramming_depth;
            float first_wipe_line;
            float wipe_volume;
			float wipe_volume_total;
            // NEOTKO_MPSCHEDULER_TAG s79b — when true, toolchange_Unload still TRAVELS
            // to the tower (drip-control visit) but SKIPS the ramming extrusion.
            bool  skip_ramming = false;
            // NEOTKO_NEOTOWER_TAG s104 — F1 purge compaction multiplier (1 = off).
            // plan_toolchange computes it; toolchange_Wipe emits with the exact value
            // the reservation used (reserve == emission).
            float flow_mult = 1.f;
            ToolChange(size_t old, size_t newtool, float depth=0.f, float ramming_depth=0.f, float fwl=0.f, float wv=0.f, bool skip_ram=false)
            : old_tool{old}, new_tool{newtool}, required_depth{depth}, ramming_depth{ramming_depth}, first_wipe_line{fwl}, wipe_volume{wv}, wipe_volume_total{wv}, skip_ramming{skip_ram} {}
		};
		float z;		// z position of the layer
		float height;	// layer height
		float depth;	// depth of the layer based on all layers above
        // NEOTKO_NEOTOWER_TAG s102 — true when every event on this plan entry was a
        // NeoTower synthetic sublayer event (canonical real-layer entry stays false).
        bool is_synthetic = false;
        // NEOTKO_NEOTOWER_TAG s102-h — true when the synthetic entry sits on the
        // canonical real layer's physical plane (lámina); false = staircase plane.
        bool is_same_plane = false;
        float normal_toolchanges_depth() const { float sum = 0.f; for (const auto &a : tool_changes) sum += a.required_depth; return sum; }
        float local_z_toolchanges_depth() const { float sum = 0.f; for (const auto &a : local_z_tool_changes) sum += a.required_depth; return sum; }
		float toolchanges_depth() const { return normal_toolchanges_depth() + local_z_toolchanges_depth(); }
        float local_z_reserve_slot_depth { 0.f };
        size_t local_z_reserve_slot_count { 0 };
        float local_z_reserve_depth() const { return local_z_reserve_slot_depth * float(local_z_reserve_slot_count); }
        float planned_depth() const { return toolchanges_depth() + local_z_reserve_depth(); }
        // NEOTKO_NEOTOWER_TAG s104-F2 — y_shift for this (synthetic) entry, assigned
        // by neo_plan_group_y_offsets(). -1 = unset → generate() uses stock centering.
        float neo_y_shift_planned = -1.f;

		std::vector<ToolChange> tool_changes;
        std::vector<ToolChange> local_z_tool_changes;

		WipeTowerInfo(float z_par, float layer_height_par)
			: z{z_par}, height{layer_height_par}, depth{0} {}
	};

	std::vector<WipeTowerInfo> m_plan; 	// Stores information about all layers and toolchanges for the future wipe tower (filled by plan_toolchange(...))
	std::vector<WipeTowerInfo>::iterator m_layer_info = m_plan.end();
    const WipeTowerInfo::ToolChange     *m_active_tool_change = nullptr;

	// This sums height of all extruded layers, not counting the layers which
	// will be later removed when the "no_sparse_layers" is used.
	float m_current_height = 0.f;

    // Stores information about used filament length per extruder:
    std::vector<float> m_used_filament_length;
	std::vector<std::pair<float, std::vector<float>>> m_used_filament_length_until_layer;

    // Return index of first toolchange that switches to non-soluble extruder
    // ot -1 if there is no such toolchange.
    int first_toolchange_to_nonsoluble(
            const std::vector<WipeTowerInfo::ToolChange>& tool_changes) const;
    bool layer_has_soluble_toolchange(const WipeTowerInfo &layer) const;
    float cumulative_toolchange_depth_before(const WipeTowerInfo::ToolChange *tool_change) const;
    WipeTower::ToolChangeResult emit_planned_tool_change(const WipeTowerInfo::ToolChange *tool_change);

	void toolchange_Unload(
		NeoWipeTowerWriter &writer,
		const WipeTower::box_coordinates  &cleaning_box,
		const std::string&	 	current_material,
		const int 				old_temperature,
		const int 				new_temperature);

    void toolchange_Change(NeoWipeTowerWriter &writer, const size_t new_tool, 
        const std::string& new_material);

	void toolchange_Load(
		NeoWipeTowerWriter &writer,
		const WipeTower::box_coordinates  &cleaning_box);

	void toolchange_Wipe(
		NeoWipeTowerWriter &writer,
		const WipeTower::box_coordinates  &cleaning_box,
		float wipe_volume);

    // NEOTKO_VNOZZLE_TAG — see WipeTower2.hpp (narrow ramming line, multi-line wall).
    float neotko_ram_base_width(size_t tool) const {
        if (m_neotko_vn && tool < m_filpar.size()) {
            const float w = m_filpar[tool].nozzle_diameter * Width_To_Nozzle_Ratio;
            const float r = m_filpar[tool].ramming_line_width_multiplicator;
            if (w > 0.f && r > 0.f && w < m_perimeter_width - WT_EPSILON) return Ram_Narrow_Ratio * w / r;
        }
        return m_perimeter_width;
    }
    const float Ram_Narrow_Ratio = 1.2f;
    // NEOTKO_VNOZZLE_TAG — a narrower tool's own tower line (purge, wall): 2 x its nozzle, as Bambu's
    // multi-diameter rules (0.2 -> 0.4). U1-C flow test 16-dic: a 0.2 lays 0.4 lines cleanly up to 7 mm3/s
    // at 215 C; the flow ceiling sets the speed. Capped by the tower line (never wider).
    const float Narrow_Line_Ratio = 2.0f;
    bool neotko_vn_wall(NeoWipeTowerWriter& writer, const Polylines& wall, float feedrate, float retract_length, float retract_speed);
    Polygon generate_support_rib_wall(NeoWipeTowerWriter&                 writer,
                                      const WipeTower::box_coordinates& wt_box,
                                      double                 feedrate,
                                      bool                   first_layer,
                                      bool                   rib_wall,
                                      bool                   extrude_perimeter,
                                      const std::vector<Vec2f>&         skip_points);

    void get_all_wall_skip_points();
    // Retrieve pre-computed gap points for a specific layer. Returns empty if layer_id out of bounds.
    std::vector<Vec2f> get_wall_skip_points(size_t layer_id);
    // Predict nozzle X after toolchange_Unload ramming, matching its xl/xr and do_ramming logic.
    // old_tool: extruder index of the filament being unloaded
    float predict_ramming_end_x(int old_tool, float layer_height) const;

    Polygon generate_support_cone_wall(
        NeoWipeTowerWriter& writer,
		const WipeTower::box_coordinates& wt_box,
		double feedrate,
		bool infill_cone,
		float spacing,
		const std::vector<Vec2f>& skip_points = {},
		bool extrude_perimeter = true); // NEOTKO_NEOTOWER_TAG s102-g

    Polygon generate_rib_polygon(const WipeTower::box_coordinates& wt_box);

    WipeTowerInfo::ToolChange set_toolchange(int old_tool, int new_tool, float layer_height, float wipe_volume);
};




} // namespace Slic3r

#endif // slic3r_GCode_WipeTower_hpp_ 
