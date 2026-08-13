// =============================================================================
//  SOCOM PSP - Open World Alpha
//  C++17 | Raylib | ImGui / rlImGui
//  MacBook M1 compatible — sin dependencias externas adicionales
//
//  CONTROLES:
//    WASD          — Moverse
//    Mouse         — Apuntar (yaw + pitch)
//    Shift         — Correr
//    Click Izq     — Disparar
//    R             — Recargar
//    F             — Cuerpo a tierra (propenso)
//    TAB           — Panel de depuración
//    ESC           — Salir
// =============================================================================

#include "raylib.h"
#include "raymath.h"
#include "imgui.h"
#include "rlImGui.h"
#include "imguiThemes.h"

#include <vector>
#include <array>
#include <cmath>
#include <string>
#include <algorithm>
#include <cstdlib>
#include <cassert>

// =============================================================================
//  CONSTANTES GLOBALES
// =============================================================================

// Terreno
constexpr int   TERRAIN_SIZE    = 64;       // celdas por lado
constexpr float TERRAIN_SCALE   = 3.0f;     // metros por celda
constexpr float TERRAIN_HEIGHT  = 12.0f;    // amplitud máxima en Y
constexpr float WATER_LEVEL     = 1.8f;     // Y del plano de agua

// Jugador
constexpr float PLAYER_RADIUS   = 0.45f;
constexpr float PLAYER_HEIGHT   = 1.8f;     // bipedestación
constexpr float PLAYER_HEIGHT_P = 0.9f;     // propenso (prone)
constexpr float PLAYER_EYE_OFS  = 0.75f;    // ojo sobre el centro del cubo
constexpr float PLAYER_SPEED    = 7.5f;
constexpr float PLAYER_SPRINT   = 13.5f;
constexpr float MOUSE_SENS      = 0.14f;
constexpr float PITCH_MIN       = -70.0f;
constexpr float PITCH_MAX       = 55.0f;
constexpr float CAM_DIST        = 4.5f;     // distancia cámara-jugador
constexpr float CAM_HEIGHT      = 1.6f;     // altura del brazo de cámara

// Arma
constexpr int   AMMO_MAX        = 30;
constexpr float FIRE_CD         = 0.11f;    // seg entre balas
constexpr float RELOAD_TIME     = 1.8f;
constexpr float BULLET_RANGE    = 180.0f;

// IA
constexpr float AI_SIGHT        = 28.0f;
constexpr float AI_ATTACK_DIST  = 10.0f;
constexpr float AI_SPEED        = 3.8f;
constexpr float AI_FIRE_CD      = 1.1f;
constexpr float PATROL_RADIUS   = 8.0f;

// Oleadas
constexpr int   WAVE_BASE_COUNT = 3;        // enemigos en oleada 1
constexpr float WAVE_DELAY      = 6.0f;     // seg entre oleadas

// Niebla
constexpr float FOG_NEAR        = 40.0f;
constexpr float FOG_FAR         = 120.0f;

// =============================================================================
//  TIPOS
// =============================================================================

struct HeightMap {
    std::array<float, TERRAIN_SIZE * TERRAIN_SIZE> data{};

    float Get(int x, int z) const {
        x = Clamp(x, 0, TERRAIN_SIZE - 1);
        z = Clamp(z, 0, TERRAIN_SIZE - 1);
        return data[(size_t)z * TERRAIN_SIZE + (size_t)x];
    }

    // Muestreo bilineal — devuelve altura real en coordenadas de celda fraccionarias
    float Sample(float cx, float cz) const {
        int x0 = (int)floorf(cx), z0 = (int)floorf(cz);
        float fx = cx - x0, fz = cz - z0;
        float h00 = Get(x0,   z0),   h10 = Get(x0+1, z0);
        float h01 = Get(x0,   z0+1), h11 = Get(x0+1, z0+1);
        float h0 = h00 + (h10 - h00) * fx;
        float h1 = h01 + (h11 - h01) * fx;
        return h0 + (h1 - h0) * fz;
    }

    // Altura del mundo en coordenadas de mundo (x, z)
    float WorldHeight(float wx, float wz) const {
        float cx = (wx / TERRAIN_SCALE) + TERRAIN_SIZE * 0.5f;
        float cz = (wz / TERRAIN_SCALE) + TERRAIN_SIZE * 0.5f;
        return Sample(cx, cz);
    }
};

// ---------------------------------------------------------------------------

enum class AIState { IDLE, PATROL, CHASE, ATTACK, DEAD };

struct Waypoint { Vector3 pos; };

struct Enemy {
    Vector3  position  = { 0, 1, 0 };
    float    rotation  = 0.0f;
    int      health    = 60;
    AIState  state     = AIState::PATROL;
    float    fireTimer = 0.0f;
    float    stateTimer= 0.0f;
    int      wpIndex   = 0;          // waypoint actual en su ruta
    Color    color     = { 55, 160, 60, 255 }; // uniforme verde oliva
};

// ---------------------------------------------------------------------------

struct Obstacle {
    Vector3 position;
    Vector3 size;
    Color   color;
    const char* label = "";
};

// ---------------------------------------------------------------------------

enum class PoseState { STAND, PRONE };

struct Player {
    Vector3   position   = { 4.0f, 5.0f, 4.0f };
    Vector3   velocity   = { 0 };
    float     yaw        = 180.0f;   // grados
    float     pitch      = -8.0f;
    int       health     = 100;
    int       ammo       = AMMO_MAX;
    float     fireTimer  = 0.0f;
    float     reloadTimer= 0.0f;
    bool      reloading  = false;
    bool      sprinting  = false;
    PoseState pose       = PoseState::STAND;
    float     eyeHeight  = PLAYER_HEIGHT * 0.5f + PLAYER_EYE_OFS;
    float     speed      = PLAYER_SPEED;   // editable en debug
    int       score      = 0;
    int       kills      = 0;
};

// ---------------------------------------------------------------------------

struct Tracer {
    Vector3 from, to;
    float   life;
    Color   col;
};

struct BloodSplat {
    Vector3 pos;
    float   life;
    float   radius;
};

struct Explosion {
    Vector3 pos;
    float   life;
    float   maxLife;
};

// =============================================================================
//  GENERACIÓN DE TERRENO
// =============================================================================

