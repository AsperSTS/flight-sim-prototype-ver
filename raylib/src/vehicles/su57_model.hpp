#pragma once
// Modelo 3D solido, texturizado y articulado del Su-57 Felon + cabina 3D.
//
// Carga las piezas GLB generadas por Blender desde resources/models/su57/,
// aplica el shader PBR-lite (aircraft.vs/fs) sincronizado con el ciclo
// dia/noche y la niebla, y anima todas las superficies de control, toberas
// vectoriales, tren de aterrizaje, postcombustion y mandos de cabina.

#include <raylib.h>

#include "core/vecmath.hpp"
#include "view/daynight.hpp"
#include "view/renderer.hpp"

namespace su57 {

struct Su57Pose {
    Vec3 pos_ned{0.0};
    Quat quat{};

    // Superficies de control (normalizadas -1..1 desde FlyByWire)
    double elevator = 0.0;
    double aileron  = 0.0;
    double rudder   = 0.0;
    double flaps    = 0.0;
    double alpha    = 0.0;   // [rad] para los LEVCON

    // Propulsion y empuje vectorial
    double tvc_pitch   = 0.0;  // [rad]
    double tvc_yaw     = 0.0;  // [rad]
    double throttle    = 0.0;  // 0..1
    double afterburner = 0.0;  // 0..1

    // Tren de aterrizaje
    double gear  = 1.0;        // 0 = recogido, 1 = extendido
    double steer = 0.0;        // [rad] rueda de morro

    // Mandos de cabina
    double stick_pitch = 0.0;  // -1..1
    double stick_roll  = 0.0;  // -1..1

    double tint = 1.0;         // 1.0 normal, 0.4 estrellado
    double time = 0.0;         // [s] parpadeo de postcombustion
    double mach = 0.0;         // numero de Mach (cono de condensacion transonico)
    double altitude = 0.0;     // [m] altitud (humedad atmosferica)
    double cas_kmh = 0.0;      // velocidad indicada [km/h] para MFD vivo
    double pitch_rad = 0.0;    // cabeceo [rad] para horizonte artificial MFD
    double roll_rad = 0.0;     // alabeo [rad] para horizonte artificial MFD
    double heading_deg = 0.0;  // rumbo [grados] para radar MFD
    double nz = 1.0;           // factor de carga G
    double fuel_frac = 0.8;    // 0..1 combustible
    int missiles_left = 4;     // R-77 restantes
    int gun_rounds = 150;      // municion GSh-30-1
    int flares_left = 30;      // bengalas restantes
    double hull_frac = 1.0;    // 0..1 integridad del casco
    double radar_range_km = 25.0;
    bool rwr_track = false;
    bool rwr_launch = false;
    bool locked = false;
    struct MfdBlip {
        float x = 0.0f;        // -1..1 relativo al radar MFD (este relativo)
        float y = 0.0f;        // -1..1 relativo al radar MFD (+ = adelante)
        unsigned char kind = 0;// 0=bandido, 1=aliado, 2=SAM, 3=superficie, 4=pista/porta, 5=misil
    };
    MfdBlip blips[24]{};
    int blip_count = 0;
    bool ambient_occlusion = true;
    bool ibl_reflections   = true;
    bool flight_fx         = true;
};

class Su57Model {
public:
    Su57Model() = default;
    ~Su57Model();

    Su57Model(const Su57Model&) = delete;
    Su57Model& operator=(const Su57Model&) = delete;

    // Carga diferida (requiere contexto OpenGL activo). Devuelve false si
    // faltan los archivos GLB y el simulador debe caer al WireMesh.
    bool ensure_loaded();
    bool loaded() const { return loaded_; }
    void set_aircraft(int idx);
    int aircraft_index() const { return aircraft_idx_; }
    void unload();

    // Dibuja el avion exterior completo con superficies articuladas y plumas.
    void draw_exterior(const Su57Pose& pose, const Camera3D& cam,
                       const TimeOfDay& tod, float fog_start, float fog_end) const;

    // Sombra plana: aplana el modelo sobre el plano z = ground_z (NED) en la
    // direccion del sol y lo pinta negro translucido. Es una sombra de
    // silueta, no una CSM; no incluye arboles ni terreno.
    void draw_shadow(const Su57Pose& pose, const Camera3D& cam,
                     const TimeOfDay& tod, double ground_y);

    // Actualiza la textura viva de las 3 pantallas MFD (llamar FUERA de BeginMode3D)
    void update_mfds(const Su57Pose& pose) const;

    // Dibuja la cabina 3D alrededor del ojo del piloto en una pasada con
    // profundidad limpia y plano cercano 0.04 m (sin arruinar el z-buffer del mundo).
    void draw_cockpit(const Su57Pose& pose, const FlightCamera& cam,
                      const TimeOfDay& tod) const;

private:
    bool attempted_ = false;
    bool loaded_ = false;
    int aircraft_idx_ = 0;   // 0 = Su-57 Felon, 1 = F-22 Raptor

    Shader shader_{};
    Shader shadow_shader_{};
    mutable bool shadow_pass_ = false;
    mutable Matrix shadow_proj_{};
    int loc_view_pos_    = -1;
    int loc_fog_color_   = -1;
    int loc_fog_start_   = -1;
    int loc_fog_end_     = -1;
    int loc_sun_dir_     = -1;
    int loc_sun_color_   = -1;
    int loc_sky_color_   = -1;
    int loc_ground_col_  = -1;
    int loc_render_mode_ = -1;
    int loc_tint_scale_  = -1;
    int loc_ab_glow_     = -1;
    int loc_ao_strength_ = -1;
    int loc_ibl_strength_= -1;

    Shader ab_shader_{};
    int loc_ab_view_pos_  = -1;
    int loc_ab_time_      = -1;
    int loc_ab_intensity_ = -1;
    int loc_ab_layer_     = -1;

    Texture2D tex_ext_{};
    Texture2D tex_cockpit_{};
    Texture2D tex_cockpit_emi_{};

    // Exterior
    Model airframe_{};
    Model canopy_glass_{};
    Model stab_L_{}, stab_R_{};
    Model vtail_L_{}, vtail_R_{};
    Model elevon_L_{}, elevon_R_{};
    Model levcon_L_{}, levcon_R_{};
    Model nozzle_L_{}, nozzle_R_{};
    Model gear_nose_{}, gear_main_L_{}, gear_main_R_{};

    // Cabina 3D
    Model cockpit_{};
    Model cockpit_hud_glass_{};
    Model cockpit_mfds_{};
    Model cockpit_stick_{};
    Model cockpit_throttle_{};
    mutable RenderTexture2D mfd_rt_{};
    mutable bool mfd_rt_ready_ = false;

    // Cono unitario para plumas de postcombustion y disco incandescente interior
    Model ab_cone_{};
    Model ab_disc_{};
    Model mach_cone_{};

    void bind_model(Model& m, Texture2D diffuse, Texture2D emissive = {}) const;
    void set_lighting_uniforms(const Camera3D& cam, const TimeOfDay& tod,
                               float fog_start, float fog_end,
                               int mode, float tint, float ab_glow = 0.0f,
                               float ao = 1.0f, float ibl = 1.0f) const;
    void draw_part(const Model& m, const Matrix& world_mat,
                   const Matrix& local_mat) const;
    void draw_afterburners(const Su57Pose& pose, const Camera3D& cam,
                           const Matrix& world_mat) const;
    void set_exterior_materials(Shader s);
};

}  // namespace su57
