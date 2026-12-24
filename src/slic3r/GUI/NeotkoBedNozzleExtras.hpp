// NEOTKO_TOOLSLEEP_TAG s294 — "Bed and Nozzle Extras", the panel that hangs under the Bed type
// combo in the sidebar's Printer section.
//
// Why it exists as its own home instead of a checkbox in a Tab: everything in here is a house
// preference, not a slicing parameter. It lives in app_config, exactly like the "Bed type" combo
// right above it (Plater.cpp reads curr_bed_type from app_config too), so it survives a Snapmaker
// profile update, never marks a preset as modified, and never collides when new profiles land.
//
// Pages (tabs): Nozzles (virtual nozzles + objects per nozzle), Energy (idle hotends). To add a
// page (Mixed filament, ...) see build(): one tab button and one sizer.
// See docs/FUTURE/IDLE_TOOL_POWER_DOWN.md and docs/FUTURE/MIXED_NOZZLE_02_04_PLAN.md.
#ifndef slic3r_GUI_NeotkoBedNozzleExtras_hpp_
#define slic3r_GUI_NeotkoBedNozzleExtras_hpp_

#include "GUI_Utils.hpp"

#include <vector>
#include <string>
#include <functional>
#include <map>
#include <set>

class Button;
class CheckBox;
class ComboBox;
class TextInput;
class StaticBox;
class wxStaticText;
class wxScrolledWindow;
class wxSizer;
class wxWindow;

namespace Slic3r {
class ModelObject;
namespace GUI {

class NeotkoBedNozzleExtrasDialog : public DPIDialog
{
public:
    explicit NeotkoBedNozzleExtrasDialog(wxWindow* parent);

    // True if anything in here changed, so the caller can invalidate the slice result.
    bool changed() const { return m_changed; }
    // Not modal: called once when the panel closes (OK, Cancel or the close box).
    void set_on_close(std::function<void(bool changed)> f) { m_on_close = std::move(f); }

protected:
    void on_dpi_changed(const wxRect& suggested_rect) override;

private:
    void build();
    void apply();

    // ---- look ----------------------------------------------------------------------------
    wxColour  m_card_bg, m_card_border, m_sub_bg, m_text, m_dim, m_accent, m_warn;
    StaticBox* make_card(wxWindow* parent, const wxColour& bg);

    // ---- Energy ----------------------------------------------------------------------------
    CheckBox*     m_toolsleep_cb{ nullptr };
    CheckBox*     m_deepsleep_cb{ nullptr };
    std::vector<wxWindow*> m_deepsleep_dim;
    void sync_enabled();

    // ---- Virtual nozzles — NEOTKO_VNOZZLE_TAG ---------------------------------------------
    CheckBox*              m_vnozzle_cb{ nullptr };
    std::vector<ComboBox*> m_vnozzle_combos;
    // Per-nozzle settings, one row per tool: max flow (mm3/s), retraction (mm), min / max / first
    // layer height (mm), line width (% of the automatic width), temperature (°C). Empty = untouched (profile value / 100 %).
    struct VNRow { TextInput* flow{}; TextInput* retract{}; TextInput* min_lh{}; TextInput* max_lh{}; TextInput* first{}; TextInput* width_pct{}; TextInput* temp{}; ComboBox* base{}; };
    // «Base» per nozzle: process preset names offered for its size; index 0 = Factory (empty name).
    std::vector<std::vector<std::string>> m_vnozzle_base_names;
    void vnozzle_fill_base(size_t tool, const std::string& keep);
    std::vector<VNRow>     m_vnozzle_rows;
    TextInput*             m_vnozzle_pass_pct{ nullptr };   // imaginary layers width %
    CheckBox*              m_vnozzle_auto_cb{ nullptr };    // automatic adjustment (on) / manual
    void vnozzle_fill_defaults(size_t tool);
    std::vector<wxWindow*> m_vnozzle_dim;

    // ---- Tabs ------------------------------------------------------------------------------
    std::vector<Button*>   m_tab_buttons;
    std::vector<wxSizer*>  m_tab_pages;
    void                   select_tab(size_t idx);

    // ---- Objects on a nozzle: preview + «Adapt» -------------------------------------------
    ComboBox*              m_obj_tool{ nullptr };
    wxScrolledWindow*      m_obj_list{ nullptr };
    Button*                m_adapt_btn{ nullptr };
    wxStaticText*          m_adapt_desc{ nullptr };          // what the Adapt card does in this mode
    wxStaticText*          m_adapt_note{ nullptr };
    struct ObjChange {
        ModelObject*        mo{ nullptr };
        CheckBox*           cb{ nullptr };
        StaticBox*          card{ nullptr };
        // key -> field holding the width to write (manual mode; prefilled with the factory value, editable).
        std::vector<std::pair<std::string, TextInput*>> widths;
        TextInput*          wall_loops{ nullptr };             // nullptr = untouched
    };
    std::vector<ObjChange> m_obj_changes;
    // What the user typed / unticked survives a list refresh (it is rebuilt when the panel comes back
    // to the front). Keyed by object and setting.
    std::map<std::pair<const ModelObject*, std::string>, wxString> m_typed;
    std::set<const ModelObject*> m_unticked;
    const ModelObject*     m_selected_mo{ nullptr };
    TextInput*             m_last_field{ nullptr };          // set by value_field in refresh_objects()
    void                   refresh_objects();
    void                   update_adapt_button();
    void                   adapt_objects();
    void                   show_object(ModelObject* mo);      // select it in the 3D scene / object list

    bool          m_changed{ false };
    std::function<void(bool)> m_on_close;
    void          finish();
};

// Opens the panel (not modal; one at a time). on_close(changed) runs when it closes, so the caller
// can invalidate the slice.
void neotko_show_bed_nozzle_extras(wxWindow* parent, std::function<void(bool changed)> on_close);
// NEOTKO_VNOZZLE_TAG — Virtual nozzles travel with the project: copy the panel's values into the project
// config (saved in the 3MF) / back into app_config when a project that has them is opened.
bool neotko_vnozzle_store_in_project();   // true = the project copy changed
bool neotko_vnozzle_load_from_project();
// NEOTKO_VNOZZLE_TAG — sidebar «Diameter» combo, «Use as virtual nozzle»: tool `tool` (0-based) gets a
// real nozzle of `size` (e.g. "0.2") while the printer profile keeps the declared one. Turns Virtual
// nozzles on (automatic adjustment stays as set), loads that size's factory values for the tool and
// marks the project modified. A size equal to the declared one makes the tool plain again.
void neotko_vnozzle_set_tool(size_t tool, const std::string& size);
// NEOTKO_VNOZZLE_TAG — after a slice: one green note per virtual nozzle (what it prints with, and that
// the G-code header keeps the declared size so the U1 accepts the file). Closes it when off.
void neotko_vnozzle_notify();
// Closes the panel (as Cancel) if it is open: MainFrame calls it when leaving Prepare / Preview, since a
// floating panel over Home, Device or Project belongs to nothing on screen.
void neotko_close_bed_nozzle_extras();

}} // namespace Slic3r::GUI

#endif // slic3r_GUI_NeotkoBedNozzleExtras_hpp_