HeightMap GenerateTerrain(unsigned int seed) {
    HeightMap hm;

    // Múltiples octavas sinusoidales para dar variedad orgánica.
    // No depende de stb_perlin ni de ninguna lib extra.
    auto noise2 = [&](float x, float z, float freq, float amp, float phase) -> float {
        return sinf(x * freq + phase * 1.3f) * cosf(z * freq + phase * 0.7f) * amp;
    };

    for (int z = 0; z < TERRAIN_SIZE; z++) {
        for (int x = 0; x < TERRAIN_SIZE; x++) {
            float fx = (float)x / TERRAIN_SIZE;
            float fz = (float)z / TERRAIN_SIZE;

            float h = 0.0f;
            h += noise2(fx, fz, 3.1f,  1.0f, 0.0f);
            h += noise2(fx, fz, 6.3f,  0.5f, 1.7f);
            h += noise2(fx, fz, 12.7f, 0.25f,3.3f);
            h += noise2(fx, fz, 1.5f,  0.8f, 2.1f);
            h += noise2(fx, fz, 0.7f,  1.2f, 5.9f);

            // Bordes del mundo bajan hacia el mar
            float edgeDist = std::min({fx, fz, 1.0f - fx, 1.0f - fz});
            float edgeMask = Clamp(edgeDist * 6.0f, 0.0f, 1.0f);
            h = (h * 0.5f + 0.5f) * edgeMask;   // [0, 1]

            // Aplanar zona central de inicio
            float dx = fx - 0.5f, dz = fz - 0.5f;
            float centerDist = sqrtf(dx*dx + dz*dz);
            float flatMask = Clamp((centerDist - 0.05f) / 0.12f, 0.0f, 1.0f);
            h = h * flatMask + 0.18f * (1.0f - flatMask);

            hm.data[(size_t)z * TERRAIN_SIZE + (size_t)x] = h * TERRAIN_HEIGHT;
        }
    }
    return hm;
}

// =============================================================================
//  RENDER DE TERRENO (malla de quads, coloreada por altura)
// =============================================================================

Color TerrainColor(float h, float slope) {
    // Agua / playa
    if (h < WATER_LEVEL + 0.4f) return { 194, 178, 128, 255 };  // arena
    // Pendiente pronunciada → roca
    if (slope > 3.5f)           return { 120, 110, 100, 255 };
    // Por altura
    if (h < 4.0f)  return {  72, 120,  50, 255 };  // hierba baja
    if (h < 7.0f)  return {  55,  95,  40, 255 };  // hierba alta
    if (h < 10.0f) return { 100,  80,  60, 255 };  // tierra/roca
    return              { 160, 155, 150, 255 };     // nieve/roca gris
}

void DrawTerrain(const HeightMap& hm) {
    float half = TERRAIN_SIZE * TERRAIN_SCALE * 0.5f;

    for (int z = 0; z < TERRAIN_SIZE - 1; z++) {
        for (int x = 0; x < TERRAIN_SIZE - 1; x++) {
            float h00 = hm.Get(x,   z);
            float h10 = hm.Get(x+1, z);
            float h01 = hm.Get(x,   z+1);
            float h11 = hm.Get(x+1, z+1);

            float wx0 = x       * TERRAIN_SCALE - half;
            float wx1 = (x + 1) * TERRAIN_SCALE - half;
            float wz0 = z       * TERRAIN_SCALE - half;
            float wz1 = (z + 1) * TERRAIN_SCALE - half;

            Vector3 p00 = { wx0, h00, wz0 };
            Vector3 p10 = { wx1, h10, wz0 };
            Vector3 p01 = { wx0, h01, wz1 };
            Vector3 p11 = { wx1, h11, wz1 };

            // Pendiente media (para colorear roca)
            float slope = fabsf(h10 - h00) + fabsf(h01 - h00) + fabsf(h11 - h00);
            float hmid  = (h00 + h10 + h01 + h11) * 0.25f;
            Color col   = TerrainColor(hmid, slope);

            // Triángulo 1
            DrawTriangle3D(p00, p10, p11, col);
            DrawTriangle3D(p00, p11, p01, col);
        }
    }
}

// Dibuja el agua como un plano semi-transparente
void DrawWater() {
    // Rectángulo grande de agua
    float half = TERRAIN_SIZE * TERRAIN_SCALE * 0.5f;
    Color wCol = { 40, 100, 180, 120 };

    // 4 triángulos grandes cubriendo el terreno
    Vector3 A = { -half, WATER_LEVEL, -half };
    Vector3 B = {  half, WATER_LEVEL, -half };
    Vector3 C = {  half, WATER_LEVEL,  half };
    Vector3 D = { -half, WATER_LEVEL,  half };
    DrawTriangle3D(A, B, C, wCol);
    DrawTriangle3D(A, C, D, wCol);
}

// =============================================================================
//  COLISIÓN Y UTILIDADES
// =============================================================================

static BoundingBox ObstacleBox(const Obstacle& o) {
    return {
        { o.position.x - o.size.x * 0.5f,
          o.position.y - o.size.y * 0.5f,
          o.position.z - o.size.z * 0.5f },
        { o.position.x + o.size.x * 0.5f,
          o.position.y + o.size.y * 0.5f,
          o.position.z + o.size.z * 0.5f }
    };
}

// Empuja `pos` fuera de la caja en XZ (no afecta Y)
static void PushOutXZ(Vector3& pos, float radius, const BoundingBox& box) {
    float cx = Clamp(pos.x, box.min.x, box.max.x);
    float cz = Clamp(pos.z, box.min.z, box.max.z);
    float dx = pos.x - cx, dz = pos.z - cz;
    float d2 = dx * dx + dz * dz;
    if (d2 < radius * radius) {
        float d = sqrtf(d2);
        if (d > 0.0001f) {
            float push = (radius - d);
            pos.x += (dx / d) * push;
            pos.z += (dz / d) * push;
        } else {
            // Dentro → empujar por eje de menor solapamiento
            float ox = (box.max.x - box.min.x) * 0.5f - fabsf(pos.x - (box.min.x + box.max.x) * 0.5f);
            float oz = (box.max.z - box.min.z) * 0.5f - fabsf(pos.z - (box.min.z + box.max.z) * 0.5f);
            if (ox < oz) pos.x += (pos.x > (box.min.x + box.max.x) * 0.5f) ? ox : -ox;
            else         pos.z += (pos.z > (box.min.z + box.max.z) * 0.5f) ? oz : -oz;
        }
    }
}

