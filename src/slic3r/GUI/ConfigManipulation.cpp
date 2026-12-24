// #include "libslic3r/GCodeSender.hpp"
#include "ConfigManipulation.hpp"
#include "I18N.hpp"
#include "GUI_App.hpp"
#include "format.hpp"
#include "libslic3r/Config.hpp"
#include "libslic3r/Model.hpp"
#include "libslic3r/PresetBundle.hpp"
#include "MsgDialog.hpp"
#include "libslic3r/PrintConfig.hpp"
#include "libslic3r/NeoDebug.hpp"   // NEOTKO_NEOSTROKE_TAG s335 — candado de depuración

#include <wx/msgdlg.h>

namespace Slic3r {
namespace GUI {

void ConfigManipulation::apply(DynamicPrintConfig* config, DynamicPrintConfig* new_config)
{
    bool modified = false;
    m_applying_keys = config->diff(*new_config);
    for (auto opt_key : m_applying_keys) {
        config->set_key_value(opt_key, new_config->option(opt_key)->clone());
        modified = true;
    }
    if (modified && load_config != nullptr)
        load_config();
    m_applying_keys.clear();
}

bool ConfigManipulation::is_applying() const { return is_msg_dlg_already_exist; }

t_config_option_keys const &ConfigManipulation::applying_keys() const
{
    return m_applying_keys;
}

void ConfigManipulation::toggle_field(const std::string &opt_key, const bool toggle, int opt_index /* = -1*/)
{
    if (local_config) {
        if (local_config->option(opt_key) == nullptr) return;
    }
    cb_toggle_field(opt_key, toggle, opt_index);
}

void ConfigManipulation::toggle_line(const std::string& opt_key, const bool toggle)
{
    if (local_config) {
        if (local_config->option(opt_key) == nullptr)
            return;
    }
    if (cb_toggle_line)
        cb_toggle_line(opt_key, toggle);
}

void ConfigManipulation::check_nozzle_recommended_temperature_range(DynamicPrintConfig *config) {
    if (is_msg_dlg_already_exist)
        return;

    int temperature_range_low, temperature_range_high;
    if (!get_temperature_range(config, temperature_range_low, temperature_range_high)) return;

    wxString msg_text;
    bool     need_check = false;
    if (temperature_range_low < 190 || temperature_range_high > 300) {
        msg_text += _L("The recommended minimum temperature is less than 190°C or the recommended maximum temperature is greater than 300°C.\n");
        need_check = true;
    }
    if (temperature_range_low > temperature_range_high) {
        msg_text += _L("The recommended minimum temperature cannot be higher than the recommended maximum temperature.\n");
        need_check = true;
    }
    if (need_check) {
        msg_text += _L("Please check.\n");
        MessageDialog dialog(m_msg_dlg_parent, msg_text, "", wxICON_WARNING | wxOK);
        is_msg_dlg_already_exist = true;
        dialog.ShowModal();
        is_msg_dlg_already_exist = false;
    }
}

void ConfigManipulation::check_nozzle_temperature_range(DynamicPrintConfig *config)
{
    if (is_msg_dlg_already_exist)
        return;

    int temperature_range_low, temperature_range_high;
    if (!get_temperature_range(config, temperature_range_low, temperature_range_high)) return;

    if (config->has("nozzle_temperature")) {
        if (config->opt_int("nozzle_temperature", 0) < temperature_range_low || config->opt_int("nozzle_temperature", 0) > temperature_range_high) {
            wxString msg_text = _(L("Nozzle may be blocked when the temperature is out of recommended range.\n"
                "Please make sure whether to use the temperature to print.\n\n"));
            msg_text += wxString::Format(_L("The recommended nozzle temperature for this filament type is [%d, %d] degrees Celsius."), temperature_range_low, temperature_range_high);
            MessageDialog dialog(m_msg_dlg_parent, msg_text, "", wxICON_WARNING | wxOK);
            is_msg_dlg_already_exist = true;
            dialog.ShowModal();
            is_msg_dlg_already_exist = false;
        }
    }
}

void ConfigManipulation::check_nozzle_temperature_initial_layer_range(DynamicPrintConfig* config)
{
    if (is_msg_dlg_already_exist)
        return;

    int temperature_range_low, temperature_range_high;
    if (!get_temperature_range(config, temperature_range_low, temperature_range_high)) return;

    if (config->has("nozzle_temperature_initial_layer")) {
        if (config->opt_int("nozzle_temperature_initial_layer", 0) < temperature_range_low ||
            config->opt_int("nozzle_temperature_initial_layer", 0) > temperature_range_high)
        {
            wxString msg_text = _(L("Nozzle may be blocked when the temperature is out of recommended range.\n"
                "Please make sure whether to use the temperature to print.\n\n"));
            msg_text += wxString::Format(_L("The recommended nozzle temperature for this filament type is [%d, %d] degrees Celsius."), temperature_range_low, temperature_range_high);
            MessageDialog dialog(m_msg_dlg_parent, msg_text, "", wxICON_WARNING | wxOK);
            is_msg_dlg_already_exist = true;
            dialog.ShowModal();
            is_msg_dlg_already_exist = false;
        }
    }
}


void ConfigManipulation::check_filament_max_volumetric_speed(DynamicPrintConfig *config)
{
    auto *max_speeds = config->option<ConfigOptionFloats>("filament_max_volumetric_speed");
    if (max_speeds == nullptr || max_speeds->values.empty())
        return;

    size_t variant_count = max_speeds->values.size();
    if (const auto *flow_support = config->option<ConfigOptionStrings>("filament_flow_support");
        flow_support != nullptr && !flow_support->values.empty())
        variant_count = std::max(variant_count, flow_support->values.size());

    ConfigOptionFloats corrected = *max_speeds;
    const double fallback = corrected.values.front();
    corrected.resize(variant_count);
    for (size_t idx = max_speeds->values.size(); idx < variant_count; ++idx)
        corrected.values[idx] = fallback;
    bool needs_correction = corrected.values.size() != max_speeds->values.size();
    bool has_invalid_value = false;
    for (size_t idx = 0; idx < variant_count; ++idx) {
        if (corrected.get_at(idx) < 0.5) {
            corrected.values[idx] = 0.5;
            needs_correction = true;
            has_invalid_value = true;
        }
    }

    if (needs_correction) {
        DynamicPrintConfig new_conf = *config;
        if (has_invalid_value) {
            const wxString msg_text = _(L("Too small max volumetric speed.\nReset to 0.5."));
            MessageDialog  dialog(nullptr, msg_text, "", wxICON_WARNING | wxOK);
            is_msg_dlg_already_exist = true;
            dialog.ShowModal();
        }
        new_conf.set_key_value("filament_max_volumetric_speed", corrected.clone());
        apply(config, &new_conf);
        is_msg_dlg_already_exist = false;
    }
}

void ConfigManipulation::check_chamber_temperature(DynamicPrintConfig* config)
{
    const static std::map<std::string, int>recommend_temp_map = {
        {"PLA",45},
        {"PLA-CF",45},
        {"PVA",45},
        {"TPU",50},
        {"PETG",55},
        {"PCTG",55},
        {"PETG-CF",55}
    };
   bool support_chamber_temp_control=GUI::wxGetApp().preset_bundle->printers.get_selected_preset().config.opt_bool("support_chamber_temp_control");
    if (support_chamber_temp_control&&config->has("chamber_temperatures")) {
        std::string filament_type = config->option<ConfigOptionStrings>("filament_type")->get_at(0);
        auto iter = recommend_temp_map.find(filament_type);
        if (iter!=recommend_temp_map.end()) {
            if (iter->second < config->option<ConfigOptionInts>("chamber_temperatures")->get_at(0)) {
                wxString msg_text = wxString::Format(_L("Current chamber temperature is higher than the material's safe temperature, this may result in material softening and clogging. "
                                                        "The maximum safe temperature for the material is %d"), iter->second);
                MessageDialog dialog(m_msg_dlg_parent, msg_text, "", wxICON_WARNING | wxOK);
                is_msg_dlg_already_exist = true;
                dialog.ShowModal();
                is_msg_dlg_already_exist = false;
            }
        }
    }
}

void ConfigManipulation::update_print_fff_config(DynamicPrintConfig* config, const bool is_global_config, const bool is_plate_config)
{
    // #ys_FIXME_to_delete
    //! Temporary workaround for the correct updates of the TextCtrl (like "layer_height"):
    // KillFocus() for the wxSpinCtrl use CallAfter function. So,
    // to except the duplicate call of the update() after dialog->ShowModal(),
    // let check if this process is already started.
    if (is_msg_dlg_already_exist)
        return;

    bool is_object_config = (!is_global_config && !is_plate_config);

    // layer_height shouldn't be equal to zero
    auto layer_height = config->opt_float("layer_height");
    auto gpreset = GUI::wxGetApp().preset_bundle->printers.get_edited_preset();
    if (layer_height < EPSILON)
    {
        const wxString msg_text = _(L("Too small layer height.\nReset to 0.2."));
        MessageDialog dialog(m_msg_dlg_parent, msg_text, "", wxICON_WARNING | wxOK);
        DynamicPrintConfig new_conf = *config;
        is_msg_dlg_already_exist = true;
        dialog.ShowModal();
        new_conf.set_key_value("layer_height", new ConfigOptionFloat(0.2));
        apply(config, &new_conf);
        is_msg_dlg_already_exist = false;
    }

    //BBS: limite the max layer_herght
    auto max_lh = gpreset.config.opt_float("max_layer_height",0);
    if (max_lh > 0.2 && layer_height > max_lh+ EPSILON)
    {
        const wxString msg_text = wxString::Format(L"Too large layer height.\nReset to %0.3f.", max_lh);
        MessageDialog dialog(nullptr, msg_text, "", wxICON_WARNING | wxOK);
        DynamicPrintConfig new_conf = *config;
        is_msg_dlg_already_exist = true;
        dialog.ShowModal();
        new_conf.set_key_value("layer_height", new ConfigOptionFloat(max_lh));
        apply(config, &new_conf);
        is_msg_dlg_already_exist = false;
    }

    //BBS: ironing_spacing shouldn't be too small or equal to zero
    if (config->opt_float("ironing_spacing") < 0.05)
    {
        const wxString msg_text = _(L("Too small ironing spacing.\nReset to 0.1."));
        MessageDialog dialog(nullptr, msg_text, "", wxICON_WARNING | wxOK);
        DynamicPrintConfig new_conf = *config;
        is_msg_dlg_already_exist = true;
        dialog.ShowModal();
        new_conf.set_key_value("ironing_spacing", new ConfigOptionFloat(0.1));
        apply(config, &new_conf);
        is_msg_dlg_already_exist = false;
    }
    if (config->opt_float("support_ironing_spacing") < 0.05)
    {
        const wxString msg_text = _(L("Too small ironing spacing.\nReset to 0.1."));
        MessageDialog dialog(nullptr, msg_text, "", wxICON_WARNING | wxOK);
        DynamicPrintConfig new_conf = *config;
        is_msg_dlg_already_exist = true;
        dialog.ShowModal();
        new_conf.set_key_value("support_ironing_spacing", new ConfigOptionFloat(0.1));
        apply(config, &new_conf);
        is_msg_dlg_already_exist = false;
    }

    if (config->option<ConfigOptionFloat>("initial_layer_print_height")->value < EPSILON)
    {
        const wxString msg_text = _(L("Zero initial layer height is invalid.\n\nThe first layer height will be reset to 0.2."));
        MessageDialog dialog(m_msg_dlg_parent, msg_text, "", wxICON_WARNING | wxOK);
        DynamicPrintConfig new_conf = *config;
        is_msg_dlg_already_exist = true;
        dialog.ShowModal();
        new_conf.set_key_value("initial_layer_print_height", new ConfigOptionFloat(0.2));
        apply(config, &new_conf);
        is_msg_dlg_already_exist = false;
    }

    if (abs(config->option<ConfigOptionFloat>("xy_hole_compensation")->value) > 2)
    {
        const wxString msg_text = _(L("This setting is only used for model size tunning with small value in some cases.\n"
                                      "For example, when model size has small error and hard to be assembled.\n"
                                      "For large size tuning, please use model scale function.\n\n"
                                      "The value will be reset to 0."));
        MessageDialog dialog(m_msg_dlg_parent, msg_text, "", wxICON_WARNING | wxOK);
        DynamicPrintConfig new_conf = *config;
        is_msg_dlg_already_exist = true;
        dialog.ShowModal();
        new_conf.set_key_value("xy_hole_compensation", new ConfigOptionFloat(0));
        apply(config, &new_conf);
        is_msg_dlg_already_exist = false;
    }

    if (abs(config->option<ConfigOptionFloat>("xy_contour_compensation")->value) > 2)
    {
        const wxString msg_text = _(L("This setting is only used for model size tunning with small value in some cases.\n"
                                      "For example, when model size has small error and hard to be assembled.\n"
                                      "For large size tuning, please use model scale function.\n\n"
                                      "The value will be reset to 0."));
        MessageDialog dialog(m_msg_dlg_parent, msg_text, "", wxICON_WARNING | wxOK);
        DynamicPrintConfig new_conf = *config;
        is_msg_dlg_already_exist = true;
        dialog.ShowModal();
        new_conf.set_key_value("xy_contour_compensation", new ConfigOptionFloat(0));
        apply(config, &new_conf);
        is_msg_dlg_already_exist = false;
    }

    if (config->option<ConfigOptionFloat>("elefant_foot_compensation")->value > 1)
    {
        const wxString msg_text = _(L("Too large elephant foot compensation is unreasonable.\n"
                                      "If really have serious elephant foot effect, please check other settings.\n"
                                      "For example, whether bed temperature is too high.\n\n"
                                      "The value will be reset to 0."));
        MessageDialog dialog(m_msg_dlg_parent, msg_text, "", wxICON_WARNING | wxOK);
        DynamicPrintConfig new_conf = *config;
        is_msg_dlg_already_exist = true;
        dialog.ShowModal();
        new_conf.set_key_value("elefant_foot_compensation", new ConfigOptionFloat(0));
        apply(config, &new_conf);
        is_msg_dlg_already_exist = false;
    }

    double sparse_infill_density = config->option<ConfigOptionPercent>("sparse_infill_density")->value;
    int    fill_multiline        = config->option<ConfigOptionInt>("fill_multiline")->value;
    auto timelapse_type = config->opt_enum<TimelapseType>("timelapse_type");

    if (!is_plate_config &&
        config->opt_bool("spiral_mode") &&
        ! (config->opt_int("wall_loops") == 1 &&
           config->opt_int("top_shell_layers") == 0 &&
           sparse_infill_density == 0 &&
           ! config->opt_bool("enable_support") &&
           config->opt_int("enforce_support_layers") == 0 &&
           ! config->opt_bool("detect_thin_wall") &&
           ! config->opt_bool("overhang_reverse") &&
            config->opt_enum<WallDirection>("wall_direction") == WallDirection::Auto &&
            config->opt_enum<TimelapseType>("timelapse_type") == TimelapseType::tlTraditional))
    {
        DynamicPrintConfig new_conf = *config;
        auto answer = show_spiral_mode_settings_dialog(is_object_config);
        bool support = true;
        if (answer == wxID_YES) {
            new_conf.set_key_value("wall_loops", new ConfigOptionInt(1));
            new_conf.set_key_value("top_shell_layers", new ConfigOptionInt(0));
            new_conf.set_key_value("sparse_infill_density", new ConfigOptionPercent(0));
            new_conf.set_key_value("enable_support", new ConfigOptionBool(false));
            new_conf.set_key_value("enforce_support_layers", new ConfigOptionInt(0));
            new_conf.set_key_value("detect_thin_wall", new ConfigOptionBool(false));
            new_conf.set_key_value("overhang_reverse", new ConfigOptionBool(false));
            new_conf.set_key_value("wall_direction", new ConfigOptionEnum<WallDirection>(WallDirection::Auto));
            new_conf.set_key_value("timelapse_type", new ConfigOptionEnum<TimelapseType>(tlTraditional));
            sparse_infill_density = 0;
            timelapse_type = TimelapseType::tlTraditional;
            support = false;
        }
        else {
            new_conf.set_key_value("spiral_mode", new ConfigOptionBool(false));
        }
        apply(config, &new_conf);
        is_msg_dlg_already_exist = false;
    }

    if (config->opt_bool("alternate_extra_wall") &&
        (config->opt_enum<EnsureVerticalShellThickness>("ensure_vertical_shell_thickness") == evstAll)) {
        wxString msg_text = _(L("Alternate extra wall does't work well when ensure vertical shell thickness is set to All."));

        if (is_global_config)
            msg_text += "\n\n" + _(L("Change these settings automatically?\n"
                                     "Yes - Change ensure vertical shell thickness to Moderate and enable alternate extra wall\n"
                                     "No  - Don't use alternate extra wall"));

        MessageDialog dialog(m_msg_dlg_parent, msg_text, "",
                               wxICON_WARNING | (is_global_config ? wxYES | wxNO : wxOK));
        DynamicPrintConfig new_conf = *config;
        auto answer = dialog.ShowModal();
        if (!is_global_config || answer == wxID_YES) {
            new_conf.set_key_value("ensure_vertical_shell_thickness", new ConfigOptionEnum<EnsureVerticalShellThickness>(evstModerate));
            new_conf.set_key_value("alternate_extra_wall", new ConfigOptionBool(true));
        }
        else {
            new_conf.set_key_value("ensure_vertical_shell_thickness", new ConfigOptionEnum<EnsureVerticalShellThickness>(evstAll));
            new_conf.set_key_value("alternate_extra_wall", new ConfigOptionBool(false));
        }
        apply(config, &new_conf);
    }

    // BBS
    int filament_cnt = wxGetApp().preset_bundle->filament_presets.size();
#if 0
    bool has_wipe_tower = filament_cnt > 1 && config->opt_bool("enable_prime_tower");
    if (has_wipe_tower && (config->opt_bool("adaptive_layer_height") || config->opt_bool("independent_support_layer_height"))) {
        wxString msg_text;
        if (config->opt_bool("adaptive_layer_height") && config->opt_bool("independent_support_layer_height")) {
            msg_text = _(L("Prime tower does not work when Adaptive Layer Height or Independent Support Layer Height is on.\n"
                "Which do you want to keep?\n"
                "YES - Keep Prime Tower\n"
                "NO  - Keep Adaptive Layer Height and Independent Support Layer Height"));
        }
        else if (config->opt_bool("adaptive_layer_height")) {
            msg_text = _(L("Prime tower does not work when Adaptive Layer Height is on.\n"
                "Which do you want to keep?\n"
                "YES - Keep Prime Tower\n"
                "NO  - Keep Adaptive Layer Height"));
        }
        else {
            msg_text = _(L("Prime tower does not work when Independent Support Layer Height is on.\n"
                "Which do you want to keep?\n"
                "YES - Keep Prime Tower\n"
                "NO  - Keep Independent Support Layer Height"));
        }

        MessageDialog dialog(m_msg_dlg_parent, msg_text, "", wxICON_WARNING | wxYES | wxNO);
        is_msg_dlg_already_exist = true;
        auto answer = dialog.ShowModal();

        DynamicPrintConfig new_conf = *config;
        if (answer == wxID_YES) {
            if (config->opt_bool("adaptive_layer_height"))
                 new_conf.set_key_value("adaptive_layer_height", new ConfigOptionBool(false));

            if (config->opt_bool("independent_support_layer_height"))
                new_conf.set_key_value("independent_support_layer_height", new ConfigOptionBool(false));
        }
        else
            new_conf.set_key_value("enable_prime_tower", new ConfigOptionBool(false));

        apply(config, &new_conf);
        is_msg_dlg_already_exist = false;
    }

    // BBS
    if (has_wipe_tower && config->opt_bool("enable_support") && !config->opt_bool("independent_support_layer_height")) {
        double top_gap_raw = config->opt_float("support_top_z_distance");
        //double bottom_gap_raw = config->opt_float("support_bottom_z_distance");
        double top_gap = std::round(top_gap_raw / layer_height) * layer_height;
        //double bottom_gap = std::round(bottom_gap_raw / layer_height) * layer_height;
        if (top_gap != top_gap_raw /* || bottom_gap != bottom_gap_raw*/) {
            DynamicPrintConfig new_conf = *config;
            new_conf.set_key_value("support_top_z_distance", new ConfigOptionFloat(top_gap));
            //new_conf.set_key_value("support_bottom_z_distance", new ConfigOptionFloat(bottom_gap));
            apply(config, &new_conf);

            //wxMessageBox(_L("Support top/bottom Z distance is automatically changed to multiple of layer height."));
        }
    }
#endif

    // Check "enable_support" and "overhangs" relations only on global settings level
    if (is_global_config && config->opt_bool("enable_support")) {
        // Ask only once.
        if (!m_support_material_overhangs_queried) {
            m_support_material_overhangs_queried = true;
            if (!config->opt_bool("detect_overhang_wall")/* != 1*/) {
                //BBS: detect_overhang_wall is setting in develop mode. Enable it directly.
                DynamicPrintConfig new_conf = *config;
                new_conf.set_key_value("detect_overhang_wall", new ConfigOptionBool(true));
                apply(config, &new_conf);
            }
        }
    }
    else {
        m_support_material_overhangs_queried = false;
    }

    if (config->opt_bool("enable_support")) {
        auto   support_type = config->opt_enum<SupportType>("support_type");
        auto   support_style = config->opt_enum<SupportMaterialStyle>("support_style");
        std::set<int> enum_set_normal = { smsDefault, smsGrid, smsSnug };
        std::set<int> enum_set_tree   = { smsDefault, smsTreeSlim, smsTreeStrong, smsTreeHybrid, smsTreeOrganic };
        auto &           set             = is_tree(support_type) ? enum_set_tree : enum_set_normal;
        if (set.find(support_style) == set.end()) {
            DynamicPrintConfig new_conf = *config;
            new_conf.set_key_value("support_style", new ConfigOptionEnum<SupportMaterialStyle>(smsDefault));
            apply(config, &new_conf);
        }

        // NEOTKO_WAVESUPPORT_TAG_UI s225 — NeoWave ships an opinionated, tested default set:
        // a Hollow base capped by a Wave (NeoWave) roof. Coerce the base/interface patterns
        // to that combo (the fields are also disabled in toggle_print_fff_options, so the
        // now-irrelevant alternatives can't be picked and stop cluttering the panel).
        if (support_type == stWaveSupport) {
            DynamicPrintConfig new_conf = *config;
            bool changed = false;
            if (config->opt_enum<SupportMaterialPattern>("support_base_pattern") != smpNone) {
                new_conf.set_key_value("support_base_pattern", new ConfigOptionEnum<SupportMaterialPattern>(smpNone));
                changed = true;
            }
            if (config->opt_enum<SupportMaterialInterfacePattern>("support_interface_pattern") != smipWave) {
                new_conf.set_key_value("support_interface_pattern", new ConfigOptionEnum<SupportMaterialInterfacePattern>(smipWave));
                changed = true;
            }
            // Tested NeoWave default: 2 support wall loops (range [0,2]; stock default 0 = auto).
            if (config->opt_int("tree_support_wall_count") != 2) {
                new_conf.set_key_value("tree_support_wall_count", new ConfigOptionInt(2));
                changed = true;
            }
            if (changed)
                apply(config, &new_conf);
        }
    }

    if (config->option<ConfigOptionPercent>("sparse_infill_density")->value == 100) {
        std::string  sparse_infill_pattern = config->option<ConfigOptionEnum<InfillPattern>>("sparse_infill_pattern")->serialize();
        const auto& top_fill_pattern_values = config->def()->get("top_surface_pattern")->enum_values;
        bool correct_100p_fill = std::find(top_fill_pattern_values.begin(), top_fill_pattern_values.end(), sparse_infill_pattern) != top_fill_pattern_values.end();
        if (!correct_100p_fill) {
            // get sparse_infill_pattern name from enum_labels for using this one at dialog_msg
            const ConfigOptionDef* fill_pattern_def = config->def()->get("sparse_infill_pattern");
            assert(fill_pattern_def != nullptr);
            auto it_pattern = std::find(fill_pattern_def->enum_values.begin(), fill_pattern_def->enum_values.end(), sparse_infill_pattern);
            assert(it_pattern != fill_pattern_def->enum_values.end());
            if (it_pattern != fill_pattern_def->enum_values.end()) {
                wxString msg_text = GUI::format_wxstr(_L("%1% infill pattern doesn't support 100%% density."),
                    _(fill_pattern_def->enum_labels[it_pattern - fill_pattern_def->enum_values.begin()]));
                if (is_global_config)
                    msg_text += "\n" + _L("Switch to rectilinear pattern?\n"
                        "Yes - switch to rectilinear pattern automatically\n"
                        "No  - reset density to default non 100% value automatically") + "\n";
                MessageDialog dialog(m_msg_dlg_parent, msg_text, "",
                    wxICON_WARNING | (is_global_config ? wxYES | wxNO : wxOK));
                DynamicPrintConfig new_conf = *config;
                is_msg_dlg_already_exist = true;
                auto answer = dialog.ShowModal();
                if (is_object_config || answer == wxID_YES) {
                    new_conf.set_key_value("sparse_infill_pattern", new ConfigOptionEnum<InfillPattern>(ipRectilinear));
                    sparse_infill_density = 100;
                }
                else
                    sparse_infill_density = wxGetApp().preset_bundle->prints.get_selected_preset().config.option<ConfigOptionPercent>("sparse_infill_density")->value;
                new_conf.set_key_value("sparse_infill_density", new ConfigOptionPercent(sparse_infill_density));
                apply(config, &new_conf);
                if (cb_value_change)
                    cb_value_change("sparse_infill_density", sparse_infill_density);
                is_msg_dlg_already_exist = false;
            }
        }
    }

    // BBS
    static const char* keys[] = { "support_filament", "support_interface_filament"};
    for (int i = 0; i < sizeof(keys) / sizeof(keys[0]); i++) {
        std::string key = std::string(keys[i]);
        auto* opt = dynamic_cast<ConfigOptionInt*>(config->option(key, false));
        if (opt != nullptr) {
            if (opt->getInt() > filament_cnt) {
                DynamicPrintConfig new_conf = *config;
                new_conf.set_key_value(key, new ConfigOptionInt(0));
                apply(config, &new_conf);
            }
        }
    }

    if (config->opt_enum<SeamScarfType>("seam_slope_type") != SeamScarfType::None &&
        config->get_abs_value("seam_slope_start_height") >= layer_height) {
        const wxString     msg_text = _(L("seam_slope_start_height need to be smaller than layer_height.\nReset to 0."));
        MessageDialog      dialog(m_msg_dlg_parent, msg_text, "", wxICON_WARNING | wxOK);
        DynamicPrintConfig new_conf = *config;
        is_msg_dlg_already_exist    = true;
        dialog.ShowModal();
        new_conf.set_key_value("seam_slope_start_height", new ConfigOptionFloatOrPercent(0, false));
        apply(config, &new_conf);
        is_msg_dlg_already_exist = false;
    }

    // layer_height shouldn't be equal to zero
    float skin_depth = config->opt_float("skin_infill_depth");
    if (config->opt_float("infill_lock_depth") > skin_depth) {
        const wxString     msg_text = _(L("Lock depth should smaller than skin depth.\nReset to 50% of skin depth."));
        MessageDialog      dialog(m_msg_dlg_parent, msg_text, "", wxICON_WARNING | wxOK);
        DynamicPrintConfig new_conf = *config;
        is_msg_dlg_already_exist    = true;
        dialog.ShowModal();
        new_conf.set_key_value("infill_lock_depth", new ConfigOptionFloat(skin_depth / 2));
        apply(config, &new_conf);
        is_msg_dlg_already_exist = false;
    }
    
    bool have_arachne = config->opt_enum<PerimeterGeneratorType>("wall_generator") == PerimeterGeneratorType::Arachne;
    if (config->opt_enum<FuzzySkinMode>("fuzzy_skin_mode") != FuzzySkinMode::Displacement && !have_arachne) {
        wxString msg_text = _(L("Both [Extrusion] and [Combined] modes of Fuzzy Skin require the Arachne Wall Generator to be enabled."));
        msg_text += "\n\n" + _(L("Change these settings automatically?\n"
                                    "Yes - Enable Arachne Wall Generator\n"
                                    "No  - Disable Arachne Wall Generator and set [Displacement] mode of the Fuzzy Skin"));
        MessageDialog dialog(m_msg_dlg_parent, msg_text, "", wxICON_WARNING | wxYES | wxNO);
        DynamicPrintConfig new_conf = *config;
        is_msg_dlg_already_exist = true;
        auto answer = dialog.ShowModal();
        if (answer == wxID_YES)
            new_conf.set_key_value("wall_generator", new ConfigOptionEnum<PerimeterGeneratorType>(PerimeterGeneratorType::Arachne));
        else 
            new_conf.set_key_value("fuzzy_skin_mode", new ConfigOptionEnum<FuzzySkinMode>(FuzzySkinMode::Displacement));
        apply(config, &new_conf);
        is_msg_dlg_already_exist = false;
    }

    // NEOTKO_LIBRE_TAG — s130 port: warn if Neotko multi-tool features are active but
    // Prime Tower is disabled. We do NOT force enable_prime_tower — user opts in.
    // has() before opt_bool() is null-safe (config may be local_config).
    {
        const bool neotko_multi_tool =
            (config->has("multipass_enabled")             && config->opt_bool("multipass_enabled")) ||
            (config->has("penultimate_multipass_enabled") && config->opt_bool("penultimate_multipass_enabled")) ||
            (config->has("multipass_path_gradient")       && config->opt_bool("multipass_path_gradient")) ||
            (config->has("interlayer_colormix_enabled")   && config->opt_bool("interlayer_colormix_enabled"));

        const bool prime_tower_off = !config->opt_bool("enable_prime_tower");

        if (neotko_multi_tool && prime_tower_off && !is_msg_dlg_already_exist) {
            MessageDialog dialog(m_msg_dlg_parent,
                _L("MultiPass / ColorStitch / PathBlend require Prime Tower for correct purging between tools.\n"
                   "Do you want to enable Prime Tower now?"),
                _L("Prime Tower required"),
                wxICON_WARNING | wxYES | wxNO);
            is_msg_dlg_already_exist = true;
            const auto answer = dialog.ShowModal();
            is_msg_dlg_already_exist = false;

            if (answer == wxID_YES) {
                DynamicPrintConfig new_conf = *config;
                new_conf.set_key_value("enable_prime_tower", new ConfigOptionBool(true));
                apply(config, &new_conf);
            }
        }
    }

    // NEOTKO_NEOSTROKE_TAG s335 — CANDADO DE DEPURACIÓN de NeoStroke, el mismo de Bump Mapping.
    // NeoStroke se publica, pero no imprime estable: hay que conocer el sistema antes de mandarlo a
    // la máquina. Dos llaves y las dos a la vez — LibreMode encendido y el canal
    // `ORCA_DEBUG_NEOSTROKE` (o `ORCA_DEBUG_ALL`).
    // 🚨 Se avisa y se REVIERTE, no se esconde la entrada del desplegable. Esconderla haría falta
    //    tocar `print_config_def`, que es `const` (un `const_cast` sobre eso es comportamiento
    //    indefinido, y el objeto puede estar en memoria de sólo lectura). Y avisar es además mejor:
    //    una entrada que desaparece deja al usuario buscándola, mientras que este diálogo es justo
    //    donde toca decirle por qué está cerrado y qué riesgo corre al abrirlo.
    if (config->has("wall_generator")
        && config->opt_enum<PerimeterGeneratorType>("wall_generator") == PerimeterGeneratorType::NeoStroke
        && !is_msg_dlg_already_exist)
    {
        // 🚨 `neotko_libre_mode` (el interruptor VIVO de la barra), la MISMA clave que lee el motor
        //    en NeoArachnePlan. Con `neotko_libre_enabled` (el maestro de Preferencias) los dos
        //    candados podían discrepar: maestro encendido pero interruptor apagado dejaba elegir
        //    NeoStroke aquí y el motor lo rechazaba en silencio.
        // NEOTKO_NEOSTROKE_TAG s336 — UNA sola llave: la casilla de Preferencias (o la variable, que
        //    abre el mismo canal). LibreMode ya NO cuenta: dos llaves a la vez era la trampa en la que
        //    caía él (variable puesta, interruptor de la barra apagado, y el aviso sin decir cuál faltaba).
        const bool ns_gate_open = NeoDebug::enabled(NeoDebug::NEOSTROKE);
        if (!ns_gate_open) {
            MessageDialog dialog(m_msg_dlg_parent,
                _L("NeoStroke is a work in progress and is locked behind debug mode.\n\n"
                   "Prints with it are not stable, and it takes a good understanding of how the "
                   "wall engine works to get a usable result. To unlock it, tick \"Enable NeoStroke "
                   "wall generator (unstable)\" in Preferences (Neotko section). It applies right away, "
                   "no restart needed.\n\n"
                   "Switch the wall generator back to Arachne?"),
                _L("NeoStroke — debug mode only"), wxICON_WARNING | wxYES | wxNO);
            is_msg_dlg_already_exist = true;
            const auto ans = dialog.ShowModal();
            is_msg_dlg_already_exist = false;
            if (ans == wxID_YES) {
                DynamicPrintConfig nc = *config;
                nc.set_key_value("wall_generator",
                    new ConfigOptionEnum<PerimeterGeneratorType>(PerimeterGeneratorType::Arachne));
                apply(config, &nc);
            }
        }
    }

    // NEOTKO_NEOARACHNE_TAG Inc1 (port s134) — validate the NeoArachne wall-source combo and Edge
    // Closure invariants. Runs on a possibly-SPARSE per-object config → guard EVERY opt_* read with
    // config->has() (bare opt_enum on a missing key crashes). The neoarachne_* keys travel together,
    // so a has() on a few gates the whole block.
    if (config->has("wall_generator")
        && config->opt_enum<PerimeterGeneratorType>("wall_generator") == PerimeterGeneratorType::NeoArachne
        && config->has("neoarachne_outer_wall")
        && config->has("neoarachne_inner_walls")
        && config->has("neoarachne_min_bead_width_pct")
        && config->has("neoarachne_min_feature_size_pct")
        && !is_msg_dlg_already_exist)
    {
        const auto outer = config->opt_enum<NeoArachneWallSource>("neoarachne_outer_wall");
        const auto inner = config->opt_enum<NeoArachneWallSource>("neoarachne_inner_walls");

        // (1) outer = Off is meaningless — every part needs at least one outer.
        if (outer == NeoArachneWallSource::Off) {
            MessageDialog dialog(m_msg_dlg_parent,
                _L("NeoArachne — outer wall set to Off is not allowed. Reset to Classic?"),
                _L("NeoArachne — invalid combo"), wxICON_WARNING | wxYES | wxNO);
            is_msg_dlg_already_exist = true;
            const auto ans = dialog.ShowModal();
            is_msg_dlg_already_exist = false;
            if (ans == wxID_YES) {
                DynamicPrintConfig nc = *config;
                nc.set_key_value("neoarachne_outer_wall",
                    new ConfigOptionEnum<NeoArachneWallSource>(NeoArachneWallSource::Classic));
                apply(config, &nc);
            }
        }
        // (2) outer = Arachne* + inner = Classic breaks Arachne's whole-slab beading.
        // NEOTKO_NEOSTROKE_TAG C1 (s325) — NeoStroke es interior propio sobre muro exterior Classic:
        // con un exterior Arachne el combo es el mismo inválido que con Classic dentro.
        else if ((outer == NeoArachneWallSource::ArachneStock || outer == NeoArachneWallSource::ArachneNeotkoEdge)
                 && (inner == NeoArachneWallSource::Classic || inner == NeoArachneWallSource::NeoStroke))
        {
            MessageDialog dialog(m_msg_dlg_parent,
                _L("NeoArachne — outer = Arachne with inner = Classic is unsupported "
                   "(Arachne's beading needs the whole slab). Switch inner to match outer?"),
                _L("NeoArachne — invalid combo"), wxICON_WARNING | wxYES | wxNO);
            is_msg_dlg_already_exist = true;
            const auto ans = dialog.ShowModal();
            is_msg_dlg_already_exist = false;
            if (ans == wxID_YES) {
                DynamicPrintConfig nc = *config;
                nc.set_key_value("neoarachne_inner_walls",
                    new ConfigOptionEnum<NeoArachneWallSource>(outer));
                apply(config, &nc);
            }
        }

        // (3) Edge Closure invariant: min_feature_size_pct must be ≤ min_bead_width_pct.
        // Read through the virtual getFloat() of the base ConfigOption — the non-const opt_float
        // template is exact-type-match and returns nullptr for ConfigOptionPercent (crash).
        const ConfigOption* min_bead_opt = config->option("neoarachne_min_bead_width_pct");
        const ConfigOption* min_feat_opt = config->option("neoarachne_min_feature_size_pct");
        if (min_bead_opt && min_feat_opt) {
            const double min_bead = min_bead_opt->getFloat();
            const double min_feat = min_feat_opt->getFloat();
            if (min_feat > min_bead) {
                // Silent swap (the relationship is non-obvious — no dialog spam).
                DynamicPrintConfig nc = *config;
                nc.set_key_value("neoarachne_min_feature_size_pct", new ConfigOptionPercent(min_bead));
                nc.set_key_value("neoarachne_min_bead_width_pct",   new ConfigOptionPercent(min_feat));
                apply(config, &nc);
            }
        }
    }
}

void ConfigManipulation::apply_null_fff_config(DynamicPrintConfig *config, std::vector<std::string> const &keys, std::map<ObjectBase *, ModelConfig *> const &configs)
{
    for (auto &k : keys) {
        if (/*k == "adaptive_layer_height" || */ k == "independent_support_layer_height" || k == "enable_support" ||
            k == "detect_thin_wall" || k == "tree_support_adaptive_layer_height")
            config->set_key_value(k, new ConfigOptionBool(true));
        else if (k == "wall_loops")
            config->set_key_value(k, new ConfigOptionInt(0));
        else if (k == "top_shell_layers" || k == "enforce_support_layers")
            config->set_key_value(k, new ConfigOptionInt(1));
        else if (k == "sparse_infill_density") {
            double v = config->option<ConfigOptionPercent>(k)->value;
            for (auto &c : configs) {
                auto o = c.second->get().option<ConfigOptionPercent>(k);
                if (o && o->value > v) v = o->value;
            }
            config->set_key_value(k, new ConfigOptionPercent(v)); // sparse_infill_pattern
        }
        else if (k == "detect_overhang_wall")
            config->set_key_value(k, new ConfigOptionBool(false));
        else if (k == "sparse_infill_pattern")
            config->set_key_value(k, new ConfigOptionEnum<InfillPattern>(ipGrid));
    }
}

void ConfigManipulation::toggle_print_fff_options(DynamicPrintConfig *config, const bool is_global_config, size_t flow_variant_index)
{
    PresetBundle *preset_bundle  = wxGetApp().preset_bundle;

    auto gcflavor = preset_bundle->printers.get_edited_preset().config.option<ConfigOptionEnum<GCodeFlavor>>("gcode_flavor")->value;
    const bool bSEMM = preset_bundle->printers.get_edited_preset().config.opt_bool("single_extruder_multi_material");

    auto process_flow_float = [config, flow_variant_index](const char *key, double fallback) {
        const auto *option = config->option<ConfigOptionFloats>(key);
        if (option == nullptr || option->values.empty())
            return fallback;
        return option->get_at(std::min(flow_variant_index, option->values.size() - 1));
    };

    bool have_volumetric_extrusion_rate_slope = process_flow_float("max_volumetric_extrusion_rate_slope", 0) > 0;
    float have_volumetric_extrusion_rate_slope_segment_length = process_flow_float("max_volumetric_extrusion_rate_slope_segment_length", 0);
    toggle_field("enable_arc_fitting", !have_volumetric_extrusion_rate_slope);
    toggle_line("max_volumetric_extrusion_rate_slope_segment_length", have_volumetric_extrusion_rate_slope);
    toggle_line("extrusion_rate_smoothing_external_perimeter_only", have_volumetric_extrusion_rate_slope);
    if(have_volumetric_extrusion_rate_slope) config->set_key_value("enable_arc_fitting", new ConfigOptionBool(false));
    if(have_volumetric_extrusion_rate_slope_segment_length < 0.5) {
        DynamicPrintConfig new_conf = *config;
        new_conf.set_key_value("max_volumetric_extrusion_rate_slope_segment_length", new ConfigOptionFloats { 1. });
        apply(config, &new_conf);
    }

    bool have_perimeters = config->opt_int("wall_loops") > 0;
    for (auto el : { "extra_perimeters_on_overhangs", "ensure_vertical_shell_thickness", "detect_thin_wall", "detect_overhang_wall",
        "seam_position", "staggered_inner_seams", "wall_sequence", "outer_wall_line_width",
        "inner_wall_speed", "outer_wall_speed", "small_perimeter_speed", "small_perimeter_threshold" })
        toggle_field(el, have_perimeters);

    // NEOTKO_FACEWALLS_TAG 22-dic: sólo Classic y con muros
    toggle_line("inner_face_wall_loops", have_perimeters && config->opt_enum<PerimeterGeneratorType>("wall_generator") == PerimeterGeneratorType::Classic);

    bool have_infill = config->option<ConfigOptionPercent>("sparse_infill_density")->value > 0;
    // sparse_infill_filament uses the same logic as in Print::extruders()
    for (auto el : { "sparse_infill_pattern", "infill_combination",
        "minimum_sparse_infill_area", "infill_anchor_max","infill_shift_step","sparse_infill_rotate_template","symmetric_infill_y_axis"})
        toggle_line(el, have_infill);
    // NeotkoLIBRE — 3-dic: el interruptor solo se ve en LibreMode; encendido, el umbral queda gris.
    {
        const bool libre_ms = wxGetApp().app_config->get_bool("neotko_libre_mode");
        toggle_line("neotko_disable_min_sparse_area", have_infill && libre_ms);
        const bool kill_ms = libre_ms && config->has("neotko_disable_min_sparse_area") && config->opt_bool("neotko_disable_min_sparse_area");
        toggle_field("minimum_sparse_infill_area", !kill_ms);
        // NeotkoLIBRE — 10-dic: «Force solid continuity» solo en LibreMode y NUNCA en Global
        // (objeto / pieza / rango de altura). Sin capas en "Insert solid layers" actúa sola (SolidContinuity.hpp).
        toggle_line("neotko_force_solid_continuity", libre_ms && !is_global_config);
    }

    bool have_combined_infill = config->opt_bool("infill_combination") && have_infill;
    toggle_line("infill_combination_max_layer_height", have_combined_infill);

    // Infill patterns that support multiline infill.
    InfillPattern pattern = config->opt_enum<InfillPattern>("sparse_infill_pattern");
    bool          have_multiline_infill_pattern = pattern == ipGyroid || pattern == ipGrid || pattern == ipRectilinear || pattern == ipTpmsD || pattern == ipTpmsFK || pattern == ipCrossHatch || pattern == ipHoneycomb || pattern == ipLateralLattice || pattern == ipLateralHoneycomb ||
                                                  pattern == ipCubic || pattern == ipStars || pattern == ipAlignedRectilinear || pattern == ipLightning || pattern == ip3DHoneycomb || pattern == ipAdaptiveCubic || pattern == ipSupportCubic;
    toggle_line("fill_multiline", have_multiline_infill_pattern);

    // If the infill pattern does not support multiline infill, set fill_multiline to 1.
    if (!have_multiline_infill_pattern) {
        DynamicPrintConfig new_conf = *config;
        new_conf.set_key_value("fill_multiline", new ConfigOptionInt(1));
        apply(config, &new_conf);
    }

    // Hide infill anchor max if sparse_infill_pattern is not line or if sparse_infill_pattern is line but infill_anchor_max is 0.
    bool infill_anchor = config->opt_enum<InfillPattern>("sparse_infill_pattern") != ipLine;
    toggle_field("infill_anchor_max",infill_anchor);

    // Only allow configuration of open anchors if the anchoring is enabled.
    bool has_infill_anchors = have_infill && config->option<ConfigOptionFloatOrPercent>("infill_anchor_max")->value > 0 && infill_anchor;
    toggle_field("infill_anchor", has_infill_anchors);

    //cross zag
    bool is_cross_zag = config->option<ConfigOptionEnum<InfillPattern>>("sparse_infill_pattern")->value == InfillPattern::ipCrossZag;
    bool is_locked_zig = config->option<ConfigOptionEnum<InfillPattern>>("sparse_infill_pattern")->value == InfillPattern::ipLockedZag;

    toggle_line("infill_shift_step", is_cross_zag || is_locked_zig);
    
    for (auto el : { "skeleton_infill_density", "skin_infill_density", "infill_lock_depth", "skin_infill_depth","skin_infill_line_width", "skeleton_infill_line_width" })
        toggle_line(el, is_locked_zig);

    bool is_zig_zag = config->option<ConfigOptionEnum<InfillPattern>>("sparse_infill_pattern")->value == InfillPattern::ipZigZag;

    toggle_line("symmetric_infill_y_axis", is_zig_zag || is_cross_zag || is_locked_zig);

    bool has_spiral_vase         = config->opt_bool("spiral_mode");
    toggle_line("spiral_mode_smooth", has_spiral_vase);
    NEOTKO_PRIVATE_SPECIAL_MODE_TOGGLE_LINES(config)
    toggle_line("spiral_mode_max_xy_smoothing", has_spiral_vase && config->opt_bool("spiral_mode_smooth"));
    toggle_line("spiral_starting_flow_ratio", has_spiral_vase);
    toggle_line("spiral_finishing_flow_ratio", has_spiral_vase);
    bool has_top_shell    = config->opt_int("top_shell_layers") > 0 || (has_spiral_vase && config->opt_int("bottom_shell_layers") > 1);
    bool has_bottom_shell = config->opt_int("bottom_shell_layers") > 0;
    bool has_solid_infill = has_top_shell || has_bottom_shell;
    toggle_field("top_surface_pattern", has_top_shell);
    toggle_field("bottom_surface_pattern", has_bottom_shell);
    toggle_field("top_surface_density", has_top_shell);
    toggle_field("bottom_surface_density", has_bottom_shell);

    for (auto el : { "infill_direction", "sparse_infill_line_width", "fill_multiline","gap_fill_target","filter_out_gap_fill","infill_wall_overlap",
        "sparse_infill_speed", "bridge_speed", "internal_bridge_speed", "bridge_angle", "internal_bridge_angle",
        "solid_infill_direction", "solid_infill_rotate_template", "internal_solid_infill_pattern", "solid_infill_filament",
        })
        toggle_field(el, have_infill || has_solid_infill);

    toggle_field("top_shell_thickness", ! has_spiral_vase && has_top_shell);
    toggle_field("bottom_shell_thickness", ! has_spiral_vase && has_bottom_shell);

    toggle_field("wall_direction", !has_spiral_vase);

    // Gap fill is newly allowed in between perimeter lines even for empty infill (see GH #1476).
    toggle_field("gap_infill_speed", have_perimeters);

    for (auto el : { "top_surface_line_width", "top_surface_speed" })
        toggle_field(el, has_top_shell);

    bool have_default_acceleration = process_flow_float("default_acceleration", 0) > 0;

    for (auto el : {"outer_wall_acceleration", "inner_wall_acceleration", "initial_layer_acceleration",
        "top_surface_acceleration", "travel_acceleration", "first_layer_travel_acceleration",
        "bridge_acceleration", "sparse_infill_acceleration", "internal_solid_infill_acceleration"})
        toggle_field(el, have_default_acceleration);

    bool have_default_jerk = process_flow_float("default_jerk", 0) > 0;

    for (auto el : { "outer_wall_jerk", "inner_wall_jerk", "initial_layer_jerk", "top_surface_jerk", "travel_jerk", "first_layer_travel_jerk", "infill_jerk"})
        toggle_field(el, have_default_jerk);

    toggle_line("default_junction_deviation", gcflavor == gcfMarlinFirmware);

    bool have_skirt = config->opt_int("skirt_loops") > 0;
    toggle_field("skirt_height", have_skirt && config->opt_enum<DraftShield>("draft_shield") != dsEnabled);
    toggle_line("single_loop_draft_shield", have_skirt); // ORCA: Display one wall if skirt enabled
    for (auto el : {"skirt_type", "min_skirt_length", "skirt_distance", "skirt_start_angle", "skirt_speed", "draft_shield"})
        toggle_field(el, have_skirt);

    bool have_brim = (config->opt_enum<BrimType>("brim_type") != btNoBrim);
    toggle_field("brim_object_gap", have_brim);
    bool have_brim_width = (config->opt_enum<BrimType>("brim_type") != btNoBrim) && config->opt_enum<BrimType>("brim_type") != btAutoBrim &&
                           config->opt_enum<BrimType>("brim_type") != btPainted;
    toggle_field("brim_width", have_brim_width);
    // wall_filament uses the same logic as in Print::extruders()
    toggle_field("wall_filament", have_perimeters || have_brim);

    bool have_brim_ear = (config->opt_enum<BrimType>("brim_type") == btEar);
    const auto brim_width = config->opt_float("brim_width");
    // disable brim_ears_max_angle and brim_ears_detection_length if brim_width is 0
    toggle_field("brim_ears_max_angle", brim_width > 0.0f);
    toggle_field("brim_ears_detection_length", brim_width > 0.0f);
    // hide brim_ears_max_angle and brim_ears_detection_length if brim_ear is not selected
    toggle_line("brim_ears_max_angle", have_brim_ear);
    toggle_line("brim_ears_detection_length", have_brim_ear);

    // Hide Elephant foot compensation layers if elefant_foot_compensation is not enabled
    toggle_line("elefant_foot_compensation_layers", config->opt_float("elefant_foot_compensation") > 0);

    bool have_raft = config->opt_int("raft_layers") > 0;
    bool have_support_material = config->opt_bool("enable_support") || have_raft;

    SupportType support_type = config->opt_enum<SupportType>("support_type");
    bool have_support_interface = config->opt_int("support_interface_top_layers") > 0 || config->opt_int("support_interface_bottom_layers") > 0;
    bool have_support_soluble = have_support_material && config->opt_float("support_top_z_distance") == 0;
    auto support_style = config->opt_enum<SupportMaterialStyle>("support_style");
    for (auto el : { "support_style", "support_base_pattern",
        "support_base_pattern_spacing", "support_expansion", "support_angle",
        "support_interface_pattern", "support_interface_top_layers", "support_interface_bottom_layers",
        "bridge_no_support", "max_bridge_length", "support_top_z_distance", "support_bottom_z_distance",
        "support_type", "support_on_build_plate_only", "support_critical_regions_only", "support_interface_not_for_body",
        "support_object_xy_distance", "support_object_first_layer_gap"/*, "independent_support_layer_height"*/})
        toggle_field(el, have_support_material);
    toggle_field("support_threshold_angle", have_support_material && is_auto(support_type));
    toggle_field("support_threshold_overlap", config->opt_int("support_threshold_angle") == 0 && have_support_material && is_auto(support_type));
    //toggle_field("support_closing_radius", have_support_material && support_style == smsSnug);

    // NEOTKO_WAVESUPPORT_TAG_UI s225 — NeoWave locks its base/interface pattern to the tested
    // Hollow + Wave combo (coerced in update_print_fff_config), so grey the two fields out to
    // remove the now-irrelevant choices from the panel.
    if (have_support_material && support_type == stWaveSupport) {
        toggle_field("support_base_pattern", false);
        toggle_field("support_interface_pattern", false);
    }

    // NEOTKO_WAVESUPPORT_TAG_VARIANTS — Fase 4c: the Wave roof variant controls apply only to the
    // NeoWave roof (support type NeoWave + interface pattern Wave). smipWave itself is only selectable
    // under LibreMode, so gating on it implicitly respects the LibreMode Tier-B gate.
    bool have_wave_roof = have_support_material && support_type == stWaveSupport &&
        config->opt_enum<SupportMaterialInterfacePattern>("support_interface_pattern") == smipWave;
    toggle_line("wavesupport_roof_pattern", have_wave_roof);
    toggle_line("wavesupport_roof_order",   have_wave_roof);
    toggle_line("wavesupport_roof_reverse", have_wave_roof);
    toggle_line("wavesupport_wall_loops",   have_wave_roof);

    bool support_is_tree = config->opt_bool("enable_support") && is_tree(support_type);
    bool support_is_normal_tree = support_is_tree && support_style != smsTreeOrganic &&
    // Orca: use organic as default
    support_style != smsDefault;
    bool support_is_organic = support_is_tree && !support_is_normal_tree;
    // settings shared by normal and organic trees
    for (auto el : {"tree_support_branch_angle", "tree_support_branch_distance", "tree_support_branch_diameter" })
        toggle_line(el, support_is_normal_tree);
    // settings specific to normal trees
    for (auto el : {"tree_support_auto_brim", "tree_support_brim_width", "tree_support_adaptive_layer_height"})
        toggle_line(el, support_is_normal_tree);
    // settings specific to organic trees
    for (auto el : {"tree_support_branch_angle_organic", "tree_support_branch_distance_organic", "tree_support_branch_diameter_organic", "tree_support_angle_slow", "tree_support_tip_diameter", "tree_support_top_rate", "tree_support_branch_diameter_angle"})
        toggle_line(el, support_is_organic);

    toggle_field("tree_support_brim_width", support_is_tree && !config->opt_bool("tree_support_auto_brim"));
    // non-organic tree support use max_bridge_length instead of bridge_no_support
    toggle_line("max_bridge_length", support_is_normal_tree);
    toggle_line("bridge_no_support", !support_is_normal_tree);
    toggle_line("support_critical_regions_only", is_auto(support_type) && support_is_tree);

    for (auto el : { "support_interface_filament",
        "support_interface_loop_pattern", "support_bottom_interface_spacing" })
        toggle_field(el, have_support_material && have_support_interface);

    bool can_ironing_support = have_raft || (have_support_material && config->opt_int("support_interface_top_layers") > 0);
    toggle_field("support_ironing", can_ironing_support);
    bool has_support_ironing = can_ironing_support && config->opt_bool("support_ironing");
    for (auto el : {"support_ironing_pattern", "support_ironing_flow", "support_ironing_spacing" })
        toggle_line(el, has_support_ironing);
    // Orca: Force solid support interface when using support ironing
    toggle_field("support_interface_spacing", have_support_material && have_support_interface && !has_support_ironing);

    bool have_skirt_height = have_skirt &&
    (config->opt_int("skirt_height") > 1 || config->opt_enum<DraftShield>("draft_shield") != dsEnabled);
    toggle_line("support_speed", have_support_material || have_skirt_height);
    toggle_line("support_interface_speed", have_support_material && have_support_interface);

    // BBS
    //toggle_field("support_material_synchronize_layers", have_support_soluble);

    toggle_field("inner_wall_line_width", have_perimeters || have_skirt || have_brim);
    toggle_field("support_filament", have_support_material || have_skirt);

    toggle_line("raft_contact_distance", have_raft && !have_support_soluble);

    // Orca: Raft, grid, snug and organic supports use these two parameters to control the size & density of the "brim"/flange
    for (auto el : { "raft_first_layer_expansion", "raft_first_layer_density"})
        toggle_field(el, have_support_material && !(support_is_normal_tree && !have_raft));

    bool has_ironing = (config->opt_enum<IroningType>("ironing_type") != IroningType::NoIroning);
    for (auto el : { "ironing_pattern", "ironing_flow", "ironing_spacing", "ironing_angle", "ironing_inset"})
        toggle_line(el, has_ironing);
    
    toggle_line("ironing_speed", has_ironing || has_support_ironing);

    bool have_sequential_printing = (config->opt_enum<PrintSequence>("print_sequence") == PrintSequence::ByObject);
    // for (auto el : { "extruder_clearance_radius", "extruder_clearance_height_to_rod", "extruder_clearance_height_to_lid" })
    //     toggle_field(el, have_sequential_printing);
    toggle_field("print_order", !have_sequential_printing);

    toggle_field("single_extruder_multi_material", !is_BBL_Printer);

    toggle_field("ooze_prevention", !bSEMM);
    bool have_ooze_prevention = config->opt_bool("ooze_prevention");
    toggle_line("standby_temperature_delta", have_ooze_prevention);
    toggle_line("preheat_time", have_ooze_prevention);
    int preheat_steps = config->opt_int("preheat_steps");
    toggle_line("preheat_steps", have_ooze_prevention && (preheat_steps > 0));

    bool have_prime_tower = config->opt_bool("enable_prime_tower");
    for (auto el : { "prime_tower_width", "prime_tower_brim_width"})
        toggle_line(el, have_prime_tower);

    for (auto el : {"wall_filament", "sparse_infill_filament", "solid_infill_filament", "wipe_tower_filament"})
        toggle_line(el, !bSEMM);

    std::string printer_model = wxGetApp().preset_bundle->printers.get_edited_preset().config.opt_string("printer_model");
    bool is_tower_interface_supported = printer_model.find("Snapmaker U1") != std::string::npos;
    toggle_line("enable_tower_interface_features", have_prime_tower && is_tower_interface_supported);
    toggle_line("enable_tower_interface_cooldown_during_tower",
                have_prime_tower && is_tower_interface_supported && config->opt_bool("enable_tower_interface_features"));

    bool purge_in_primetower = preset_bundle->printers.get_edited_preset().config.opt_bool("purge_in_prime_tower");

    for (auto el : {"wipe_tower_cone_angle",
                    "wipe_tower_extra_spacing", "wipe_tower_max_purge_speed",
                    "wipe_tower_wall_type",
                    "wipe_tower_extra_rib_length","wipe_tower_rib_width","wipe_tower_fillet_wall",
                    "wipe_tower_bridging", "wipe_tower_extra_flow",
                    "wipe_tower_no_sparse_layers"})
      toggle_line(el, have_prime_tower && !is_BBL_Printer);

    const bool local_z_dithering_enabled =
        config->has("dithering_local_z_mode") && config->option("dithering_local_z_mode") != nullptr &&
        config->opt_bool("dithering_local_z_mode");
    toggle_line("dithering_local_z_whole_objects", local_z_dithering_enabled);
    toggle_line("dithering_local_z_infill", local_z_dithering_enabled);
    toggle_line("dithering_local_z_direct_multicolor", local_z_dithering_enabled);

    WipeTowerWallType wipe_tower_wall_type = config->opt_enum<WipeTowerWallType>("wipe_tower_wall_type");
    toggle_line("wipe_tower_cone_angle", have_prime_tower && !is_BBL_Printer && wipe_tower_wall_type == WipeTowerWallType::wtwCone);
    // With the private tower type the rib size is not the user's: both lines hidden.
    const bool rib_size_hidden = config->has("neotko_tower_type") &&
        config->opt_enum<NeoTowerType>("neotko_tower_type") == NeoTowerType::nttPrivate;
    toggle_line("wipe_tower_extra_rib_length", have_prime_tower && !is_BBL_Printer && wipe_tower_wall_type == WipeTowerWallType::wtwRib && !rib_size_hidden);
    toggle_line("wipe_tower_rib_width", have_prime_tower && !is_BBL_Printer && wipe_tower_wall_type == WipeTowerWallType::wtwRib && !rib_size_hidden);
    toggle_line("wipe_tower_fillet_wall", have_prime_tower && !is_BBL_Printer && wipe_tower_wall_type == WipeTowerWallType::wtwRib);
    
    // The private tower type keeps its own width with Rib.
    toggle_field("prime_tower_width", have_prime_tower && (wipe_tower_wall_type != WipeTowerWallType::wtwRib ||
        (config->has("neotko_tower_type") && config->opt_enum<NeoTowerType>("neotko_tower_type") == NeoTowerType::nttPrivate)));

    toggle_line("wipe_tower_wall_gap", have_prime_tower);
    toggle_line("prime_tower_enable_framework", have_prime_tower);
    toggle_line("prime_tower_brim_chamfer_max_width", have_prime_tower);
    toggle_line("prime_tower_brim_chamfer", have_prime_tower);

    toggle_line("single_extruder_multi_material_priming", !bSEMM && have_prime_tower && !is_BBL_Printer);

    // NEOTKO_NEOTOWER_TAG s104 — s130 port: tower type selector + NeoTower-only options.
    // zigurat/compaction only make sense when the NeoTower planner is selected.
    {
        const bool show_tower_type = have_prime_tower && !is_BBL_Printer;
        toggle_line("neotko_tower_type", show_tower_type);
        // The private tower type runs on the NeoTower planner: its options apply too.
        const bool is_neotower = show_tower_type &&
            (config->opt_enum<NeoTowerType>("neotko_tower_type") == NeoTowerType::nttNeoTower ||
             config->opt_enum<NeoTowerType>("neotko_tower_type") == NeoTowerType::nttPrivate);
        // The zigurat is NeoTower's own: hidden (and off, NeoWipeTower.cpp) with the private tower type.
        toggle_line("neotower_zigurat", is_neotower &&
            config->opt_enum<NeoTowerType>("neotko_tower_type") != NeoTowerType::nttPrivate);
        toggle_line("neotower_purge_compaction", is_neotower);
        // The private tower's own lines, only for it.
        const bool is_private_tower = show_tower_type &&
            config->opt_enum<NeoTowerType>("neotko_tower_type") == NeoTowerType::nttPrivate;
        // NEOTKO_NEOTOWER_TAG s310. Shown with the private tower type too (s359).
        toggle_line("neotower_no_ramming", is_neotower);
        NEOTKO_PRIVATE_TOWER_TOGGLE_LINES(config, is_private_tower)
        // The private tower type purges "Prime volume" on every toolchange, and the
        // Classic tower cannot print Sandwich at all (s361): the knob is NeoTower's only.
        toggle_line("multipass_prime_volume", is_neotower && !is_private_tower);
        // NEOTKO_NEOTOWER_TAG — Variable layer height (Experimental): visible whenever the
        // NeoTower planner is selected. s361: no longer locked to LibreMode.
        toggle_line("neotower_variable_layer_height", is_neotower);
        toggle_field("neotower_variable_layer_height", is_neotower);
        // NEOTKO_GRAVITY_TAG s363 — «Stacked objects: real layers» hangs from the line above.
        toggle_line("neotko_stacked_real_layers", is_neotower && config->opt_bool("neotower_variable_layer_height"));
    }

    toggle_line("prime_volume",have_prime_tower && (!purge_in_primetower || !bSEMM));

    for (auto el : {"flush_into_infill", "flush_into_support", "flush_into_objects"})
        toggle_field(el, have_prime_tower);

    bool have_avoid_crossing_perimeters = config->opt_bool("reduce_crossing_wall");
    toggle_line("max_travel_detour_distance", have_avoid_crossing_perimeters);

    bool has_overhang_speed = config->opt_bool("enable_overhang_speed", 0);
    for (auto el : {"overhang_1_4_speed", "overhang_2_4_speed", "overhang_3_4_speed", "overhang_4_4_speed"})
        toggle_line(el, has_overhang_speed);

    toggle_line("slowdown_for_curled_perimeters", has_overhang_speed);

    // NEOTKO_OVERHANGSHADOW_TAG / NeotkoLIBRE — Tier B: the whole block is invisible with LibreMode
    // OFF, and the two numeric sub-options only show once the toggle itself is on. Reading
    // app_config here mirrors the NeoArachne gate a few lines below (LIBREMODE.md §2.3).
    const bool libre_active_shadow = wxGetApp().app_config->get_bool("neotko_libre_mode");
    const bool has_overhang_shadow = libre_active_shadow && has_overhang_speed;
    toggle_line("overhang_shadow_inner_wall", has_overhang_shadow);
    const bool shadow_on = has_overhang_shadow && config->has("overhang_shadow_inner_wall")
                        && config->opt_bool("overhang_shadow_inner_wall");
    for (auto el : { "overhang_shadow_speed_ratio", "overhang_shadow_distance" })
        toggle_line(el, shadow_on);

    toggle_line("flush_into_objects", !is_global_config);

    toggle_line("support_interface_not_for_body",config->opt_int("support_interface_filament")&&!config->opt_int("support_filament"));

    NoiseType fuzzy_skin_noise_type = config->opt_enum<NoiseType>("fuzzy_skin_noise_type");
    toggle_line("fuzzy_skin_scale", fuzzy_skin_noise_type != NoiseType::Classic);
    toggle_line("fuzzy_skin_octaves", fuzzy_skin_noise_type != NoiseType::Classic && fuzzy_skin_noise_type != NoiseType::Voronoi);
    toggle_line("fuzzy_skin_persistence", fuzzy_skin_noise_type == NoiseType::Perlin || fuzzy_skin_noise_type == NoiseType::Billow);

    // NEOTKO_TEXTUREBUMP_TAG — hide the sub-options while the feature is off, and only show the
    // projection axis for the two modes that actually use it (Planar/Cubic derive their axes from
    // the object's own bounding box, no user-facing axis needed).
    bool texture_bump_enabled = config->opt_enum<TextureBumpType>("texture_bump") != TextureBumpType::None;
    TextureProjectionMode texture_bump_projection_mode = config->opt_enum<TextureProjectionMode>("texture_bump_projection_mode");
    for (auto el : { "texture_bump_image_path", "texture_bump_projection_mode", "texture_bump_scale",
                     "texture_bump_repeat_u", "texture_bump_thickness", "texture_bump_point_distance",
                     "texture_bump_first_layer", "texture_bump_max_angle", "texture_bump_blur_strength" })
        toggle_line(el, texture_bump_enabled);
    toggle_line("texture_bump_axis", texture_bump_enabled &&
        (texture_bump_projection_mode == TextureProjectionMode::Cylindrical || texture_bump_projection_mode == TextureProjectionMode::Spherical));

    bool have_arachne = config->opt_enum<PerimeterGeneratorType>("wall_generator") == PerimeterGeneratorType::Arachne;
    for (auto el : { "wall_transition_length", "wall_transition_filter_deviation", "wall_transition_angle",
        "min_feature_size", "min_length_factor", "min_bead_width", "wall_distribution_count", "initial_layer_min_bead_width"})
        toggle_line(el, have_arachne);
    toggle_field("detect_thin_wall", !have_arachne);

    // NEOTKO_NEOARACHNE_TAG Inc1 (port s134) — show the NeoArachne controls only when the user
    // picked NeoArachne AND LibreMode is active (Tier-B gate). toggle_line is safe on any key
    // (it only sets UI visibility, no value read); opt_enum reads keep their config->has() guard
    // for sparse per-object configs. The LibreMode app_config flag mirrors the Tier-B gating used
    // for the internal-bridge toggles.
    const bool libre_active = wxGetApp().app_config->get_bool("neotko_libre_mode");
    const bool have_neoarachne =
        config->opt_enum<PerimeterGeneratorType>("wall_generator") == PerimeterGeneratorType::NeoArachne
        && libre_active;
    for (auto el : { "neoarachne_outer_wall", "neoarachne_inner_walls" })
        toggle_line(el, have_neoarachne);
    // NEOTKO_NEOARACHNE_TAG v3-spine (s323) — gap_fill selector never did anything (advisory
    // only, see NeoArachnePlan.cpp); hidden until it is removed in phase 3.
    toggle_line("neoarachne_gap_fill", false);
    const bool inner_readable = have_neoarachne && config->has("neoarachne_inner_walls");
    const auto inner_src = inner_readable
        ? config->opt_enum<NeoArachneWallSource>("neoarachne_inner_walls")
        : NeoArachneWallSource::Classic; // v3 default
    // Spine keys: only meaningful with inner = Classic; the width/length knobs also need it on.
    {
        // NEOTKO_NEOSTROKE_TAG C1-C5 (s325) — la espina es SÓLO de la v3 (inner = Classic). NeoStroke
        // pone su propio interior y no la usa: enseñar sus mandos ahí engañaría.
        const bool inner_is_classic = have_neoarachne && inner_src == NeoArachneWallSource::Classic;
        const bool spine_on = inner_is_classic && config->has("neoarachne_spine")
                              && config->opt_bool("neoarachne_spine");
        toggle_line("neoarachne_spine", inner_is_classic);
        for (auto el : { "neoarachne_spine_min_width_pct", "neoarachne_spine_max_width_pct",
                         "neoarachne_spine_min_length", "neoarachne_spine_sliver_pct" })
            toggle_line(el, spine_on);
    }
    // NEOTKO_NEOSTROKE_TAG C5b (s325) — los mandos de NeoStroke sólo con NeoStroke dentro.
    // NEOTKO_NEOSTROKE_TAG s332 — dos caminos llevan a NeoStroke: el generador propio
    // (`wall_generator = NeoStroke`, sin pasar por LibreMode ni por el panel de la v3) y la RUTA
    // VIEJA de s325 (NeoArachne + inner_walls = NeoStroke), que se mantiene viva para no romper los
    // perfiles del TEST13. 🚨 El generador propio NO se cuela por `have_neoarachne`, que exige
    // LibreMode: se comprueba aparte.
    // NEOTKO_NEOSTROKE_TAG s335 — los mandos siguen al CANDADO, no sólo al generador elegido: con
    // el candado cerrado no se enseña nada de NeoStroke, ni aunque un 3mf ajeno traiga la clave.
    // Misma llave que el motor (ver arriba).
    const bool ns_gate_open = NeoDebug::enabled(NeoDebug::NEOSTROKE);   // s336 — una sola llave
    const bool neostroke_gen = ns_gate_open
        && config->opt_enum<PerimeterGeneratorType>("wall_generator") == PerimeterGeneratorType::NeoStroke;
    const bool neostroke_on = neostroke_gen
                              || (ns_gate_open && have_neoarachne && inner_src == NeoArachneWallSource::NeoStroke);
    // s338 — fuera `corner_hooks`, `min_width_pct`, `detail_min_pct`, `continuous_turns` y `variable_k`: ya no
    //        tienen línea en la pestaña ni en la ventana (el planificador por campo no los usa).
    for (auto el : { "neostroke_bead_min_pct", "neostroke_width_ref",
                     "neostroke_max_width_pct",
                     "neostroke_curve_overlap", "neostroke_max_bead_pct", "neostroke_max_stroke_width", "neostroke_band_mm",
                     "neostroke_layer_jitter", "neostroke_skate", "neostroke_skate_detour",
                     "neostroke_lane_overlap", "neostroke_end_at_junctions", "neostroke_lead_in",   // s339
                     // NEOTKO_NEOSTROKE_TAG s335 — el BOTÓN de la ventana de Avanzado. No es una
                     // clave de config: es la `neotko_toggle_key` de su línea de widget, y se
                     // enseña/oculta con el mismo criterio que los mandos que abre.
                     "neostroke_advanced_dialog" })
        toggle_line(el, neostroke_on);
    // NEOTKO_NEOSTROKE_TAG s336h — los cinco mandos de FORMA de la rampa (`neostroke_overlap_*`) se retiraron:
    //    su bloque de visibilidad se fue con ellos. 🚨 La lección se queda: NUNCA `opt_float()` sobre una
    //    clave `coPercent` (`option<T>()` compara el tipo EXACTO y devuelve null → EXC_BAD_ACCESS en 0x8).
    const bool inner_is_arachne =
        inner_src == NeoArachneWallSource::ArachneStock ||
        inner_src == NeoArachneWallSource::ArachneNeotkoEdge;
    for (auto el : { "neoarachne_allowed_overlap_pct", "neoarachne_min_bead_width_pct",
                     "neoarachne_max_bead_width_pct",
                     "neoarachne_min_feature_size_pct", "neoarachne_keep_short_tails" })
        toggle_line(el, have_neoarachne && inner_is_arachne);
    const auto outer_src = (have_neoarachne && config->has("neoarachne_outer_wall"))
        ? config->opt_enum<NeoArachneWallSource>("neoarachne_outer_wall")
        : NeoArachneWallSource::Classic;
    const bool neotko_edge_active = have_neoarachne &&
        (inner_src == NeoArachneWallSource::ArachneNeotkoEdge ||
         outer_src == NeoArachneWallSource::ArachneNeotkoEdge);
    toggle_line("neoarachne_pin_outer_width", neotko_edge_active);
    toggle_line("neoarachne_bead_count_hysteresis_pct", neotko_edge_active);
    toggle_line("neoarachne_transition_filter_dist_mm", have_neoarachne && inner_is_arachne);

    // Orca
    auto is_role_based_wipe_speed = config->opt_bool("role_based_wipe_speed");
    toggle_field("wipe_speed",!is_role_based_wipe_speed);

    for (auto el : {"accel_to_decel_enable", "accel_to_decel_factor"})
        toggle_line(el, gcflavor == gcfKlipper);
    if(gcflavor == gcfKlipper)
        toggle_field("accel_to_decel_factor", config->opt_bool("accel_to_decel_enable", 0));

    bool have_make_overhang_printable = config->opt_bool("make_overhang_printable");
    toggle_line("make_overhang_printable_angle", have_make_overhang_printable);
    toggle_line("make_overhang_printable_hole_size", have_make_overhang_printable);

    toggle_line("min_width_top_surface", config->opt_bool("only_one_wall_top") || ((config->opt_float("min_length_factor") > 0.5f) && have_arachne)); // 0.5 is default value

    for (auto el : { "hole_to_polyhole_threshold", "hole_to_polyhole_twisted" })
        toggle_line(el, config->opt_bool("hole_to_polyhole"));

    bool has_detect_overhang_wall = config->opt_bool("detect_overhang_wall");
    bool has_overhang_reverse     = config->opt_bool("overhang_reverse");
    bool force_wall_direction     = config->opt_enum<WallDirection>("wall_direction") != WallDirection::Auto;
    bool allow_overhang_reverse   = !has_spiral_vase && !force_wall_direction;
    toggle_line("overhang_reverse", allow_overhang_reverse);
    toggle_line("overhang_reverse_internal_only", allow_overhang_reverse && has_overhang_reverse);
    bool has_overhang_reverse_internal_only = config->opt_bool("overhang_reverse_internal_only");
    if (has_overhang_reverse_internal_only){
        DynamicPrintConfig new_conf = *config;
        new_conf.set_key_value("overhang_reverse_threshold", new ConfigOptionFloatOrPercent(0,true));
        apply(config, &new_conf);
    }
    toggle_line("overhang_reverse_threshold", has_detect_overhang_wall && allow_overhang_reverse && has_overhang_reverse && !has_overhang_reverse_internal_only);
    toggle_line("timelapse_type", is_BBL_Printer);


    bool have_small_area_infill_flow_compensation = config->opt_bool("small_area_infill_flow_compensation");
    toggle_line("small_area_infill_flow_compensation_model", have_small_area_infill_flow_compensation);


    toggle_field("seam_slope_type", !has_spiral_vase);
    bool has_seam_slope = !has_spiral_vase && config->opt_enum<SeamScarfType>("seam_slope_type") != SeamScarfType::None;
    toggle_line("seam_slope_conditional", has_seam_slope);
    toggle_line("seam_slope_start_height", has_seam_slope);
    toggle_line("seam_slope_entire_loop", has_seam_slope);
    toggle_line("seam_slope_min_length", has_seam_slope);
    toggle_line("seam_slope_steps", has_seam_slope);
    toggle_line("seam_slope_inner_walls", has_seam_slope);
    toggle_line("scarf_joint_speed", has_seam_slope);
    toggle_line("scarf_joint_flow_ratio", has_seam_slope);
    toggle_field("seam_slope_min_length", !config->opt_bool("seam_slope_entire_loop"));
    toggle_line("scarf_angle_threshold", has_seam_slope && config->opt_bool("seam_slope_conditional"));
    toggle_line("scarf_overhang_threshold", has_seam_slope && config->opt_bool("seam_slope_conditional"));

    bool use_beam_interlocking = config->opt_bool("interlocking_beam");
    toggle_line("mmu_segmented_region_interlocking_depth", !use_beam_interlocking);
    toggle_line("interlocking_beam_width", use_beam_interlocking);
    toggle_line("interlocking_orientation", use_beam_interlocking);
    toggle_line("interlocking_beam_layer_count", use_beam_interlocking);
    toggle_line("interlocking_depth", use_beam_interlocking);
    toggle_line("interlocking_boundary_avoidance", use_beam_interlocking);

    bool lattice_options = config->opt_enum<InfillPattern>("sparse_infill_pattern") == InfillPattern::ipLateralLattice;
    for (auto el : { "lateral_lattice_angle_1", "lateral_lattice_angle_2"})
        toggle_line(el, lattice_options);

    //Orca: disable infill_direction/solid_infill_direction if sparse_infill_rotate_template/solid_infill_rotate_template is not empty value
    toggle_field("infill_direction", config->opt_string("sparse_infill_rotate_template") == "");
    toggle_field("solid_infill_direction", config->opt_string("solid_infill_rotate_template") == "");


    toggle_line("infill_overhang_angle", config->opt_enum<InfillPattern>("sparse_infill_pattern") == InfillPattern::ipLateralHoneycomb);
}

void ConfigManipulation::update_print_sla_config(DynamicPrintConfig* config, const bool is_global_config/* = false*/)
{
    double head_penetration = config->opt_float("support_head_penetration");
    double head_width = config->opt_float("support_head_width");
    if (head_penetration > head_width) {
        //wxString msg_text = _(L("Head penetration should not be greater than the head width."));
        wxString msg_text = "Head penetration should not be greater than the head width.";

        //MessageDialog dialog(m_msg_dlg_parent, msg_text, _(L("Invalid Head penetration")), wxICON_WARNING | wxOK);
        MessageDialog dialog(m_msg_dlg_parent, msg_text, "Invalid Head penetration", wxICON_WARNING | wxOK);
        DynamicPrintConfig new_conf = *config;
        if (dialog.ShowModal() == wxID_OK) {
            new_conf.set_key_value("support_head_penetration", new ConfigOptionFloat(head_width));
            apply(config, &new_conf);
        }
    }

    double pinhead_d = config->opt_float("support_head_front_diameter");
    double pillar_d = config->opt_float("support_pillar_diameter");
    if (pinhead_d > pillar_d) {
        //wxString msg_text = _(L("Pinhead diameter should be smaller than the pillar diameter."));
        wxString msg_text = "Pinhead diameter should be smaller than the pillar diameter.";

        //MessageDialog dialog(m_msg_dlg_parent, msg_text, _(L("Invalid pinhead diameter")), wxICON_WARNING | wxOK);
        MessageDialog dialog(m_msg_dlg_parent, msg_text, "Invalid pinhead diameter", wxICON_WARNING | wxOK);

        DynamicPrintConfig new_conf = *config;
        if (dialog.ShowModal() == wxID_OK) {
            new_conf.set_key_value("support_head_front_diameter", new ConfigOptionFloat(pillar_d / 2.0));
            apply(config, &new_conf);
        }
    }
}

void ConfigManipulation::toggle_print_sla_options(DynamicPrintConfig* config)
{
    bool supports_en = config->opt_bool("supports_enable");

    toggle_field("support_head_front_diameter", supports_en);
    toggle_field("support_head_penetration", supports_en);
    toggle_field("support_head_width", supports_en);
    toggle_field("support_pillar_diameter", supports_en);
    toggle_field("support_small_pillar_diameter_percent", supports_en);
    toggle_field("support_max_bridges_on_pillar", supports_en);
    toggle_field("support_pillar_connection_mode", supports_en);
    toggle_field("support_buildplate_only", supports_en);
    toggle_field("support_base_diameter", supports_en);
    toggle_field("support_base_height", supports_en);
    toggle_field("support_base_safety_distance", supports_en);
    toggle_field("support_critical_angle", supports_en);
    toggle_field("support_max_bridge_length", supports_en);
    toggle_field("support_max_pillar_link_distance", supports_en);
    toggle_field("support_points_density_relative", supports_en);
    toggle_field("support_points_minimal_distance", supports_en);

    bool pad_en = config->opt_bool("pad_enable");

    toggle_field("pad_wall_thickness", pad_en);
    toggle_field("pad_wall_height", pad_en);
    toggle_field("pad_brim_size", pad_en);
    toggle_field("pad_max_merge_distance", pad_en);
 // toggle_field("pad_edge_radius", supports_en);
    toggle_field("pad_wall_slope", pad_en);
    toggle_field("pad_around_object", pad_en);
    toggle_field("pad_around_object_everywhere", pad_en);

    bool zero_elev = config->opt_bool("pad_around_object") && pad_en;

    toggle_field("support_object_elevation", supports_en && !zero_elev);
    toggle_field("pad_object_gap", zero_elev);
    toggle_field("pad_around_object_everywhere", zero_elev);
    toggle_field("pad_object_connector_stride", zero_elev);
    toggle_field("pad_object_connector_width", zero_elev);
    toggle_field("pad_object_connector_penetration", zero_elev);
}

int ConfigManipulation::show_spiral_mode_settings_dialog(bool is_object_config)
{
    wxString msg_text = _(L("Spiral mode only works when wall loops is 1, support is disabled, top shell layers is 0, sparse infill density is 0 and timelapse type is traditional."));
    auto printer_structure_opt = wxGetApp().preset_bundle->printers.get_edited_preset().config.option<ConfigOptionEnum<PrinterStructure>>("printer_structure");
    if (printer_structure_opt && printer_structure_opt->value == PrinterStructure::psI3) {
        msg_text += _(L(" But machines with I3 structure will not generate timelapse videos."));
    }
    if (!is_object_config)
        msg_text += "\n\n" + _(L("Change these settings automatically?\n"
            "Yes - Change these settings and enable spiral mode automatically\n"
            "No  - Give up using spiral mode this time"));

    MessageDialog dialog(m_msg_dlg_parent, msg_text, "",
        wxICON_WARNING | (!is_object_config ? wxYES | wxNO : wxOK));
    is_msg_dlg_already_exist = true;
    auto answer = dialog.ShowModal();
    is_msg_dlg_already_exist = false;
    if (is_object_config)
        answer = wxID_YES;
    return answer;
}

bool ConfigManipulation::get_temperature_range(DynamicPrintConfig *config, int &range_low, int &range_high)
{
    bool range_low_exist = false, range_high_exist = false;
    if (config->has("nozzle_temperature_range_low")) {
        range_low       = config->opt_int("nozzle_temperature_range_low", (unsigned int) 0);
        range_low_exist       = true;
    }
    if (config->has("nozzle_temperature_range_high")) {
        range_high       = config->opt_int("nozzle_temperature_range_high", (unsigned int) 0);
        range_high_exist       = true;
    }
    return range_low_exist && range_high_exist;
}


} // GUI
} // Slic3r
