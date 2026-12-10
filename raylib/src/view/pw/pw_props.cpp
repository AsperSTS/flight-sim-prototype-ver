#include "view/pw/pw_props.hpp"

#include "view/pw/pw_assets.hpp"
#include "view/pw/pw_config.hpp"
#include "view/pw/pw_noise.hpp"
#include "view/pw/pw_view.hpp"
#include "view/pw/pw_world.hpp"

#include "raymath.h"
#include "rlgl.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <string>

namespace su57 {
namespace pw {

namespace {

// Número entre 0 y 1 a partir de (i, j, salt). Fijo: la misma celda siempre da lo mismo.
float hash01(int i, int j, uint32_t salt)
{
    uint32_t h = salt * 0x9e3779b1U;
    h ^= static_cast<uint32_t>(i) * 0x27d4eb2dU;
    h ^= static_cast<uint32_t>(j) * 0x165667b1U;
    h ^= h >> 15;
    h *= 0x2c1b3c6dU;
    h ^= h >> 12;
    h *= 0x297a2d39U;
    h ^= h >> 15;
    return static_cast<float>(h) / 4294967295.0f;
}

// Número entre 0 y 1 a partir de un variant y un índice. Para la variación interna de un prop.
float vary(uint32_t variant, int k)
{
    return hash01(static_cast<int>(variant), k, 7u);
}

// Color multiplicado por un tono (con tope en 255).
Color tinted(Color c, Vector3 t)
{
    return {static_cast<unsigned char>(std::min(255.0f, c.r * t.x)),
            static_cast<unsigned char>(std::min(255.0f, c.g * t.y)),
            static_cast<unsigned char>(std::min(255.0f, c.b * t.z)), 255};
}

// Color más claro u oscuro. k = 1 no cambia.
Color shaded(Color c, float k)
{
    return tinted(c, {k, k, k});
}

float smoothstep(float e0, float e1, float x)
{
    const float t = std::clamp((x - e0) / (e1 - e0), 0.0f, 1.0f);
    return t * t * (3.0f - 2.0f * t);
}

// Regla de colocación de un tipo de prop.
struct ScatterRule {
    PropType type;
    float cell;                // lado de la celda de la rejilla, en metros
    float Surface::*density;   // qué densidad de Surface usar
    float cluster;             // tamaño de los grupos (bosquecillos), en metros
    float sink;                // cuánto se entierra la base, en metros
    float maxNode;             // solo en nodos de este tamaño o menos (los pequeños no se ven lejos)
    uint32_t salt;             // cambia el hash por tipo, para que no coincidan las posiciones
};

// Las reglas se arman en una función y no en una constante global.
// Dos de ellas leen cfg:: (GRASS_MAX_NODE, PROPS_MAX_NODE), que se carga del .ini en main().
// Una constante global se evaluaría ANTES de main() y se quedaría con los valores por defecto.
std::array<ScatterRule, PROP_TYPE_COUNT> scatterRules()
{
    return {{
        {PropType::Grass,    8.0f,  &Surface::grass,    8.0f, 0.04f, cfg::GRASS_MAX_NODE, 101u},
        {PropType::Rock,    35.0f,  &Surface::rocks,   40.0f, 0.15f, cfg::PROPS_MAX_NODE, 202u},
        {PropType::Pine,     26.0f,  &Surface::pine,    80.0f, 0.20f, cfg::PROPS_MAX_NODE, 303u},
        {PropType::Fir,      26.0f,  &Surface::fir,     80.0f, 0.20f, cfg::PROPS_MAX_NODE, 404u},
        {PropType::Cactus,  26.0f,  &Surface::cactus,  60.0f, 0.10f, cfg::PROPS_MAX_NODE, 505u},
        {PropType::LilyPad,  6.0f,  &Surface::lily,    15.0f, 0.00f, cfg::PROPS_MAX_NODE, 606u},
        {PropType::Bush,    26.0f,  &Surface::bush,    22.0f, 0.06f, cfg::PROPS_MAX_NODE, 707u},
        {PropType::Birch,    26.0f,  &Surface::birch,   75.0f, 0.20f, cfg::PROPS_MAX_NODE, 808u},
        {PropType::Oak,     26.0f,  &Surface::oak,     85.0f, 0.25f, cfg::PROPS_MAX_NODE, 909u},
        {PropType::Willow,  26.0f,  &Surface::willow,  65.0f, 0.22f, cfg::PROPS_MAX_NODE, 1010u},
        {PropType::Palm,     26.0f,  &Surface::palm,    70.0f, 0.22f, cfg::PROPS_MAX_NODE, 1111u},
        {PropType::Maple,    26.0f,  &Surface::maple,   75.0f, 0.20f, cfg::PROPS_MAX_NODE, 1212u},
        {PropType::Cedar,   26.0f,  &Surface::cedar,   85.0f, 0.25f, cfg::PROPS_MAX_NODE, 1313u},
        {PropType::Sycamore,26.0f,  &Surface::sycamore,85.0f, 0.25f, cfg::PROPS_MAX_NODE, 1414u},
        {PropType::Spruce,   26.0f,  &Surface::spruce,  80.0f, 0.20f, cfg::PROPS_MAX_NODE, 1515u},
        {PropType::Baobab,  26.0f,  &Surface::baobab, 120.0f, 0.35f, cfg::PROPS_MAX_NODE, 1616u},
        {PropType::Elm,     26.0f,  &Surface::elm,     85.0f, 0.22f, cfg::PROPS_MAX_NODE, 1717u},
    }};
}

}  // namespace

const char* propName(PropType type)
{
    switch (type) {
        case PropType::Grass:    return "Césped";
        case PropType::Rock:     return "Roca";
        case PropType::Pine:     return "Pino";
        case PropType::Fir:      return "Abeto";
        case PropType::Cactus:   return "Cactus";
        case PropType::LilyPad:  return "Nenúfar";
        case PropType::Bush:     return "Arbusto";
        case PropType::Birch:    return "Abedul";
        case PropType::Oak:      return "Roble";
        case PropType::Willow:   return "Sauce";
        case PropType::Palm:     return "Palmera";
        case PropType::Maple:    return "Arce";
        case PropType::Cedar:    return "Cedro";
        case PropType::Sycamore: return "Sicomoro";
        case PropType::Spruce:   return "Pícea";
        case PropType::Baobab:   return "Baobab";
        case PropType::Elm:      return "Olmo";
    }
    return "?";
}

// ---------------------------------------------------------------- formas

void buildProp(MeshBuilder& b, PropType type, uint32_t variant, Vector3 tint)
{
    const float v1 = vary(variant, 1), v2 = vary(variant, 2), v3 = vary(variant, 3);

    switch (type) {
    case PropType::Grass: {
        // Mata de hierba: varias hojas en abanico. Cada hoja es un triángulo
        // estrecho que nace junto al centro y se abre hacia fuera. La base va
        // oscura y la punta clara, para que la luz parezca venir de arriba.
        // El alfa de cada color guarda cuánto se mueve con el viento:
        // 255 = rígida (raíz), 0 = suelta (punta). Lo usa props.vs.
        b.setFlat(true);
        // Un poco de variación de tono por mata: unas más claras, otras más secas.
        const float j = 0.86f + 0.28f * v3;
        const Vector3 t = {tint.x * j, tint.y * j, tint.z * j};
        const Color low = tinted({74, 120, 50, 255}, t);
        Color mid = tinted({118, 168, 72, 255}, t);
        Color high = tinted({178, 222, 120, 255}, t);
        mid.a = 120;
        high.a = 0;
        const int blades = 7 + static_cast<int>(v1 * 3.0f);
        const float baseH = 0.42f + 0.42f * v2;
        for (int k = 0; k < blades; ++k) {
            const float r1 = vary(variant, 10 + k);
            const float r2 = vary(variant, 40 + k);
            const float a = 2.0f * PI * (static_cast<float>(k) + 0.5f * r1) / static_cast<float>(blades)
                            + v3 * 0.35f;
            const float outward = 0.05f + 0.20f * r2;              // cuánto se abre la hoja
            const float h = baseH * (0.55f + 0.7f * r1);            // altura de esta hoja
            const float w = 0.05f + 0.05f * r2;                     // media anchura en la base
            const float c = std::cos(a), s = std::sin(a);
            const float bx = c * 0.04f, bz = s * 0.04f;             // nacimiento, junto al centro
            const Vector3 a0 = {bx - c * w, 0.0f, bz - s * w};
            const Vector3 a1 = {bx + c * w, 0.0f, bz + s * w};
            const Vector3 tip = {bx + c * outward, h, bz + s * outward};
            b.triangle(a0, a1, tip, low, low, high);

            // Hoja corta cruzada a media altura: da volumen sin llenar de triángulos.
            if ((k % 2) == 0) {
                const Vector3 b0 = {bx - c * w - s * w, 0.0f, bz - s * w + c * w};
                const Vector3 b1 = {bx - c * w + s * w, 0.0f, bz - s * w - c * w};
                const Vector3 tip2 = {bx - c * outward * 0.7f - s * outward * 0.3f, h * 0.5f,
                                      bz - s * outward * 0.7f + c * outward * 0.3f};
                b.triangle(b0, b1, tip2, low, low, mid);
            }
        }
        // Flores: en algunas matas, dos o tres puntos claros entre las hojas.
        if (v3 > 0.82f) {
            const Color flower = (v2 > 0.5f) ? Color{244, 238, 208, 255} : Color{246, 214, 96, 255};
            const float fh = baseH * 1.02f;
            b.blob({0.10f, fh, 0.04f}, 0.055f, 0.7f, 0.2f, variant + 11u, flower, false);
            b.blob({-0.12f, fh * 0.92f, 0.09f}, 0.05f, 0.7f, 0.2f, variant + 12u, flower, false);
            b.blob({0.02f, fh * 1.08f, -0.12f}, 0.045f, 0.7f, 0.2f, variant + 13u, flower, false);
        }
        b.setFlat(false);
        break;
    }
    case PropType::Rock: {
        // Una roca grande aplastada y, a veces, una piedra pequeña al lado.
        const Color grey = shaded({122, 117, 110, 255}, 0.85f + 0.25f * v3);
        b.blob({0.0f, 0.15f, 0.0f}, 0.5f + 0.6f * v1, 0.55f + 0.25f * v2, 0.45f, variant, grey);
        if (v2 > 0.5f) b.blob({0.7f, 0.05f, 0.3f}, 0.25f, 0.6f, 0.4f, variant + 1u, shaded(grey, 0.9f));
        break;
    }
    case PropType::Pine: {
        // Pino (11-14.5 m): tronco alto desnudo, ramas visibles y racimos irregulares de agujas.
        const float h = 11.2f + 2.8f * v1;
        const float leanX = (v2 - 0.5f) * 1.1f;
        const float leanZ = (v3 - 0.5f) * 1.1f;
        const Color barkLo = {84, 52, 34, 255};
        const Color barkHi = {124, 78, 48, 255};
        const Color leaf = {44, 88, 38, 255};
        const Color leafHi = {70, 120, 52, 255};
        const Color leafLo = {32, 68, 28, 255};
        const Vector3 mid = {leanX * 0.45f, h * 0.48f, leanZ * 0.45f};
        const Vector3 top = {leanX, h * 0.86f, leanZ};
        b.limb({0.0f, 0.0f, 0.0f}, mid, 0.34f, 0.24f, 6, barkLo, barkHi, false);
        b.limb(mid, top, 0.24f, 0.11f, 6, barkHi, barkHi, false);

        const int branches = 6;
        for (int k = 0; k < branches; ++k) {
            const float t = static_cast<float>(k) / static_cast<float>(branches - 1);
            const float a = 2.0f * PI * static_cast<float>(k) * 0.618034f + v2 * 2.0f * PI;
            const float rk = vary(variant, 10 + k);
            const float by = h * (0.50f + 0.36f * t);
            const float bt = (by - h * 0.48f) / (h * 0.38f);
            const Vector3 orig = {mid.x + (top.x - mid.x) * bt, by, mid.z + (top.z - mid.z) * bt};
            const float len = (2.3f - 1.1f * t) + 0.55f * rk;
            const float lift = 0.45f + 0.65f * t + 0.35f * rk;
            const Vector3 tip = {orig.x + std::cos(a) * len, orig.y + lift, orig.z + std::sin(a) * len};
            b.limb(orig, tip, 0.13f * (1.0f - 0.4f * t), 0.05f, 5, barkHi, barkLo, false);
            const float rad = (1.55f - 0.35f * t) + 0.30f * rk;
            b.blob({tip.x, tip.y + 0.25f, tip.z}, rad, 0.46f, 0.28f,
                   variant + static_cast<uint32_t>(k * 2), (k % 2 == 0) ? leaf : leafHi, true);
        }
        b.blob({top.x, h * 0.94f, top.z}, 1.75f, 0.48f, 0.26f, variant + 21u, leafHi, true);
        b.blob({top.x + 0.4f, h * 0.82f, top.z - 0.3f}, 1.45f, 0.46f, 0.28f, variant + 22u, leafLo, true);
        break;
    }
    case PropType::Fir: {
        // Abeto (12.5-16 m): verticilos densos de ramas 3D en abanico ligeramente levantadas.
        const float h = 12.6f + 2.8f * v1;
        const Color bark = {76, 52, 36, 255};
        const Color leafLo = {22, 58, 36, 255};
        const Color leaf = {32, 78, 46, 255};
        const Color leafHi = {54, 108, 64, 255};
        b.limb({0.0f, 0.0f, 0.0f}, {0.0f, h * 0.92f, 0.0f}, 0.32f, 0.06f, 6, shaded(bark, 0.8f), bark, false);

        const int whorls = 10;
        const float baseR = 3.35f + 0.40f * v2;
        for (int w = 0; w < whorls; ++w) {
            const float t = static_cast<float>(w) / static_cast<float>(whorls - 1);
            const float y = 1.15f + (h - 2.15f) * t;
            const float r = baseR * (1.0f - 0.78f * t);
            const int boughs = (w < 6) ? 6 : 5;
            const float rot = static_cast<float>(w) * 0.58f + v3 * 2.0f * PI;
            for (int k = 0; k < boughs; ++k) {
                const float rk = vary(variant, w * 13 + k);
                const float a = rot + 2.0f * PI * static_cast<float>(k) / static_cast<float>(boughs) + (rk - 0.5f) * 0.22f;
                const float c = std::cos(a), s = std::sin(a);
                const float px = -s, pz = c;
                const float len = r * (0.90f + 0.22f * rk);
                const float bw = len * (0.46f + 0.12f * t);
                const Vector3 p0 = {c * 0.08f, y + 0.35f, s * 0.08f};
                const Vector3 pm = {c * len * 0.56f, y - 0.04f, s * len * 0.56f};
                const Vector3 pl = {pm.x - px * bw, pm.y - 0.22f, pm.z - pz * bw};
                const Vector3 pr = {pm.x + px * bw, pm.y - 0.22f, pm.z + pz * bw};
                const Vector3 tip = {c * len, y + 0.24f * (1.0f - t) + 0.16f, s * len};
                b.triangle(p0, pm, pl, leafLo, leaf, leafLo);
                b.triangle(p0, pr, pm, leafLo, leafLo, leaf);
                b.triangle(pl, pm, tip, leafLo, leaf, leafHi);
                b.triangle(pm, pr, tip, leaf, leafLo, leafHi);
            }
        }
        b.cone({0.0f, h - 1.45f, 0.0f}, 0.72f, 1.65f, 6, leaf, leafHi);
        break;
    }
    case PropType::Cactus: {
        // Cactus saguaro: tronco con tapa y hasta dos brazos.
        // Cada brazo es un codo (bola) más un tramo vertical.
        const Color green = {64, 116, 58, 255};
        const Color light = {88, 144, 72, 255};
        const float h = 2.6f + 1.2f * v1;
        b.prism({0.0f, 0.0f, 0.0f}, 0.28f, h, 7, green, light, true);
        if (v2 > 0.3f) {
            b.blob({0.42f, 1.2f, 0.0f}, 0.24f, 1.0f, 0.1f, variant, green);
            b.prism({0.52f, 1.2f, 0.0f}, 0.2f, 1.1f, 6, green, light, true);
        }
        if (v3 > 0.4f) {
            b.blob({-0.42f, 1.7f, 0.0f}, 0.22f, 1.0f, 0.1f, variant + 1u, green);
            b.prism({-0.5f, 1.7f, 0.0f}, 0.18f, 0.9f, 6, green, light, true);
        }
        break;
    }
    case PropType::LilyPad: {
        // Nenúfar: disco plano con un corte en V. A veces, una flor rosa.
        b.disc({0.0f, 0.0f, 0.0f}, 0.35f + 0.35f * v1, 10, 0.7f, {64, 124, 52, 255});
        if (v2 > 0.7f) b.blob({0.08f, 0.07f, 0.05f}, 0.09f, 0.8f, 0.2f, variant, {236, 160, 196, 255});
        break;
    }
    case PropType::Bush: {
        // Tres matas pequenas que rotan segun la variante, inspiradas en los
        // arbustos de hoja ancha de las referencias:
        //   0 = mata redondeada, con borde ondulado y flores
        //   1 = mata espigada, con hojas largas en abanico
        //   2 = mata frondosa, con muchas hojas anchas y redondeadas
        // El tono viene del bioma y cambia un poco en cada mata.
        const float j = 0.88f + 0.22f * v3;
        const Vector3 t = {tint.x * j, tint.y * j, tint.z * j};
        const Color leaf = tinted({96, 150, 62, 255}, t);
        const Color light = shaded(leaf, 1.26f);
        const Color pale = shaded(leaf, 1.42f);
        const Color dark = shaded(leaf, 0.74f);
        const Color upper = shaded(leaf, 1.13f);
        const Color petal = (v1 > 0.66f) ? Color{248, 204, 96, 255}
                          : (v1 > 0.33f) ? Color{246, 242, 222, 255}
                                         : Color{236, 138, 172, 255};
        const int option = static_cast<int>(variant % 3u);
        const bool bloom = v2 > 0.45f;

        // Flor de cinco petalos planos y centro amarillo.
        int flowerSeed = 0;
        const auto addFlower = [&](Vector3 c, float r) {
            for (int p = 0; p < 5; ++p) {
                const float a = 2.0f * PI * static_cast<float>(p) / 5.0f;
                b.blob({c.x + std::cos(a) * r * 0.85f, c.y, c.z + std::sin(a) * r * 0.85f},
                       r * 0.55f, 0.35f, 0.12f,
                       variant + 200u + static_cast<uint32_t>(flowerSeed * 8 + p), petal, false);
            }
            b.blob(c, r * 0.45f, 0.35f, 0.08f, variant + 300u + static_cast<uint32_t>(flowerSeed),
                   Color{250, 220, 120, 255}, false);
            ++flowerSeed;
        };

        if (option == 0) {
            // Cúpula de bolas pequenas: el borde queda ondulado, como en el dibujo.
            // Se reparten con la espiral de girasol para que no queden en fila.
            const int lumps = 18;
            for (int k = 0; k < lumps; ++k) {
                const float a = 2.399963f * static_cast<float>(k) + v3;
                const float rr = 0.38f * std::sqrt((static_cast<float>(k) + 0.5f) / static_cast<float>(lumps));
                const float y = 0.16f + 0.38f * (1.0f - (rr / 0.40f) * (rr / 0.40f));
                const float size = 0.10f + 0.07f * (1.0f - rr / 0.40f);
                const Color c = ((k % 4) == 0) ? light : (((k % 4) == 1) ? leaf
                              : (((k % 4) == 2) ? upper : light));
                b.blob({std::cos(a) * rr, y, std::sin(a) * rr}, size, 0.9f, 0.16f,
                       variant + static_cast<uint32_t>(k) + 1u, c, k < 6);
            }
            // Hojas cortas y erguidas sobre la cúpula.
            b.setFlat(true);
            const int sprigs = 6 + static_cast<int>(v1 * 4.0f);
            for (int k = 0; k < sprigs; ++k) {
                const float r1 = vary(variant, 80 + k);
                const float r2 = vary(variant, 110 + k);
                const float a = 2.0f * PI * (static_cast<float>(k) + 0.4f * r1) / static_cast<float>(sprigs)
                                + v3 * 0.3f;
                const float c = std::cos(a), s = std::sin(a);
                const float out = 0.08f + 0.14f * r2;
                const float h = 0.16f + 0.22f * r1;
                const float w = 0.045f + 0.03f * r2;
                const Vector3 a0 = {c * 0.06f - c * w, 0.44f, s * 0.06f - s * w};
                const Vector3 a1 = {c * 0.06f + c * w, 0.44f, s * 0.06f + s * w};
                Color tipColor = ((k % 2) == 0) ? pale : light;
                tipColor.a = 60;
                b.triangle(a0, a1, {c * out, 0.44f + h, s * out}, leaf, leaf, tipColor);
            }
            b.setFlat(false);
            if (bloom) {
                addFlower({0.16f, 0.58f, 0.10f}, 0.065f);
                addFlower({-0.19f, 0.50f, 0.05f}, 0.055f);
            }
        } else if (option == 1) {
            // Hojas largas y estrechas que nacen juntas y se abren en abanico.
            b.setFlat(true);
            b.blob({0.0f, 0.08f, 0.0f}, 0.20f, 0.5f, 0.2f, variant, leaf, false);
            const int blades = 12 + static_cast<int>(v1 * 5.0f);
            for (int k = 0; k < blades; ++k) {
                const float r1 = vary(variant, 20 + k);
                const float r2 = vary(variant, 60 + k);
                const float a = 2.0f * PI * (static_cast<float>(k) + 0.35f * r1) / static_cast<float>(blades)
                                + v3 * 0.5f;
                const float c = std::cos(a), s = std::sin(a);
                const float out = 0.12f + 0.34f * r2;
                const float h = 0.38f + 0.62f * r1;
                const float w = 0.08f + 0.06f * r2;
                const Vector3 a0 = {-c * w, 0.05f, -s * w};
                const Vector3 a1 = {c * w, 0.05f, s * w};
                const Vector3 tip = {c * out, h, s * out};
                Color tipColor = ((k % 4) == 0) ? pale : light;
                tipColor.a = 55;
                Color baseColor = ((k % 2) == 0) ? dark : leaf;
                b.triangle(a0, a1, tip, baseColor, baseColor, tipColor);
            }
            const int inner = 5;
            for (int k = 0; k < inner; ++k) {
                const float r1 = vary(variant, 130 + k);
                const float a = 2.0f * PI * static_cast<float>(k) / static_cast<float>(inner) + v3;
                const float c = std::cos(a), s = std::sin(a);
                const float w = 0.06f;
                const float h = 0.24f + 0.26f * r1;
                Color tipColor = pale;
                tipColor.a = 55;
                b.triangle({-c * w, 0.06f, -s * w}, {c * w, 0.06f, s * w},
                           {c * 0.10f, h, s * 0.10f}, leaf, leaf, tipColor);
            }
            b.setFlat(false);
        } else {
            // Mata frondosa: muchas hojas medianas en rombo, sin tronco visible.
            b.blob({0.0f, 0.16f, 0.0f}, 0.18f, 0.8f, 0.2f, variant, leaf, false);
            b.blob({0.15f, 0.11f, 0.06f}, 0.12f, 0.7f, 0.2f, variant + 60u, upper, false);
            b.blob({-0.13f, 0.11f, -0.06f}, 0.12f, 0.7f, 0.2f, variant + 61u, dark, false);
            b.setFlat(true);
            const int leaves = 26 + static_cast<int>(v1 * 7.0f);
            for (int k = 0; k < leaves; ++k) {
                const float r1 = vary(variant, 30 + k);
                const float r2 = vary(variant, 70 + k);
                const float a = 2.0f * PI * (static_cast<float>(k) + 0.4f * r1) / static_cast<float>(leaves)
                                + v3 * 0.4f;
                const float c = std::cos(a), s = std::sin(a);
                const float px = -s, pz = c;
                const float baseR = 0.05f + 0.05f * r2;
                const float out = 0.20f + 0.24f * r2;
                const float h = 0.08f + 0.40f * r1;
                const float w = 0.055f + 0.045f * vary(variant, 100 + k);
                const float by = 0.08f + 0.28f * r2;
                const Vector3 p0 = {c * baseR, by, s * baseR};
                const Vector3 p1 = {c * out * 0.55f + px * w, by + h * 0.45f, s * out * 0.55f + pz * w};
                const Vector3 p2 = {c * out, by + h, s * out};
                const Vector3 p3 = {c * out * 0.55f - px * w, by + h * 0.45f, s * out * 0.55f - pz * w};
                Color tipColor = ((k % 3) == 0) ? pale : light;
                tipColor.a = 45;
                Color midColor = ((k % 2) == 0) ? leaf : upper;
                midColor.a = 150;
                b.triangle(p0, p1, p2, leaf, midColor, tipColor);
                b.triangle(p0, p2, p3, leaf, tipColor, midColor);
            }
            // Hojas cortas y erguidas arriba que cierran la copa.
            for (int k = 0; k < 8; ++k) {
                const float r1 = vary(variant, 150 + k);
                const float a = 2.0f * PI * static_cast<float>(k) / 8.0f + v3;
                const float c = std::cos(a), s = std::sin(a);
                const float w = 0.05f;
                const float h = 0.26f + 0.26f * r1;
                Color tipColor = ((k % 2) == 0) ? pale : light;
                tipColor.a = 50;
                b.triangle({-c * w, 0.32f, -s * w}, {c * w, 0.32f, s * w},
                           {c * 0.09f, 0.32f + h, s * 0.09f}, upper, upper, tipColor);
            }
            b.setFlat(false);
            if (bloom) {
                addFlower({0.02f, 0.58f, 0.02f}, 0.06f);
                if (v1 > 0.4f) addFlower({-0.20f, 0.50f, 0.06f}, 0.05f);
            }
        }
        break;
    }

    case PropType::Birch: {
        // Abedul (9.5-12 m): muy esbelto y elegante, a veces con doble tronco, copa estrecha y ligera.
        const float h = 9.5f + 2.4f * v1;
        const bool twin = v3 > 0.55f;
        const Color barkW = {238, 234, 224, 255};
        const Color barkD = {52, 46, 40, 255};
        const Color leaf = {118, 170, 64, 255};
        const Color leafHi = {152, 200, 88, 255};
        const Color leafLo = {90, 140, 48, 255};
        const auto buildStem = [&](Vector3 base, Vector3 lean, float sh, uint32_t sVar) {
            b.limb(base, {base.x, 0.7f, base.z}, 0.19f, 0.14f, 6, barkD, barkW, false);
            const Vector3 p1 = {base.x + lean.x * 0.25f, sh * 0.28f, base.z + lean.z * 0.25f};
            const Vector3 p2 = {base.x + lean.x * 0.55f, sh * 0.54f, base.z + lean.z * 0.55f};
            const Vector3 top = {base.x + lean.x, sh * 0.88f, base.z + lean.z};
            b.limb({base.x, 0.7f, base.z}, p1, 0.14f, 0.12f, 5, barkW, barkW, false);
            b.limb(p1, {p1.x, p1.y + 0.22f, p1.z}, 0.125f, 0.122f, 5, barkD, barkD, false);
            b.limb({p1.x, p1.y + 0.22f, p1.z}, p2, 0.12f, 0.09f, 5, barkW, barkW, false);
            b.limb(p2, {p2.x, p2.y + 0.20f, p2.z}, 0.095f, 0.092f, 5, barkD, barkD, false);
            b.limb({p2.x, p2.y + 0.20f, p2.z}, top, 0.09f, 0.04f, 5, barkW, barkW, false);
            for (int k = 0; k < 4; ++k) {
                const float a = 2.0f * PI * static_cast<float>(k) / 4.0f + vary(sVar, 5) * 2.0f;
                const float t = 0.45f + 0.12f * static_cast<float>(k);
                const Vector3 orig = {base.x + lean.x * t, sh * t, base.z + lean.z * t};
                const float rOut = 0.80f + 0.35f * vary(sVar, 10 + k);
                const Vector3 tip = {orig.x + std::cos(a) * rOut, orig.y + 1.25f, orig.z + std::sin(a) * rOut};
                b.limb(orig, tip, 0.055f, 0.02f, 4, barkW, barkW, false);
                b.blob(tip, 0.78f + 0.20f * vary(sVar, 20 + k), 0.90f, 0.26f,
                       sVar + static_cast<uint32_t>(k + 1), (k % 2 == 0) ? leafHi : leaf, true);
            }
            b.blob({top.x, sh * 0.94f, top.z}, 0.85f, 0.92f, 0.25f, sVar + 8u, leafHi, true);
        };
        buildStem({0.0f, 0.0f, 0.0f}, {(v2 - 0.5f) * 0.7f, 0.0f, (v3 - 0.5f) * 0.6f}, h, variant);
        if (twin) {
            buildStem({0.25f, 0.0f, 0.15f}, {0.95f, 0.0f, 0.45f}, h * 0.78f, variant + 77u);
        } else {
            b.blob({0.0f, h * 0.66f, 0.0f}, 1.05f, 0.95f, 0.25f, variant + 9u, leafLo, true);
        }
        break;
    }
    case PropType::Oak: {
        // Roble (10-12.5 m): tronco robusto y copa muy ancha y poderosa (casi tan ancha como alta).
        const float h = 10.0f + 2.2f * v1;
        const float spread = 1.0f + 0.25f * v2;
        const Color bark = {74, 52, 36, 255};
        const Color leaf = {48, 94, 38, 255};
        const Color leafHi = {70, 124, 50, 255};
        const Color leafLo = {36, 74, 28, 255};
        b.limb({0.0f, 0.0f, 0.0f}, {0.0f, 1.0f, 0.0f}, 0.72f, 0.50f, 7, shaded(bark, 0.75f), bark, false);
        b.limb({0.0f, 1.0f, 0.0f}, {0.0f, 3.6f, 0.0f}, 0.50f, 0.36f, 7, bark, bark, false);
        const int arms = 4;
        for (int k = 0; k < arms; ++k) {
            const float a = 2.0f * PI * (static_cast<float>(k) + 0.25f * v3) / static_cast<float>(arms);
            const float len = (2.1f + 0.45f * vary(variant, 10 + k)) * spread;
            const Vector3 tip = {std::cos(a) * len, 5.4f + 0.6f * vary(variant, 20 + k), std::sin(a) * len};
            b.limb({0.0f, 3.2f, 0.0f}, tip, 0.24f, 0.10f, 5, bark, bark, false);
            b.blob({tip.x * 1.12f, h * 0.62f, tip.z * 1.12f}, 2.10f * spread, 0.72f, 0.24f,
                   variant + static_cast<uint32_t>(k + 1), (k % 2 == 0) ? leafHi : leaf, true);
        }
        b.blob({0.0f, h * 0.72f, 0.0f}, 2.75f * spread, 0.72f, 0.24f, variant, leaf, true);
        b.blob({0.45f, h * 0.88f, -0.35f}, 1.95f * spread, 0.66f, 0.22f, variant + 5u, leafHi, true);
        b.blob({-0.55f, h * 0.54f, 0.55f}, 1.65f * spread, 0.70f, 0.24f, variant + 6u, leafLo, true);
        break;
    }
    case PropType::Willow: {
        // Sauce llorón (7.2-9 m): altura media pero copa muy ancha y caída casi hasta el suelo.
        const float h = 7.2f + 1.6f * v1;
        const float leanX = (v2 - 0.5f) * 0.8f;
        const Color bark = {72, 52, 36, 255};
        const Color leaf = {96, 146, 54, 255};
        const Color leafHi = {122, 172, 70, 255};
        const Color leafLo = {70, 116, 40, 255};
        b.limb({0.0f, 0.0f, 0.0f}, {leanX, 3.0f, 0.0f}, 0.44f, 0.26f, 6,
               shaded(bark, 0.8f), bark, false);
        b.blob({leanX, h * 0.74f, 0.0f}, 2.55f, 0.62f, 0.22f, variant, leaf, true);
        b.blob({leanX + 1.15f, h * 0.66f, 0.65f}, 1.65f, 0.64f, 0.22f, variant + 1u, leafHi, true);
        b.blob({leanX - 1.15f, h * 0.66f, -0.55f}, 1.65f, 0.64f, 0.22f, variant + 2u, leafLo, true);

        b.setFlat(true);
        const int strands = 28;
        for (int k = 0; k < strands; ++k) {
            const bool outer = (k % 2 == 0);
            const float rk = vary(variant, 20 + k);
            const float a = 2.0f * PI * static_cast<float>(k) / static_cast<float>(strands) + v3 * 0.3f;
            const float c = std::cos(a), s = std::sin(a);
            const float px = -s, pz = c;
            const float rTop = outer ? (2.10f + 0.45f * rk) : (1.35f + 0.40f * rk);
            const float rBot = rTop + (outer ? 0.45f : 0.25f);
            const float yTop = h * (outer ? 0.72f : 0.76f);
            const float yBot = 0.55f + 1.15f * vary(variant, 40 + k);
            const float w = outer ? (0.56f + 0.14f * rk) : (0.48f + 0.12f * rk);
            Color cTop = outer ? leafHi : leafLo;
            Color cBot = outer ? Color{90, 140, 50, 175} : Color{64, 108, 38, 185};
            const Vector3 a0 = {leanX + c * rTop - px * w, yTop, s * rTop - pz * w};
            const Vector3 a1 = {leanX + c * rTop + px * w, yTop, s * rTop + pz * w};
            const Vector3 tip = {leanX + c * rBot, yBot, s * rBot};
            b.triangle(a0, a1, tip, cTop, cTop, cBot);
        }
        b.setFlat(false);
        break;
    }
    case PropType::Palm: {
        // Palmera (6.8-10 m): esbelta, con inclinación muy variable y corona de hojas largas.
        const float h = 6.8f + 3.0f * v1;
        const Color barkA = {122, 88, 56, 255};
        const Color barkB = {94, 66, 40, 255};
        const float leanA = v2 * 2.0f * PI;
        const float leanDist = 0.55f + 1.65f * v3;
        const Vector3 lean = {std::cos(leanA) * leanDist, 0.0f, std::sin(leanA) * leanDist};
        Vector3 prev{0.0f, 0.0f, 0.0f};
        const int segs = 5;
        for (int k = 1; k <= segs; ++k) {
            const float t = static_cast<float>(k) / static_cast<float>(segs);
            const float curve = t * t;
            const Vector3 next = {lean.x * curve, h * t, lean.z * curve};
            const float r0 = 0.27f * (1.0f - 0.45f * static_cast<float>(k - 1) / static_cast<float>(segs));
            const float r1 = 0.27f * (1.0f - 0.45f * t);
            b.limb(prev, next, r0, r1, 6, (k % 2 == 0) ? barkA : barkB, (k % 2 == 0) ? barkB : barkA, k == segs);
            prev = next;
        }
        b.blob({prev.x, prev.y - 0.14f, prev.z}, 0.34f, 0.8f, 0.2f, variant, {92, 68, 40, 255}, false);

        b.setFlat(true);
        const Color frondBase = {60, 120, 36, 255};
        const Color frondMid = {88, 154, 48, 235};
        const Color frondDark = {70, 132, 40, 235};
        Color frondTip = {118, 182, 66, 180};
        const int fronds = 10;
        for (int k = 0; k < fronds; ++k) {
            const bool upper = (k % 2 == 0);
            const float rk = vary(variant, 10 + k);
            const float a = 2.0f * PI * static_cast<float>(k) / static_cast<float>(fronds) + v2 * 0.5f;
            const float c = std::cos(a), s = std::sin(a);
            const float px = -s, pz = c;
            const float len = (upper ? 2.65f : 3.20f) + 0.45f * rk;
            const float arch = (upper ? 1.15f : 0.60f) + 0.25f * rk;
            const float drop = (upper ? 0.55f : 1.55f) + 0.35f * rk;
            const float w = 0.52f;
            const float ridge = 0.18f;
            const Vector3 p0 = {prev.x, prev.y, prev.z};
            const Vector3 p1m = {prev.x + c * len * 0.46f, prev.y + arch, prev.z + s * len * 0.46f};
            const Vector3 p1l = {p1m.x - px * w, p1m.y - ridge, p1m.z - pz * w};
            const Vector3 p1r = {p1m.x + px * w, p1m.y - ridge, p1m.z + pz * w};
            const Vector3 tip = {prev.x + c * len, prev.y - drop, prev.z + s * len};
            b.triangle(p0, p1m, p1l, frondBase, frondMid, frondDark);
            b.triangle(p0, p1r, p1m, frondBase, frondDark, frondMid);
            b.triangle(p1l, p1m, tip, frondDark, frondMid, frondTip);
            b.triangle(p1m, p1r, tip, frondMid, frondDark, frondTip);
        }
        b.setFlat(false);
        break;
    }
    case PropType::Maple: {
        // Arce (7.5-9.5 m): tamaño medio, copa ovalada densa con variación otoñal (rojo/naranja/oro).
        const float h = 7.4f + 1.9f * v1;
        const Color bark = {86, 62, 44, 255};
        const bool golden = v3 > 0.66f;
        const bool crimson = v3 < 0.33f;
        const Color cMain = crimson ? Color{198, 62, 28, 255}
                          : golden  ? Color{234, 162, 44, 255}
                                    : Color{226, 112, 34, 255};
        const Color cHi = crimson ? Color{228, 102, 34, 255}
                        : golden  ? Color{244, 194, 62, 255}
                                  : Color{238, 166, 48, 255};
        const Color cLo = crimson ? Color{148, 38, 22, 255}
                        : golden  ? Color{204, 114, 34, 255}
                                  : Color{178, 56, 26, 255};
        b.limb({0.0f, 0.0f, 0.0f}, {0.0f, 2.8f, 0.0f}, 0.26f, 0.16f, 6, shaded(bark, 0.8f), bark, false);
        b.limb({0.0f, 2.5f, 0.0f}, {0.75f, 4.3f, 0.45f}, 0.12f, 0.05f, 5, bark, bark, false);
        b.limb({0.0f, 2.5f, 0.0f}, {-0.70f, 4.4f, -0.40f}, 0.12f, 0.05f, 5, bark, bark, false);
        b.blob({0.0f, h * 0.66f, 0.0f}, 2.00f, 0.98f, 0.24f, variant, cMain, true);
        b.blob({1.05f, h * 0.58f, 0.55f}, 1.35f, 0.90f, 0.24f, variant + 1u, cLo, true);
        b.blob({-1.00f, h * 0.62f, -0.45f}, 1.35f, 0.90f, 0.24f, variant + 2u, cHi, true);
        b.blob({0.35f, h * 0.85f, -0.45f}, 1.25f, 0.90f, 0.24f, variant + 3u, cHi, true);
        b.blob({-0.40f, h * 0.52f, 0.90f}, 1.25f, 0.86f, 0.24f, variant + 4u, cLo, true);
        break;
    }
    case PropType::Cedar: {
        // Cedro (13.5-17 m): ramas horizontales gruesas y plataformas planas escalonadas (cedro del Líbano).
        const float h = 13.5f + 3.0f * v1;
        const Color bark = {94, 58, 38, 255};
        const Color leafLo = {28, 66, 36, 255};
        const Color leaf = {40, 88, 46, 255};
        const Color leafHi = {64, 120, 62, 255};
        b.limb({0.0f, 0.0f, 0.0f}, {0.0f, 1.4f, 0.0f}, 0.62f, 0.44f, 7, shaded(bark, 0.78f), bark, false);
        b.limb({0.0f, 1.4f, 0.0f}, {0.0f, h * 0.88f, 0.0f}, 0.44f, 0.14f, 6, bark, bark, false);

        const int tiers = 4;
        for (int tIdx = 0; tIdx < tiers; ++tIdx) {
            const float t = static_cast<float>(tIdx) / static_cast<float>(tiers - 1);
            const float y = h * (0.30f + 0.52f * t);
            const int arms = (tIdx < 3) ? 3 : 2;
            const float baseLen = (3.45f - 1.35f * t) + 0.35f * v2;
            for (int k = 0; k < arms; ++k) {
                const float rk = vary(variant, tIdx * 11 + k);
                const float a = 2.0f * PI * (static_cast<float>(k) / static_cast<float>(arms) + 0.27f * static_cast<float>(tIdx)) + v3 * 2.0f;
                const float len = baseLen * (0.85f + 0.30f * rk);
                const Vector3 tip = {std::cos(a) * len, y + 0.35f + 0.25f * rk, std::sin(a) * len};
                b.limb({0.0f, y - 0.35f, 0.0f}, tip, 0.18f * (1.0f - 0.45f * t), 0.06f, 5, bark, bark, false);
                const float padR = (1.85f - 0.45f * t) + 0.25f * rk;
                b.blob({tip.x, tip.y + 0.20f, tip.z}, padR, 0.28f, 0.22f,
                       variant + static_cast<uint32_t>(tIdx * 7 + k), (k % 2 == 0) ? leafHi : leaf, true);
            }
        }
        // Corona superior plana y ancha, sello típico del cedro maduro.
        b.blob({0.0f, h * 0.93f, 0.0f}, 2.45f, 0.30f, 0.20f, variant + 40u, leafHi, true);
        b.blob({0.6f, h * 0.87f, -0.5f}, 1.75f, 0.28f, 0.22f, variant + 41u, leafLo, true);
        break;
    }
    case PropType::Sycamore: {
        // Sicomoro (12-14.5 m): árbol grande de tronco grueso pálido moteado y gran copa luminosa.
        const float h = 11.8f + 2.6f * v1;
        const Color barkLo = {164, 160, 148, 255};
        const Color barkHi = {212, 208, 198, 255};
        const Color leaf = {82, 136, 48, 255};
        const Color leafHi = {116, 168, 66, 255};
        const Color leafLo = {62, 108, 36, 255};
        b.limb({0.0f, 0.0f, 0.0f}, {0.0f, 1.1f, 0.0f}, 0.64f, 0.44f, 7, barkLo, barkHi, false);
        b.limb({0.0f, 1.1f, 0.0f}, {0.0f, 4.4f, 0.0f}, 0.44f, 0.30f, 7, barkLo, barkHi, false);
        for (int k = 0; k < 3; ++k) {
            const float a = 2.0f * PI * (static_cast<float>(k) + 0.3f * v2) / 3.0f;
            const Vector3 tip = {std::cos(a) * 1.95f, 6.8f, std::sin(a) * 1.95f};
            b.limb({0.0f, 4.0f, 0.0f}, tip, 0.21f, 0.10f, 5, barkHi, barkLo, false);
            b.blob({tip.x * 1.22f, h * 0.64f, tip.z * 1.22f}, 2.15f, 0.80f, 0.24f,
                   variant + static_cast<uint32_t>(k + 1), (k % 2 == 0) ? leafHi : leaf, true);
        }
        b.blob({0.0f, h * 0.72f, 0.0f}, 2.85f, 0.82f, 0.24f, variant, leaf, true);
        b.blob({-0.45f, h * 0.89f, 0.35f}, 1.95f, 0.76f, 0.22f, variant + 5u, leafHi, true);
        b.blob({0.45f, h * 0.56f, -0.45f}, 1.75f, 0.78f, 0.24f, variant + 6u, leafLo, true);
        break;
    }
    case PropType::Spruce: {
        // Pícea (12-15.5 m): aguja esbelta azulada con ramas 3D caídas y arqueadas hacia abajo.
        const float h = 12.2f + 3.0f * v1;
        const Color bark = {70, 52, 40, 255};
        const Color leafLo = {24, 58, 54, 255};
        const Color leaf = {34, 78, 70, 255};
        const Color leafHi = {58, 114, 98, 255};
        b.limb({0.0f, 0.0f, 0.0f}, {0.0f, h * 0.94f, 0.0f}, 0.26f, 0.05f, 6, shaded(bark, 0.8f), bark, false);

        const int whorls = 11;
        const float baseR = 2.60f + 0.30f * v2;
        for (int w = 0; w < whorls; ++w) {
            const float t = static_cast<float>(w) / static_cast<float>(whorls - 1);
            const float y = 1.35f + (h - 2.15f) * t;
            const float r = baseR * (1.0f - 0.78f * t);
            const int boughs = (w < 7) ? 6 : 5;
            const float rot = static_cast<float>(w) * 0.62f + v3 * 2.0f * PI;
            for (int k = 0; k < boughs; ++k) {
                const float rk = vary(variant, w * 17 + k);
                const float a = rot + 2.0f * PI * static_cast<float>(k) / static_cast<float>(boughs) + (rk - 0.5f) * 0.25f;
                const float c = std::cos(a), s = std::sin(a);
                const float px = -s, pz = c;
                const float len = r * (0.88f + 0.26f * rk);
                const float bw = len * (0.42f + 0.12f * t);
                const float droop = (0.72f - 0.50f * t) + 0.18f * rk;
                const Vector3 p0 = {c * 0.08f, y + 0.25f, s * 0.08f};
                const Vector3 pm = {c * len * 0.52f, y - droop * 0.55f, s * len * 0.52f};
                const Vector3 pl = {pm.x - px * bw, pm.y - 0.24f, pm.z - pz * bw};
                const Vector3 pr = {pm.x + px * bw, pm.y - 0.24f, pm.z + pz * bw};
                const Vector3 tip = {c * len, y - droop, s * len};
                b.triangle(p0, pm, pl, leafLo, leaf, leafLo);
                b.triangle(p0, pr, pm, leafLo, leafLo, leaf);
                b.triangle(pl, pm, tip, leafLo, leaf, leafHi);
                b.triangle(pm, pr, tip, leaf, leafLo, leafHi);
            }
        }
        b.cone({0.0f, h - 1.35f, 0.0f}, 0.60f, 1.55f, 6, leaf, leafHi);
        break;
    }
    case PropType::Baobab: {
        // Baobab (11-13.5 m): monumental, tronco en botella gigantesco y copa ancha plana.
        const float h = 11.2f + 2.2f * v1;
        const float girth = 1.0f + 0.20f * v2;
        const Color barkLo = {136, 106, 74, 255};
        const Color barkHi = {170, 138, 100, 255};
        const Color leaf = {82, 126, 46, 255};
        const Color leafHi = {108, 154, 62, 255};
        b.limb({0.0f, 0.0f, 0.0f}, {0.0f, 1.4f, 0.0f}, 2.15f * girth, 1.72f * girth, 8, barkLo, barkHi, false);
        b.limb({0.0f, 1.4f, 0.0f}, {0.0f, h * 0.54f, 0.0f}, 1.72f * girth, 1.46f * girth, 8, barkHi, barkHi, false);
        b.limb({0.0f, h * 0.54f, 0.0f}, {0.0f, h * 0.72f, 0.0f}, 1.46f * girth, 1.00f * girth, 8, barkHi, barkLo, true);
        const int arms = 5;
        for (int k = 0; k < arms; ++k) {
            const float rk = vary(variant, 10 + k);
            const float a = 2.0f * PI * static_cast<float>(k) / static_cast<float>(arms) + v3 * 0.6f;
            const Vector3 start = {std::cos(a) * 0.65f, h * 0.68f, std::sin(a) * 0.65f};
            const Vector3 end = {std::cos(a) * (2.55f + 0.65f * rk), h * (0.86f + 0.06f * rk),
                                 std::sin(a) * (2.55f + 0.65f * rk)};
            b.limb(start, end, 0.40f, 0.18f, 5, barkHi, barkLo, false);
            b.blob({end.x, end.y + 0.30f, end.z}, 1.75f + 0.35f * rk, 0.40f, 0.20f,
                   variant + static_cast<uint32_t>(k), (k % 2 == 0) ? leafHi : leaf, true);
        }
        b.blob({0.0f, h * 0.95f, 0.0f}, 2.25f, 0.42f, 0.20f, variant + 8u, leafHi, true);
        break;
    }
    case PropType::Elm: {
        // Olmo (11-13.5 m): silueta alta en jarrón con tronco limpio y cúpula ancha envolvente.
        const float h = 11.0f + 2.4f * v1;
        const Color bark = {84, 66, 48, 255};
        const Color leaf = {60, 114, 44, 255};
        const Color leafHi = {88, 146, 58, 255};
        const Color leafLo = {46, 90, 34, 255};
        b.limb({0.0f, 0.0f, 0.0f}, {0.0f, 4.4f, 0.0f}, 0.44f, 0.26f, 6, shaded(bark, 0.8f), bark, false);
        for (int k = 0; k < 4; ++k) {
            const float a = 2.0f * PI * (static_cast<float>(k) + 0.2f * v2) / 4.0f;
            const Vector3 tip = {std::cos(a) * 1.65f, 6.9f, std::sin(a) * 1.65f};
            b.limb({0.0f, 4.0f, 0.0f}, tip, 0.17f, 0.08f, 5, bark, bark, false);
            b.blob({tip.x * 1.12f, h * 0.68f, tip.z * 1.12f}, 2.05f, 0.72f, 0.22f,
                   variant + static_cast<uint32_t>(k + 1), (k % 2 == 0) ? leafHi : leaf, true);
        }
        b.blob({0.0f, h * 0.78f, 0.0f}, 2.75f, 0.68f, 0.22f, variant, leaf, true);
        b.blob({0.0f, h * 0.92f, 0.0f}, 1.90f, 0.64f, 0.20f, variant + 5u, leafHi, true);
        b.blob({-0.55f, h * 0.62f, 0.55f}, 1.70f, 0.70f, 0.22f, variant + 6u, leafLo, true);
        break;
    }
    }
}

// ---------------------------------------------------------------- colocación

float NodeGrid::heightAt(float x, float z) const
{
    const float maxIndex = static_cast<float>(count - 1) - 0.001f;
    const float gx = std::clamp((x - x0) / spacing, 0.0f, maxIndex);
    const float gz = std::clamp((z - z0) / spacing, 0.0f, maxIndex);
    const int i = static_cast<int>(gx), j = static_cast<int>(gz);
    const float fx = gx - static_cast<float>(i), fz = gz - static_cast<float>(j);

    const auto h = [&](int a, int c) { return (*samples)[static_cast<size_t>(c * count + a)].height; };
    const float top = h(i, j) + (h(i + 1, j) - h(i, j)) * fx;
    const float bottom = h(i, j + 1) + (h(i + 1, j + 1) - h(i, j + 1)) * fx;
    return top + (bottom - top) * fz;
}

int NodeGrid::nearest(float x, float z) const
{
    const int i = std::clamp(static_cast<int>(std::lround((x - x0) / spacing)), 0, count - 1);
    const int j = std::clamp(static_cast<int>(std::lround((z - z0) / spacing)), 0, count - 1);
    return j * count + i;
}

bool scatterPropsChunk(MeshBuilder& b, const World& world, const NodeGrid& grid,
                       float size, float detailScale, ScatterState& state,
                       int maxCells)
{
    if (state.done) return true;
    const uint32_t seed = world.seed();
    const auto rules = scatterRules();
    int processed = 0;

    // Emite una celda. Los antiguos `continue` del bucle se convierten en
    // `return` de este lambda; el cursor avanza siempre fuera de el.
    const auto emitCell = [&](const ScatterRule& rule, int ci, int cj) {
        // Posición dentro de la celda, fija para esta celda.
        const float px = (static_cast<float>(ci) + hash01(ci, cj, rule.salt + 1u)) * rule.cell;
        const float pz = (static_cast<float>(cj) + hash01(ci, cj, rule.salt + 2u)) * rule.cell;

        const int k = grid.nearest(px, pz);
        const TerrainSample& s = (*grid.samples)[static_cast<size_t>(k)];
        const Surface& surf = (*grid.surfaces)[static_cast<size_t>(k)];

        // Descarte rápido antes de evaluar el ruido de agrupamiento (fbm).
        const float dens = surf.*rule.density;
        if (dens <= 0.001f) return;
        const float h3 = hash01(ci, cj, rule.salt + 3u);
        if (h3 >= dens * 1.45f) return;

        // Probabilidad: densidad del bioma por agrupamiento.
        // El agrupamiento es un ruido grande: alto en los bosquecillos, bajo en los claros.
        // La base 0.55 evita claros del todo pelados: siempre queda algo de hierba.
        const float group = 0.55f + 0.9f * smoothstep(0.3f, 0.7f,
            noise::fbm(px / rule.cluster, pz / rule.cluster, seed + rule.salt, 2));
        if (h3 >= dens * group) return;

        // Agua: los nenúfares solo en agua poco profunda. El resto, solo en tierra seca.
        float y;
        if (rule.type == PropType::LilyPad) {
            if (!s.underwater()) return;
            const float depth = s.water - s.height;
            if (depth < 0.3f || depth > 3.0f) return;
            y = s.water + 0.02f;
        } else {
            if (s.underwater() || s.riverBank > 0.4f) return;
            y = grid.heightAt(px, pz) - rule.sink;
        }

        Xform xf;
        xf.pos = {px, y, pz};
        xf.yaw = hash01(ci, cj, rule.salt + 4u) * 2.0f * PI;
        const float sRand = hash01(ci, cj, rule.salt + 5u);
        // Arboles monumentales (20-30 m en bosques y selvas) para dar escala
        // real y sensacion de velocidad en vuelo rasante.
        xf.scale = 1.10f + 0.85f * sRand;
        if (rule.type == PropType::Grass || rule.type == PropType::LilyPad) {
            xf.scale = 0.7f + 0.5f * sRand;
        } else if (rule.type == PropType::Bush) {
            xf.scale = 0.55f + 0.45f * sRand;
            if (surf.jungle > 0.5f) xf.scale *= 1.8f;   // selva: más grandes
        } else if (rule.type == PropType::Baobab) {
            xf.scale = 1.25f + 0.55f * sRand;           // siempre monumentales
        } else if (rule.type == PropType::Palm) {
            xf.scale = 1.05f + 0.60f * sRand;
        } else if (rule.type == PropType::Rock || rule.type == PropType::Cactus) {
            xf.scale = 0.85f + 0.55f * sRand;
        }

        b.setTransform(xf);
        // El césped no se apaga del todo en la sombra: a esta resolución se
        // vería como motas negras. El resto de props sí lleva la sombra completa.
        float sun = world.shadowAt(px, pz);
        if (rule.type == PropType::Grass) sun = std::max(sun, 0.6f);
        b.setLight(sun, 1.0f - cfg::AO_STRENGTH * (1.0f - world.aoAt(px, pz)));
        const auto variant = static_cast<uint32_t>(hash01(ci, cj, rule.salt + 6u) * 1.0e6f);
        buildProp(b, rule.type, variant, surf.grassTint);
    };

    while (state.rule < static_cast<int>(rules.size())) {
        const ScatterRule& rule = rules[state.rule];
        if (size > rule.maxNode * detailScale) {
            ++state.rule;
            state.started = false;
            continue;
        }

        // Celdas cuya esquina cae dentro del nodo. Así cada celda pertenece a un solo nodo.
        const int ci0 = static_cast<int>(std::ceil(grid.x0 / rule.cell));
        const int ci1 = static_cast<int>(std::ceil((grid.x0 + size) / rule.cell)) - 1;
        const int cj0 = static_cast<int>(std::ceil(grid.z0 / rule.cell));
        const int cj1 = static_cast<int>(std::ceil((grid.z0 + size) / rule.cell)) - 1;

        if (!state.started) {
            state.ci = ci0;
            state.cj = cj0;
            state.started = true;
        }
        while (state.cj <= cj1) {
            while (state.ci <= ci1) {
                emitCell(rule, state.ci, state.cj);
                ++state.ci;
                if (++processed >= maxCells) return false;
            }
            state.ci = ci0;
            ++state.cj;
        }
        ++state.rule;
        state.started = false;
    }

    state.done = true;
    return true;
}

void scatterProps(MeshBuilder& b, const World& world, const NodeGrid& grid,
                  float size, float detailScale)
{
    ScatterState state;
    scatterPropsChunk(b, world, grid, size, detailScale, state, 1 << 30);
}

// ---------------------------------------------------------------- biblioteca

PropLibrary::PropLibrary()
{
    // Un modelo por tipo, en el origen, sin sombra.
    for (int t = 0; t < PROP_TYPE_COUNT; ++t) {
        MeshBuilder b;
        buildProp(b, static_cast<PropType>(t), 12345u, {1.0f, 1.0f, 1.0f});
        meshes_[t] = b.upload();
    }

    // Material: el de por defecto de raylib, con nuestro shader de props.
    material_ = LoadMaterialDefault();
    material_.shader = assets::loadShader("props");

    const float fogColor[3] = {cfg::SKY_R / 255.0f, cfg::SKY_G / 255.0f, cfg::SKY_B / 255.0f};
    SetShaderValue(material_.shader, GetShaderLocation(material_.shader, "fogColor"), fogColor, SHADER_UNIFORM_VEC3);
    viewPosLoc_ = GetShaderLocation(material_.shader, "viewPos");
    fogColorLoc_ = GetShaderLocation(material_.shader, "fogColor");
    lightColorLoc_ = GetShaderLocation(material_.shader, "lightColor");
    fogStartLoc_ = GetShaderLocation(material_.shader, "fogStart");
    fogEndLoc_ = GetShaderLocation(material_.shader, "fogEnd");
    windTimeLoc_ = GetShaderLocation(material_.shader, "windTime");

    // Distancias de niebla por defecto. Terrain las vuelve a poner si cambian los ajustes.
    const ViewSettings defaults;
    setFog(defaults.fogStart(), defaults.fogEnd());
}

void PropLibrary::setFogColor(Vector3 c) const
{
    const float v[3] = {c.x, c.y, c.z};
    SetShaderValue(material_.shader, fogColorLoc_, v, SHADER_UNIFORM_VEC3);
}

void PropLibrary::setLightColor(Vector3 c) const
{
    const float v[3] = {c.x, c.y, c.z};
    SetShaderValue(material_.shader, lightColorLoc_, v, SHADER_UNIFORM_VEC3);
}

void PropLibrary::setFog(float start, float end) const
{
    SetShaderValue(material_.shader, fogStartLoc_, &start, SHADER_UNIFORM_FLOAT);
    SetShaderValue(material_.shader, fogEndLoc_, &end, SHADER_UNIFORM_FLOAT);
}

PropLibrary::~PropLibrary()
{
    for (Mesh& m : meshes_) UnloadMesh(m);
    UnloadMaterial(material_);   // libera el shader del material
}

void PropLibrary::setViewPos(Vector3 p) const
{
    const float pos[3] = {p.x, p.y, p.z};
    SetShaderValue(material_.shader, viewPosLoc_, pos, SHADER_UNIFORM_VEC3);
}

void PropLibrary::setTime(float seconds) const
{
    SetShaderValue(material_.shader, windTimeLoc_, &seconds, SHADER_UNIFORM_FLOAT);
}

void PropLibrary::drawInstance(PropType type, Vector3 pos, float yaw, float scale) const
{
    // Escala, luego giro, luego traslación (el mismo orden que usa raylib en DrawModelEx).
    const Matrix m = MatrixMultiply(MatrixMultiply(MatrixScale(scale, scale, scale), MatrixRotateY(yaw)),
                                    MatrixTranslate(pos.x, pos.y, pos.z));
    rlDisableBackfaceCulling();
    DrawMesh(meshes_[static_cast<int>(type)], material_, m);
    rlEnableBackfaceCulling();
}

}  // namespace pw
}  // namespace su57