static bool LineOfSight(Vector3 from, Vector3 to, const std::vector<Obstacle>& map) {
    Vector3 dir = Vector3Subtract(to, from);
    float maxD  = Vector3Length(dir);
    if (maxD < 0.01f) return true;
    dir = Vector3Scale(dir, 1.0f / maxD);
    Ray r = { from, dir };
    for (const auto& o : map) {
        auto rc = GetRayCollisionBox(r, ObstacleBox(o));
        if (rc.hit && rc.distance < maxD) return false;
    }
    return true;
}

// Genera una posición de patrulla aleatoria alrededor de un punto base
static Vector3 RandomPatrolPoint(Vector3 base, float radius, const HeightMap& hm) {
    float ang = (float)(rand() % 360) * DEG2RAD;
    float r   = PATROL_RADIUS * 0.3f + (float)(rand() % 100) / 100.0f * radius * 0.7f;
    float px  = base.x + cosf(ang) * r;
    float pz  = base.z + sinf(ang) * r;
    float py  = hm.WorldHeight(px, pz) + PLAYER_HEIGHT * 0.5f;
    return { px, py, pz };
}

// =============================================================================
//  CONSTRUCCIÓN DEL MAPA
// =============================================================================

struct MapData {
    std::vector<Obstacle>  obstacles;
    std::vector<Waypoint>  waypoints;     // puntos de patrulla globales
    std::vector<Vector3>   spawnPoints;   // posiciones de spawn de enemigos
};

MapData BuildMap(const HeightMap& hm) {
    MapData md;
    auto H = [&](float x, float z) { return hm.WorldHeight(x, z); };

    // --- ZONA 1: Base Militar (NE) ---
    // Bunker principal
    float bx = 50.0f, bz = -40.0f;
    md.obstacles.push_back({{ bx,       H(bx, bz) + 2.0f, bz},       {8, 4, 6}, { 90, 80, 70, 255}, "Bunker"});
    md.obstacles.push_back({{ bx + 7,   H(bx+7, bz) + 1.5f, bz+3},  {3, 3, 5}, { 80, 70, 60, 255}, "Torre"});
    md.obstacles.push_back({{ bx - 7,   H(bx-7, bz) + 1.0f, bz-2},  {4, 2, 2}, { 70, 60, 50, 255}, "Cobertura"});
    // Barriles
    for (int i = 0; i < 5; i++) {
        float ox = bx - 3 + i * 2.2f;
        md.obstacles.push_back({{ ox, H(ox, bz+5) + 0.6f, bz + 5}, {0.8f, 1.2f, 0.8f}, { 40, 40, 40, 255}, "Barril"});
    }
    // Valla
    for (int i = 0; i < 6; i++) {
        float ox = bx - 12 + i * 4.0f;
        md.obstacles.push_back({{ ox, H(ox, bz-10) + 1.0f, bz-10}, {0.3f, 2.0f, 0.3f}, { 60, 55, 50, 255}, "Valla"});
    }
    // Spawns zona 1
    md.spawnPoints.push_back({ bx + 5,  0, bz + 8  });
    md.spawnPoints.push_back({ bx - 5,  0, bz + 8  });
    md.spawnPoints.push_back({ bx + 10, 0, bz - 5  });
    md.spawnPoints.push_back({ bx,      0, bz - 12 });
    // Waypoints zona 1
    md.waypoints.push_back({{ bx + 8,  0, bz + 10 }});
    md.waypoints.push_back({{ bx - 10, 0, bz + 5  }});
    md.waypoints.push_back({{ bx,      0, bz - 8  }});
    md.waypoints.push_back({{ bx + 12, 0, bz - 4  }});

    // --- ZONA 2: Pueblo (SW) ---
    float vx = -55.0f, vz = 55.0f;
    // Casas
    for (int row = 0; row < 3; row++) {
        for (int col = 0; col < 3; col++) {
            float hx = vx + col * 12.0f;
            float hz = vz + row * 12.0f;
            float hy = H(hx, hz) + 2.0f;
            // Cuerpo de la casa
            md.obstacles.push_back({{ hx, hy, hz}, {6, 4, 5}, {180, 160, 130, 255}, "Casa"});
            // Tejado
            md.obstacles.push_back({{ hx, hy + 3.2f, hz}, {6.4f, 1.0f, 5.4f}, {140, 60, 40, 255}, "Tejado"});
        }
    }
    // Pozo central
    md.obstacles.push_back({{ vx + 12, H(vx+12, vz+12) + 1.0f, vz + 12}, {1.5f, 1.5f, 1.5f}, {100, 90, 80, 255}, "Pozo"});
    // Sacos terreros
    for (int i = 0; i < 4; i++) {
        float ang = i * 90.0f * DEG2RAD;
        float sx  = vx + 12 + cosf(ang) * 6.0f;
        float sz  = vz + 12 + sinf(ang) * 6.0f;
        md.obstacles.push_back({{ sx, H(sx, sz) + 0.6f, sz}, {2.5f, 1.2f, 1.0f}, {120, 100, 70, 255}, "Saco"});
    }
    md.spawnPoints.push_back({ vx + 5,  0, vz + 5  });
    md.spawnPoints.push_back({ vx + 15, 0, vz + 15 });
    md.spawnPoints.push_back({ vx,      0, vz + 25 });
    md.waypoints.push_back({{ vx + 5,  0, vz + 5  }});
    md.waypoints.push_back({{ vx + 20, 0, vz + 10 }});
    md.waypoints.push_back({{ vx + 10, 0, vz + 25 }});

    // --- ZONA 3: Muelle / Puerto (SE) ---
    float dx = 55.0f, dz = 55.0f;
    // Muelle (tablones)
    for (int i = 0; i < 8; i++) {
        float mx = dx - 3 + i * 1.5f;
        md.obstacles.push_back({{ mx, WATER_LEVEL + 0.1f, dz + 10}, {1.4f, 0.3f, 6.0f}, {100, 80, 50, 255}, "Tablon"});
    }
    // Coberturas en muelle
    md.obstacles.push_back({{ dx,     WATER_LEVEL + 1.0f, dz + 4 }, {4, 2, 1}, {80, 70, 60, 255}, "Caja"});
    md.obstacles.push_back({{ dx + 6, WATER_LEVEL + 1.0f, dz + 4 }, {2, 2, 1}, {60, 50, 40, 255}, "Caja"});
    // Depósito de combustible
    md.obstacles.push_back({{ dx - 8, H(dx-8, dz) + 2.0f, dz - 5}, {4, 4, 4}, {80, 80, 80, 255}, "Deposito"});
    md.spawnPoints.push_back({ dx + 5,  0, dz + 15 });
    md.spawnPoints.push_back({ dx - 10, 0, dz + 8  });
    md.waypoints.push_back({{ dx,      0, dz + 8  }});
    md.waypoints.push_back({{ dx - 8,  0, dz - 2  }});

    // --- ZONA 4: Colina Central (NW) ---
    float cx = -50.0f, cz = -45.0f;
    md.obstacles.push_back({{ cx,     H(cx, cz) + 2.5f, cz},     {5, 5, 5}, {110, 100, 90, 255}, "Fortin"});
    md.obstacles.push_back({{ cx + 8, H(cx+8, cz+2) + 1.5f, cz+2}, {3, 3, 3}, {90, 80, 70, 255}, "Fortin"});
    for (int i = 0; i < 5; i++) {
        float ang = i * 72.0f * DEG2RAD;
        float ox  = cx + cosf(ang) * 12.0f;
        float oz  = cz + sinf(ang) * 12.0f;
        md.obstacles.push_back({{ ox, H(ox, oz) + 0.8f, oz}, {1.5f, 1.6f, 1.5f}, {70, 60, 50, 255}, "Roca"});
    }
    md.spawnPoints.push_back({ cx + 5,  0, cz + 5  });
    md.spawnPoints.push_back({ cx - 5,  0, cz - 5  });
    md.waypoints.push_back({{ cx + 8,  0, cz      }});
    md.waypoints.push_back({{ cx - 5,  0, cz + 10 }});
    md.waypoints.push_back({{ cx,      0, cz - 10 }});

    // Ajustar Y de los waypoints al terreno
    for (auto& wp : md.waypoints) {
        wp.pos.y = hm.WorldHeight(wp.pos.x, wp.pos.z) + PLAYER_HEIGHT * 0.5f;
    }

    return md;
}

