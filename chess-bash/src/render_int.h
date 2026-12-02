/* Shared between the board renderer (render.c) and the interface (ui.c). */
#ifndef CHESS_BASH_RENDER_INT_H
#define CHESS_BASH_RENDER_INT_H

#include "chess_bash.h"
#include "soft_raster.h"

extern sr_canvas canvas;
extern int W, H;
extern Bitmap title_img, board_bg_img, piece_atlas, piece_direction_atlas;
extern Bitmap fight_atlas, effect_atlas, portrait_atlas, icon_atlas, icon2_atlas, crest_img;
extern float board_cx, board_top, tile_w, tile_h;
extern float shake_x, shake_y;
extern const int8_t fight_facing[8][6];

/* icon atlas cells */
enum {
    ICON_SWORDS, ICON_BANNER, ICON_SCROLL, ICON_TROPHY,
    ICON_GEAR, ICON_BOOK, ICON_DOOR, ICON_HOURGLASS,
    ICON_LOCK = 8, ICON_LAUREL, ICON_STAR, ICON_BULB,
    ICON_UNDO, ICON_FLAG, ICON_SPEAKER, ICON_SHIELD
};

uint32_t rgb_mix(uint32_t a, uint32_t b, float t);
void px_set(int x, int y, uint32_t rgb);
void px_blend(int x, int y, uint32_t rgb, float a);
void fill_rect(int x0, int y0, int w, int h, uint32_t rgb, float a);
void fill_circle(float cx, float cy, float r, uint32_t rgb, float a);
void draw_line(float x0, float y0, float x1, float y1, float width, uint32_t rgb, float a);
void fill_diamond(float cx, float cy, float tw, float th, uint32_t rgb, float a);
void fill_triangle(float ax, float ay, float bx, float by, float cx, float cy,
                   uint32_t rgb, float a);
void outline_diamond(float cx, float cy, float tw, float th, uint32_t rgb, float a);
int text_width(const char *s, int scale);
void draw_text(float fx, float fy, const char *s, uint32_t rgb, float a, int scale);
void draw_text_center(float cx, float y, const char *s, uint32_t rgb, float a, int scale);
void draw_text_banner(float cx, float y, const char *s, uint32_t rgb, float a, int scale);
Bitmap load_ppm(const char *path);
void free_bitmap(Bitmap *b);
void draw_bitmap_cover_zoom(const Bitmap *b, float zoom);
void draw_bitmap_cover(const Bitmap *b);
void draw_atlas_cell(const Bitmap *b, int cols, int rows, int col, int row,
                     float cx, float by, float size, float alpha, bool flip);
void draw_sprite_cell_pose(const Bitmap *b, int cols, int rows, int col, int row,
                           float cx, float by, float size, float alpha, bool flip,
                           float angle);
void draw_piece_direction_pose(char piece, float cx, float by, float size,
                               float alpha, bool away, bool flip, float angle);
bool motion_flip_for_piece(char piece, bool away);
void draw_piece_static(char piece, float cx, float by, float size, float alpha);
bool cell_flip(const int8_t table[8][6], int row, int type, int dirx, bool fallback_flip);
void draw_spark_burst(float cx, float cy, float r, uint32_t color, float a);
float ease_smooth(float t);
float pulse_window(float t, float a, float b);
void clear_bg(uint32_t top, uint32_t bottom);
void square_center(int sq, float *cx, float *cy);
int hud_top_height(void);
bool key_green(uint32_t rgb);
uint32_t degreen(uint32_t rgb);

/* nearest-neighbour blit of a bitmap region, optionally chroma-keyed */
void draw_image(const Bitmap *b, int sx, int sy, int sw, int sh,
                float dx, float dy, float dw, float dh, float alpha, bool keyed);
void draw_icon(int icon, float cx, float cy, float size, float alpha);
void draw_portrait(int stage, float x, float y, float size, float alpha, bool gray);

/* ui.c */
void ui_draw_intro(void);
void ui_draw_title(void);
void ui_draw_hud(void);
void ui_draw_promotion(void);
void ui_draw_gameover(void);
void ui_draw_overlay(void);
void ui_draw_post(void);   /* toasts, fade: always last */

#endif
