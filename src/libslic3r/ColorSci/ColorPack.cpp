// Ver ColorPack.hpp. 15-nov-2026.
#include "ColorPack.hpp"

#include "libslic3r/Utils.hpp"
#include "libslic3r/NeoDebug.hpp"

#include <nlohmann/json.hpp>

#include <boost/filesystem.hpp>

#include <chrono>
#include <cmath>
#include <cstdlib>
#include <fstream>
#include <map>
#include <mutex>
#include <sstream>

namespace Slic3r {
namespace ColorPack {

namespace {
std::mutex                 g_mutex;
std::map<unsigned, Entry>  g_entries;      // clave: 0xRRGGBB
std::string                g_path;
std::time_t                g_mtime  = 0;
bool                       g_tried  = false;
float                      g_union  = 0.f;

unsigned key_of(const std::array<float, 3>& rgb)
{
    unsigned k = 0;
    for (int c = 0; c < 3; ++c) {
        const float v = std::min(std::max(rgb[c], 0.f), 1.f);
        k = (k << 8) | unsigned(std::lround(v * 255.f));
    }
    return k;
}

std::string pack_path()
{
    if (const char* e = std::getenv("ORCA_COLOR_PACK"); e && *e)
        return e;
    return (boost::filesystem::path(data_dir()) / "color_pack.json").string();
}

void load_locked()
{
    // Mirar el disco como mucho una vez por segundo: km_medium se llama en cada fotograma del visor.
    static std::chrono::steady_clock::time_point last;
    const auto now = std::chrono::steady_clock::now();
    if (g_tried && now - last < std::chrono::seconds(1))
        return;
    last = now;
    const std::string path = pack_path();
    boost::system::error_code ec;
    const bool exists = boost::filesystem::exists(path, ec);
    const std::time_t mt = exists ? boost::filesystem::last_write_time(path, ec) : 0;
    if (g_tried && path == g_path && mt == g_mtime)
        return;
    g_tried = true; g_path = path; g_mtime = mt;
    g_entries.clear();
    g_union = 0.f;
    if (!exists)
        return;
    try {
        std::ifstream f(path);
        nlohmann::json j = nlohmann::json::parse(f);
        for (const auto& fil : j.at("filamentos")) {
            const std::string hex = fil.at("hex").get<std::string>();
            if (hex.size() != 7 || hex[0] != '#')
                continue;
            const unsigned k = unsigned(std::stoul(hex.substr(1), nullptr, 16));
            Entry e;
            for (int c = 0; c < 3; ++c) e.ks[c] = fil.at("ks").at(c).get<float>();
            e.S = fil.at("S").get<float>();
            if (fil.contains("hex_maestro") && fil.contains("td_maestro")) {
                const std::string mh = fil.at("hex_maestro").get<std::string>();
                if (mh.size() == 7 && mh[0] == '#') {
                    const unsigned mv = unsigned(std::stoul(mh.substr(1), nullptr, 16));
                    e.master_rgb = { ((mv >> 16) & 255) / 255.f, ((mv >> 8) & 255) / 255.f, (mv & 255) / 255.f };
                    e.master_td  = fil.at("td_maestro").get<float>();
                    e.has_master = true;
                }
            }
            if (e.S > 0.f)
                g_entries[k] = e;
        }
        g_union = std::min(std::max(j.value("union_capas", 0.f), 0.f), 0.99f);
        std::ostringstream s;
        s << "[ColorPack] cargado " << path << ": " << g_entries.size() << " filamentos (maestro "
          << j.value("maestro", std::string("?")) << ")";
        NeoDebug::write(NeoDebug::REALCOLOR, s.str());
    } catch (const std::exception& ex) {
        g_entries.clear();
        g_union = 0.f;
        NeoDebug::write(NeoDebug::REALCOLOR, std::string("[ColorPack] no se pudo leer ") + path + ": " + ex.what());
    }
}
} // namespace

bool lookup(const std::array<float, 3>& rgb, Entry& out)
{
    std::lock_guard<std::mutex> lock(g_mutex);
    load_locked();
    auto it = g_entries.find(key_of(rgb));
    if (it == g_entries.end())
        return false;
    out = it->second;
    return true;
}

float layer_union()
{
    std::lock_guard<std::mutex> lock(g_mutex);
    load_locked();
    return g_union;
}

} // namespace ColorPack
} // namespace Slic3r
