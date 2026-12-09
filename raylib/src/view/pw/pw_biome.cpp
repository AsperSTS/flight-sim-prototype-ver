#include "view/pw/pw_biome.hpp"

#include <algorithm>
#include <cmath>

namespace su57 {
namespace pw {

namespace {

// smoothstep: 0 antes de e0, 1 después de e1, curva suave entre medias.
// Si e0 > e1 la dirección se invierte (útil para "cuanto más bajo, más").
float ss(float e0, float e1, float x)
{
    const float t = std::clamp((x - e0) / (e1 - e0), 0.0f, 1.0f);
    return t * t * (3.0f - 2.0f * t);
}

// Tono del césped de cada bioma. Se multiplica por la textura de hierba.
// Valores mayores que 1 aclaran ese canal. Por ejemplo, la estepa sube el rojo y baja el azul: amarillo seco.
constexpr Vector3 TINT_PLAINS{0.85f, 1.05f, 0.80f};
constexpr Vector3 TINT_FOREST{0.70f, 0.95f, 0.70f};
constexpr Vector3 TINT_JUNGLE{0.55f, 1.05f, 0.55f};
constexpr Vector3 TINT_STEPPE{1.30f, 1.12f, 0.62f};
constexpr Vector3 TINT_SWAMP{0.78f, 0.92f, 0.62f};
constexpr Vector3 TINT_ARCTIC{0.95f, 1.00f, 0.95f};
constexpr Vector3 TINT_DESERT{1.30f, 1.10f, 0.70f};

}  // namespace

Surface computeSurface(const TerrainSample& s, float ny)
{
    Surface r;
    const float T = s.temperature;
    const float M = s.moisture;
    const float h = s.height;

    // --- Pesos de bioma ---
    // Cada uno es un producto de smoothsteps: "caliente Y seco", "frío", etc.
    // Las bandas de las smoothstep (por ejemplo 0.58 a 0.66) son la zona de mezcla.
    r.desert = ss(0.55f, 0.63f, T) * ss(0.42f, 0.34f, M);
    r.jungle = ss(0.56f, 0.64f, T) * ss(0.58f, 0.66f, M);
    r.arctic = ss(0.20f, 0.12f, T);
    r.swamp = ss(0.62f, 0.70f, M) * ss(30.0f, 12.0f, h) * ss(0.30f, 0.40f, T) * (1.0f - r.desert);
    r.steppe = ss(0.44f, 0.34f, M) * (1.0f - r.desert) * (1.0f - r.arctic);
    r.forest = ss(0.46f, 0.54f, M) * (1.0f - r.jungle) * (1.0f - r.swamp) * (1.0f - r.arctic);
    r.mountain = ss(260.0f, 480.0f, h);
    r.beach = s.sea ? ss(2.5f, 1.0f, h) : 0.0f;   // incluye el fondo arenoso cerca de la costa

    const float others = std::max({r.desert, r.jungle, r.arctic, r.swamp, r.steppe, r.forest});
    r.plains = std::clamp(1.0f - others, 0.0f, 1.0f);

    // --- Materiales ---
    const float slopeRock = ss(0.80f, 0.62f, ny);   // pendiente fuerte -> roca
    r.rock = std::max(slopeRock, r.mountain * 0.35f * ss(0.92f, 0.78f, ny));

    // Nieve por frío. Como la temperatura baja con la altura, las cumbres también se nevan.
    // Las paredes muy empinadas no retienen nieve.
    r.snow = ss(0.16f, 0.06f, T) * (1.0f - slopeRock * 0.7f);

    const float riverSand = s.riverBank * (1.0f - r.swamp) * 0.8f;
    r.sand = std::max({r.desert, r.beach, riverSand});

    r.dirtBias = 0.5f + 0.35f * r.steppe + 0.15f * r.desert - 0.25f * r.jungle - 0.15f * r.forest;
    r.mudBias = 0.25f + 0.65f * r.swamp;
    r.stoneBias = 0.35f + 0.35f * r.mountain + 0.25f * r.arctic + 0.15f * r.steppe;

    // Tono del césped: media de los tonos, con el peso de cada bioma.
    const float w[7] = {r.plains, r.forest, r.jungle, r.steppe, r.swamp, r.arctic, r.desert};
    const Vector3 tints[7] = {TINT_PLAINS, TINT_FOREST, TINT_JUNGLE, TINT_STEPPE,
                              TINT_SWAMP, TINT_ARCTIC, TINT_DESERT};
    float sum = 0.0f;
    Vector3 tint{0.0f, 0.0f, 0.0f};
    for (int k = 0; k < 7; ++k) {
        sum += w[k];
        tint.x += tints[k].x * w[k];
        tint.y += tints[k].y * w[k];
        tint.z += tints[k].z * w[k];
    }
    r.grassTint = sum > 0.001f ? Vector3{tint.x / sum, tint.y / sum, tint.z / sum} : TINT_PLAINS;

    // --- Props ---
    // "open": suelo donde crecen plantas (sin arena, nieve ni roca).
    const float open = (1.0f - r.sand) * (1.0f - r.snow) * (1.0f - r.rock);
    const float flat = 1.0f - slopeRock;
    const float cold = ss(0.45f, 0.25f, T);   // 1 en clima frío: más abetos, píceas y abedules
    const float warm = ss(0.50f, 0.68f, T);
    const float mild = ss(0.24f, 0.36f, T) * ss(0.58f, 0.48f, T);   // templado puro, lejos de selva
    const float notJungle = 1.0f - ss(0.15f, 0.45f, r.jungle);
    const float bank = ss(0.02f, 0.22f, s.riverBank) * (1.0f - ss(0.35f, 0.45f, s.riverBank));
    const float lowland = ss(45.0f, 15.0f, h) * (1.0f - r.mountain);
    const float midland = ss(180.0f, 90.0f, h) * (1.0f - r.mountain);

    r.grass = open * (0.95f * r.plains + 0.6f * r.steppe + 0.6f * r.forest +
                      1.05f * r.jungle + 0.8f * r.swamp + 0.45f * r.arctic);
    r.rocks = 0.02f + 0.08f * r.mountain + 0.05f * r.steppe + 0.04f * r.arctic +
              0.04f * r.desert + 0.10f * slopeRock;
    r.pine = open * notJungle *
             (r.forest * (0.20f * (1.0f - cold) + 0.08f) + 0.03f * r.plains +
              0.02f * r.steppe + 0.20f * r.mountain * (1.0f - cold * 0.5f));
    r.fir = open * notJungle * (r.forest * 0.24f * cold + 0.08f * r.arctic + 0.24f * r.mountain * cold);
    r.birch = open * notJungle * ss(240.0f, 140.0f, h) *
              (r.forest * (0.28f * cold + 0.14f * mild) + 0.05f * r.plains * cold + 0.06f * r.arctic);
    r.oak = open * notJungle * midland *
            (r.forest * 0.30f * (1.0f - cold * 0.7f) + 0.07f * r.plains * (1.0f - cold * 0.4f));
    r.willow = (1.0f - r.snow) * (1.0f - r.rock) * flat * ss(120.0f, 40.0f, h) * (1.0f - r.mountain) *
               (r.swamp * 0.48f + bank * 0.65f * (1.0f - r.desert) + (s.lake ? 0.20f : 0.0f) * (1.0f - r.desert));
    r.palm = (1.0f - r.snow) * (1.0f - r.rock) * flat *
             (r.beach * ss(0.45f, 0.60f, T) * 0.55f +
              ss(0.55f, 0.80f, r.jungle) * lowland * 0.45f +
              ss(0.55f, 0.80f, r.desert) * bank * lowland * 0.50f);
    r.maple = open * notJungle * midland * (r.forest * mild * 0.26f + r.plains * mild * 0.05f);
    r.cedar = open * notJungle * (r.mountain * 0.24f + r.forest * cold * 0.14f);
    r.sycamore = open * midland *
                 (r.forest * (1.0f - cold) * 0.16f + r.swamp * 0.12f + r.jungle * 0.22f + r.plains * 0.04f);
    r.spruce = open * notJungle * (r.forest * 0.24f * cold + 0.10f * r.arctic + 0.24f * r.mountain * cold);
    r.baobab = (1.0f - r.snow) * (1.0f - r.rock) * flat * ss(120.0f, 50.0f, h) * (1.0f - r.mountain) *
               (r.steppe * warm * (1.0f - r.forest) * 0.26f + r.desert * ss(0.30f, 0.42f, M) * 0.08f);
    r.elm = open * notJungle * midland * (r.plains * 0.07f + r.forest * mild * 0.16f);
    r.cactus = r.desert * 0.12f * (1.0f - slopeRock);
    r.bush = (1.0f - r.sand * 0.8f) * (1.0f - r.snow) *
             (0.10f * r.plains + 0.13f * r.steppe + 0.40f * r.jungle + 0.16f * r.forest +
              0.18f * r.swamp + 0.05f * r.desert);
    r.lily = r.swamp * 0.6f + (s.lake ? 0.25f : 0.0f) + s.riverBank * 0.08f;   // solo se usa sobre el agua
    return r;
}

Biome classify(const TerrainSample& s, const Surface& surf)
{
    // 1. El agua manda.
    if (s.underwater()) {
        if (s.sea) return Biome::Ocean;
        if (s.lake) return Biome::Lake;
        return Biome::River;
    }
    if (s.riverBank > 0.6f) return Biome::River;

    // 2. Relieve.
    if (surf.beach > 0.5f) return Biome::Beach;
    if (surf.mountain > 0.5f) return Biome::Mountain;

    // 3. Clima: el bioma con más peso.
    struct Option { float w; Biome b; };
    const Option options[] = {
        {surf.desert, Biome::Desert}, {surf.jungle, Biome::Jungle}, {surf.arctic, Biome::Arctic},
        {surf.swamp, Biome::Swamp},   {surf.steppe, Biome::Steppe}, {surf.forest, Biome::Forest},
        {surf.plains, Biome::Plains},
    };
    Option best = options[0];
    for (const Option& o : options)
        if (o.w > best.w) best = o;
    return best.b;
}

const char* biomeName(Biome b)
{
    switch (b) {
        case Biome::Ocean:    return "Mar";
        case Biome::Beach:    return "Playa";
        case Biome::Plains:   return "Planicie";
        case Biome::Swamp:    return "Pantano";
        case Biome::Mountain: return "Montaña";
        case Biome::River:    return "Río";
        case Biome::Lake:     return "Lago";
        case Biome::Desert:   return "Desierto";
        case Biome::Jungle:   return "Selva";
        case Biome::Forest:   return "Bosque";
        case Biome::Steppe:   return "Estepa";
        case Biome::Arctic:   return "Ártico";
    }
    return "?";
}

Color biomeMapColor(Biome b)
{
    switch (b) {
        case Biome::Ocean:    return {30, 70, 140, 255};
        case Biome::Beach:    return {220, 205, 150, 255};
        case Biome::Plains:   return {110, 165, 75, 255};
        case Biome::Swamp:    return {80, 105, 70, 255};
        case Biome::Mountain: return {130, 120, 110, 255};
        case Biome::River:    return {50, 110, 215, 255};
        case Biome::Lake:     return {70, 140, 205, 255};
        case Biome::Desert:   return {215, 190, 120, 255};
        case Biome::Jungle:   return {40, 120, 50, 255};
        case Biome::Forest:   return {60, 115, 60, 255};
        case Biome::Steppe:   return {175, 165, 95, 255};
        case Biome::Arctic:   return {225, 232, 238, 255};
    }
    return {255, 0, 255, 255};
}

}  // namespace pw
}  // namespace su57
