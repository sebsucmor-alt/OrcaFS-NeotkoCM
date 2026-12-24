// NEOTKO_TOOLSLEEP_TAG s294 — see NeotkoBedNozzleExtras.hpp for why this lives outside the presets.
#include "NeotkoBedNozzleExtras.hpp"

#include "GUI_App.hpp"
#include "GUI_ObjectList.hpp"
#include "I18N.hpp"
#include "Plater.hpp"
#include "libslic3r/NeoDebug.hpp"
#include "NotificationManager.hpp"
#include "GLCanvas3D.hpp"
#include "Widgets/Button.hpp"
#include "Widgets/CheckBox.hpp"
#include "Widgets/ComboBox.hpp"
#include "Widgets/DialogButtons.hpp"
#include "Widgets/Label.hpp"
#include "Widgets/StaticBox.hpp"
#include "Widgets/TextInput.hpp"

#include "libslic3r/AppConfig.hpp"
#include "libslic3r/Model.hpp"
#include "libslic3r/PresetBundle.hpp"

#include <sstream>
#include <algorithm>

#include <wx/display.h>
#include <wx/scrolwin.h>
#include <wx/sizer.h>
#include <wx/stattext.h>
#include <wx/dcmemory.h>
#include <wx/statbmp.h>
#include <wx/dcbuffer.h>
#include <wx/panel.h>

#include <boost/format.hpp>

#include <cmath>
#include <set>

