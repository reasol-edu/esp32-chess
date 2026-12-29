// Animales dibujados a mano en un solo objeto: triángulos, círculos y arcos sobre una cuadrícula de 100 x 100.
#include "ui_avatar.h"
#include <math.h>

namespace {
struct Pen {
    lv_layer_t *l;
    int x, y, s;
    int px(float v) const { return (int)lroundf(v * s / 100); }

    // Óvalo centrado en (cx, cy); con r >= 0, rectángulo de esquinas redondeadas
    void oval(float cx, float cy, float w, float h, uint32_t c, lv_opa_t opa = LV_OPA_COVER, float r = -1) const {
        lv_draw_rect_dsc_t d;
        lv_draw_rect_dsc_init(&d);
        d.bg_color = lv_color_hex(c); d.bg_opa = opa; d.radius = r < 0 ? LV_RADIUS_CIRCLE : px(r);
        const int x0 = x + px(cx - w / 2), y0 = y + px(cy - h / 2);
        const lv_area_t a = {x0, y0, x0 + LV_MAX(px(w), 1) - 1, y0 + LV_MAX(px(h), 1) - 1};
        lv_draw_rect(l, &d, &a);
    }
    void tri(float x0, float y0, float x1, float y1, float x2, float y2, uint32_t c) const {
        lv_draw_triangle_dsc_t d;
        lv_draw_triangle_dsc_init(&d);
        const float p[6] = {x0, y0, x1, y1, x2, y2};
        for (int i = 0; i < 3; i++) { d.p[i].x = x + px(p[i * 2]); d.p[i].y = y + px(p[i * 2 + 1]); }
        d.color = lv_color_hex(c);
        lv_draw_triangle(l, &d);
    }
    void line(float x0, float y0, float x1, float y1, float w, uint32_t c) const {
        lv_draw_line_dsc_t d;
        lv_draw_line_dsc_init(&d);
        d.p1.x = x + px(x0); d.p1.y = y + px(y0); d.p2.x = x + px(x1); d.p2.y = y + px(y1);
        d.width = LV_MAX(px(w), 2); d.color = lv_color_hex(c); d.round_start = d.round_end = 1;
        lv_draw_line(l, &d);
    }
    // Ángulos en grados desde las 3, en el sentido del reloj
    void arc(float cx, float cy, float r, int from, int to, float w, uint32_t c, bool round = true) const {
        lv_draw_arc_dsc_t d;
        lv_draw_arc_dsc_init(&d);
        d.center.x = x + px(cx); d.center.y = y + px(cy); d.radius = (uint16_t)px(r); d.width = LV_MAX(px(w), 2);
        d.start_angle = from; d.end_angle = to; d.color = lv_color_hex(c); d.rounded = round;
        lv_draw_arc(l, &d);
    }
};

constexpr uint32_t INK = 0x1B1B2F, WHITE = 0xFFFFFF, BEAK = 0xFFA21F, TONGUE = 0xB3431F, CHEEK = 0xFF8FA3, MOUTH = 0x7A2430, LIP = 0x3B1F1F;

// Dos ojos simétricos: contentos, cerrados; pensando, miran arriba; tristes, abajo y con cejas; sorprendidos, más abiertos.
void eyes(const Pen &p, Mood m, float dx, float cy, float d, uint32_t ring) {
    for (int k = -1; k <= 1; k += 2) {
        const float cx = 50 + k * dx;
        if (ring) p.oval(cx, cy, d, d, ring);
        if (m == Mood::Happy) { p.arc(cx, cy + d * 0.24f, d * 0.36f, 205, 335, 4.5f, INK); continue; }
        const bool wow = m == Mood::Surprised;
        const float w = (ring ? d * 0.78f : d) * (wow ? 1.15f : 1), pd = w * (wow ? 0.42f : 0.6f);
        p.oval(cx, cy, w, w, WHITE);
        const float px = m == Mood::Thinking ? cx + d * 0.11f : cx;
        const float py = m == Mood::Thinking ? cy - d * 0.12f : (m == Mood::Sad ? cy + d * 0.12f : cy);
        p.oval(px, py, pd, pd, INK);
        p.oval(px + pd * 0.2f, py - pd * 0.2f, pd * 0.34f, pd * 0.34f, WHITE);
        if (m == Mood::Sad) p.line(cx - k * d * 0.3f, cy - d * 0.72f, cx + k * d * 0.38f, cy - d * 0.5f, 4, INK);
    }
}
void cheeks(const Pen &p, float dx, float cy) { p.oval(50 - dx, cy, 13, 8, CHEEK, LV_OPA_70); p.oval(50 + dx, cy, 13, 8, CHEEK, LV_OPA_70); }
void beak(const Pen &p, Mood m, float cy, float w, float h) {
    if (m == Mood::Happy || m == Mood::Surprised) {
        p.tri(50 - w * 0.8f, cy + h * 0.3f, 50 + w * 0.8f, cy + h * 0.3f, 50, cy + h * 1.45f, TONGUE);
        p.tri(50 - w, cy + h * 0.35f, 50, cy - h * 0.25f, 50 + w, cy + h * 0.35f, BEAK);
        p.tri(50 - w, cy + h * 0.35f, 50 + w, cy + h * 0.35f, 50, cy + h * 0.8f, BEAK);
    } else p.tri(50 - w, cy, 50 + w, cy, 50, cy + h, BEAK);
}
void smile(const Pen &p, Mood m, float cy, float r) {
    switch (m) {
        case Mood::Happy:
            p.arc(50, cy, r, 0, 180, r, MOUTH, false);
            p.oval(50, cy + r * 0.62f, r * 0.9f, r * 0.55f, 0xFF7A8A);
            break;
        case Mood::Surprised: p.oval(50, cy + r * 0.6f, r * 0.95f, r * 1.1f, MOUTH); break;
        case Mood::Thinking: p.line(50 - r * 0.3f, cy + r * 0.75f, 50 + r * 0.6f, cy + r * 0.55f, 3.5f, LIP); break;
        case Mood::Sad: p.arc(50, cy + r * 1.35f, r * 0.8f, 215, 325, 3.5f, LIP); break;
        default: p.arc(50, cy, r, 25, 155, 3.5f, LIP);
    }
}

void draw(const Pen &p, int level, Mood m) {
    switch (level) {
        case 0:                                                     // pollito: cresta de plumas y pico
            p.tri(40, 20, 34, 3, 50, 14, 0xE8B72E); p.tri(60, 20, 66, 3, 50, 14, 0xE8B72E); p.tri(42, 20, 50, 0, 58, 20, 0xFFD54A);
            p.tri(10, 50, 0, 66, 16, 72, 0xE8B72E); p.tri(90, 50, 100, 66, 84, 72, 0xE8B72E);
            p.oval(50, 55, 86, 80, 0xFFD54A);
            eyes(p, m, 18, 48, 22, 0);
            cheeks(p, 31, 64);
            beak(p, m, 59, 9, 13);
            break;
        case 1:                                                     // tortuga: asoma del caparazón
            p.oval(50, 52, 98, 92, 0x8A6A3F); p.oval(50, 52, 88, 82, 0xB08A52);
            p.tri(50, 6, 40, 16, 60, 16, 0x8A6A3F); p.tri(12, 22, 22, 32, 14, 40, 0x8A6A3F); p.tri(88, 22, 78, 32, 86, 40, 0x8A6A3F);
            p.oval(50, 60, 76, 70, 0x7BC96F);
            p.oval(38, 33, 9, 6, 0x5FAF55); p.oval(62, 33, 9, 6, 0x5FAF55); p.oval(50, 30, 10, 6, 0x5FAF55);
            eyes(p, m, 17, 52, 22, 0);
            p.oval(46, 66, 3, 3, 0x4A8F42); p.oval(54, 66, 3, 3, 0x4A8F42);
            cheeks(p, 27, 68);
            smile(p, m, 71, 10);
            break;
        case 2:                                                     // conejo: orejas más largas, hocico y dientes
            for (int k = -1; k <= 1; k += 2) { p.oval(50 + k * 19, 24, 20, 50, 0xF1E7DC); p.oval(50 + k * 19, 25, 10, 36, 0xF4A6B8); }
            p.oval(50, 63, 82, 72, 0xF1E7DC);
            eyes(p, m, 18, 56, 21, 0);
            cheeks(p, 30, 71);
            if (m == Mood::Happy || m == Mood::Surprised) p.oval(50, 85, m == Mood::Happy ? 15 : 13, 16, MOUTH);
            p.oval(50, 85, 11, 11, WHITE, LV_OPA_COVER, 2); p.oval(50, 85, 1.5f, 11, 0xD8CCC0);
            p.oval(43, 76, 17, 13, WHITE); p.oval(57, 76, 17, 13, WHITE);
            p.tri(44, 67, 56, 67, 50, 74, 0xEE7F98);
            break;
        case 3:                                                     // zorro: orejas en punta y hocico blanco
            p.tri(10, 44, 10, 3, 44, 22, 0xD9731A); p.tri(90, 44, 90, 3, 56, 22, 0xD9731A);
            p.tri(16, 32, 15, 12, 33, 22, 0x4A2A1A); p.tri(84, 32, 85, 12, 67, 22, 0x4A2A1A);
            p.oval(50, 54, 86, 74, 0xF28C28);
            p.oval(26, 69, 34, 30, WHITE); p.oval(74, 69, 34, 30, WHITE); p.oval(50, 76, 40, 30, WHITE);
            eyes(p, m, 19, 48, 21, 0);
            cheeks(p, 31, 67);
            smile(p, m, 76, 9);
            p.oval(50, 68, 15, 11, 0x2B2B2B); p.oval(47, 66, 4, 3, WHITE, LV_OPA_60);
            break;
        case 5:                                                     // dragón: cuernos en punta, cresta y colmillos
            p.tri(18, 34, 12, 2, 36, 20, 0xFFF1C1); p.tri(82, 34, 88, 2, 64, 20, 0xFFF1C1);
            p.tri(40, 20, 50, 2, 60, 20, 0xFF8A3D);
            p.tri(10, 46, 0, 56, 12, 66, 0xFF8A3D); p.tri(90, 46, 100, 56, 88, 66, 0xFF8A3D);
            p.oval(50, 55, 86, 80, 0x8E6CD8);
            p.oval(50, 76, 56, 32, 0xB79CF0);
            eyes(p, m, 19, 45, 23, 0);
            cheeks(p, 34, 62);
            p.oval(41, 68, 5, 4, 0x5E3FA8); p.oval(59, 68, 5, 4, 0x5E3FA8);
            smile(p, m, 74, 11);
            p.tri(39, 79, 45, 81, 41, 86, WHITE); p.tri(61, 79, 55, 81, 59, 86, WHITE);
            break;
        default:                                                    // búho
            p.tri(12, 44, 10, 3, 46, 20, 0x7A5C4A); p.tri(88, 44, 90, 3, 54, 20, 0x7A5C4A);
            p.tri(17, 32, 15, 11, 34, 21, 0xD7C2A8); p.tri(83, 32, 85, 11, 66, 21, 0xD7C2A8);
            p.oval(50, 55, 86, 80, 0x9C7A66);
            p.oval(33, 49, 38, 38, 0xD7C2A8); p.oval(67, 49, 38, 38, 0xD7C2A8);
            eyes(p, m, 17, 49, 29, 0xF5B800);
            cheeks(p, 29, 71);
            beak(p, m, 60, 7, 14);
    }
}

void draw_cb(lv_event_t *e) {
    lv_obj_t *o = (lv_obj_t *)lv_event_get_current_target(e);
    const int id = (int)(intptr_t)lv_obj_get_user_data(o);
    lv_area_t a;
    lv_obj_get_coords(o, &a);
    draw({lv_event_get_layer(e), (int)a.x1, (int)a.y1, (int)lv_area_get_width(&a)}, id / 8, (Mood)(id % 8));
}
}  // namespace

Avatar avatar_create(lv_obj_t *parent, int level, int size) {
    Avatar a{};
    a.root = lv_obj_create(parent);
    lv_obj_remove_style_all(a.root);
    lv_obj_set_size(a.root, size, size);
    lv_obj_remove_flag(a.root, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_remove_flag(a.root, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_user_data(a.root, (void *)(intptr_t)(level * 8));
    lv_obj_add_event_cb(a.root, draw_cb, LV_EVENT_DRAW_MAIN, nullptr);
    return a;
}

void avatar_set_mood(Avatar &a, Mood m) {
    const int id = (int)(intptr_t)lv_obj_get_user_data(a.root);
    lv_obj_set_user_data(a.root, (void *)(intptr_t)(id / 8 * 8 + (int)m));
    lv_obj_invalidate(a.root);
}