// =============================================================================
//  SPAWNER DE ENEMIGOS
// =============================================================================

std::vector<Enemy> SpawnWave(int wave, const MapData& md, const HeightMap& hm) {
    std::vector<Enemy> batch;
    int count = WAVE_BASE_COUNT + wave * 2;

    for (int i = 0; i < count && !md.spawnPoints.empty(); i++) {
        int si = rand() % (int)md.spawnPoints.size();
        Vector3 sp = md.spawnPoints[si];
        sp.y = hm.WorldHeight(sp.x, sp.z) + PLAYER_HEIGHT * 0.5f;

        Enemy e;
        e.position   = sp;
        e.health     = 60 + wave * 10;
        e.state      = AIState::PATROL;
        e.wpIndex    = rand() % (int)md.waypoints.size();
        e.rotation   = (float)(rand() % 360);
        batch.push_back(e);
    }
    return batch;
}

// =============================================================================
//  DIBUJO AUXILIAR
// =============================================================================

// Dibujar enemigo (bloque con triángulo indicador de frente)
void DrawEnemy(const Enemy& e) {
    if (e.state == AIState::DEAD) {
        DrawCube({ e.position.x, e.position.y - 0.7f, e.position.z }, 1.3f, 0.3f, 1.3f, DARKGRAY);
        return;
    }
    float h2 = PLAYER_HEIGHT * 0.5f;
    Color body = e.color;
    if (e.state == AIState::ATTACK) body = { 220, 80, 30, 255 };
    else if (e.state == AIState::CHASE) body = { 180, 140, 30, 255 };

    DrawCube(e.position, 1.0f, PLAYER_HEIGHT, 1.0f, body);
    DrawCubeWires(e.position, 1.0f, PLAYER_HEIGHT, 1.0f, { 20, 30, 20, 255 });

    // Barra de vida sobre la cabeza
    Vector3 head = { e.position.x, e.position.y + h2 + 0.3f, e.position.z };
    float   pct  = (float)e.health / 80.0f;
    // Pequeña cápsula de vida (simulada con cubo)
    DrawCube({ head.x - 0.5f + pct * 0.5f, head.y, head.z },
             pct, 0.15f, 0.15f, { 50, 220, 50, 255 });

    // Punto de frente
    float ang = e.rotation * DEG2RAD;
    Vector3 nose = { e.position.x + cosf(ang) * 0.7f, e.position.y + 0.5f, e.position.z - sinf(ang) * 0.7f };
    DrawSphere(nose, 0.12f, YELLOW);
}

// Dibujar jugador en tercera persona (solo visible en modo debug)
void DrawPlayer(const Player& pl, bool debugVisible) {
    if (!debugVisible) return;
    DrawCube(pl.position, 1.0f, PLAYER_HEIGHT, 1.0f, RED);
    DrawCubeWires(pl.position, 1.0f, PLAYER_HEIGHT, 1.0f, MAROON);
}

// HUD: barra de relleno
void DrawBar(int x, int y, int w, int h, float pct, Color full, Color empty) {
    DrawRectangle(x, y, w, h, Fade(empty, 0.5f));
    DrawRectangle(x, y, (int)(w * Clamp(pct, 0, 1)), h, full);
    DrawRectangleLines(x, y, w, h, Fade(WHITE, 0.4f));
}

// =============================================================================
//  MAIN
// =============================================================================

