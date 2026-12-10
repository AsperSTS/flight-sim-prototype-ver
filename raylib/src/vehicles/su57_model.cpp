#include "vehicles/su57_model.hpp"

#include <raymath.h>
#include <rlgl.h>

#include <algorithm>
#include <cmath>
#include <string>

#include "view/pw/pw_assets.hpp"

// Limpia unicamente el z-buffer entre el mundo lejano y la cabina 3D.
extern "C" void glClear(unsigned int mask);
static constexpr unsigned int kGLDepthBufferBit = 0x00000100u;

namespace su57 {
namespace {

// Matriz mundo (local Raylib -> mundo Raylib) identica a draw_wire_mesh:
//   local +X = morro   -> to_rl(C^T * (1, 0, 0))
//   local +Y = arriba  -> to_rl(C^T * (0, 0, -1))
//   local +Z = estribor-> to_rl(C^T * (0, 1, 0))
Matrix aircraft_world_matrix(const Vec3& pos_ned, const Quat& quat) {
    const Mat3 C = quat_to_dcm(quat);
    const Vector3 bx = to_rl(dcm_mul_T(C, Vec3{1.0, 0.0, 0.0}));
    const Vector3 by = to_rl(dcm_mul_T(C, Vec3{0.0, 0.0, -1.0}));
    const Vector3 bz = to_rl(dcm_mul_T(C, Vec3{0.0, 1.0, 0.0}));
    const Vector3 t  = to_rl(pos_ned);

    Matrix m{};
    m.m0 = bx.x;  m.m4 = by.x;  m.m8  = bz.x;  m.m12 = t.x;
    m.m1 = bx.y;  m.m5 = by.y;  m.m9  = bz.y;  m.m13 = t.y;
    m.m2 = bx.z;  m.m6 = by.z;  m.m10 = bz.z;  m.m14 = t.z;
    m.m3 = 0.0f;  m.m7 = 0.0f;  m.m11 = 0.0f;  m.m15 = 1.0f;
    return m;
}

std::string find_models_dir(const char* sub) {
    const std::string candidates[] = {
        std::string(RESOURCES_PATH) + "models/" + sub,
        std::string("raylib/resources/models/") + sub,
        std::string("resources/models/") + sub,
        std::string("../resources/models/") + sub,
    };
    for (const std::string& c : candidates) {
        if (FileExists((c + "/airframe.glb").c_str())) return c;
    }
    return "";
}

void safe_unload(Model& m) {
    if (m.meshCount > 0) {
        UnloadModel(m);
        m = Model{};
    }
}

void safe_unload_tex(Texture2D& t) {
    if (t.id != 0) {
        UnloadTexture(t);
        t = Texture2D{};
    }
}

}  // namespace

Su57Model::~Su57Model() { unload(); }

void Su57Model::unload() {
    if (!loaded_) return;
    safe_unload(airframe_);
    safe_unload(canopy_glass_);
    safe_unload(stab_L_);
    safe_unload(stab_R_);
    safe_unload(vtail_L_);
    safe_unload(vtail_R_);
    safe_unload(elevon_L_);
    safe_unload(elevon_R_);
    safe_unload(levcon_L_);
    safe_unload(levcon_R_);
    safe_unload(nozzle_L_);
    safe_unload(nozzle_R_);
    safe_unload(gear_nose_);
    safe_unload(gear_main_L_);
    safe_unload(gear_main_R_);
    safe_unload(cockpit_);
    safe_unload(cockpit_hud_glass_);
    safe_unload(cockpit_mfds_);
    safe_unload(cockpit_stick_);
    safe_unload(cockpit_throttle_);
    if (mfd_rt_ready_) {
        UnloadRenderTexture(mfd_rt_);
        mfd_rt_ = RenderTexture2D{};
        mfd_rt_ready_ = false;
    }
    safe_unload(ab_cone_);
    safe_unload(ab_disc_);
    safe_unload(mach_cone_);

    safe_unload_tex(tex_ext_);
    safe_unload_tex(tex_cockpit_);
    safe_unload_tex(tex_cockpit_emi_);

    if (shader_.id != 0 && shader_.id != rlGetShaderIdDefault()) {
        UnloadShader(shader_);
        shader_ = Shader{};
    }
    if (ab_shader_.id != 0 && ab_shader_.id != rlGetShaderIdDefault()) {
        UnloadShader(ab_shader_);
        ab_shader_ = Shader{};
    }
    loaded_ = false;
}

void Su57Model::bind_model(Model& m, Texture2D diffuse, Texture2D emissive) const {
    for (int i = 0; i < m.materialCount; ++i) {
        m.materials[i].shader = shader_;
        if (diffuse.id != 0)
            m.materials[i].maps[MATERIAL_MAP_DIFFUSE].texture = diffuse;
        m.materials[i].maps[MATERIAL_MAP_METALNESS].texture =
            (emissive.id != 0) ? emissive : tex_cockpit_emi_;
        m.materials[i].maps[MATERIAL_MAP_DIFFUSE].color = WHITE;
    }
}

void Su57Model::set_aircraft(int idx) {
    const int clamped = (idx == 1) ? 1 : 0;
    if (clamped == aircraft_idx_) return;
    if (loaded_) unload();
    attempted_ = false;
    aircraft_idx_ = clamped;
}

namespace {
// Si falta el PNG (entrega incompleta) el modelo salia blanco liso y sin
// relieve. Un gris metalico con su aviso al menos deja ver las formas y
// avisa en el log de que falta el archivo.
Texture2D cargar_textura_o_gris(const std::string& ruta, Color gris) {
    Texture2D t = LoadTexture(ruta.c_str());
    if (t.id != 0) return t;
    TraceLog(LOG_WARNING, "AIRCRAFT: falta la textura %s; se usa un gris liso.",
             ruta.c_str());
    Image img = GenImageColor(4, 4, gris);
    t = LoadTextureFromImage(img);
    UnloadImage(img);
    return t;
}
}  // namespace

bool Su57Model::ensure_loaded() {
    if (attempted_) return loaded_;
    attempted_ = true;

    const bool is_f22 = (aircraft_idx_ == 1);
    const std::string dir = find_models_dir(is_f22 ? "f22" : "su57");
    const std::string cdir = find_models_dir("su57");
    if (dir.empty() || cdir.empty()) {
        TraceLog(LOG_WARNING, "AIRCRAFT: no se encontro models/%s/airframe.glb; usando WireMesh.",
                 is_f22 ? "f22" : "su57");
        return false;
    }

    shader_ = pw::assets::loadShader("aircraft");
    shader_.locs[SHADER_LOC_MAP_METALNESS] = GetShaderLocation(shader_, "texture1");
    shadow_shader_ = pw::assets::loadShader("shadow");

    loc_view_pos_    = GetShaderLocation(shader_, "viewPos");
    loc_fog_color_   = GetShaderLocation(shader_, "fogColor");
    loc_fog_start_   = GetShaderLocation(shader_, "fogStart");
    loc_fog_end_     = GetShaderLocation(shader_, "fogEnd");
    loc_sun_dir_     = GetShaderLocation(shader_, "sunDir");
    loc_sun_color_   = GetShaderLocation(shader_, "sunColor");
    loc_sky_color_   = GetShaderLocation(shader_, "skyColor");
    loc_ground_col_  = GetShaderLocation(shader_, "groundColor");
    loc_render_mode_ = GetShaderLocation(shader_, "renderMode");
    loc_tint_scale_  = GetShaderLocation(shader_, "tintScale");
    loc_ab_glow_     = GetShaderLocation(shader_, "abGlow");
    loc_ao_strength_ = GetShaderLocation(shader_, "aoStrength");
    loc_ibl_strength_= GetShaderLocation(shader_, "iblStrength");

    ab_shader_        = pw::assets::loadShader("afterburner");
    loc_ab_view_pos_  = GetShaderLocation(ab_shader_, "viewPos");
    loc_ab_time_      = GetShaderLocation(ab_shader_, "time");
    loc_ab_intensity_ = GetShaderLocation(ab_shader_, "intensity");
    loc_ab_layer_     = GetShaderLocation(ab_shader_, "layer");

    tex_ext_ = cargar_textura_o_gris(dir + (is_f22 ? "/f22_albedo.png" : "/su57_albedo.png"), Color{120, 126, 134, 255});
    // Los mipmaps primero: poner el filtro trilineal antes hace que raylib
    // avise de que la textura todavia no tiene mipmaps.
    GenTextureMipmaps(&tex_ext_);
    SetTextureFilter(tex_ext_, TEXTURE_FILTER_TRILINEAR);

    tex_cockpit_ = cargar_textura_o_gris(cdir + "/cockpit_albedo.png", Color{58, 62, 68, 255});
    GenTextureMipmaps(&tex_cockpit_);
    SetTextureFilter(tex_cockpit_, TEXTURE_FILTER_TRILINEAR);

    tex_cockpit_emi_ = cargar_textura_o_gris(cdir + "/cockpit_emissive.png", BLACK);
    GenTextureMipmaps(&tex_cockpit_emi_);
    SetTextureFilter(tex_cockpit_emi_, TEXTURE_FILTER_TRILINEAR);

    auto load_part = [&](const char* name) {
        return LoadModel((dir + "/" + name).c_str());
    };
    auto load_cockpit_part = [&](const char* name) {
        return LoadModel((cdir + "/" + name).c_str());
    };

    airframe_     = load_part("airframe.glb");
    canopy_glass_ = load_part("canopy_glass.glb");
    stab_L_       = load_part("stab_L.glb");
    stab_R_       = load_part("stab_R.glb");
    vtail_L_      = load_part("vtail_L.glb");
    vtail_R_      = load_part("vtail_R.glb");
    elevon_L_     = load_part("elevon_L.glb");
    elevon_R_     = load_part("elevon_R.glb");
    levcon_L_     = load_part("levcon_L.glb");
    levcon_R_     = load_part("levcon_R.glb");
    nozzle_L_     = load_part("nozzle_L.glb");
    nozzle_R_     = load_part("nozzle_R.glb");
    gear_nose_    = load_part("gear_nose.glb");
    gear_main_L_  = load_part("gear_main_L.glb");
    gear_main_R_  = load_part("gear_main_R.glb");

    cockpit_           = load_cockpit_part("cockpit.glb");
    cockpit_hud_glass_ = load_cockpit_part("cockpit_hud_glass.glb");
    cockpit_mfds_      = load_cockpit_part("cockpit_mfds.glb");
    cockpit_stick_     = load_cockpit_part("cockpit_stick.glb");
    cockpit_throttle_  = load_cockpit_part("cockpit_throttle.glb");

    // Cono con shader de postcombustion (anillos de Mach), disco de llama y cono transonico
    ab_cone_ = LoadModelFromMesh(GenMeshCone(0.46f, 1.0f, 20));
    ab_cone_.materials[0].shader = ab_shader_;
    ab_disc_ = LoadModelFromMesh(GenMeshCylinder(0.40f, 0.04f, 16));
    mach_cone_ = LoadModelFromMesh(GenMeshCone(0.45f, 1.0f, 18));

    bind_model(airframe_, tex_ext_);
    bind_model(canopy_glass_, Texture2D{});
    bind_model(stab_L_, tex_ext_);
    bind_model(stab_R_, tex_ext_);
    bind_model(vtail_L_, tex_ext_);
    bind_model(vtail_R_, tex_ext_);
    bind_model(elevon_L_, tex_ext_);
    bind_model(elevon_R_, tex_ext_);
    bind_model(levcon_L_, tex_ext_);
    bind_model(levcon_R_, tex_ext_);
    bind_model(nozzle_L_, tex_ext_);
    bind_model(nozzle_R_, tex_ext_);
    bind_model(gear_nose_, tex_ext_);
    bind_model(gear_main_L_, tex_ext_);
    bind_model(gear_main_R_, tex_ext_);

    bind_model(cockpit_, tex_cockpit_, tex_cockpit_emi_);
    bind_model(cockpit_hud_glass_, Texture2D{});
    bind_model(cockpit_mfds_, tex_cockpit_, tex_cockpit_emi_);
    bind_model(cockpit_stick_, tex_cockpit_, tex_cockpit_emi_);
    bind_model(cockpit_throttle_, tex_cockpit_, tex_cockpit_emi_);

    loaded_ = (airframe_.meshCount > 0);
    TraceLog(LOG_INFO, "SU57: modelo 3D cargado desde %s (%d mallas base)",
             dir.c_str(), airframe_.meshCount);
    return loaded_;
}

void Su57Model::set_lighting_uniforms(const Camera3D& cam, const TimeOfDay& tod,
                                      float fog_start, float fog_end,
                                      int mode, float tint, float ab_glow,
                                      float ao, float ibl) const {
    const float vp[3] = {cam.position.x, cam.position.y, cam.position.z};
    SetShaderValue(shader_, loc_view_pos_, vp, SHADER_UNIFORM_VEC3);

    // Luz solar real segun la hora del dia (o luna de noche)
    const double dl = tod.daylight();
    const Vec3 light_ned = tod.is_day() ? tod.sun_dir() : tod.moon_dir();
    Vector3 sdir = to_rl(light_ned);
    if (Vector3Length(sdir) < 1e-4f) sdir = Vector3{0.4f, 0.8f, 0.4f};
    sdir = Vector3Normalize(sdir);
    const float sd[3] = {sdir.x, sdir.y, sdir.z};
    SetShaderValue(shader_, loc_sun_dir_, sd, SHADER_UNIFORM_VEC3);

    const SkyColor sun_c = sun_disc_color(tod);
    const float sun_gain = static_cast<float>(0.25 + 0.90 * dl);
    const float sc[3] = {
        static_cast<float>((sun_c.r / 255.0) * sun_gain + 0.30 * (1.0 - dl)),
        static_cast<float>((sun_c.g / 255.0) * sun_gain + 0.38 * (1.0 - dl)),
        static_cast<float>((sun_c.b / 255.0) * sun_gain + 0.58 * (1.0 - dl)),
    };
    SetShaderValue(shader_, loc_sun_color_, sc, SHADER_UNIFORM_VEC3);

    const float sky[3] = {
        static_cast<float>(0.18 + 0.36 * dl),
        static_cast<float>(0.24 + 0.44 * dl),
        static_cast<float>(0.34 + 0.52 * dl),
    };
    const float grd[3] = {
        static_cast<float>(0.10 + 0.22 * dl),
        static_cast<float>(0.12 + 0.22 * dl),
        static_cast<float>(0.14 + 0.18 * dl),
    };
    SetShaderValue(shader_, loc_sky_color_, sky, SHADER_UNIFORM_VEC3);
    SetShaderValue(shader_, loc_ground_col_, grd, SHADER_UNIFORM_VEC3);

    const float fc[3] = {
        static_cast<float>(0.08 + 0.54 * dl),
        static_cast<float>(0.12 + 0.62 * dl),
        static_cast<float>(0.20 + 0.70 * dl),
    };
    SetShaderValue(shader_, loc_fog_color_, fc, SHADER_UNIFORM_VEC3);
    SetShaderValue(shader_, loc_fog_start_, &fog_start, SHADER_UNIFORM_FLOAT);
    SetShaderValue(shader_, loc_fog_end_, &fog_end, SHADER_UNIFORM_FLOAT);
    SetShaderValue(shader_, loc_render_mode_, &mode, SHADER_UNIFORM_INT);
    SetShaderValue(shader_, loc_tint_scale_, &tint, SHADER_UNIFORM_FLOAT);
    SetShaderValue(shader_, loc_ab_glow_, &ab_glow, SHADER_UNIFORM_FLOAT);
    SetShaderValue(shader_, loc_ao_strength_, &ao, SHADER_UNIFORM_FLOAT);
    SetShaderValue(shader_, loc_ibl_strength_, &ibl, SHADER_UNIFORM_FLOAT);
}

void Su57Model::draw_part(const Model& m, const Matrix& world_mat,
                          const Matrix& local_mat) const {
    if (m.meshCount <= 0) return;
    const Matrix xf = MatrixMultiply(local_mat, world_mat);
    for (int i = 0; i < m.meshCount; ++i) {
        DrawMesh(m.meshes[i], m.materials[m.meshMaterial[i]], xf);
    }
}

void Su57Model::draw_afterburners(const Su57Pose& pose, const Camera3D& cam,
                                  const Matrix& world_mat) const {
    const double ab = std::clamp(pose.afterburner, 0.0, 1.0);
    const double dry_glow = std::clamp((pose.throttle - 0.40) / 0.60, 0.0, 1.0);
    const float plume_int = static_cast<float>(
        std::max(ab, std::max(0.0, (pose.throttle - 0.68) / 0.32) * 0.42));
    if (dry_glow < 0.05 && plume_int < 0.04f) return;

    const float vp[3] = {cam.position.x, cam.position.y, cam.position.z};
    const float tm = static_cast<float>(pose.time);
    SetShaderValue(ab_shader_, loc_ab_view_pos_, vp, SHADER_UNIFORM_VEC3);
    SetShaderValue(ab_shader_, loc_ab_time_, &tm, SHADER_UNIFORM_FLOAT);
    SetShaderValue(ab_shader_, loc_ab_intensity_, &plume_int, SHADER_UNIFORM_FLOAT);

    const float flicker = 0.92f + 0.08f * std::sin(tm * 71.0f);
    const float len = (1.75f + 6.90f * plume_int) * flicker;
    const float rad = 0.95f + 0.28f * plume_int;

    rlDrawRenderBatchActive();
    BeginBlendMode(BLEND_ADDITIVE);
    rlDisableDepthMask();
    rlDisableBackfaceCulling();

    const float noz_x = (aircraft_idx_ == 1) ? -8.50f : -10.25f;
    const float noz_y = (aircraft_idx_ == 1) ?  0.02f : -0.08f;
    const float noz_z = (aircraft_idx_ == 1) ?  0.92f :  1.32f;

    for (int side : {-1, 1}) {
        const Matrix tvc_rot = MatrixMultiply(
            MatrixRotateY(aircraft_idx_ == 1 ? 0.0f : static_cast<float>(-pose.tvc_yaw)),
            MatrixRotateZ(static_cast<float>(-pose.tvc_pitch))
        );
        const Matrix gimbal = MatrixMultiply(
            tvc_rot, MatrixTranslate(noz_x, noz_y, static_cast<float>(side) * noz_z));

        // 1. Disco estabilizador de llama incandescente dentro de la garganta de la tobera
        const float heat = static_cast<float>(std::max(ab, dry_glow * 0.65));
        const Matrix disc_xf = MatrixMultiply(
            MatrixMultiply(
                MatrixRotateZ(static_cast<float>(M_PI * 0.5)),
                MatrixMultiply(MatrixTranslate(-0.88f, 0.0f, 0.0f), gimbal)),
            world_mat);
        ab_disc_.materials[0].maps[MATERIAL_MAP_DIFFUSE].color = Color{
            255, static_cast<unsigned char>(120 + 115 * heat),
            static_cast<unsigned char>(35 + 165 * static_cast<float>(ab)),
            static_cast<unsigned char>(std::min(240.0f, 210.0f * heat))
        };
        DrawMesh(ab_disc_.meshes[0], ab_disc_.materials[0], disc_xf);

        if (plume_int < 0.04f) continue;

        // 2. Manto exterior naranja-dorado con shader volumetrico
        const float layer0 = 0.0f;
        SetShaderValue(ab_shader_, loc_ab_layer_, &layer0, SHADER_UNIFORM_FLOAT);
        const Matrix outer_xf = MatrixMultiply(
            MatrixMultiply(
                MatrixMultiply(MatrixScale(rad, len, rad),
                               MatrixRotateZ(static_cast<float>(M_PI * 0.5))),
                MatrixMultiply(MatrixTranslate(-1.02f, 0.0f, 0.0f), gimbal)),
            world_mat);
        DrawMesh(ab_cone_.meshes[0], ab_cone_.materials[0], outer_xf);

        // 3. Nucleo supersonico azul-blanco con anillos de choque de Mach
        const float layer1 = 1.0f;
        SetShaderValue(ab_shader_, loc_ab_layer_, &layer1, SHADER_UNIFORM_FLOAT);
        const Matrix inner_xf = MatrixMultiply(
            MatrixMultiply(
                MatrixMultiply(MatrixScale(rad * 0.62f, len * 0.78f, rad * 0.62f),
                               MatrixRotateZ(static_cast<float>(M_PI * 0.5))),
                MatrixMultiply(MatrixTranslate(-0.98f, 0.0f, 0.0f), gimbal)),
            world_mat);
        DrawMesh(ab_cone_.meshes[0], ab_cone_.materials[0], inner_xf);
    }

    rlDrawRenderBatchActive();
    rlEnableBackfaceCulling();
    rlEnableDepthMask();
    EndBlendMode();
}

void Su57Model::draw_exterior(const Su57Pose& pose, const Camera3D& cam,
                              const TimeOfDay& tod, float fog_start, float fog_end) const {
    if (!loaded_) return;

    Matrix W = aircraft_world_matrix(pose.pos_ned, pose.quat);
    // En la pasada de sombra, el mundo se aplana sobre el suelo con una
    // matriz de proyeccion. Todo lo que sigue (partes articuladas, tren,
    // toberas) hereda el aplanado sin codigo extra.
    if (shadow_pass_) W = MatrixMultiply(W, shadow_proj_);
    const float ab_glow = static_cast<float>(
        std::max(std::clamp(pose.afterburner, 0.0, 1.0),
                 std::max(0.0, (pose.throttle - 0.55) / 0.45) * 0.45));
    const float ao  = pose.ambient_occlusion ? 1.0f : 0.0f;
    const float ibl = pose.ibl_reflections   ? 1.0f : 0.0f;
    set_lighting_uniforms(cam, tod, fog_start, fog_end, 0, static_cast<float>(pose.tint), ab_glow, ao, ibl);

    // 1. Fuselaje, alas, tomas, gondolas, sensores
    draw_part(airframe_, W, MatrixIdentity());

    // 2-7. Superficies articuladas, toberas y tren de aterrizaje
    if (aircraft_idx_ == 1) {
        // F-22 Raptor: piezas ya posicionadas en coordenadas del avion; rotar alrededor de su pivote
        auto pivot_rot = [](const Matrix& rot, float px, float py, float pz) {
            return MatrixMultiply(MatrixMultiply(MatrixTranslate(-px, -py, -pz), rot),
                                  MatrixTranslate(px, py, pz));
        };
        const float stab_L_ang = static_cast<float>(pose.elevator * 0.48 - pose.aileron * 0.22);
        const float stab_R_ang = static_cast<float>(pose.elevator * 0.48 + pose.aileron * 0.22);
        draw_part(stab_L_, W, pivot_rot(MatrixRotateZ(stab_L_ang), -7.4f, 0.02f, -2.2f));
        draw_part(stab_R_, W, pivot_rot(MatrixRotateZ(stab_R_ang), -7.4f, 0.02f,  2.2f));

        const float rud = static_cast<float>(pose.rudder * 0.35);
        const Vector3 axL = Vector3Normalize(Vector3{0.0f, std::cos(28.0f * DEG2RAD), -std::sin(28.0f * DEG2RAD)});
        const Vector3 axR = Vector3Normalize(Vector3{0.0f, std::cos(28.0f * DEG2RAD),  std::sin(28.0f * DEG2RAD)});
        draw_part(vtail_L_, W, pivot_rot(MatrixRotate(axL, rud), -6.5f, 1.5f, -1.8f));
        draw_part(vtail_R_, W, pivot_rot(MatrixRotate(axR, rud), -6.5f, 1.5f,  1.8f));

        const float el_L = static_cast<float>(-pose.aileron * 0.42 - pose.flaps * 0.32);
        const float el_R = static_cast<float>( pose.aileron * 0.42 - pose.flaps * 0.32);
        draw_part(elevon_L_, W, pivot_rot(MatrixRotateZ(el_L), -4.5f, 0.03f, -3.5f));
        draw_part(elevon_R_, W, pivot_rot(MatrixRotateZ(el_R), -4.5f, 0.03f,  3.5f));
        draw_part(levcon_L_, W, MatrixIdentity());
        draw_part(levcon_R_, W, MatrixIdentity());

        // Toberas 2D F119 (empuje vectorial solo en cabeceo)
        const Matrix tvc2d = MatrixRotateZ(static_cast<float>(-pose.tvc_pitch));
        draw_part(nozzle_L_, W, pivot_rot(tvc2d, -8.3f, 0.02f, -0.92f));
        draw_part(nozzle_R_, W, pivot_rot(tvc2d, -8.3f, 0.02f,  0.92f));

        if (pose.gear > 0.04) {
            draw_part(gear_nose_, W, MatrixIdentity());
            draw_part(gear_main_L_, W, MatrixIdentity());
            draw_part(gear_main_R_, W, MatrixIdentity());
        }
    } else {
        // Su-57 Felon: piezas centradas en su origen local
        const float stab_L_ang = static_cast<float>(pose.elevator * 0.56 - pose.aileron * 0.24);
        const float stab_R_ang = static_cast<float>(pose.elevator * 0.56 + pose.aileron * 0.24);
        draw_part(stab_L_, W, MatrixMultiply(MatrixRotateZ(stab_L_ang), MatrixTranslate(-8.05f, 0.02f, -2.08f)));
        draw_part(stab_R_, W, MatrixMultiply(MatrixRotateZ(stab_R_ang), MatrixTranslate(-8.05f, 0.02f,  2.08f)));

        const float rud = static_cast<float>(pose.rudder * 0.52);
        const Vector3 axis_L = Vector3Normalize(Vector3{0.0f, std::cos(26.0f * DEG2RAD), -std::sin(26.0f * DEG2RAD)});
        const Vector3 axis_R = Vector3Normalize(Vector3{0.0f, std::cos(26.0f * DEG2RAD),  std::sin(26.0f * DEG2RAD)});
        draw_part(vtail_L_, W, MatrixMultiply(MatrixRotate(axis_L, rud), MatrixTranslate(-7.45f, 0.44f, -2.08f)));
        draw_part(vtail_R_, W, MatrixMultiply(MatrixRotate(axis_R, rud), MatrixTranslate(-7.45f, 0.44f,  2.08f)));

        const float el_L = static_cast<float>(-pose.aileron * 0.48 - pose.flaps * 0.36);
        const float el_R = static_cast<float>( pose.aileron * 0.48 - pose.flaps * 0.36);
        draw_part(elevon_L_, W, MatrixMultiply(MatrixRotateZ(el_L), MatrixTranslate(-5.55f, 0.14f, -4.35f)));
        draw_part(elevon_R_, W, MatrixMultiply(MatrixRotateZ(el_R), MatrixTranslate(-5.55f, 0.14f,  4.35f)));

        const float lev = static_cast<float>(std::clamp(pose.alpha * 0.65, -0.15, 0.38));
        draw_part(levcon_L_, W, MatrixMultiply(MatrixRotateZ(-lev), MatrixTranslate(3.45f, 0.10f, -1.65f)));
        draw_part(levcon_R_, W, MatrixMultiply(MatrixRotateZ(-lev), MatrixTranslate(3.45f, 0.10f,  1.65f)));

        const Matrix tvc_rot = MatrixMultiply(
            MatrixRotateY(static_cast<float>(-pose.tvc_yaw)),
            MatrixRotateZ(static_cast<float>(-pose.tvc_pitch))
        );
        draw_part(nozzle_L_, W, MatrixMultiply(tvc_rot, MatrixTranslate(-10.25f, -0.08f, -1.32f)));
        draw_part(nozzle_R_, W, MatrixMultiply(tvc_rot, MatrixTranslate(-10.25f, -0.08f,  1.32f)));

        if (pose.gear > 0.04) {
            const float retract = static_cast<float>(1.0 - std::clamp(pose.gear, 0.0, 1.0));
            const Matrix ng_rot = MatrixMultiply(
                MatrixRotateY(static_cast<float>(-pose.steer)),
                MatrixRotateZ(retract * 1.45f)
            );
            draw_part(gear_nose_, W, MatrixMultiply(ng_rot, MatrixTranslate(4.60f, -0.55f, 0.0f)));
            draw_part(gear_main_L_, W, MatrixMultiply(MatrixRotateX( retract * 1.45f), MatrixTranslate(-1.40f, -0.62f, -1.55f)));
            draw_part(gear_main_R_, W, MatrixMultiply(MatrixRotateX(-retract * 1.45f), MatrixTranslate(-1.40f, -0.62f,  1.55f)));
        }
    }

    // 8. Cupula translucida con recubrimiento dorado ITO (pasada alfa)
    rlDrawRenderBatchActive();
    set_lighting_uniforms(cam, tod, fog_start, fog_end, 1, static_cast<float>(pose.tint), 0.0f, ao, ibl);
    BeginBlendMode(BLEND_ALPHA);
    rlDisableDepthMask();
    draw_part(canopy_glass_, W, MatrixIdentity());
    rlDrawRenderBatchActive();
    rlEnableDepthMask();
    EndBlendMode();

    // 9. Plumas de postcombustion con anillos de Mach
    draw_afterburners(pose, cam, W);

    // 10. Cono de condensacion transonico (Prandtl-Glauert entre Mach 0.92 y 1.07)
    if (pose.flight_fx && pose.mach > 0.92 && pose.mach < 1.07 && pose.altitude < 9500.0) {
        const double dm = (pose.mach - 0.995) / 0.052;
        const double hum = std::clamp(1.0 - pose.altitude / 9500.0, 0.0, 1.0);
        const float k = static_cast<float>(std::exp(-dm * dm) * hum);
        if (k > 0.04f) {
            const float pulse = 0.94f + 0.06f * std::sin(static_cast<float>(pose.time * 41.0));
            rlDrawRenderBatchActive();
            BeginBlendMode(BLEND_ALPHA);
            rlDisableDepthMask();
            rlDisableBackfaceCulling();

            const Matrix cone_xf = MatrixMultiply(
                MatrixMultiply(
                    MatrixMultiply(MatrixScale(11.5f * k * pulse, 5.2f * pulse, 11.5f * k * pulse),
                                   MatrixRotateZ(static_cast<float>(-M_PI * 0.5))),
                    MatrixTranslate(-2.4f, 0.1f, 0.0f)),
                W);
            mach_cone_.materials[0].maps[MATERIAL_MAP_DIFFUSE].color = Color{
                238, 244, 255, static_cast<unsigned char>(std::min(145.0f, 130.0f * k))
            };
            DrawMesh(mach_cone_.meshes[0], mach_cone_.materials[0], cone_xf);

            rlDrawRenderBatchActive();
            rlEnableBackfaceCulling();
            rlEnableDepthMask();
            EndBlendMode();
        }
    }
}

void Su57Model::set_exterior_materials(Shader s) {
    auto set = [s](Model& m) {
        for (int i = 0; i < m.materialCount; ++i) m.materials[i].shader = s;
    };
    set(airframe_);
    set(canopy_glass_);
    set(stab_L_); set(stab_R_);
    set(vtail_L_); set(vtail_R_);
    set(elevon_L_); set(elevon_R_);
    set(levcon_L_); set(levcon_R_);
    set(nozzle_L_); set(nozzle_R_);
    set(gear_nose_); set(gear_main_L_); set(gear_main_R_);
}

void Su57Model::draw_shadow(const Su57Pose& pose, const Camera3D& cam,
                            const TimeOfDay& tod, double ground_y) {
    if (!loaded_ || shadow_shader_.id == 0) return;
    // El mundo del modelo esta en coordenadas de raylib (Y arriba), no en NED.
    const Vector3 L = to_rl(tod.sun_dir());
    // Con el sol casi en el horizonte la proyeccion se va al infinito.
    if (L.y < 0.08f) return;

    const float fx = L.x / L.y;
    const float fz = L.z / L.y;
    const float gy = static_cast<float>(ground_y);

    // Plano y = gy:  x' = x - fx*(y-gy),  z' = z - fz*(y-gy)
    Matrix F = MatrixIdentity();
    F.m4 = -fx;
    F.m5 = 0.0f;
    F.m6 = -fz;
    F.m12 = fx * gy;
    F.m13 = gy;
    F.m14 = fz * gy;

    shadow_proj_ = F;
    shadow_pass_ = true;
    set_exterior_materials(shadow_shader_);

    Su57Pose p = pose;
    p.afterburner = 0.0;   // sin plumas ni cono de vapor en la sombra
    p.throttle = 0.0;
    p.flight_fx = false;

    rlDisableDepthMask();
    BeginBlendMode(BLEND_ALPHA);
    draw_exterior(p, cam, tod, 0.0f, 0.0f);
    EndBlendMode();
    rlEnableDepthMask();

    set_exterior_materials(shader_);
    shadow_pass_ = false;
}

void Su57Model::update_mfds(const Su57Pose& pose) const {
    if (!loaded_ || cockpit_mfds_.meshCount <= 0) return;
    if (!mfd_rt_ready_) {
        mfd_rt_ = LoadRenderTexture(1536, 512);
        SetTextureFilter(mfd_rt_.texture, TEXTURE_FILTER_BILINEAR);
        mfd_rt_ready_ = true;
        // Enlazar la textura viva a los 3 displays de cabina (difuso + emisivo)
        for (int i = 0; i < cockpit_mfds_.materialCount; ++i) {
            cockpit_mfds_.materials[i].maps[MATERIAL_MAP_DIFFUSE].texture = mfd_rt_.texture;
            cockpit_mfds_.materials[i].maps[MATERIAL_MAP_METALNESS].texture = mfd_rt_.texture;
        }
    }

    const Color bg   = Color{6, 16, 15, 255};
    const Color phos = Color{42, 238, 162, 255};
    const Color dim  = Color{22, 110, 82, 255};
    const Color amb  = Color{245, 175, 40, 255};
    const Color red  = Color{245, 55, 45, 255};

    BeginTextureMode(mfd_rt_);
    ClearBackground(bg);
    rlPushMatrix();
    rlScalef(2.0f, 2.0f, 1.0f);

    // === MFD IZQUIERDO (0..256): PFD / Horizonte artificial vivo ===
    {
        const float cx = 128.0f, cy = 128.0f;
        const float cr = std::cos(static_cast<float>(pose.roll_rad));
        const float sr = std::sin(static_cast<float>(pose.roll_rad));
        const float po = static_cast<float>(std::clamp(pose.pitch_rad * 150.0, -90.0, 90.0));
        // Cielo azul oscuro y tierra ocre rotados por alabeo/cabeceo
        BeginScissorMode(12, 12, 488, 488);
        DrawRectangle(6, 6, 244, 244, Color{10, 32, 52, 255});
        const Vector2 h1{cx - cr * 200.0f - sr * po, cy + sr * 200.0f + cr * po};
        const Vector2 h2{cx + cr * 200.0f - sr * po, cy - sr * 200.0f + cr * po};
        const Vector2 g1{h1.x - sr * 260.0f, h1.y + cr * 260.0f};
        const Vector2 g2{h2.x - sr * 260.0f, h2.y + cr * 260.0f};
        DrawTriangle(h1, g1, g2, Color{42, 30, 18, 255});
        DrawTriangle(h1, g2, h2, Color{42, 30, 18, 255});
        DrawLineEx(h1, h2, 2.8f, phos);
        for (int k = -3; k <= 3; ++k) {
            if (k == 0) continue;
            const float off = po + k * 26.0f;
            const float hw = (k % 2 == 0) ? 42.0f : 24.0f;
            const Vector2 a{cx - cr * hw - sr * off, cy + sr * hw + cr * off};
            const Vector2 b{cx + cr * hw - sr * off, cy - sr * hw + cr * off};
            DrawLineEx(a, b, 1.8f, k > 0 ? dim : phos);
        }
        EndScissorMode();
        // Simbolo de avion fijo al centro
        DrawLineEx({cx - 28, cy}, {cx - 9, cy}, 3.0f, amb);
        DrawLineEx({cx + 9, cy}, {cx + 28, cy}, 3.0f, amb);
        DrawLineEx({cx, cy - 8}, {cx, cy - 14}, 2.0f, amb);
        DrawCircleLines(static_cast<int>(cx), static_cast<int>(cy), 5.0f, amb);
        // Lecturas numericas vivas
        DrawRectangle(10, 14, 76, 28, Color{4, 12, 11, 225});
        DrawRectangleLines(10, 14, 76, 28, dim);
        DrawText(TextFormat("%.0f", pose.cas_kmh), 16, 19, 18, phos);
        DrawRectangle(170, 14, 76, 28, Color{4, 12, 11, 225});
        DrawRectangleLines(170, 14, 76, 28, dim);
        DrawText(TextFormat("%.0f", pose.altitude), 176, 19, 18, phos);
        DrawRectangle(10, 214, 236, 30, Color{4, 12, 11, 220});
        DrawText(TextFormat("M %.2f", pose.mach), 16, 221, 16, pose.mach > 1.0 ? amb : phos);
        DrawText(TextFormat("AoA %+.0f", pose.alpha * 57.2958), 90, 221, 15,
                 std::fabs(pose.alpha * 57.3) > 20.0 ? amb : dim);
        DrawText(TextFormat("G%+.1f", pose.nz), 182, 221, 16, std::fabs(pose.nz) > 7.0 ? red : phos);
        DrawRectangleLines(6, 6, 244, 244, phos);
    }

    // === MFD CENTRAL (256..512): Radar tactico N036 BYELKA en vivo ===
    {
        const float cx = 384.0f, cy = 152.0f;
        const float R = 96.0f;
        DrawCircle(static_cast<int>(cx), static_cast<int>(cy), R, Color{4, 16, 14, 255});
        for (float frac : {0.33f, 0.66f, 1.0f})
            DrawCircleLines(static_cast<int>(cx), static_cast<int>(cy), R * frac, dim);
        DrawLine(static_cast<int>(cx - R), static_cast<int>(cy), static_cast<int>(cx + R), static_cast<int>(cy), dim);
        DrawLine(static_cast<int>(cx), static_cast<int>(cy - R), static_cast<int>(cx), static_cast<int>(cy + R), dim);
        // Barrido giratorio en vivo
        const float sw = static_cast<float>(std::fmod(pose.time * 1.8, 6.28318));
        DrawLineEx({cx, cy}, {cx + std::sin(sw) * R, cy - std::cos(sw) * R}, 2.2f, phos);
        // Contactos tacticos reales en vivo!
        for (int i = 0; i < pose.blip_count && i < 24; ++i) {
            const auto& b = pose.blips[i];
            const float bx = cx + b.x * R;
            const float by = cy - b.y * R;
            if ((bx - cx) * (bx - cx) + (by - cy) * (by - cy) > R * R) continue;
            if (b.kind == 0) { // Bandido
                DrawRectangle(static_cast<int>(bx - 4), static_cast<int>(by - 4), 8, 8, red);
            } else if (b.kind == 1) { // Ala aliada
                DrawCircle(static_cast<int>(bx), static_cast<int>(by), 4.0f, Color{65, 220, 255, 255});
            } else if (b.kind == 2) { // SAM + anillo de peligro
                DrawCircleLines(static_cast<int>(bx), static_cast<int>(by), 14.0f, Color{255, 110, 40, 140});
                DrawTriangle({bx, by - 5}, {bx - 4.5f, by + 4}, {bx + 4.5f, by + 4}, amb);
            } else if (b.kind == 3) { // Barco / Convoy
                DrawRectangleLines(static_cast<int>(bx - 4), static_cast<int>(by - 4), 8, 8, amb);
            } else if (b.kind == 4) { // Pista / Portaaviones
                DrawRectangle(static_cast<int>(bx - 5), static_cast<int>(by - 2), 10, 4, phos);
            } else if (b.kind == 5) { // Misil entrante
                DrawCircle(static_cast<int>(bx), static_cast<int>(by), 5.0f, red);
            }
        }
        // Avion propio al centro
        DrawTriangle({cx, cy - 6}, {cx - 5, cy + 5}, {cx + 5, cy + 5}, phos);
        DrawText(TextFormat("HDG %03.0f", pose.heading_deg), 268, 12, 17, phos);
        DrawText(TextFormat("%.0f KM", pose.radar_range_km), 432, 12, 16, amb);
        DrawText(pose.locked ? "STT LOCK" : "N036 BYELKA", 268, 34, 13, pose.locked ? red : dim);
        DrawRectangleLines(262, 6, 244, 244, pose.rwr_launch ? red : phos);
    }

    // === MFD DERECHO (512..768): Motores AL-41F1, Combustible, Casco y Armas ===
    {
        DrawText("SISTEMAS SU-57", 528, 12, 16, phos);
        const int rpm_h = static_cast<int>(std::clamp(pose.throttle, 0.0, 1.0) * 96.0);
        const bool ab_on = pose.afterburner > 0.08;
        const Color eng_c = ab_on ? red : phos;
        // Barras motor izquierdo y derecho
        DrawRectangleLines(532, 42, 32, 100, dim);
        DrawRectangle(534, 140 - rpm_h, 28, rpm_h, eng_c);
        DrawRectangleLines(574, 42, 32, 100, dim);
        DrawRectangle(576, 140 - rpm_h, 28, rpm_h, eng_c);
        DrawText("AL-41F1", 534, 146, 13, dim);
        if (ab_on) {
            DrawRectangle(622, 42, 126, 28, Color{130, 22, 18, 255});
            DrawText("POSTCOMB AB", 630, 48, 15, amb);
        } else {
            DrawText(TextFormat("THR %3.0f%%", pose.throttle * 100.0), 624, 46, 17, phos);
        }
        DrawText(TextFormat("COMB %3.0f%%", pose.fuel_frac * 100.0), 624, 78, 16,
                 pose.fuel_frac < 0.2 ? red : phos);
        DrawText(TextFormat("R-77  [%d]", pose.missiles_left), 624, 104, 16, phos);
        DrawText(TextFormat("GUN  %03d", pose.gun_rounds), 624, 128, 16, phos);
        DrawText(TextFormat("FLR  %02d", pose.flares_left), 624, 152, 16, amb);
        // Barra de integridad del casco
        const Color hc = pose.hull_frac > 0.6 ? phos : (pose.hull_frac > 0.3 ? amb : red);
        DrawText(TextFormat("CASCO %.0f%%", pose.hull_frac * 100.0), 532, 178, 15, hc);
        DrawRectangleLines(624, 180, 124, 12, dim);
        DrawRectangle(626, 182, static_cast<int>(120 * std::clamp(pose.hull_frac, 0.0, 1.0)), 8, hc);
        // Estado RWR y tren
        DrawText(pose.gear > 0.5 ? "TREN: ABAJO" : "TREN: ARRIBA", 532, 206, 16,
                 pose.gear > 0.5 ? amb : phos);
        if (pose.rwr_launch) {
            DrawRectangle(650, 202, 100, 24, Color{150, 20, 20, 255});
            DrawText("MISIL!", 668, 206, 16, WHITE);
        } else if (pose.rwr_track) {
            DrawText("RWR TRK", 662, 206, 16, amb);
        }
        DrawRectangleLines(518, 6, 244, 244, phos);
    }

    rlPopMatrix();
    EndTextureMode();
}

void Su57Model::draw_cockpit(const Su57Pose& pose, const FlightCamera& cam,
                             const TimeOfDay& tod) const {
    if (!loaded_ || cockpit_.meshCount <= 0) return;

    // Vaciamos el lote del mundo y limpiamos SOLO el z-buffer para dibujar la
    // cabina a 0.04..12 m sin perder la precision de profundidad de 40 km.
    rlDrawRenderBatchActive();
    glClear(kGLDepthBufferBit);

    const double aspect = static_cast<double>(GetScreenWidth())
                          / std::max(GetScreenHeight(), 1);
    rlSetMatrixProjection(MatrixPerspective(cam.cam.fovy * DEG2RAD, aspect, 0.04, 15.0));

    const Matrix W = aircraft_world_matrix(pose.pos_ned, pose.quat);
    const float ao  = pose.ambient_occlusion ? 1.0f : 0.0f;
    const float ibl = pose.ibl_reflections   ? 1.0f : 0.0f;
    set_lighting_uniforms(cam.cam, tod, 10000.0f, 20000.0f, 2, static_cast<float>(pose.tint), 0.0f, ao, ibl);

    // Estructura estatica biselada + 3 pantallas MFD vivas + arco + asiento K-36D-5
    draw_part(cockpit_, W, MatrixIdentity());
    draw_part(cockpit_mfds_, W, MatrixIdentity());

    // Palanca HOTAS animada con cabeceo/alabeo (pivote (5.92, 0.16, 0.0))
    const Matrix stick_rot = MatrixMultiply(
        MatrixRotateX(static_cast<float>(pose.stick_roll * 0.24)),
        MatrixRotateZ(static_cast<float>(-pose.stick_pitch * 0.26))
    );
    draw_part(cockpit_stick_, W, MatrixMultiply(stick_rot, MatrixTranslate(5.92f, 0.16f, 0.0f)));

    // Doble palanca de gases en consola izquierda (pivote (5.68, 0.26, -0.39))
    const float thr_ang = static_cast<float>((pose.throttle - 0.5) * -0.58);
    draw_part(cockpit_throttle_, W, MatrixMultiply(MatrixRotateZ(thr_ang), MatrixTranslate(5.68f, 0.26f, -0.39f)));

    // Cristal combinador del HUD translucido
    rlDrawRenderBatchActive();
    set_lighting_uniforms(cam.cam, tod, 10000.0f, 20000.0f, 3, static_cast<float>(pose.tint));
    BeginBlendMode(BLEND_ALPHA);
    rlDisableDepthMask();
    draw_part(cockpit_hud_glass_, W, MatrixIdentity());
    rlDrawRenderBatchActive();
    rlEnableDepthMask();
    EndBlendMode();

    // Restaurar proyeccion de mundo por si se dibuja algo mas despues
    rlSetMatrixProjection(MatrixPerspective(cam.cam.fovy * DEG2RAD, aspect,
                                            FlightCamera::NEAR_PLANE, cam.far_plane));
}

}  // namespace su57
