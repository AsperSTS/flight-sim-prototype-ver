#include "combat/fx.hpp"

#include <algorithm>
#include <cmath>
#include <cstdint>

namespace su57 {

namespace {
// Ruido barato y reproducible. No hace falta calidad: son chispas.
std::uint32_t g_seed = 0xC0FFEEu;
double rnd() {
    g_seed ^= g_seed << 13;
    g_seed ^= g_seed >> 17;
    g_seed ^= g_seed << 5;
    return static_cast<double>(g_seed) / 4294967295.0;
}
double rnds() { return rnd() * 2.0 - 1.0; }
Vec3 rand_dir() {
    for (int i = 0; i < 8; ++i) {
        const Vec3 v{rnds(), rnds(), rnds()};
        const double l = glm::length(v);
        if (l > 0.1 && l <= 1.0) return v / l;
    }
    return Vec3{0.0, 0.0, -1.0};
}
}  // namespace

void FxSystem::update(double dt) {
    for (Particle& p : parts) {
        p.t += dt;
        if (p.t >= p.life) { p.alive = false; continue; }
        p.vel.z += p.gravity * dt;
        p.vel -= p.vel * (p.drag * dt);
        p.pos += p.vel * dt;
    }
    parts.erase(std::remove_if(parts.begin(), parts.end(),
                               [](const Particle& p) { return !p.alive; }),
                parts.end());
    flash = std::max(0.0, flash - dt * 2.2);
}

void FxSystem::explosion(const Vec3& c, double power) {
    flash_pos = c;
    flash = std::min(1.0, std::max(flash, 0.35 + 0.5 * power));
    const int n_fire = static_cast<int>(10 + 14 * power);
    const int n_smoke = static_cast<int>(12 + 12 * power);
    const int n_spark = static_cast<int>(26 + 40 * power);
    const int n_debris = static_cast<int>(6 + 10 * power);

    // Nucleo: destello breve y enorme. Es lo que ciega un instante.
    {
        Particle p; p.kind = Particle::GLOW; p.pos = c;
        p.life = 0.28 + 0.14 * power;
        p.size0 = static_cast<float>(14.0 * power); p.size1 = static_cast<float>(58.0 * power);
        p.r = 255; p.g = 242; p.b = 205; p.a = 255;
        add(p);
    }
    for (int i = 0; i < n_fire; ++i) {
        Particle p; p.kind = Particle::FIRE;
        const Vec3 d = rand_dir();
        p.pos = c + d * (3.0 * power * rnd());
        p.vel = d * (14.0 + 26.0 * power * rnd()) + Vec3{0.0, 0.0, -6.0};
        p.life = 0.7 + 1.0 * rnd() * power;
        p.size0 = static_cast<float>(5.0 * power * (0.6 + rnd()));
        p.size1 = static_cast<float>(16.0 * power * (0.7 + rnd()));
        p.drag = 1.6f; p.gravity = -5.0f;
        p.r = 255; p.g = static_cast<unsigned char>(150 + 80 * rnd()); p.b = 40; p.a = 230;
        add(p);
    }
    for (int i = 0; i < n_smoke; ++i) {
        Particle p; p.kind = Particle::SMOKE;
        const Vec3 d = rand_dir();
        p.pos = c + d * (4.0 * power * rnd());
        p.vel = d * (4.0 + 12.0 * power * rnd()) + Vec3{0.0, 0.0, -5.0 - 6.0 * rnd()};
        p.life = 3.5 + 4.0 * rnd();
        p.size0 = static_cast<float>(6.0 * power);
        p.size1 = static_cast<float>(24.0 * power * (0.8 + rnd()));
        p.drag = 0.7f; p.gravity = -2.2f;
        const unsigned char g = static_cast<unsigned char>(36 + 40 * rnd());
        p.r = g; p.g = g; p.b = static_cast<unsigned char>(g + 4); p.a = 190;
        add(p);
    }
    for (int i = 0; i < n_spark; ++i) {
        Particle p; p.kind = Particle::SPARK;
        const Vec3 d = rand_dir();
        p.pos = c;
        p.vel = d * (60.0 + 190.0 * rnd());
        p.life = 0.5 + 1.1 * rnd();
        p.size0 = 0.18f; p.size1 = 0.05f;
        p.gravity = 9.0f; p.drag = 0.5f;
        p.r = 255; p.g = static_cast<unsigned char>(190 + 60 * rnd()); p.b = 90; p.a = 255;
        add(p);
    }
    for (int i = 0; i < n_debris; ++i) {
        Particle p; p.kind = Particle::DEBRIS;
        const Vec3 d = rand_dir();
        p.pos = c;
        p.vel = d * (25.0 + 85.0 * rnd());
        p.life = 1.8 + 2.2 * rnd();
        p.size0 = p.size1 = static_cast<float>(0.25 + 0.5 * rnd());
        p.gravity = 9.8f; p.drag = 0.15f;
        const unsigned char g = static_cast<unsigned char>(40 + 60 * rnd());
        p.r = g; p.g = g; p.b = g; p.a = 255;
        add(p);
    }
}

void FxSystem::impact(const Vec3& c, const Vec3& dir, Surface s) {
    const Vec3 back = -dir;
    if (s == METAL) {
        // Chispas naranjas que rebotan, un destello fuerte y humo oscuro
        // para que cada impacto de 30 mm se lea a distancia.
        Particle g; g.kind = Particle::GLOW; g.pos = c; g.life = 0.16;
        g.size0 = 2.0f; g.size1 = 6.2f; g.r = 255; g.g = 232; g.b = 165; g.a = 255;
        add(g);
        for (int i = 0; i < 22; ++i) {
            Particle p; p.kind = Particle::SPARK; p.pos = c;
            p.vel = back * (28.0 + 55.0 * rnd()) + rand_dir() * (38.0 + 68.0 * rnd());
            p.life = 0.30 + 0.52 * rnd();
            p.size0 = 0.16f; p.size1 = 0.04f; p.gravity = 9.8f; p.drag = 0.75f;
            p.r = 255; p.g = static_cast<unsigned char>(175 + 75 * rnd()); p.b = 85; p.a = 255;
            add(p);
        }
        for (int i = 0; i < 4; ++i) {
            Particle p; p.kind = Particle::SMOKE; p.pos = c;
            p.vel = rand_dir() * 4.5 + Vec3{0.0, 0.0, -3.5};
            p.life = 1.4 + 0.9 * rnd();
            p.size0 = 0.9f; p.size1 = 4.2f; p.drag = 0.95f; p.gravity = -1.2f;
            p.r = 32; p.g = 32; p.b = 36; p.a = 175;
            add(p);
        }
    } else if (s == WATER) {
        for (int i = 0; i < 10; ++i) {
            Particle p; p.kind = Particle::SPRAY; p.pos = c;
            p.vel = Vec3{rnds() * 6.0, rnds() * 6.0, -(10.0 + 16.0 * rnd())};
            p.life = 0.9 + 0.7 * rnd();
            p.size0 = 0.7f; p.size1 = 2.4f; p.gravity = 11.0f; p.drag = 0.6f;
            p.r = 225; p.g = 238; p.b = 248; p.a = 170;
            add(p);
        }
    } else {
        for (int i = 0; i < 7; ++i) {
            Particle p; p.kind = Particle::DUST; p.pos = c;
            p.vel = Vec3{rnds() * 7.0, rnds() * 7.0, -(4.0 + 9.0 * rnd())};
            p.life = 1.4 + 1.1 * rnd();
            p.size0 = 1.0f; p.size1 = 5.5f; p.gravity = 0.4f; p.drag = 1.1f;
            p.r = 128; p.g = 110; p.b = 88; p.a = 140;
            add(p);
        }
        for (int i = 0; i < 6; ++i) {
            Particle p; p.kind = Particle::SPARK; p.pos = c;
            p.vel = Vec3{rnds() * 25.0, rnds() * 25.0, -(15.0 + 30.0 * rnd())};
            p.life = 0.3 + 0.4 * rnd();
            p.size0 = 0.1f; p.size1 = 0.03f; p.gravity = 9.8f;
            p.r = 255; p.g = 205; p.b = 120; p.a = 255;
            add(p);
        }
    }
}

void FxSystem::flare_burn(const Vec3& c, const Vec3& v) {
    Particle p; p.kind = Particle::SMOKE; p.pos = c;
    p.vel = v * 0.15 + rand_dir() * 1.4;
    p.life = 2.6 + rnd();
    p.size0 = 0.5f; p.size1 = 3.4f; p.drag = 0.8f; p.gravity = -0.6f;
    p.r = 225; p.g = 226; p.b = 232; p.a = 95;
    add(p);
}

void FxSystem::smoke_puff(const Vec3& c, const Vec3& v, double size, bool fire) {
    Particle p; p.kind = fire ? Particle::FIRE : Particle::SMOKE; p.pos = c;
    p.vel = v * 0.08 + rand_dir() * 2.0;
    p.life = fire ? 0.45 + 0.3 * rnd() : 3.0 + 2.0 * rnd();
    p.size0 = static_cast<float>(size * (fire ? 0.5 : 0.7));
    p.size1 = static_cast<float>(size * (fire ? 1.2 : 4.0));
    p.drag = 0.9f; p.gravity = fire ? -3.0f : -0.8f;
    if (fire) { p.r = 255; p.g = static_cast<unsigned char>(120 + 90 * rnd()); p.b = 30; p.a = 220; }
    else { const unsigned char g = static_cast<unsigned char>(20 + 28 * rnd()); p.r = g; p.g = g; p.b = g; p.a = 170; }
    add(p);
}

void FxSystem::muzzle_flash(const Vec3& c, const Vec3& dir) {
    Particle g; g.kind = Particle::GLOW; g.pos = c + dir * 1.5; g.life = 0.05;
    g.size0 = 1.2f; g.size1 = 2.6f; g.r = 255; g.g = 214; g.b = 140; g.a = 255;
    add(g);
}

}  // namespace su57