int main() {
    const int SCR_W = 1280, SCR_H = 720;
    InitWindow(SCR_W, SCR_H, "SOCOM PSP — Open World Alpha");
    SetTargetFPS(60);
    DisableCursor();

    rlImGuiSetup(true);
    imguiThemes::embraceTheDarkness();

    // -------------------------------------------------------------------
    //  INICIALIZACIÓN DEL MUNDO
    // -------------------------------------------------------------------
    srand(42);
    HeightMap hm = GenerateTerrain(42);
    MapData   md = BuildMap(hm);

    // Ajustar Y de los spawnPoints al terreno (ahora que hm existe)
    for (auto& sp : md.spawnPoints)
        sp.y = hm.WorldHeight(sp.x, sp.z) + PLAYER_HEIGHT * 0.5f;

    Player player;
    player.position.y = hm.WorldHeight(player.position.x, player.position.z) + PLAYER_HEIGHT * 0.5f;

    Camera3D camera = {};
    camera.up         = { 0, 1, 0 };
    camera.fovy       = 65.0f;
    camera.projection = CAMERA_PERSPECTIVE;

    std::vector<Enemy>     enemies;
    std::vector<Tracer>    tracers;
    std::vector<BloodSplat> blood;
    std::vector<Explosion>  explosions;

    // Oleadas
    int   wave       = 0;
    float waveTimer  = 0.0f;    // cuenta atrás para siguiente oleada
    bool  waveActive = false;

    // Disparar primera oleada
    auto LaunchWave = [&]() {
        wave++;
        auto batch = SpawnWave(wave, md, hm);
        for (auto& e : batch) enemies.push_back(e);
        waveActive = true;
    };
    LaunchWave();

    bool  debugMode      = false;
    bool  showPlayerMesh = true;
    float timeTotal      = 0.0f;

    // Mensaje de zona
    std::string zoneMsg    = "";
    float       zoneMsgTimer = 0.0f;

    // -------------------------------------------------------------------
    //  LOOP PRINCIPAL
    // -------------------------------------------------------------------
    while (!WindowShouldClose()) {
        float dt = GetFrameTime();
        timeTotal += dt;

        // ----------------------------------------------------------------
        //  TOGGLE DEBUG
        // ----------------------------------------------------------------
        if (IsKeyPressed(KEY_TAB)) {
            debugMode = !debugMode;
            if (debugMode) EnableCursor();
            else           DisableCursor();
        }

        // ----------------------------------------------------------------
        //  LÓGICA DE OLEADAS
        // ----------------------------------------------------------------
        if (waveActive) {
            bool allDead = true;
            for (const auto& e : enemies)
                if (e.state != AIState::DEAD) { allDead = false; break; }
            if (allDead) {
                waveActive  = false;
                waveTimer   = WAVE_DELAY;
                // Eliminar cadáveres para limpiar
                enemies.clear();
            }
        } else {
            waveTimer -= dt;
            if (waveTimer <= 0.0f) LaunchWave();
        }

        // ----------------------------------------------------------------
        //  LÓGICA DE JUEGO (solo si no hay debug)
        // ----------------------------------------------------------------
        if (!debugMode && player.health > 0) {

            // ── Ratón ─────────────────────────────────────────────────
            Vector2 md2 = GetMouseDelta();
            player.yaw   -= md2.x * MOUSE_SENS;
            player.pitch += md2.y * MOUSE_SENS;   // invertido para sentirse natural
            player.pitch  = Clamp(player.pitch, PITCH_MIN, PITCH_MAX);

            float yawRad   = player.yaw   * DEG2RAD;
            float pitchRad = player.pitch * DEG2RAD;

            // Vectores de orientación
            Vector3 forward = {
                cosf(yawRad) * cosf(pitchRad),
                sinf(pitchRad),
                -sinf(yawRad) * cosf(pitchRad)
            };
            Vector3 flatFwd = { cosf(yawRad), 0.0f, -sinf(yawRad) };
            Vector3 right   = Vector3CrossProduct(flatFwd, { 0, 1, 0 });
            right = Vector3Normalize(right);

            // ── Postura ───────────────────────────────────────────────
            if (IsKeyPressed(KEY_F)) {
                player.pose = (player.pose == PoseState::STAND) ? PoseState::PRONE : PoseState::STAND;
            }
            float targetEye = (player.pose == PoseState::STAND)
                ? PLAYER_HEIGHT * 0.5f + PLAYER_EYE_OFS
                : PLAYER_HEIGHT_P * 0.5f + 0.05f;
            player.eyeHeight += (targetEye - player.eyeHeight) * 8.0f * dt;

            // ── Movimiento ────────────────────────────────────────────
            Vector3 wish = { 0 };
            if (IsKeyDown(KEY_W)) { wish.x += flatFwd.x; wish.z += flatFwd.z; }
            if (IsKeyDown(KEY_S)) { wish.x -= flatFwd.x; wish.z -= flatFwd.z; }
            if (IsKeyDown(KEY_A)) { wish.x -= right.x;   wish.z -= right.z;   }
            if (IsKeyDown(KEY_D)) { wish.x += right.x;   wish.z += right.z;   }

            float wishLen = Vector3Length(wish);
            if (wishLen > 0.001f) {
                wish = Vector3Scale(wish, 1.0f / wishLen);
                player.sprinting = IsKeyDown(KEY_LEFT_SHIFT) && player.pose == PoseState::STAND;
                float spd = player.sprinting ? player.speed * 1.8f :
                            (player.pose == PoseState::PRONE ? player.speed * 0.35f : player.speed);
                player.position.x += wish.x * spd * dt;
                player.position.z += wish.z * spd * dt;
            }

            // ── Colisión con obstáculos ───────────────────────────────
            for (const auto& obs : md.obstacles)
                PushOutXZ(player.position, PLAYER_RADIUS, ObstacleBox(obs));

            // ── Pegar al terreno ──────────────────────────────────────
            float groundY  = hm.WorldHeight(player.position.x, player.position.z);
            float targetY  = groundY + ((player.pose == PoseState::STAND)
                                        ? PLAYER_HEIGHT * 0.5f
                                        : PLAYER_HEIGHT_P * 0.5f);
            // Snap suave
            player.position.y += (targetY - player.position.y) * 15.0f * dt;

            // ── Límites del mundo ─────────────────────────────────────
            float halfW = TERRAIN_SIZE * TERRAIN_SCALE * 0.5f - 2.0f;
            player.position.x = Clamp(player.position.x, -halfW, halfW);
            player.position.z = Clamp(player.position.z, -halfW, halfW);

            // ── Recarga ───────────────────────────────────────────────
            if (IsKeyPressed(KEY_R) && !player.reloading && player.ammo < AMMO_MAX) {
                player.reloading   = true;
                player.reloadTimer = RELOAD_TIME;
            }
            if (player.reloading) {
                player.reloadTimer -= dt;
                if (player.reloadTimer <= 0.0f) {
                    player.ammo     = AMMO_MAX;
                    player.reloading = false;
                }
            }
            if (player.fireTimer > 0) player.fireTimer -= dt;

            // ── Disparo ───────────────────────────────────────────────
            Vector3 eye = {
                player.position.x,
                player.position.y - (player.pose == PoseState::STAND ? PLAYER_HEIGHT * 0.5f : PLAYER_HEIGHT_P * 0.5f) + player.eyeHeight,
                player.position.z
            };

            if (IsMouseButtonDown(MOUSE_BUTTON_LEFT) &&
                !player.reloading && player.ammo > 0 && player.fireTimer <= 0.0f) {
                player.ammo--;
                player.fireTimer = FIRE_CD;

                Ray shot = { eye, Vector3Normalize(forward) };
                float bestD = BULLET_RANGE;
                int   hitIdx = -1;

                for (size_t i = 0; i < enemies.size(); i++) {
                    if (enemies[i].state == AIState::DEAD) continue;
                    BoundingBox eb = {
                        { enemies[i].position.x - 0.5f, enemies[i].position.y - 1.0f, enemies[i].position.z - 0.5f },
                        { enemies[i].position.x + 0.5f, enemies[i].position.y + 1.0f, enemies[i].position.z + 0.5f }
                    };
                    auto rc = GetRayCollisionBox(shot, eb);
                    if (rc.hit && rc.distance < bestD) {
                        if (LineOfSight(eye, enemies[i].position, md.obstacles)) {
                            bestD  = rc.distance;
                            hitIdx = (int)i;
                        }
                    }
                }

                Vector3 tracerEnd = Vector3Add(eye, Vector3Scale(forward, bestD));
                tracers.push_back({ eye, tracerEnd, 0.06f, { 255, 230, 80, 200 } });

                if (hitIdx >= 0) {
                    enemies[hitIdx].health -= 25 + rand() % 10;
                    blood.push_back({ enemies[hitIdx].position, 1.2f, 0.6f });
                    if (enemies[hitIdx].health <= 0) {
                        enemies[hitIdx].state = AIState::DEAD;
                        player.score += 150;
                        player.kills++;
                    } else {
                        enemies[hitIdx].state = AIState::CHASE;
                    }
                }

                // Auto-reload si se acaba el cargador
                if (player.ammo == 0 && !player.reloading) {
                    player.reloading   = true;
                    player.reloadTimer = RELOAD_TIME;
                }
            }

            // ── IA de enemigos ────────────────────────────────────────
            for (auto& e : enemies) {
                if (e.state == AIState::DEAD) continue;

                float dist2P  = Vector3Distance(e.position, player.position);
                bool  canSee  = LineOfSight(e.position, player.position, md.obstacles);

                // Transición de estado
                e.stateTimer -= dt;
                switch (e.state) {
                    case AIState::PATROL:
                        if (canSee && dist2P < AI_SIGHT) e.state = AIState::CHASE;
                        break;
                    case AIState::CHASE:
                        if (dist2P < AI_ATTACK_DIST && canSee) e.state = AIState::ATTACK;
                        else if (dist2P > AI_SIGHT * 1.4f)     e.state = AIState::PATROL;
                        break;
                    case AIState::ATTACK:
                        if (!canSee || dist2P > AI_ATTACK_DIST * 1.3f) e.state = AIState::CHASE;
                        break;
                    default: break;
                }

                // Dirección al jugador (XZ)
                Vector3 toPlayer = Vector3Subtract(player.position, e.position);
                toPlayer.y = 0;
                float toPlayerLen = Vector3Length(toPlayer);
                Vector3 toPlayerN = (toPlayerLen > 0.001f) ? Vector3Scale(toPlayer, 1.0f / toPlayerLen) : Vector3Zero();
                e.rotation = atan2f(-toPlayerN.z, toPlayerN.x) * RAD2DEG;

                // Comportamiento
                if (e.state == AIState::PATROL && !md.waypoints.empty()) {
                    Waypoint& wp = md.waypoints[(size_t)e.wpIndex % md.waypoints.size()];
                    Vector3 toWP = Vector3Subtract(wp.pos, e.position);
                    toWP.y = 0;
                    float dWP = Vector3Length(toWP);
                    if (dWP < 1.5f) {
                        e.wpIndex = (e.wpIndex + 1) % (int)md.waypoints.size();
                    } else {
                        Vector3 dir = Vector3Scale(toWP, 1.0f / dWP);
                        e.position.x += dir.x * AI_SPEED * 0.5f * dt;
                        e.position.z += dir.z * AI_SPEED * 0.5f * dt;
                    }
                }
                else if (e.state == AIState::CHASE) {
                    e.position.x += toPlayerN.x * AI_SPEED * dt;
                    e.position.z += toPlayerN.z * AI_SPEED * dt;
                }
                else if (e.state == AIState::ATTACK) {
                    e.fireTimer -= dt;
                    if (e.fireTimer <= 0.0f && canSee) {
                        e.fireTimer = AI_FIRE_CD * (0.7f + (float)(rand()%60)/100.0f);
                        player.health -= 6 + rand() % 5;
                        player.health = std::max(0, player.health);
                        // Tracer del enemigo
                        Vector3 eEye = { e.position.x, e.position.y + 0.5f, e.position.z };
                        tracers.push_back({ eEye, eye, 0.05f, { 255, 80, 40, 200 } });
                    }
                }

                // Pegar al terreno
                float eg = hm.WorldHeight(e.position.x, e.position.z);
                e.position.y = eg + PLAYER_HEIGHT * 0.5f;

                // Colisión con obstáculos
                for (const auto& obs : md.obstacles)
                    PushOutXZ(e.position, PLAYER_RADIUS, ObstacleBox(obs));
            }

            // ── Separación entre enemigos ─────────────────────────────
            for (size_t i = 0; i < enemies.size(); i++) {
                if (enemies[i].state == AIState::DEAD) continue;
                for (size_t j = i + 1; j < enemies.size(); j++) {
                    if (enemies[j].state == AIState::DEAD) continue;
                    Vector3 diff = Vector3Subtract(enemies[i].position, enemies[j].position);
                    diff.y = 0;
                    float d = Vector3Length(diff);
                    float minD = PLAYER_RADIUS * 2.4f;
                    if (d < minD && d > 0.001f) {
                        Vector3 push = Vector3Scale(diff, (minD - d) * 0.5f / d);
                        enemies[i].position = Vector3Add(enemies[i].position, push);
                        enemies[j].position = Vector3Subtract(enemies[j].position, push);
                    }
                }
            }

            // ── Cámara ───────────────────────────────────────────────
            // Brazo de cámara: va atrás y arriba del jugador,
            // el pitch sube y baja el punto de mira
            float camYaw   = player.yaw   * DEG2RAD;
            float camPitch = player.pitch * DEG2RAD;

            // Dirección de la cámara (inversa del forward)
            Vector3 camBack = {
                -cosf(camYaw) * cosf(camPitch),
                -sinf(camPitch),
                sinf(camYaw)  * cosf(camPitch)
            };

            // El target es el ojo del jugador
            Vector3 playerEye = {
                player.position.x,
                player.position.y
                    - (player.pose == PoseState::STAND ? PLAYER_HEIGHT * 0.5f : PLAYER_HEIGHT_P * 0.5f)
                    + player.eyeHeight,
                player.position.z
            };

            camera.target   = playerEye;
            camera.position = Vector3Add(playerEye,
                              Vector3Scale(camBack, CAM_DIST));
            // Asegurar que no quede bajo el suelo
            float camGround = hm.WorldHeight(camera.position.x, camera.position.z);
            if (camera.position.y < camGround + 0.5f)
                camera.position.y = camGround + 0.5f;

        } // fin if (!debugMode)

        // ── Actualizar efectos ────────────────────────────────────────
        for (auto& t : tracers)  t.life -= dt;
        for (auto& b : blood)    b.life -= dt;
        for (auto& ex : explosions) ex.life -= dt;
        tracers.erase(std::remove_if(tracers.begin(),    tracers.end(),    [](const Tracer& t){ return t.life <= 0; }), tracers.end());
        blood.erase  (std::remove_if(blood.begin(),      blood.end(),      [](const BloodSplat& b){ return b.life <= 0; }), blood.end());
        explosions.erase(std::remove_if(explosions.begin(), explosions.end(), [](const Explosion& e){ return e.life <= 0; }), explosions.end());

        // Mensaje de zona (detectar por coordenadas)
        if (zoneMsgTimer > 0) zoneMsgTimer -= dt;
        {
            // Cambiar zona según posición
            float px = player.position.x, pz = player.position.z;
            std::string newZone = "";
            if (px > 30 && pz < -20)  newZone = "ZONA: BASE MILITAR";
            else if (px < -30 && pz > 30) newZone = "ZONA: PUEBLO";
            else if (px > 30 && pz > 30)  newZone = "ZONA: MUELLE";
            else if (px < -30 && pz < -20) newZone = "ZONA: COLINA NORTE";
            else if (fabsf(px) < 20 && fabsf(pz) < 20) newZone = "ZONA: INICIO";
            if (newZone != zoneMsg && !newZone.empty()) {
                zoneMsg = newZone;
                zoneMsgTimer = 3.0f;
            }
        }

        // ================================================================
        //  RENDER
        // ================================================================
        BeginDrawing();
        ClearBackground({ 100, 140, 180, 255 }); // Cielo azul neutro

        BeginMode3D(camera);

            // Terreno
            DrawTerrain(hm);

            // Agua (semi-transparente, al final para blending)
            DrawWater();

            // Obstáculos
            for (const auto& obs : md.obstacles) {
                DrawCube(obs.position, obs.size.x, obs.size.y, obs.size.z, obs.color);
                DrawCubeWires(obs.position, obs.size.x, obs.size.y, obs.size.z, { 0, 0, 0, 60 });
            }

            // Jugador (solo en debug)
            DrawPlayer(player, debugMode && showPlayerMesh);

            // Enemigos
            for (const auto& e : enemies) DrawEnemy(e);

            // Tracers
            for (const auto& t : tracers) DrawLine3D(t.from, t.to, t.col);

            // Sangre (manchas en el suelo)
            for (const auto& b : blood) {
                float r = b.radius * (b.life / 1.2f);
                DrawSphere({ b.pos.x, b.pos.y - PLAYER_HEIGHT * 0.4f, b.pos.z },
                           r, Fade({ 160, 10, 10, 255 }, b.life / 1.2f));
            }

        EndMode3D();

        // ================================================================
        //  HUD
        // ================================================================
        int cx = SCR_W / 2, cy = SCR_H / 2;

        if (player.health > 0 && !debugMode) {
            // Mira tipo Cruz fina
            DrawRectangle(cx - 14, cy - 1, 10, 2, Fade(WHITE, 0.85f));
            DrawRectangle(cx + 5,  cy - 1, 10, 2, Fade(WHITE, 0.85f));
            DrawRectangle(cx - 1, cy - 14, 2, 10, Fade(WHITE, 0.85f));
            DrawRectangle(cx - 1, cy + 5,  2, 10, Fade(WHITE, 0.85f));
            DrawRectangle(cx - 1, cy - 1,  2,  2, { 255, 60, 60, 220 }); // punto central
        }

        // Panel HUD esquina inferior izquierda — estilo militar
        int hudX = 24, hudY = SCR_H - 150;

        // Fondo semitransparente
        DrawRectangle(hudX - 8, hudY - 8, 240, 140, Fade(BLACK, 0.45f));
        DrawRectangleLines(hudX - 8, hudY - 8, 240, 140, Fade({ 80, 180, 80, 255 }, 0.5f));

        // Vida
        DrawText("VIDA", hudX, hudY, 16, { 80, 200, 80, 255 });
        DrawBar(hudX, hudY + 18, 200, 14,
                (float)player.health / 100.0f,
                { 50, 200, 50, 255 }, { 60, 20, 20, 255 });
        DrawText(TextFormat("%d %%", player.health), hudX + 204, hudY + 18, 14, WHITE);

        // Munición
        const char* ammoStr = player.reloading
            ? TextFormat("RECARGANDO... %.1fs", player.reloadTimer)
            : TextFormat("AMMO  %d / %d", player.ammo, AMMO_MAX);
        DrawText(ammoStr, hudX, hudY + 42, 18,
                 player.reloading ? ORANGE : WHITE);

        // Postura
        DrawText(player.pose == PoseState::STAND ? "POSTURA: DE PIE" : "POSTURA: PROPENSO",
                 hudX, hudY + 66, 16, { 180, 220, 180, 255 });

        // Score / kills
        DrawText(TextFormat("BAJAS:  %d", player.kills), hudX, hudY + 88, 16, GOLD);
        DrawText(TextFormat("SCORE: %d",  player.score), hudX, hudY + 108, 16, GOLD);

        // Oleada
        {
            const char* waveStr;
            if (waveActive) waveStr = TextFormat(">> OLEADA %d  ACTIVA <<", wave);
            else            waveStr = TextFormat("   RESPIRO... %.1fs",    waveTimer);
            Color wc = waveActive ? RED : Color{ 180, 220, 180, 255 };
            DrawText(waveStr, cx - MeasureText(waveStr, 22) / 2, 20, 22, wc);
        }

        // Mensaje de zona (aparece al entrar)
        if (zoneMsgTimer > 0) {
            float alpha = std::min(1.0f, zoneMsgTimer);
            int tw = MeasureText(zoneMsg.c_str(), 28);
            DrawRectangle(cx - tw/2 - 12, SCR_H / 3 - 8, tw + 24, 44, Fade(BLACK, 0.5f * alpha));
            DrawText(zoneMsg.c_str(), cx - tw/2, SCR_H / 3, 28, Fade(Color{ 255, 220, 80, 255 }, alpha));
        }

        // Muerte del jugador
        if (player.health <= 0) {
            DrawRectangle(0, 0, SCR_W, SCR_H, Fade(BLACK, 0.65f));
            const char* msg = "HAS CAIDO EN COMBATE";
            DrawText(msg, cx - MeasureText(msg, 46) / 2, cy - 60, 46, RED);
            const char* sub = "Presiona ESC para salir";
            DrawText(sub, cx - MeasureText(sub, 22) / 2, cy + 20, 22, GRAY);
        }

        // Breve tutorial en pantalla
        if (timeTotal < 8.0f) {
            float alpha = std::min(1.0f, 8.0f - timeTotal);
            DrawText("WASD Mover  |  Shift Correr  |  F Propenso  |  Click Disparar  |  R Recargar  |  TAB Debug",
                     cx - 420, SCR_H - 30, 18, Fade(WHITE, alpha * 0.8f));
        }

        // Indicador de posición (esquina sup derecha)
        DrawText(TextFormat("POS  X:%.0f  Z:%.0f", player.position.x, player.position.z),
                 SCR_W - 230, 10, 16, Fade(WHITE, 0.6f));
        DrawText(TextFormat("ALT  %.1f m", player.position.y), SCR_W - 230, 28, 16, Fade(WHITE, 0.6f));

        // ================================================================
        //  PANEL DEBUG (ImGui)
        // ================================================================
        if (debugMode) {
            rlImGuiBegin();

            ImGui::Begin("Panel Tactico Debug");

            if (ImGui::CollapsingHeader("Jugador", ImGuiTreeNodeFlags_DefaultOpen)) {
                ImGui::Text("Pos: (%.1f, %.1f, %.1f)", player.position.x, player.position.y, player.position.z);
                ImGui::Text("Yaw: %.1f  Pitch: %.1f", player.yaw, player.pitch);
                ImGui::Text("Altura terreno: %.2f", hm.WorldHeight(player.position.x, player.position.z));
                ImGui::Separator();
                ImGui::SliderFloat("Velocidad Base", &player.speed, 2.0f, 20.0f);
                ImGui::SliderInt("Salud", &player.health, 0, 100);
                ImGui::ProgressBar((float)player.health / 100.0f, { 0,0 });
                if (ImGui::Button("Sanar Completo")) player.health = 100;
                ImGui::SameLine();
                if (ImGui::Button("Recargar Ammo")) { player.ammo = AMMO_MAX; player.reloading = false; }
                ImGui::SameLine();
                if (ImGui::Button("Reset Posicion")) {
                    player.position = { 4, 5, 4 };
                    player.position.y = hm.WorldHeight(player.position.x, player.position.z) + PLAYER_HEIGHT * 0.5f;
                }
                ImGui::Checkbox("Mostrar Malla Jugador", &showPlayerMesh);
            }

            if (ImGui::CollapsingHeader("Oleadas")) {
                ImGui::Text("Oleada actual: %d", wave);
                ImGui::Text("Estado: %s", waveActive ? "ACTIVA" : TextFormat("Proxima en %.1fs", waveTimer));
                ImGui::Text("Enemigos vivos: %zu", std::count_if(enemies.begin(), enemies.end(),
                                                   [](const Enemy& e){ return e.state != AIState::DEAD; }));
                if (ImGui::Button("Lanzar Oleada Ahora")) LaunchWave();
                ImGui::SameLine();
                if (ImGui::Button("Eliminar Todos")) {
                    for (auto& e : enemies) e.state = AIState::DEAD;
                }
            }

            if (ImGui::CollapsingHeader("Enemigos")) {
                for (size_t i = 0; i < enemies.size(); i++) {
                    const Enemy& e = enemies[i];
                    const char* st = "?";
                    switch (e.state) {
                        case AIState::IDLE:   st = "IDLE";    break;
                        case AIState::PATROL: st = "PATROL";  break;
                        case AIState::CHASE:  st = "CHASE";   break;
                        case AIState::ATTACK: st = "ATTACK";  break;
                        case AIState::DEAD:   st = "DEAD";    break;
                    }
                    ImGui::Text("#%zu  HP:%d  [%s]  (%.0f,%.0f)", i, e.health, st, e.position.x, e.position.z);
                }
            }

            if (ImGui::CollapsingHeader("Camara")) {
                ImGui::Text("Pos: (%.1f, %.1f, %.1f)", camera.position.x, camera.position.y, camera.position.z);
                ImGui::Text("Target: (%.1f, %.1f, %.1f)", camera.target.x, camera.target.y, camera.target.z);
                ImGui::SliderFloat("FOV", &camera.fovy, 40.0f, 100.0f);
            }

            if (ImGui::CollapsingHeader("Terreno")) {
                ImGui::Text("Celdas: %d x %d", TERRAIN_SIZE, TERRAIN_SIZE);
                ImGui::Text("Escala: %.1f m/celda", TERRAIN_SCALE);
                ImGui::Text("Amplitud: %.1f m", TERRAIN_HEIGHT);
                ImGui::Text("Nivel agua: %.1f m", WATER_LEVEL);
            }

            ImGui::Separator();
            ImGui::Text("Score: %d  |  Bajas: %d", player.score, player.kills);
            ImGui::Text("FPS: %d", GetFPS());

            ImGui::End();
            rlImGuiEnd();
        }

        EndDrawing();
    }

    rlImGuiShutdown();
    CloseWindow();
    return 0;
}