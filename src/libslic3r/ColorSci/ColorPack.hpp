// 15-nov-2026 — UN SOLO MODELO DE COLOR. RealView es el maestro: `vectoriza/unifica/unifica.py` renderiza una carta
// de pilas planas con RealView y ajusta a esos renders los números de la Lupa (K/S por canal y S por filamento).
// El resultado vive en <data_dir>/color_pack.json (o en la ruta de ORCA_COLOR_PACK). Si un filamento tiene el
// mismo color (hex) que una entrada del pack, DepthStack::km_medium usa esos números en vez de sacarlos del
// color y el TD. Sin fichero, o sin coincidencia, todo queda como antes.
#ifndef slic3r_ColorSci_ColorPack_hpp_
#define slic3r_ColorSci_ColorPack_hpp_

#include <array>

namespace Slic3r {
namespace ColorPack {

struct Entry {
    std::array<float, 3> ks { 0.f, 0.f, 0.f };   // K/S por canal (lineal)
    float                S = 0.f;                // esparcido por mm
    // El material del MAESTRO (RealView) para este filamento: lo usa la Lupa 3D, que traza la luz como RealView y no
    // necesita números ajustados, solo la misma definición del material.
    std::array<float, 3> master_rgb { 1.f, 1.f, 1.f };   // sRGB [0..1]
    float                master_td = 0.f;                 // mm (TD del maestro, sin apaños)
    bool                 has_master = false;
};

// Busca el filamento por su color sRGB [0..1] (coincide si los tres canales redondean al mismo byte).
// Carga el fichero la primera vez; si cambia en disco, lo vuelve a leer.
bool lookup(const std::array<float, 3>& rgb, Entry& out);

// Unión entre capas del maestro (modelo 2.0): probabilidad de que la luz rebote al pasar a un cordón de OTRA capa.
// 0 si no hay pack o el pack no la trae.
float layer_union();

} // namespace ColorPack
} // namespace Slic3r

#endif // slic3r_ColorSci_ColorPack_hpp_
