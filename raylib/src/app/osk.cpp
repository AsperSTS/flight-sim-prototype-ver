#include "app/osk.hpp"

#include <algorithm>
#include <cctype>

#include "app/uinput.hpp"
#include "view/theme.hpp"
#include "view/ui.hpp"

namespace su57 {

std::size_t Osk::max_len() const {
    switch (kind_) {
    case Kind::NAME: return 12;
    case Kind::IP:   return 15;
    case Kind::PORT: return 5;
    }
    return 12;
}

bool Osk::allowed(int ch) const {
    switch (kind_) {
    case Kind::NAME:
        return (ch >= 'a' && ch <= 'z') || (ch >= 'A' && ch <= 'Z')
            || (ch >= '0' && ch <= '9') || ch == '-' || ch == '_';
    case Kind::IP:   return (ch >= '0' && ch <= '9') || ch == '.';
    case Kind::PORT: return ch >= '0' && ch <= '9';
    }
    return false;
}

void Osk::build() {
    rows_.clear();
    auto letters = [](const char* s) {
        std::vector<Key> r;
        for (const char* p = s; *p; ++p) r.push_back(Key{std::string(1, *p), 0});
        return r;
    };
    if (kind_ == Kind::NAME) {
        rows_.push_back(letters("1234567890"));
        rows_.push_back(letters("QWERTYUIOP"));
        rows_.push_back(letters("ASDFGHJKL-"));
        rows_.push_back(letters("ZXCVBNM_"));
    } else {
        rows_.push_back(letters("123"));
        rows_.push_back(letters("456"));
        rows_.push_back(letters("789"));
        rows_.push_back(kind_ == Kind::IP ? letters(".0") : letters("0"));
    }
    rows_.push_back({Key{"BORRAR", 1}, Key{"LIMPIAR", 4}, Key{"CANCELAR", 3},
                     Key{"LISTO", 2}});
}

void Osk::open(const char* title, const std::string& initial, Kind kind) {
    active_ = true;
    finished = false;
    accepted = false;
    kind_ = kind;
    title_ = title;
    text_ = initial;
    build();
    row_ = 1;
    col_ = 0;
    t_ = 0.0;
    // Que el ENTER/A que abrio el teclado no cuente como primera pulsacion.
    while (GetCharPressed() > 0) {}
}

void Osk::type_char(int ch) {
    if (!active_) return;
    if (!allowed(ch)) return;
    if (text_.size() >= max_len()) return;
    text_.push_back(kind_ == Kind::NAME ? static_cast<char>(std::toupper(ch))
                                        : static_cast<char>(ch));
}

void Osk::press(const Key& k) {
    switch (k.action) {
    case 0: type_char(k.label[0]); break;
    case 1: if (!text_.empty()) text_.pop_back(); break;
    case 4: text_.clear(); break;
    case 2: accepted = true; finished = true; active_ = false; break;
    case 3: accepted = false; finished = true; active_ = false; break;
    }
}

void Osk::clamp_cursor() {
    row_ = std::max(0, std::min(row_, static_cast<int>(rows_.size()) - 1));
    col_ = std::max(0, std::min(col_, static_cast<int>(rows_[row_].size()) - 1));
}

namespace {
float key_size(int w, int h) {
    return std::max(38.0f, std::min(64.0f, std::min(static_cast<float>(h) / 13.0f,
                                                    static_cast<float>(w) / 20.0f)));
}
}  // namespace

Rectangle Osk::panel_rect(int w, int h) const {
    const float ks = key_size(w, h);
    const float pw = ks * 11.0f + 40.0f;
    const float ph = ks * (static_cast<float>(rows_.size()) + 0.9f) + 150.0f;
    return Rectangle{(static_cast<float>(w) - pw) * 0.5f,
                     (static_cast<float>(h) - ph) * 0.5f, pw, ph};
}

Rectangle Osk::key_rect(int r, int c, int w, int h) const {
    const float ks = key_size(w, h);
    const Rectangle p = panel_rect(w, h);
    const auto& row = rows_[r];
    const bool special = (r == static_cast<int>(rows_.size()) - 1);
    const float gap = 6.0f;
    // La fila de acciones reparte el ancho; las de letras llevan teclas fijas.
    const float kw = special ? (p.width - 40.0f - gap * (row.size() - 1)) / row.size()
                             : ks;
    const float rw = kw * row.size() + gap * (row.size() - 1);
    const float x0 = p.x + (p.width - rw) * 0.5f;
    const float y0 = p.y + 112.0f;
    return Rectangle{x0 + static_cast<float>(c) * (kw + gap),
                     y0 + static_cast<float>(r) * (ks + gap), kw, ks};
}

void Osk::update(double dt) {
    if (!active_) return;
    t_ += dt;
    finished = false;
    const int w = GetScreenWidth(), h = GetScreenHeight();

    int ch = GetCharPressed();
    while (ch > 0) { type_char(ch); ch = GetCharPressed(); }
    if (uin::key(KEY_BACKSPACE) && !text_.empty()) text_.pop_back();
    if (IsKeyPressed(KEY_ENTER) || IsKeyPressed(KEY_KP_ENTER)) {
        accepted = true; finished = true; active_ = false; return;
    }
    if (IsKeyPressed(KEY_ESCAPE)) {
        accepted = false; finished = true; active_ = false; return;
    }

    const bool gp = IsGamepadAvailable(0);
    if (uin::pad_pressed(GAMEPAD_BUTTON_LEFT_FACE_UP)) --row_;
    if (uin::pad_pressed(GAMEPAD_BUTTON_LEFT_FACE_DOWN)) ++row_;
    if (uin::pad_pressed(GAMEPAD_BUTTON_LEFT_FACE_LEFT)) --col_;
    if (uin::pad_pressed(GAMEPAD_BUTTON_LEFT_FACE_RIGHT)) ++col_;
    // Las flechas del teclado solo mueven el cursor si no se esta escribiendo
    // con letras; aqui no estorban porque ninguna letra es una flecha.
    if (uin::key(KEY_UP)) --row_;
    if (uin::key(KEY_DOWN)) ++row_;
    if (uin::key(KEY_LEFT)) --col_;
    if (uin::key(KEY_RIGHT)) ++col_;
    const int last = static_cast<int>(rows_.size()) - 1;
    if (row_ < 0) row_ = last;
    if (row_ > last) row_ = 0;
    const int n = static_cast<int>(rows_[row_].size());
    if (col_ < 0) col_ = n - 1;
    if (col_ >= n) col_ = 0;
    clamp_cursor();

    if (gp) {
        if (IsGamepadButtonPressed(0, GAMEPAD_BUTTON_RIGHT_FACE_DOWN)) press(rows_[row_][col_]);
        if (IsGamepadButtonPressed(0, GAMEPAD_BUTTON_RIGHT_FACE_LEFT) && !text_.empty()) text_.pop_back();
        if (IsGamepadButtonPressed(0, GAMEPAD_BUTTON_RIGHT_FACE_UP)
            || IsGamepadButtonPressed(0, GAMEPAD_BUTTON_MIDDLE_RIGHT)) {
            accepted = true; finished = true; active_ = false; return;
        }
        if (IsGamepadButtonPressed(0, GAMEPAD_BUTTON_RIGHT_FACE_RIGHT)) {
            accepted = false; finished = true; active_ = false; return;
        }
    }

    // Raton: pasar por encima mueve el cursor; clic pulsa.
    const Vector2 m = GetMousePosition();
    for (int r = 0; r < static_cast<int>(rows_.size()); ++r)
        for (int c = 0; c < static_cast<int>(rows_[r].size()); ++c) {
            if (!active_) return;
            const Rectangle kr = key_rect(r, c, w, h);
            if (!CheckCollisionPointRec(m, kr)) continue;
            if (uin::mouse_moved()) { row_ = r; col_ = c; }
            if (IsMouseButtonPressed(MOUSE_BUTTON_LEFT)) {
                row_ = r; col_ = c;
                press(rows_[r][c]);
            }
        }
}

void Osk::draw(int w, int h) const {
    if (!active_) return;
    DrawRectangle(0, 0, w, h, theme::with_alpha(theme::VOID_, 200));
    const Rectangle p = panel_rect(w, h);
    ui::glass(p, 0.96f, 6.0f);
    ui::brackets(p, 16.0f, theme::AMBER);
    ui::text_center(p.x + p.width * 0.5f, p.y + 18.0f, title_.c_str(), 17.0f,
                    theme::BONE, 2.0f, ui::Weight::SemiBold);

    const Rectangle fr{p.x + 20.0f, p.y + 50.0f, p.width - 40.0f, 46.0f};
    DrawRectangleRec(fr, theme::with_alpha(theme::VOID_, 220));
    ui::outline(fr, theme::PHOS, 3.0f, 2.0f);
    const bool blink = (static_cast<int>(t_ * 2.5) % 2) == 0;
    const std::string shown = text_ + (blink ? "_" : " ");
    ui::text_vmid(fr.x + 14.0f, fr.y + fr.height * 0.5f, shown.c_str(), 22.0f,
                  theme::BONE, 1.6f, ui::Weight::Medium);

    for (int r = 0; r < static_cast<int>(rows_.size()); ++r)
        for (int c = 0; c < static_cast<int>(rows_[r].size()); ++c) {
            const Rectangle kr = key_rect(r, c, w, h);
            const bool sel = (r == row_ && c == col_);
            const Key& k = rows_[r][c];
            const bool accion = (k.action != 0);
            ui::glass(kr, sel ? 0.92f : 0.55f, 4.0f);
            if (sel) ui::outline(kr, theme::AMBER, 4.0f, 2.0f);
            const Color tc = sel ? theme::AMBER
                           : (k.action == 2 ? theme::PHOS : (accion ? theme::STEEL : theme::BONE));
            ui::text_vmid(kr.x + (kr.width - ui::width(k.label.c_str(), accion ? 11.0f : 18.0f, 1.0f)) * 0.5f,
                          kr.y + kr.height * 0.5f, k.label.c_str(), accion ? 11.0f : 18.0f,
                          tc, 1.0f, ui::Weight::SemiBold);
        }

    const bool gp = IsGamepadAvailable(0);
    const std::vector<ui::Hint> hs = gp
        ? std::vector<ui::Hint>{{{"DPAD"}, "MOVER"}, {{"A"}, "TECLA"}, {{"X"}, "BORRAR"},
                                {{"Y"}, "LISTO"}, {{"B"}, "CANCELAR"}}
        : std::vector<ui::Hint>{{{"ENTER"}, "LISTO"}, {{"ESC"}, "CANCELAR"}};
    ui::hint_bar_center(p.x + p.width * 0.5f, p.y + p.height - 28.0f, hs, gp);
}

}  // namespace su57