namespace Slic3r { namespace GUI {

static const char* TOOLSLEEP_KEY = "neotko_idle_tool_power_down";
static const char* DEEPSLEEP_KEY = "neotko_idle_tool_deep_sleep";
// NEOTKO_VNOZZLE_TAG — read back by Plater::priv::neotko_full_config().
static const char* VNOZZLE_KEY    = "neotko_vnozzle_enabled";
static const char* VNOZZLE_SIZES[] = { "0.2", "0.4", "0.6", "0.8" };
static std::string vnozzle_tool_key(size_t i) { return "neotko_vnozzle_" + std::to_string(i + 1); }
// Per-nozzle settings: neotko_vnozzle_<n>_flow / _retract / _minlh / _maxlh / _first (empty = profile value).
static std::string vnozzle_set_key(size_t i, const char* what) { return vnozzle_tool_key(i) + "_" + what; }
// Factory values per size (Snapmaker U1 profiles; 0.2 flow 5 mm3/s from the U1-C test of 16-dic, not the
// inherited 2). Retraction is left empty on purpose: the 0.2's factory 0.4 mm is Bambu's, not calibrated.
// first: highest first layer this nozzle may print (0.7 x nozzle; Neotko prints 0.28 with the 0.4).
// 0.2 max layer 0.20, not the factory 0.14: 0.2 layers printed clean at 5 mm3/s (17-dic, plan §13).
struct VNDefaults { const char* flow; const char* min_lh; const char* max_lh; const char* first; };
static const VNDefaults VNOZZLE_DEFAULTS[] = { {"5", "0.04", "0.20", "0.14"}, {"", "0.08", "0.32", "0.28"},
                                               {"", "0.12", "0.42", "0.42"}, {"", "0.16", "0.56", "0.56"} };
// Line widths are automatic while Virtual nozzles is on (plan §16): Orca's auto width for the real
// nozzle (walls 1.125 x) times the tool's «Width %»; imaginary layers take one more %.
static const char* VNOZZLE_PASS_PCT_KEY = "neotko_vnozzle_pass_pct";
// Automatic adjustment (default on): automatic widths and wall loops, «Adapt objects» off. Off = manual:
// the set widths rule and «Adapt objects» writes widths and wall loops object by object.
static const char* VNOZZLE_AUTO_KEY = "neotko_vnozzle_auto";
static bool vnozzle_auto_on()
{
    const std::string v = wxGetApp().app_config->get(VNOZZLE_AUTO_KEY);
    return v.empty() || v == "1" || v == "true";
}
// «Base» (plan §19): the process presets made for a nozzle size, system ones and the user's own that
// inherit from them. Their line widths become the 100 % of the tool's Width % (Automatic only).
static std::vector<std::string> vnozzle_base_presets(const std::string& size)
{
    std::vector<std::string> out;
    const std::string tag = "U1 (" + size + " nozzle)";
    for (const Preset& p : wxGetApp().preset_bundle->prints) {
        if (p.is_default || !p.is_visible) continue;
        if (p.name.find(tag) != std::string::npos || (!p.inherits().empty() && p.inherits().find(tag) != std::string::npos))
            out.push_back(p.name);
    }
    return out;
}
// "0.12mm Standard @Snapmaker U1 (0.2 nozzle)" -> "0.12mm Standard".
static wxString vnozzle_base_label(const std::string& name)
{
    const size_t at = name.find(" @");
    return wxString::FromUTF8(at == std::string::npos ? name : name.substr(0, at));
}
// Manual mode: the widths each size wants (Snapmaker U1 factory profiles; 0.2 sparse at 0.25 = top of
// its quality range, ~1.25 x). Order matches VNOZZLE_WIDTH_KEYS.
struct VNWidths { double w[6]; };
static const VNWidths VNOZZLE_WIDTHS[] = { {{0.22, 0.22, 0.22, 0.25, 0.22, 0.22}}, {{0.42, 0.42, 0.45, 0.45, 0.42, 0.42}},
                                           {{0.62, 0.62, 0.62, 0.62, 0.62, 0.62}}, {{0.82, 0.82, 0.82, 0.82, 0.82, 0.82}} };
static const char* VNOZZLE_WIDTH_KEYS[]  = { "line_width", "outer_wall_line_width", "inner_wall_line_width",
                                             "sparse_infill_line_width", "internal_solid_infill_line_width", "top_surface_line_width" };

// Is a standby temperature command actually being emitted? Without one there is nothing for the
// post-processor to rewrite, so the toggle would silently do nothing.
static bool ooze_prevention_active()
{
    const DynamicPrintConfig& cfg = wxGetApp().preset_bundle->full_config();
    const ConfigOptionBool*   opt = cfg.option<ConfigOptionBool>("ooze_prevention");
    return opt != nullptr && opt->value;
}

// Filament colour of tool i (filament i = tool i on the U1), for the little colour chips.
static wxColour tool_colour(size_t i)
{
    const auto* c = wxGetApp().preset_bundle->project_config.option<ConfigOptionStrings>("filament_colour");
    if (c != nullptr && i < c->values.size()) {
        wxColour col(wxString::FromUTF8(c->values[i]));
        if (col.IsOk()) return col;
    }
    return wxColour(128, 128, 128);
}

// Width bar under a nozzle: the usable range (0.9 x to 1.5 x the nozzle), the quality band
// (walls 1.05-1.15 x, sparse infill 1.10-1.30 x) and a marker at the field's value. Dragging the
// marker writes the field; typing in the field moves the marker.
class WidthBar : public wxPanel
{
public:
    WidthBar(wxWindow* parent, TextInput* field, double nozzle, bool infill,
             const wxColour& bg, const wxColour& track, const wxColour& accent, const wxColour& dim)
        : wxPanel(parent, wxID_ANY, wxDefaultPosition, wxSize(parent->FromDIP(150), parent->FromDIP(22)))
        , m_field(field), m_d(nozzle), m_lo(0.9 * nozzle), m_hi(1.5 * nozzle)
        , m_q0((infill ? 1.10 : 1.05) * nozzle), m_q1((infill ? 1.30 : 1.15) * nozzle)
        , m_bg(bg), m_track(track), m_accent(accent), m_dim(dim)
    {
        SetBackgroundColour(bg);
        SetBackgroundStyle(wxBG_STYLE_PAINT);
        SetCursor(wxCursor(wxCURSOR_SIZEWE));
        SetToolTip(wxString::Format(_L("Usable %.2f to %.2f mm; best quality %.2f to %.2f mm. Drag to set."), m_lo, m_hi, m_q0, m_q1));
        Bind(wxEVT_PAINT, &WidthBar::on_paint, this);
        Bind(wxEVT_LEFT_DOWN, [this](wxMouseEvent& e) { CaptureMouse(); set_from_x(e.GetX()); });
        Bind(wxEVT_MOTION, [this](wxMouseEvent& e) { if (e.Dragging() && HasCapture()) set_from_x(e.GetX()); });
        Bind(wxEVT_LEFT_UP, [this](wxMouseEvent&) { if (HasCapture()) ReleaseMouse(); });
        Bind(wxEVT_MOUSE_CAPTURE_LOST, [](wxMouseCaptureLostEvent&) {});
        if (m_field) m_field->GetTextCtrl()->Bind(wxEVT_TEXT, [this](wxCommandEvent& e) { Refresh(); e.Skip(); });
    }

private:
    double value() const {
        if (!m_field) return 0.;
        std::string v = m_field->GetTextCtrl()->GetValue().ToStdString();
        for (char& c : v) if (c == ',') c = '.';
        try { return std::stod(v); } catch (...) { return 0.; }
    }
    int pad() const { return FromDIP(7); }
    double x_of(double w) const { const int W = GetClientSize().x - 2 * pad(); return pad() + (w - m_lo) / (m_hi - m_lo) * W; }
    void set_from_x(int x) {
        const int W = GetClientSize().x - 2 * pad();
        double w = m_lo + (x - pad()) * (m_hi - m_lo) / std::max(1, W);
        w = std::clamp(std::round(w * 100.) / 100., m_lo, m_hi);
        if (m_field) m_field->GetTextCtrl()->SetValue(wxString::Format("%.2f", w));   // fires wxEVT_TEXT
        Refresh();
    }
    void on_paint(wxPaintEvent&) {
        wxAutoBufferedPaintDC dc(this);
        dc.SetBackground(wxBrush(m_bg));
        dc.Clear();
        const int h = GetClientSize().y, cy = h / 2, th = FromDIP(4);
        dc.SetPen(*wxTRANSPARENT_PEN);
        dc.SetBrush(wxBrush(m_track));
        dc.DrawRoundedRectangle(pad(), cy - th / 2, GetClientSize().x - 2 * pad(), th, th / 2);
        wxColour band(m_accent.Red(), m_accent.Green(), m_accent.Blue());
        dc.SetBrush(wxBrush(band.ChangeLightness(70)));
        dc.DrawRoundedRectangle(int(x_of(m_q0)), cy - th / 2, std::max(2, int(x_of(m_q1) - x_of(m_q0))), th, th / 2);
        const double v = value();
        if (v > 0.) {
            const bool ok = v >= m_q0 - 1e-6 && v <= m_q1 + 1e-6;
            const bool usable = v >= m_lo - 1e-6 && v <= m_hi + 1e-6;
            const wxColour mc = ok ? m_accent : (usable ? wxColour(0xE6, 0x82, 0x28) : wxColour(0xE0, 0x40, 0x40));
            dc.SetBrush(wxBrush(mc));
            dc.SetPen(wxPen(m_bg, FromDIP(2)));
            const int x = int(x_of(std::clamp(v, m_lo, m_hi)));
            dc.DrawCircle(x, cy, FromDIP(6));
        }
    }
    TextInput* m_field;
    double     m_d, m_lo, m_hi, m_q0, m_q1;
    wxColour   m_bg, m_track, m_accent, m_dim;
};

// Top view of an object (first instance), filled with the tool's colour: every triangle projected
// on XY. Small and cheap enough for keychain-sized meshes; big meshes are sampled.
static wxBitmap object_thumbnail(const ModelObject* mo, const wxColour& colour, int size, const wxColour& bg)
{
    wxBitmap bmp(size, size);
    wxMemoryDC dc(bmp);
    dc.SetBackground(wxBrush(bg));
    dc.Clear();
    if (mo == nullptr || mo->instances.empty()) return bmp;
    const Transform3d inst = mo->instances.front()->get_matrix();
    std::vector<std::array<Vec2d, 3>> tris;
    double minx = 1e9, miny = 1e9, maxx = -1e9, maxy = -1e9;
    for (const ModelVolume* mv : mo->volumes) {
        if (!mv->is_model_part()) continue;
        const Transform3d t = inst * mv->get_matrix();
        const indexed_triangle_set& its = mv->mesh().its;
        const size_t step = std::max<size_t>(1, its.indices.size() / 60000);
        for (size_t f = 0; f < its.indices.size(); f += step) {
            std::array<Vec2d, 3> tri;
            for (int k = 0; k < 3; ++k) {
                const Vec3d p = t * its.vertices[its.indices[f][k]].cast<double>();
                tri[k] = Vec2d(p.x(), p.y());
                minx = std::min(minx, p.x()); maxx = std::max(maxx, p.x());
                miny = std::min(miny, p.y()); maxy = std::max(maxy, p.y());
            }
            tris.push_back(tri);
        }
    }
    if (tris.empty() || maxx <= minx || maxy <= miny) return bmp;
    const double pad = 4., sc = (size - 2. * pad) / std::max(maxx - minx, maxy - miny);
    const double ox = (size - (maxx - minx) * sc) / 2., oy = (size - (maxy - miny) * sc) / 2.;
    dc.SetBrush(wxBrush(colour));
    dc.SetPen(wxPen(colour));
    for (const auto& tri : tris) {
        wxPoint pts[3];
        for (int k = 0; k < 3; ++k)   // Y up in the scene, down on screen
            pts[k] = wxPoint(int(ox + (tri[k].x() - minx) * sc), int(size - oy - (tri[k].y() - miny) * sc));
        dc.DrawPolygon(3, pts);
    }
    dc.SelectObject(wxNullBitmap);
    return bmp;
}

NeotkoBedNozzleExtrasDialog::NeotkoBedNozzleExtrasDialog(wxWindow* parent)
    : DPIDialog(parent, wxID_ANY, _L("Bed and Nozzle Extras"), wxDefaultPosition, wxDefaultSize,
                wxDEFAULT_DIALOG_STYLE | wxFRAME_FLOAT_ON_PARENT)
{
    build();
}

StaticBox* NeotkoBedNozzleExtrasDialog::make_card(wxWindow* parent, const wxColour& bg)
{
    StaticBox* card = new StaticBox(parent);
    card->SetCornerRadius(FromDIP(8));
    card->SetBackgroundColor(StateColor(bg));
    card->SetBorderColor(StateColor(m_card_border));
    card->SetBorderWidth(1);
    card->SetBackgroundColour(bg);
    return card;
}

void NeotkoBedNozzleExtrasDialog::build()
{
    // Palette: follows day / night mode (hard-coded white broke the theme elsewhere, s291).
    const bool dark = wxGetApp().dark_mode();
    m_card_bg     = dark ? wxColour(0x2B, 0x2B, 0x30) : wxColour(0xF7, 0xF7, 0xF8);
    m_sub_bg      = dark ? wxColour(0x34, 0x34, 0x3A) : wxColour(0xFF, 0xFF, 0xFF);
    m_card_border = dark ? wxColour(0x44, 0x44, 0x4C) : wxColour(0xDD, 0xDD, 0xE0);
    m_text        = dark ? wxColour(0xE6, 0xE6, 0xEA) : wxColour(0x26, 0x26, 0x26);
    m_dim         = dark ? wxColour(0x9A, 0x9A, 0xA2) : wxColour(0x6B, 0x6B, 0x6B);
    m_accent      = wxColour(0x00, 0xAE, 0x42);
    m_warn        = wxColour(0xE6, 0x82, 0x28);

    // Spacing scale: 4 / 8 / 12 / 16 / 24.
    const int s8 = FromDIP(8), s12 = FromDIP(12), s16 = FromDIP(16), s24 = FromDIP(24);

    // Text helper. Labels on a card take its background, or they paint grey boxes.
    auto text = [&](wxWindow* parent, const wxFont& font, const wxString& t, const wxColour& fg, int wrap = 0) {
        Label* l = new Label(parent, font, t);
        l->SetForegroundColour(fg);
        l->SetBackgroundColour(parent->GetBackgroundColour());
        if (wrap > 0) l->Wrap(wrap);
        return l;
    };

    wxBoxSizer* root = new wxBoxSizer(wxVERTICAL);
    root->AddSpacer(s16);

    // ---- Tabs ------------------------------------------------------------------------------
    wxBoxSizer* tabs = new wxBoxSizer(wxHORIZONTAL);
    for (const wxString& t : { _L("Nozzles"), _L("Energy") }) {
        Button* b = new Button(this, t);
        b->SetMinSize(wxSize(FromDIP(110), FromDIP(30)));
        const size_t idx = m_tab_buttons.size();
        b->Bind(wxEVT_BUTTON, [this, idx](wxCommandEvent&) { select_tab(idx); });
        tabs->Add(b, 0, wxRIGHT, s8);
        m_tab_buttons.push_back(b);
    }
    root->Add(tabs, 0, wxLEFT | wxRIGHT, s24);
    root->AddSpacer(s16);

    const DynamicPrintConfig& pcfg = wxGetApp().preset_bundle->full_config();
    const ConfigOptionFloats* nd   = pcfg.option<ConfigOptionFloats>("nozzle_diameter");
    const size_t n_tools = nd ? nd->values.size() : 4;

    // ===================================== Nozzles page =====================================
    wxBoxSizer* page_nozzle = new wxBoxSizer(wxVERTICAL);   // nozzles on top, objects below

    // ---- Left card: virtual nozzles ----------------------------------------------------------
    StaticBox*  vcard = make_card(this, m_card_bg);
    wxBoxSizer* vs    = new wxBoxSizer(wxVERTICAL);
    {
        wxBoxSizer* head = new wxBoxSizer(wxHORIZONTAL);
        m_vnozzle_cb = new CheckBox(vcard);
        m_vnozzle_cb->SetValue(wxGetApp().app_config->get_bool(VNOZZLE_KEY));
        head->Add(m_vnozzle_cb, 0, wxALIGN_CENTER_VERTICAL | wxRIGHT, s8);
        head->Add(text(vcard, Label::Head_14, _L("Virtual nozzles"), m_text), 0, wxALIGN_CENTER_VERTICAL);
        head->AddSpacer(s8);
        head->Add(text(vcard, Label::Head_10, _L("EXPERIMENTAL"), m_warn), 0, wxALIGN_CENTER_VERTICAL);
        vs->Add(head, 0, wxBOTTOM, s8);

        Label* sub = text(vcard, Label::Body_12,
                          _L("The nozzle really mounted on each tool. The slicer uses it; the printer keeps the declared size."),
                          m_dim, FromDIP(460));
        vs->Add(sub, 0, wxBOTTOM, s16);
        m_vnozzle_dim.push_back(sub);

        // Grid: colour chip | tool | size | seven settings. Fixed widths keep the columns square.
        const int wf = FromDIP(54);
        wxFlexGridSizer* grid = new wxFlexGridSizer(11, s8, s12);
        struct Col { wxString title, tip; };
        const Col cols[] = {
            { "", "" }, { "", "" }, { _L("Size"), "" },
            { _L("mm³/s"), _L("Max flow, mm³/s. Replaces the filament's maximum volumetric speed for this tool.") },
            { _L("Temp"), _L("Nozzle temperature, °C, first layer and the rest. Empty = the filament's.\n"
                             "A fine nozzle at its flow limit may want it hotter (0.2 at 7 mm³/s: clean at 230 °C).") },
            { _L("Retract"), _L("Retraction, mm. Empty = the printer profile. The 0.2's factory 0.4 mm is inherited from another "
                                   "printer and not calibrated: leave it empty and tune it with a retraction test.") },
            { _L("Min layer"), _L("Min layer height, mm. Lowest layer height this nozzle prints.") },
            { _L("Max layer"), _L("mm. Highest layer height this nozzle prints.") },
            { _L("1st layer"), _L("mm. Replaces the global first layer height. The thickest nozzle sets it; an object "
                                  "printed with a finer nozzle splits it into equal layers (0.28 = 2 x 0.14 with a 0.2) "
                                  "and all objects meet again at that height. Unpainted objects only.") },
            { _L("Width %"), _L("Line width, % of the automatic width for this nozzle (walls and infill 1.125 x its size,\n"
                                "top surface and supports 1 x). Empty = 100.\n"
                                "While Virtual nozzles is on every nozzle prints automatic widths: the widths of the\n"
                                "process and of the objects are not used.") },
            { _L("Base"), _L("Automatic adjustment only. Factory: the 100 % of Width % is Orca's automatic width for this\n"
                             "nozzle. A process preset: its line widths are the 100 % instead (outer and inner wall,\n"
                             "infill, solid infill, top surface, support), read again at every slice, so an update\n"
                             "of the Snapmaker profiles is followed. Nothing else is taken from it.") },
        };
        for (const Col& c : cols) {
            Label* hl = text(vcard, Label::Body_11, c.title, m_dim);
            if (!c.tip.empty()) hl->SetToolTip(c.tip);
            grid->Add(hl, 0, wxALIGN_CENTER_VERTICAL | wxALIGN_CENTER_HORIZONTAL);
            m_vnozzle_dim.push_back(hl);
        }
        auto field = [&](const std::string& key, const wxString& tip) {
            // TextInput(parent, text, label, ...): the value is the TEXT (as label it showed grey and read back empty).
            TextInput* t = new TextInput(vcard, wxString::FromUTF8(wxGetApp().app_config->get(key)), wxEmptyString, wxEmptyString,
                                         wxDefaultPosition, wxSize(wf, -1), wxTE_CENTRE);
            t->SetToolTip(tip);
            return t;
        };
        for (size_t i = 0; i < n_tools; ++i) {
            wxPanel* chip = new wxPanel(vcard, wxID_ANY, wxDefaultPosition, wxSize(FromDIP(10), FromDIP(22)));
            chip->SetBackgroundColour(tool_colour(i));
            Label* l = text(vcard, Label::Head_12, wxString::Format(_L("Nozzle %d"), int(i + 1)), m_text);
            ComboBox* cb = new ComboBox(vcard, wxID_ANY, "", wxDefaultPosition, wxSize(FromDIP(84), -1), 0, nullptr, wxCB_READONLY);
            for (const char* d : VNOZZLE_SIZES) cb->Append(wxString(d) + " mm");
            std::string cur = wxGetApp().app_config->get(vnozzle_tool_key(i));
            if (cur.empty() && nd) cur = (boost::format("%.1f") % nd->values[i]).str();   // default: declared
            int sel = 1;
            for (int k = 0; k < 4; ++k) if (cur == VNOZZLE_SIZES[k]) sel = k;
            cb->SetSelection(sel);
            VNRow row{ field(vnozzle_set_key(i, "flow"),  cols[3].tip), field(vnozzle_set_key(i, "retract"), cols[5].tip),
                       field(vnozzle_set_key(i, "minlh"), cols[6].tip), field(vnozzle_set_key(i, "maxlh"),   cols[7].tip),
                       field(vnozzle_set_key(i, "first"), cols[8].tip), field(vnozzle_set_key(i, "wpct"),   cols[9].tip),
                       field(vnozzle_set_key(i, "temp"),  cols[4].tip) };
            row.base = new ComboBox(vcard, wxID_ANY, "", wxDefaultPosition, wxSize(FromDIP(150), -1), 0, nullptr, wxCB_READONLY);
            row.base->SetToolTip(cols[10].tip);
            grid->Add(chip, 0, wxALIGN_CENTER_VERTICAL);
            grid->Add(l, 0, wxALIGN_CENTER_VERTICAL);
            grid->Add(cb, 0, wxALIGN_CENTER_VERTICAL);
            for (TextInput* t : { row.flow, row.temp, row.retract, row.min_lh, row.max_lh, row.first, row.width_pct }) grid->Add(t, 0, wxALIGN_CENTER_VERTICAL);
            grid->Add(row.base, 0, wxALIGN_CENTER_VERTICAL);
            m_vnozzle_combos.push_back(cb);
            m_vnozzle_rows.push_back(row);
            m_vnozzle_base_names.emplace_back();
            vnozzle_fill_base(i, wxGetApp().app_config->get(vnozzle_set_key(i, "base")));
            m_vnozzle_dim.push_back(l);
            if (wxGetApp().app_config->get(vnozzle_set_key(i, "minlh")).empty()) vnozzle_fill_defaults(i);
            cb->Bind(wxEVT_COMBOBOX, [this, i](wxCommandEvent& e) { vnozzle_fill_defaults(i); vnozzle_fill_base(i, ""); refresh_objects(); e.Skip(); });
        }
        vs->Add(grid, 0);

        // One more % for the imaginary layers: MultiPass, Sandwich, ColorStitch, stickers.
        wxBoxSizer* pass = new wxBoxSizer(wxHORIZONTAL);
        Label* pass_l = text(vcard, Label::Body_12, _L("Imaginary layers width %"), m_text);
        const wxString pass_tip = _L("Extra % on the line width of sub-layers (MultiPass, Sandwich, ColorStitch,\n"
                                     "stickers) and of their walls, on top of the nozzle's Width %. Empty = 100.\n"
                                     "One value for every object: no need to adapt them one by one.");
        pass_l->SetToolTip(pass_tip);
        m_vnozzle_pass_pct = field(VNOZZLE_PASS_PCT_KEY, pass_tip);
        pass->Add(pass_l, 0, wxALIGN_CENTER_VERTICAL | wxRIGHT, s12);
        pass->Add(m_vnozzle_pass_pct, 0, wxALIGN_CENTER_VERTICAL);
        vs->Add(pass, 0, wxTOP, s12);
        m_vnozzle_dim.push_back(pass_l);

        // Automatic adjustment: nothing to think about (on) / object by object (off).
        wxBoxSizer* autos = new wxBoxSizer(wxHORIZONTAL);
        m_vnozzle_auto_cb = new CheckBox(vcard);
        m_vnozzle_auto_cb->SetValue(vnozzle_auto_on());
        Label* auto_l = text(vcard, Label::Body_12, _L("Automatic adjustment"), m_text);
        const wxString auto_tip = _L("On: every line width is automatic for each real nozzle (x its Width %) and the\n"
                                     "wall loops are set so walls keep their thickness. Change a nozzle and all\n"
                                     "objects follow; nothing to adapt.\n"
                                     "Off: the widths of the process and of each object are used; adapt objects\n"
                                     "one by one below.");
        auto_l->SetToolTip(auto_tip);
        m_vnozzle_auto_cb->SetToolTip(auto_tip);
        autos->Add(m_vnozzle_auto_cb, 0, wxALIGN_CENTER_VERTICAL | wxRIGHT, s8);
        autos->Add(auto_l, 0, wxALIGN_CENTER_VERTICAL);
        vs->Add(autos, 0, wxTOP, s12);
        m_vnozzle_dim.push_back(auto_l);
        m_vnozzle_auto_cb->Bind(wxEVT_TOGGLEBUTTON, [this](wxCommandEvent& e) { refresh_objects(); sync_enabled(); e.Skip(); });

        Label* hint = text(vcard, Label::Body_11, _L("Empty = the profile's / filament's own value (Width %: 100). Hover a column title for details."), m_dim);
        vs->Add(hint, 0, wxTOP, s12);
        m_vnozzle_dim.push_back(hint);

        // A filament's own "Retraction length" (Setting Overrides) is applied on top of the
        // printer's per-extruder value (PrintApply.cpp, print_config_diffs), so it beats the panel.
        if (const auto* ff = dynamic_cast<const ConfigOptionFloatsNullable*>(pcfg.option("filament_retraction_length"))) {
            wxString tools;
            for (size_t i = 0; i < n_tools && i < ff->size(); ++i)
                if (!ff->is_nil(i)) tools += (tools.empty() ? "" : ", ") + wxString::Format("%d (%.2f mm)", int(i + 1), ff->values[i]);
            if (!tools.empty()) {
                Label* warn = text(vcard, Label::Body_11,
                                   _L("Retraction is set by the filament (Setting Overrides) on nozzle ") + tools +
                                   _L(": that value rules, not the column above."), m_warn, FromDIP(460));
                vs->Add(warn, 0, wxTOP, s8);
                m_vnozzle_dim.push_back(warn);
            }
        }
    }
    wxBoxSizer* vpad = new wxBoxSizer(wxVERTICAL);
    vpad->Add(vs, 1, wxEXPAND | wxALL, s16);
    vcard->SetSizer(vpad);

    // ---- Right card: objects on a nozzle -----------------------------------------------------
    StaticBox*  ocard = make_card(this, m_card_bg);
    wxBoxSizer* os    = new wxBoxSizer(wxVERTICAL);
    {
        os->Add(text(ocard, Label::Head_14, _L("Adapt objects"), m_text), 0, wxBOTTOM, s8);
        m_adapt_desc = text(ocard, Label::Body_12, wxEmptyString, m_dim, FromDIP(460));
        os->Add(m_adapt_desc, 0, wxBOTTOM, s12);
        m_obj_tool = new ComboBox(ocard, wxID_ANY, "", wxDefaultPosition, wxSize(FromDIP(260), -1), 0, nullptr, wxCB_READONLY);
        for (size_t i = 0; i < n_tools; ++i) {
            const int sz = i < m_vnozzle_combos.size() ? std::max(0, m_vnozzle_combos[i]->GetSelection()) : 1;
            m_obj_tool->Append(wxString::Format(_L("Nozzle %d"), int(i + 1)) + "  ·  " + wxString(VNOZZLE_SIZES[sz]) + " mm");
        }
        int first_diff = 0;   // default: the first tool whose real nozzle is not the declared one
        for (size_t i = 0; i < m_vnozzle_combos.size() && nd; ++i) {
            const int sz = m_vnozzle_combos[i]->GetSelection();
            if (sz >= 0 && std::abs(std::stod(VNOZZLE_SIZES[sz]) - nd->values[i]) > 0.001) { first_diff = int(i); break; }
        }
        if (n_tools > 0) m_obj_tool->SetSelection(first_diff);
        os->Add(m_obj_tool, 0, wxBOTTOM, s12);

        m_obj_list = new wxScrolledWindow(ocard, wxID_ANY, wxDefaultPosition, wxSize(-1, FromDIP(260)), wxVSCROLL);
        m_obj_list->SetBackgroundColour(m_card_bg);
        m_obj_list->SetScrollRate(0, FromDIP(10));
        m_obj_list->SetSizer(new wxBoxSizer(wxVERTICAL));
        os->Add(m_obj_list, 1, wxEXPAND);

        wxBoxSizer* foot = new wxBoxSizer(wxHORIZONTAL);
        m_adapt_btn = new Button(ocard, _L("Adapt"));
        m_adapt_btn->SetStyle(ButtonStyle::Confirm, ButtonType::Choice);
        m_adapt_btn->Bind(wxEVT_BUTTON, [this](wxCommandEvent&) { adapt_objects(); });
        foot->Add(m_adapt_btn, 0, wxALIGN_CENTER_VERTICAL);
        m_adapt_note = text(ocard, Label::Body_11, _L("Writes the object's own settings. Ctrl+Z undoes it."), m_dim);
        foot->Add(m_adapt_note, 0, wxALIGN_CENTER_VERTICAL | wxLEFT, s12);
        os->Add(foot, 0, wxTOP, s12);

        m_obj_tool->Bind(wxEVT_COMBOBOX, [this](wxCommandEvent& e) { refresh_objects(); e.Skip(); });
    }
    wxBoxSizer* opad = new wxBoxSizer(wxVERTICAL);
    opad->Add(os, 1, wxEXPAND | wxALL, s16);
    ocard->SetSizer(opad);

    page_nozzle->Add(vcard, 0, wxEXPAND);
    page_nozzle->AddSpacer(s12);
    page_nozzle->Add(ocard, 1, wxEXPAND);

    // ===================================== Energy page ======================================
    wxBoxSizer* page_energy = new wxBoxSizer(wxVERTICAL);
    {
        StaticBox*  ecard  = make_card(this, m_card_bg);
        wxBoxSizer* es     = new wxBoxSizer(wxVERTICAL);
        const int   indent = FromDIP(28);
        const int   wrap   = FromDIP(520);

        wxBoxSizer* r1 = new wxBoxSizer(wxHORIZONTAL);
        m_toolsleep_cb = new CheckBox(ecard);
        m_toolsleep_cb->SetValue(wxGetApp().app_config->get_bool(TOOLSLEEP_KEY));
        r1->Add(m_toolsleep_cb, 0, wxALIGN_CENTER_VERTICAL | wxRIGHT, s8);
        r1->Add(text(ecard, Label::Head_14, _L("Turn off unused hotends fully (0 °C)"), m_text), 0, wxALIGN_CENTER_VERTICAL);
        es->Add(r1, 0);
        wxBoxSizer* c1 = new wxBoxSizer(wxVERTICAL);
        c1->Add(text(ecard, Label::Body_12,
                     _L("After a tool's last extrusion, its standby command is set to 0 °C instead of the idle temperature, "
                        "so it stops heating for the rest of the print. Saves around 3 W per idle hotend, and stops the "
                        "filament parked in the nozzle from cooking. A tool is only switched off when nothing uses it again."),
                     m_dim, wrap), 0, wxTOP, s8);
        if (!ooze_prevention_active())
            c1->Add(text(ecard, Label::Body_12,
                         _L("Ooze prevention is off in this print profile, so there is no standby command to rewrite and "
                            "nothing would be turned off."), m_warn, wrap), 0, wxTOP, s8);
        es->Add(c1, 0, wxLEFT, indent);
        es->AddSpacer(s24);

        wxBoxSizer* r2 = new wxBoxSizer(wxHORIZONTAL);
        m_deepsleep_cb = new CheckBox(ecard);
        m_deepsleep_cb->SetValue(wxGetApp().app_config->get_bool(DEEPSLEEP_KEY));
        r2->Add(m_deepsleep_cb, 0, wxALIGN_CENTER_VERTICAL | wxRIGHT, s8);
        Label* deep_title = text(ecard, Label::Head_14, _L("Extra Energy Save mode"), m_text);
        m_deepsleep_dim.push_back(deep_title);
        r2->Add(deep_title, 0, wxALIGN_CENTER_VERTICAL);
        es->Add(r2, 0);
        wxBoxSizer* c2 = new wxBoxSizer(wxVERTICAL);
        Label* deep_body = text(ecard, Label::Body_12,
            _L("Also switches a tool off while it waits, not only when it has finished for good: a tool that prints on "
               "layer 2 and is not needed until layer 200 goes to 0 °C for the gap. It costs no print time: a tool coming "
               "back too soon keeps its heat, and preheating starts well before the tool is picked up."), m_dim, wrap);
        m_deepsleep_dim.push_back(deep_body);
        c2->Add(deep_body, 0, wxTOP, s8);
        es->Add(c2, 0, wxLEFT, indent);

        wxBoxSizer* epad = new wxBoxSizer(wxVERTICAL);
        epad->Add(es, 1, wxEXPAND | wxALL, s16);
        ecard->SetSizer(epad);
        page_energy->Add(ecard, 0, wxEXPAND);
    }

    root->Add(page_nozzle, 1, wxEXPAND | wxLEFT | wxRIGHT, s24);
    root->Add(page_energy, 1, wxEXPAND | wxLEFT | wxRIGHT, s24);
    root->AddSpacer(s16);
    m_tab_pages = { page_nozzle, page_energy };

    m_vnozzle_cb->Bind(wxEVT_TOGGLEBUTTON, [this](wxCommandEvent& e) { sync_enabled(); e.Skip(); });
    m_toolsleep_cb->Bind(wxEVT_TOGGLEBUTTON, [this](wxCommandEvent& e) { sync_enabled(); e.Skip(); });

    DialogButtons* buttons = new DialogButtons(this, { "OK", "Cancel" });
    if (Button* ok = buttons->GetOK())
        ok->Bind(wxEVT_BUTTON, [this](wxCommandEvent&) { apply(); finish(); });
    if (Button* cancel = buttons->GetCANCEL())
        cancel->Bind(wxEVT_BUTTON, [this](wxCommandEvent&) { finish(); });
    root->Add(buttons, 0, wxEXPAND);

    Bind(wxEVT_CLOSE_WINDOW, [this](wxCloseEvent&) { finish(); });
    // Not modal: the scene stays usable. Coming back to the panel re-reads the objects, in case
    // they changed meanwhile (added, deleted, retooled).
    Bind(wxEVT_ACTIVATE, [this](wxActivateEvent& e) { if (e.GetActive()) refresh_objects(); e.Skip(); });

    wxGetApp().UpdateDlgDarkUI(this);
    SetSizer(root);
    refresh_objects();
    sync_enabled();
    select_tab(0);
    CenterOnParent();
}

void NeotkoBedNozzleExtrasDialog::select_tab(size_t idx)
{
    wxSizer* root = GetSizer();
    for (size_t i = 0; i < m_tab_pages.size(); ++i) {
        root->Show(m_tab_pages[i], i == idx, true);
        if (i < m_tab_buttons.size())
            m_tab_buttons[i]->SetStyle(i == idx ? ButtonStyle::Confirm : ButtonStyle::Regular, ButtonType::Choice);
    }
    Layout();
    Fit();
    // Never taller than the screen's usable area (Dock and menu bar left out): the objects list
    // scrolls instead, so OK / Cancel stay reachable on a laptop screen.
    const wxRect area = wxDisplay(wxDisplay::GetFromWindow(this) == wxNOT_FOUND ? 0u : unsigned(wxDisplay::GetFromWindow(this))).GetClientArea();
    if (GetSize().y > area.height) {
        SetSize(GetSize().x, area.height);
        Move(GetPosition().x, area.y);
        Layout();
    }
}

void NeotkoBedNozzleExtrasDialog::refresh_objects()
{
    if (m_obj_list == nullptr || m_obj_tool == nullptr) return;
    m_obj_changes.clear();
    wxSizer* list = m_obj_list->GetSizer();
    list->Clear(true);

    // Keep the tool combo's size labels current.
    for (size_t i = 0; i < m_vnozzle_combos.size() && i < m_obj_tool->GetCount(); ++i) {
        const int sz = std::max(0, m_vnozzle_combos[i]->GetSelection());
        m_obj_tool->SetString(i, wxString::Format(_L("Nozzle %d"), int(i + 1)) + "  ·  " + wxString(VNOZZLE_SIZES[sz]) + " mm");
    }
    const bool automatic = m_vnozzle_auto_cb == nullptr || m_vnozzle_auto_cb->GetValue();
    if (m_adapt_desc)
        m_adapt_desc->SetLabel(automatic
            ? _L("Automatic adjustment is on: every object already prints with its nozzle's widths and wall loops.")
            : _L("Objects printed by a nozzle, and the widths its real size wants. Tick the ones to change."));
    m_obj_tool->Enable(!automatic);
    if (automatic) {
        m_obj_list->FitInside();
        m_obj_list->Layout();
        update_adapt_button();
        return;
    }
    const int tool = m_obj_tool->GetSelection();
    if (tool < 0 || size_t(tool) >= m_vnozzle_combos.size()) { update_adapt_button(); return; }
    const int sz = std::max(0, m_vnozzle_combos[tool]->GetSelection());
    const double phys = std::stod(VNOZZLE_SIZES[sz]);
    const VNWidths& want = VNOZZLE_WIDTHS[sz];
    const DynamicPrintConfig& print = wxGetApp().preset_bundle->prints.get_edited_preset().config;
    const int s4 = FromDIP(4), s8 = FromDIP(8), s12 = FromDIP(12);

    // A part's own setting beats the object's (assemblies), the object's beats the profile.
    auto value_of = [&](const ModelObject* mo, const char* key) -> const ConfigOption* {
        for (const ModelVolume* mv : mo->volumes)
            if (mv->is_model_part() && mv->config.has(key)) return mv->config.option(key);
        if (mo->config.has(key)) return mo->config.option(key);
        return print.option(key);
    };
    auto mm_of = [&](const ConfigOption* o) -> double {
        if (const auto* fp = dynamic_cast<const ConfigOptionFloatOrPercent*>(o))
            return fp->percent ? fp->value * phys / 100. : fp->value;
        return o ? o->getFloat() : 0.;
    };
    auto lbl = [&](wxWindow* parent, const wxFont& f, const wxString& t, const wxColour& fg) {
        Label* l = new Label(parent, f, t);
        l->SetForegroundColour(fg);
        l->SetBackgroundColour(parent->GetBackgroundColour());
        return l;
    };

    // Editable proposal: «→ [0.22]». Prefilled with the factory value of the size; the user may type their own.
    auto value_field = [&](wxWindow* parent, const ModelObject* mo, const std::string& key, wxString v) -> wxSizer* {
        if (auto it = m_typed.find({ mo, key }); it != m_typed.end()) v = it->second;
        wxBoxSizer* bs = new wxBoxSizer(wxHORIZONTAL);
        bs->Add(lbl(parent, Label::Head_12, wxString::FromUTF8("→"), m_accent), 0, wxALIGN_CENTER_VERTICAL | wxRIGHT, s8);
        TextInput* t = new TextInput(parent, v, wxEmptyString, wxEmptyString, wxDefaultPosition, wxSize(FromDIP(72), -1), wxTE_CENTRE);
        wxGetApp().UpdateDarkUI(t);                  // created after the dialog was themed
        t->SetTextColor(StateColor(std::make_pair(m_dim, (int) StateColor::Disabled), std::make_pair(m_accent, (int) StateColor::Normal)));
        bs->Add(t, 0, wxALIGN_CENTER_VERTICAL);
        t->GetTextCtrl()->Bind(wxEVT_TEXT, [this, mo, key, t](wxCommandEvent& e) {
            m_typed[{ mo, key }] = t->GetTextCtrl()->GetValue(); e.Skip(); });
        m_last_field = t;
        return bs;
    };

    int shown = 0;
    for (ModelObject* mo : wxGetApp().model().objects) {
        std::set<int> tools;
        bool painted = false;
        int obj_ext = mo->config.has("extruder") ? mo->config.opt_int("extruder") : 0;
        if (obj_ext <= 0) obj_ext = 1;
        for (const ModelVolume* mv : mo->volumes) {
            if (!mv->is_model_part()) continue;
            const int e = mv->config.has("extruder") ? mv->config.opt_int("extruder") : 0;
            tools.insert(e > 0 ? e : obj_ext);
            if (!mv->mmu_segmentation_facets.empty()) painted = true;
        }
        if (tools.count(tool + 1) == 0) continue;
        ++shown;

        // One sub-card per object: [tick] name, then setting | now | → new.
        StaticBox*  card = make_card(m_obj_list, m_sub_bg);
        wxBoxSizer* row  = new wxBoxSizer(wxHORIZONTAL);   // thumbnail | name + settings
        wxStaticBitmap* thumb = new wxStaticBitmap(card, wxID_ANY, object_thumbnail(mo, tool_colour(size_t(tool)), FromDIP(64), m_sub_bg));
        row->Add(thumb, 0, wxALIGN_TOP | wxRIGHT, s12);
        wxBoxSizer* cs   = new wxBoxSizer(wxVERTICAL);
        wxBoxSizer* head = new wxBoxSizer(wxHORIZONTAL);
        ObjChange ch;
        ch.mo = mo;
        const bool blocked = painted || tools.size() > 1;
        if (!blocked) {
            ch.cb = new CheckBox(card);
            ch.cb->SetValue(m_unticked.count(mo) == 0);
            CheckBox* cbp = ch.cb;
            ch.cb->Bind(wxEVT_TOGGLEBUTTON, [this, mo, cbp](wxCommandEvent& e) {
                if (cbp->GetValue()) m_unticked.erase(mo); else m_unticked.insert(mo);
                update_adapt_button(); e.Skip(); });
            head->Add(ch.cb, 0, wxALIGN_CENTER_VERTICAL | wxRIGHT, s8);
        }
        head->Add(lbl(card, Label::Head_13, wxString::FromUTF8(mo->name), m_text), 1, wxALIGN_CENTER_VERTICAL);
        cs->Add(head, 0, wxEXPAND);

        if (blocked) {
            cs->Add(lbl(card, Label::Body_11, painted ? _L("Painted: not adapted.") : _L("Uses more than one nozzle: not adapted."),
                        m_warn), 0, wxTOP, s4);
        } else {
            wxFlexGridSizer* g = new wxFlexGridSizer(4, s4, s12);
            g->AddGrowableCol(0, 1);
            double outer_now = 0.;
            for (size_t k = 0; k < 6; ++k) {
                const ConfigOption* o = value_of(mo, VNOZZLE_WIDTH_KEYS[k]);
                if (o == nullptr) continue;
                double now = mm_of(o);
                if (now <= 0. && k > 0) {   // 0 = auto: follows «Default» (line_width)
                    if (k == 1) if (const ConfigOption* lw = value_of(mo, "line_width")) outer_now = mm_of(lw);
                    continue;
                }
                if (k == 1) outer_now = now;
                if (std::abs(now - want.w[k]) < 0.005) continue;
                const ConfigOptionDef* def = print_config_def.get(VNOZZLE_WIDTH_KEYS[k]);
                g->Add(lbl(card, Label::Body_12, def ? _(def->label) : wxString(VNOZZLE_WIDTH_KEYS[k]), m_dim), 0, wxALIGN_CENTER_VERTICAL);
                g->Add(lbl(card, Label::Body_12, wxString::FromUTF8(o->serialize()), m_dim), 0, wxALIGN_RIGHT | wxALIGN_CENTER_VERTICAL);
                g->Add(value_field(card, mo, VNOZZLE_WIDTH_KEYS[k], wxString::Format("%.2f", want.w[k])), 0, wxALIGN_CENTER_VERTICAL);
                ch.widths.emplace_back(VNOZZLE_WIDTH_KEYS[k], m_last_field);
                g->Add(new WidthBar(card, m_last_field, phys, k == 3, m_sub_bg, m_card_border, m_accent, m_dim),
                       0, wxALIGN_CENTER_VERTICAL);
            }
            // Wall loops that keep the same wall thickness with the new outer width.
            if (const ConfigOption* wl = value_of(mo, "wall_loops"); wl != nullptr && outer_now > 0.) {
                const int now  = wl->getInt();
                const int keep = std::max(1, int(std::lround(now * outer_now / want.w[1])));
                if (keep != now) {
                    g->Add(lbl(card, Label::Body_12, _L("Wall loops"), m_dim), 0, wxALIGN_CENTER_VERTICAL);
                    g->Add(lbl(card, Label::Body_12, wxString::Format("%d", now), m_dim), 0, wxALIGN_RIGHT | wxALIGN_CENTER_VERTICAL);
                    g->Add(value_field(card, mo, "wall_loops", wxString::Format("%d", keep)), 0, wxALIGN_CENTER_VERTICAL);
                    ch.wall_loops = m_last_field;
                    g->AddSpacer(0);
                }
            }
            if (ch.widths.empty() && ch.wall_loops == nullptr) {
                cs->Add(lbl(card, Label::Body_11, _L("Already right for this nozzle."), m_dim), 0, wxTOP, s4);
                if (ch.cb) { ch.cb->SetValue(false); ch.cb->Enable(false); }
            } else
                cs->Add(g, 0, wxEXPAND | wxTOP, s8);
        }
        row->Add(cs, 1, wxEXPAND);
        wxBoxSizer* cpad = new wxBoxSizer(wxVERTICAL);
        cpad->Add(row, 1, wxEXPAND | wxALL, s12);
        card->SetSizer(cpad);
        // Click the card (or its texts) to see the object: selects it in the scene and the list.
        ch.card = card;
        auto on_click = [this, mo](wxMouseEvent& e) { show_object(mo); e.Skip(); };
        card->Bind(wxEVT_LEFT_UP, on_click);
        for (wxWindow* w : card->GetChildren())
            if (dynamic_cast<Label*>(w) != nullptr || dynamic_cast<wxStaticBitmap*>(w) != nullptr) { w->Bind(wxEVT_LEFT_UP, on_click); w->SetCursor(wxCursor(wxCURSOR_HAND)); }
        card->SetCursor(wxCursor(wxCURSOR_HAND));
        list->Add(card, 0, wxEXPAND | wxBOTTOM | wxRIGHT, s8);
        m_obj_changes.push_back(std::move(ch));
    }
    if (m_selected_mo != nullptr)   // keep the picked card marked
        for (ObjChange& c : m_obj_changes)
            if (c.card && c.mo == m_selected_mo) { c.card->SetBorderColor(StateColor(m_accent)); c.card->SetBorderWidth(2); }
    if (shown == 0)
        list->Add(lbl(m_obj_list, Label::Body_12, _L("No object prints with this nozzle."), m_dim), 0, wxTOP, s8);
    m_obj_list->FitInside();
    m_obj_list->Layout();
    update_adapt_button();
}

void NeotkoBedNozzleExtrasDialog::update_adapt_button()
{
    if (m_adapt_btn == nullptr) return;
    int n = 0;
    for (const ObjChange& c : m_obj_changes)
        if (c.cb && c.cb->GetValue()) ++n;
    m_adapt_btn->SetLabel(n == 1 ? _L("Adapt 1 object") : wxString::Format(_L("Adapt %d objects"), n));
    m_adapt_btn->Enable(n > 0 && m_vnozzle_cb && m_vnozzle_cb->GetValue() && m_vnozzle_auto_cb && !m_vnozzle_auto_cb->GetValue());
    m_adapt_btn->GetParent()->Layout();
}

// Manual mode: writes the widths and wall loops into each ticked object's own settings, as one undo step.
void NeotkoBedNozzleExtrasDialog::adapt_objects()
{
    Plater* plater = wxGetApp().plater();
    if (plater == nullptr) return;
    std::vector<size_t> idxs;
    {
        Plater::TakeSnapshot snapshot(plater, "Adapt objects to nozzle");
        const ModelObjectPtrs& objs = wxGetApp().model().objects;
        for (const ObjChange& c : m_obj_changes) {
            if (c.cb == nullptr || !c.cb->GetValue() || c.mo == nullptr) continue;
            auto num = [](TextInput* t) {
                std::string v = t->GetTextCtrl()->GetValue().ToStdString();
                for (char& ch : v) if (ch == ',') ch = '.';
                try { return std::stod(v); } catch (...) { return 0.; }
            };
            // Written on the object, and on every part that has its own value (it would win otherwise).
            auto write = [&](const std::string& key, ConfigOption* opt) {
                for (ModelVolume* mv : c.mo->volumes)
                    if (mv->is_model_part() && mv->config.has(key)) mv->config.set_key_value(key, opt->clone());
                c.mo->config.set_key_value(key, opt);
            };
            for (const auto& kv : c.widths)
                if (const double mm = num(kv.second); mm > 0.)
                    write(kv.first, new ConfigOptionFloatOrPercent(mm, false));
            if (c.wall_loops != nullptr)
                if (const int n = int(std::lround(num(c.wall_loops))); n > 0)
                    write("wall_loops", new ConfigOptionInt(n));
            for (size_t i = 0; i < objs.size(); ++i)
                if (objs[i] == c.mo) idxs.push_back(i);
            if (ObjectList* ol = wxGetApp().obj_list())
                ol->object_config_options_changed(ObjectVolumeID{ c.mo, nullptr });
        }
    }
    for (const ObjChange& c : m_obj_changes)
        if (c.cb && c.cb->GetValue())
            for (auto it = m_typed.begin(); it != m_typed.end();)
                it = (it->first.first == c.mo) ? m_typed.erase(it) : std::next(it);
    if (!idxs.empty()) {
        plater->changed_objects(idxs);
        m_changed = true;
    }
    refresh_objects();
    if (m_adapt_note)
        m_adapt_note->SetLabel(wxString::Format(_L("%d adapted. Ctrl+Z undoes it."), int(idxs.size())));
}

void NeotkoBedNozzleExtrasDialog::show_object(ModelObject* mo)
{
    m_selected_mo = mo;
    if (ObjectList* ol = wxGetApp().obj_list())
        ol->select_item(ObjectVolumeID{ mo, nullptr });
    // Mark the picked card.
    for (ObjChange& c : m_obj_changes)
        if (c.card) {
            c.card->SetBorderColor(StateColor(c.mo == mo ? m_accent : m_card_border));
            c.card->SetBorderWidth(c.mo == mo ? 2 : 1);
            c.card->Refresh();
        }
    if (Plater* p = wxGetApp().plater())
        if (GLCanvas3D* c = p->get_current_canvas3D()) { c->zoom_to_selection(); c->set_as_dirty(); }
}

// Extra Energy Save is meaningless with its parent off; the virtual nozzle fields follow theirs.
void NeotkoBedNozzleExtrasDialog::sync_enabled()
{
    const bool on = m_toolsleep_cb->GetValue();
    if (m_deepsleep_cb != nullptr) m_deepsleep_cb->Enable(on);
    for (wxWindow* w : m_deepsleep_dim) w->Enable(on);
    const bool vn = m_vnozzle_cb != nullptr && m_vnozzle_cb->GetValue();
    for (wxWindow* w : m_vnozzle_dim) w->Enable(vn);
    for (ComboBox* c : m_vnozzle_combos) c->Enable(vn);
    for (VNRow& r : m_vnozzle_rows)
        for (TextInput* t : { r.flow, r.retract, r.min_lh, r.max_lh, r.first }) t->Enable(vn);
    // «Base» only matters in Automatic.
    const bool automatic = m_vnozzle_auto_cb == nullptr || m_vnozzle_auto_cb->GetValue();
    for (VNRow& r : m_vnozzle_rows)
        if (r.base) r.base->Enable(vn && automatic);
    update_adapt_button();
}

// Lists Factory + the process presets of the size picked in the row; selects `keep` when it is there.
void NeotkoBedNozzleExtrasDialog::vnozzle_fill_base(size_t tool, const std::string& keep)
{
    if (tool >= m_vnozzle_rows.size() || tool >= m_vnozzle_combos.size() || !m_vnozzle_rows[tool].base) return;
    ComboBox* c = m_vnozzle_rows[tool].base;
    const int sel = m_vnozzle_combos[tool]->GetSelection();
    std::vector<std::string>& names = m_vnozzle_base_names[tool];
    names = { std::string() };
    if (sel >= 0 && sel <= 3)
        for (const std::string& n : vnozzle_base_presets(VNOZZLE_SIZES[sel])) names.push_back(n);
    c->Clear();
    c->Append(_L("Factory"));
    int pick = 0;
    for (size_t k = 1; k < names.size(); ++k) {
        c->Append(vnozzle_base_label(names[k]));
        if (names[k] == keep) pick = int(k);
    }
    c->SetSelection(pick);
    if (pick > 0) c->SetToolTip(wxString::FromUTF8(names[pick]));
}

void NeotkoBedNozzleExtrasDialog::vnozzle_fill_defaults(size_t tool)
{
    if (tool >= m_vnozzle_rows.size() || tool >= m_vnozzle_combos.size()) return;
    const int sel = m_vnozzle_combos[tool]->GetSelection();
    if (sel < 0 || sel > 3) return;
    const VNDefaults& d = VNOZZLE_DEFAULTS[sel];
    m_vnozzle_rows[tool].flow->GetTextCtrl()->SetValue(d.flow);
    m_vnozzle_rows[tool].min_lh->GetTextCtrl()->SetValue(d.min_lh);
    m_vnozzle_rows[tool].max_lh->GetTextCtrl()->SetValue(d.max_lh);
    m_vnozzle_rows[tool].first->GetTextCtrl()->SetValue(d.first);
}

void NeotkoBedNozzleExtrasDialog::apply()
{
    NeoDebug::write(NeoDebug::VNOZZLE, "[VN] panel apply (OK)");
    auto store = [this](const char* key, bool now) {
        if (wxGetApp().app_config->get_bool(key) != now) {
            wxGetApp().app_config->set_bool(key, now);
            m_changed = true;
        }
    };
    store(TOOLSLEEP_KEY, m_toolsleep_cb->GetValue());
    store(DEEPSLEEP_KEY, m_deepsleep_cb->GetValue());
    store(VNOZZLE_KEY, m_vnozzle_cb->GetValue());
    for (size_t i = 0; i < m_vnozzle_combos.size(); ++i) {
        const int sel = m_vnozzle_combos[i]->GetSelection();
        if (sel < 0 || sel > 3) continue;
        const std::string key = vnozzle_tool_key(i);
        if (wxGetApp().app_config->get(key) != VNOZZLE_SIZES[sel]) {
            wxGetApp().app_config->set(key, VNOZZLE_SIZES[sel]);
            m_changed = true;
        }
    }
    // Per-nozzle settings: stored as typed (trimmed, comma -> dot); a non-number is stored empty.
    auto store_num = [this](const std::string& key, TextInput* t) {
        std::string v = t->GetTextCtrl()->GetValue().ToStdString();
        v.erase(0, v.find_first_not_of(" \t")); v.erase(v.find_last_not_of(" \t") + 1);
        for (char& c : v) if (c == ',') c = '.';
        if (!v.empty()) { try { if (std::stod(v) <= 0.) v.clear(); } catch (...) { v.clear(); } }
        if (wxGetApp().app_config->get(key) != v) { wxGetApp().app_config->set(key, v); m_changed = true; }
    };
    for (size_t i = 0; i < m_vnozzle_rows.size(); ++i) {
        store_num(vnozzle_set_key(i, "flow"),    m_vnozzle_rows[i].flow);
        store_num(vnozzle_set_key(i, "retract"), m_vnozzle_rows[i].retract);
        store_num(vnozzle_set_key(i, "minlh"),   m_vnozzle_rows[i].min_lh);
        store_num(vnozzle_set_key(i, "maxlh"),   m_vnozzle_rows[i].max_lh);
        store_num(vnozzle_set_key(i, "first"),   m_vnozzle_rows[i].first);
        store_num(vnozzle_set_key(i, "wpct"),    m_vnozzle_rows[i].width_pct);
        store_num(vnozzle_set_key(i, "temp"),    m_vnozzle_rows[i].temp);
        if (ComboBox* b = m_vnozzle_rows[i].base) {
            const int k = b->GetSelection();
            const std::string name = (k > 0 && size_t(k) < m_vnozzle_base_names[i].size()) ? m_vnozzle_base_names[i][k] : std::string();
            if (wxGetApp().app_config->get(vnozzle_set_key(i, "base")) != name) {
                wxGetApp().app_config->set(vnozzle_set_key(i, "base"), name);
                m_changed = true;
            }
        }
    }
    store_num(VNOZZLE_PASS_PCT_KEY, m_vnozzle_pass_pct);
    if (m_vnozzle_auto_cb && vnozzle_auto_on() != m_vnozzle_auto_cb->GetValue()) {
        wxGetApp().app_config->set(VNOZZLE_AUTO_KEY, m_vnozzle_auto_cb->GetValue() ? "1" : "0");
        m_changed = true;
    }
    // The project carries a copy: a change here makes it «modified» (Save Project enabled).
    if (neotko_vnozzle_store_in_project())
        if (Plater* plater = wxGetApp().plater()) { plater->set_plater_dirty(true); plater->update_project_dirty_from_presets(); }
}

void NeotkoBedNozzleExtrasDialog::on_dpi_changed(const wxRect& suggested_rect)
{
    Fit();
    Refresh();
}

// One panel at a time; clicking the button again brings it to the front.
static NeotkoBedNozzleExtrasDialog* s_extras_dlg = nullptr;

void NeotkoBedNozzleExtrasDialog::finish()
{
    if (m_on_close) m_on_close(m_changed);
    s_extras_dlg = nullptr;
    Destroy();
}

// ---- Virtual nozzles in the project (plan §17 B) -------------------------------------------------
// The panel's values live in app_config (that is what neotko_full_config reads). The project carries a
// copy: «key=value» lines of every panel key, in project_config["neotko_vnozzle_project"] (saved in
// the 3MF). Opening a project that has it puts those values back into app_config, so the panel and
// the slice show them and the next new project starts from them.
static std::vector<std::string> vnozzle_panel_keys()
{
    std::vector<std::string> keys{ VNOZZLE_KEY, VNOZZLE_PASS_PCT_KEY, VNOZZLE_AUTO_KEY };
    const auto* nd = wxGetApp().preset_bundle->printers.get_edited_preset().config.option<ConfigOptionFloats>("nozzle_diameter");
    const size_t n = nd ? nd->values.size() : 4;
    for (size_t i = 0; i < n; ++i) {
        keys.push_back(vnozzle_tool_key(i));
        for (const char* what : { "flow", "temp", "retract", "minlh", "maxlh", "first", "wpct", "base" })
            keys.push_back(vnozzle_set_key(i, what));
    }
    return keys;
}

bool neotko_vnozzle_store_in_project()
{
    std::string text;
    for (const std::string& key : vnozzle_panel_keys())
        text += key + "=" + wxGetApp().app_config->get(key) + "\n";
    DynamicPrintConfig& project = wxGetApp().preset_bundle->project_config;
    if (project.has("neotko_vnozzle_project") && project.opt_string("neotko_vnozzle_project") == text)
        return false;
    project.set_key_value("neotko_vnozzle_project", new ConfigOptionString(text));
    return true;
}

bool neotko_vnozzle_load_from_project()
{
    NeoDebug::write(NeoDebug::VNOZZLE, "[VN] load_from_project");
    const DynamicPrintConfig& project = wxGetApp().preset_bundle->project_config;
    if (!project.has("neotko_vnozzle_project")) return false;
    const std::string text = project.opt_string("neotko_vnozzle_project");
    if (text.empty()) return false;   // project saved before this existed / never touched the panel
    const std::vector<std::string> known = vnozzle_panel_keys();
    std::istringstream lines(text);
    std::string line;
    while (std::getline(lines, line)) {
        const size_t eq = line.find('=');
        if (eq == std::string::npos) continue;
        const std::string key = line.substr(0, eq);
        if (std::find(known.begin(), known.end(), key) != known.end())
            wxGetApp().app_config->set(key, line.substr(eq + 1));
    }
    if (s_extras_dlg != nullptr)   // an open panel would show stale values: close it
        s_extras_dlg->Close();
    return true;
}

void neotko_vnozzle_set_tool(size_t tool, const std::string& size)
{
    AppConfig* ac = wxGetApp().app_config;
    ac->set_bool(VNOZZLE_KEY, true);
    ac->set(vnozzle_tool_key(tool), size);
    for (int k = 0; k < 4; ++k)
        if (size == VNOZZLE_SIZES[k]) {   // the size's factory values (the panel does the same on a size change)
            const VNDefaults& d = VNOZZLE_DEFAULTS[k];
            ac->set(vnozzle_set_key(tool, "flow"),  d.flow);
            ac->set(vnozzle_set_key(tool, "minlh"), d.min_lh);
            ac->set(vnozzle_set_key(tool, "maxlh"), d.max_lh);
            ac->set(vnozzle_set_key(tool, "first"), d.first);
        }
    if (s_extras_dlg != nullptr)   // an open panel would show stale values
        s_extras_dlg->Close();
    NeoDebug::write(NeoDebug::VNOZZLE, "[VN] set_tool tool=" + std::to_string(tool) + " size=" + size +
                                       " now=" + ac->get(vnozzle_tool_key(tool)));
    if (neotko_vnozzle_store_in_project())
        if (Plater* plater = wxGetApp().plater()) { plater->set_plater_dirty(true); plater->update_project_dirty_from_presets(); }
}

void neotko_vnozzle_notify()
{
    Plater* plater = wxGetApp().plater();
    if (plater == nullptr) return;
    NotificationManager& nm = *plater->get_notification_manager();
    nm.close_notification_of_type(NotificationType::NeotkoVirtualNozzles);
    AppConfig* ac = wxGetApp().app_config;
    if (!ac->get_bool(VNOZZLE_KEY)) return;
    const DynamicPrintConfig& printer = wxGetApp().preset_bundle->printers.get_edited_preset().config;
    const DynamicPrintConfig& print   = wxGetApp().preset_bundle->prints.get_edited_preset().config;
    const auto* nd = printer.option<ConfigOptionFloats>("nozzle_diameter");
    if (nd == nullptr) return;
    std::string list;
    double declared_any = 0.;
    for (size_t i = 0; i < nd->values.size(); ++i) {
        double phys = 0.;
        try { const std::string v = ac->get(vnozzle_tool_key(i)); if (!v.empty()) phys = std::stod(v); } catch (...) {}
        const double dec = nd->values[i];
        if (phys <= 0. || std::abs(phys - dec) < 1e-3) continue;
        declared_any = dec;
        // Outer wall as set (on the declared nozzle) -> what this nozzle prints.
        double was = 0.;
        if (const auto* ow = print.option<ConfigOptionFloatOrPercent>("outer_wall_line_width"))
            was = ow->get_abs_value(dec);
        if (was <= 0.)
            if (const auto* lw = print.option<ConfigOptionFloatOrPercent>("line_width")) was = lw->get_abs_value(dec);
        if (was <= 0.) was = 1.125 * dec;
        double pct = 100.;
        try { const std::string v = ac->get(vnozzle_set_key(i, "wpct")); if (!v.empty() && std::stod(v) > 0.) pct = std::stod(v); } catch (...) {}
        const double now = vnozzle_auto_on() ? 1.125 * phys * pct / 100. : (was > 1.3 * phys ? was * phys / dec : was);
        const std::string flow = ac->get(vnozzle_set_key(i, "flow"));
        list += (boost::format(_u8L("Nozzle %1% is sliced as a real %2% mm: outer wall %3$.2f -> %4$.2f mm%5%")) % (i + 1) % phys % was % now %
                 (flow.empty() ? std::string() : (boost::format(_u8L(", flow up to %1% mm³/s")) % flow).str())).str() + ". ";
    }
    if (list.empty()) return;
    const std::string text = _u8L("Virtual nozzles: ") + list +
        (boost::format(_u8L("The G-code header keeps %1% mm on every nozzle so the printer accepts the file. "
                            "Mount the real nozzles on those heads before printing.")) % declared_any).str();
    nm.push_notification(NotificationType::NeotkoVirtualNozzles, NotificationManager::NotificationLevel::PrintInfoNotificationLevel, text);
}

void neotko_close_bed_nozzle_extras()
{
    if (s_extras_dlg != nullptr)
        s_extras_dlg->Close();   // EVT_CLOSE_WINDOW => finish(): same as Cancel
}

void neotko_show_bed_nozzle_extras(wxWindow* parent, std::function<void(bool changed)> on_close)
{
    if (s_extras_dlg != nullptr) { s_extras_dlg->Raise(); return; }
    s_extras_dlg = new NeotkoBedNozzleExtrasDialog(parent);
    s_extras_dlg->set_on_close(std::move(on_close));
    s_extras_dlg->Show();
}

}} // namespace Slic3r::GUI
