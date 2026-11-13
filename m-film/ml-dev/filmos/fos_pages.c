/* fos_pages: home, the settings pages and the roll in the camera.
 *
 * Home is the film OS's main menu: the loaded film's canister turning in
 * the middle, the places you can go on an arc around it. The
 * settings pages replace the Magic Lantern menu; every row is a toggle,
 * a choice or an action, and the highlight glides between rows.
 */

#include "fos_ui.h"
#include "fos_studio.h"
#include <string.h>
#include <math.h>

static float absf(float v) { return v < 0 ? -v : v; }

static int roll_active()
{
    return ui_roll.loaded && ui_roll.shot < ui_roll.exposures;
}

/* the highlight behind the selected row of a list */
static void row_highlight(int x, int w, float y, int h)
{
    int yi = (int) (y + 0.5f);
    fos_rrect(cv, x, yi, w, h, 12, FC(RAMP_GRAY, 27), OPAQUE);
    fos_rrect(cv, x, yi + 10, 3, h - 20, 1, C_ACCENT, OPAQUE);
}

/* ---------------------------------------------------------------- home */
/* Home comes in three styles, chosen in System > Home style (and the first time Home opens): the orbit, live tiles, and a
 * PlayStation-style bar. The picker shows each one live before one is kept. All three show the loaded film's canister turning,
 * the six places, the bake under way and, for a few seconds after a bake ends, a card with the finished picture's name.
 * Only the parts that move are redrawn. */

enum { H_FILM, H_IMAGES, H_BAKE, H_FINDER, H_LENS, H_SYSTEM, H_COUNT };   /* the last three open the Viewfinder, Lens and System settings pages */
enum { HS_ORBIT, HS_TILES, HS_XMB, HS_COUNT };
#define ACT_HOME_STYLE   101            /* System > Home style: opens the picker (handled with the pages) */
#define SYS_HOME_ROW     7              /* where Home style sits in System */

static const char *const home_style_names[HS_COUNT] = { "Orbit", "Live tiles", "PlayStation bar" };
static const char *const home_titles[H_COUNT] = { "FILM", "IMAGES", "DEVELOP", "VIEWFINDER", "LENS", "SYSTEM" };
static const char *const home_subs[H_COUNT] = { "Choose a film for this roll", "Your baked JPEGs", "Bakes in progress and the queue",
                                                "Meter and LEDs in LiveView", "Aperture for manual lenses", "Colours, start up, Canon menu" };
static const int home_icons[H_COUNT] = { ICON_FILM, ICON_PRINTS, ICON_ROLL, ICON_FINDER, ICON_LENS, ICON_SYSTEM };

/* the rows of the settings pages, for the PlayStation bar's lists (defined with the pages below) */
static int xmb_page_count(int p);
static const char *xmb_page_label(int p, int i);
static void xmb_page_value(int p, int i, char *b, int n);

static int home_style;              /* the style being drawn: the setting, or the one being previewed */
static int home_pick;               /* choosing a style: left and right show them, SET keeps one */
static int home_pick_sys;           /* ... opened from System (MENU goes back there), not the first time */
static int home_sel;
static struct spring home_hl;       /* where the highlight is, a fraction between two places while it moves */
static struct spring xmb_y;         /* PlayStation bar: the list's row */
static int xmb_item;
static int home_t, home_spun;
static int home_spin;               /* the canister's turn is due */
static int home_full = 1;           /* next frame redraws everything */
static int home_list = 1;           /* ... what the highlight moves over */
static int home_status;             /* ... the right of the status bar */
static int home_polled, bake_q = -1, bake_pct = -1, bake_done = -1;
static int pop_t = -100000, pop_on, pop_was;    /* the finished-bake card */
static char pop_name[24];

#define POP_Y     74
#define POP_W     164
#define POP_H     88
#define POP_LIFE  3400

static float ease3(float t) { t = clampf(t, 0, 1); return 1 - (1 - t) * (1 - t) * (1 - t); }

static void ellipse(int cx, int cy, int rx, int ry, fcol c, int a)
{
    int xy[24];                     /* fos_convex takes up to 12 points */
    for (int i = 0; i < 12; i++)
    {
        int t = i * 65536 / 12;
        xy[2 * i] = cx * 256 + fos_cos(t) * rx / 16;
        xy[2 * i + 1] = cy * 256 + fos_sin(t) * ry / 16;
    }
    fos_convex(cv, xy, 12, c, a);
}

/* where the loaded film's canister stands and the box it turns in (kept clear of what else moves) */
struct can_spot { int cx, floor, scale, x0, y0, x1, y1; };

#define T_X 30                      /* the live tiles: six places and three status tiles on a grid */
#define T_Y 54
#define T_W 159
#define T_H 124
#define T_G 8
static void tile_rect(int i, int *x, int *y, int *w, int *h)
{
    static const signed char at[9][4] = { { 0, 0, 2, 2 }, { 2, 0, 1, 1 }, { 3, 0, 1, 1 }, { 2, 1, 1, 1 }, { 3, 1, 1, 1 },
                                          { 0, 2, 1, 1 }, { 1, 2, 1, 1 }, { 2, 2, 1, 1 }, { 3, 2, 1, 1 } };
    *x = T_X + at[i][0] * (T_W + T_G); *y = T_Y + at[i][1] * (T_H + T_G);
    *w = at[i][2] * T_W + (at[i][2] - 1) * T_G; *h = at[i][3] * T_H + (at[i][3] - 1) * T_G;
}

static void can_spot_get(struct can_spot *s)
{
    if (home_style == HS_TILES)
    {
        int x, y, w, h;
        tile_rect(0, &x, &y, &w, &h);
        s->cx = x + w - 94; s->floor = y + h - 30; s->scale = 176;
        s->x1 = x + w;
    }
    else if (home_style == HS_XMB)
    {
        s->cx = 585; s->floor = 336; s->scale = 215;
        s->x1 = FOS_W;
    }
    else
    {
        s->cx = 360; s->floor = 310; s->scale = 230;
        s->x1 = FOS_W;
    }
    int w = fos_can_width(s->scale), h = fos_can_height(s->scale);
    s->x0 = s->cx - w / 2 - 50;
    if (s->x1 > s->cx + w / 2 + 56) s->x1 = s->cx + w / 2 + 56;
    s->y0 = s->floor - h - 4; s->y1 = s->floor + 3;
}

static int cur_film() { return fos_clamp(fos_port_get(FS_FILM), 0, fos_nfilms - 1); }

/* the biggest of the large fonts that fits the width */
static const struct fos_font *fit_font(const char *s, int w)
{
    if (fos_text_w(&fos_font_xl, s, 0) <= w) return &fos_font_xl;
    if (fos_text_w(&fos_font_lg, s, 0) <= w) return &fos_font_lg;
    return &fos_font_mdb;
}

/* ---- orbit: the canister on a lit disc with its name above, the six places on an arc round it */

static const short orbit_xy[H_COUNT][2] = { { 89, 339 }, { 193, 377 }, { 304, 390 }, { 416, 390 }, { 527, 376 }, { 631, 339 } };

static void orbit_bake()
{
    ellipse(360 + 2, 310 + 8, 66, 9, FC(RAMP_GRAY, 0), 150);
    ellipse(360, 310 + 4, 58, 10, FC(RAMP_GRAY, 14), OPAQUE);
    ellipse(360, 310, 70, 14, C_ACCENT, 40);
    ellipse(360, 310, 58, 10, FC(RAMP_GRAY, 52), OPAQUE);
    ellipse(360, 310 - 2, 50, 7, FC(RAMP_GRAY, 70), 120);
    int film = cur_film();
    char name[32];
    snprintf(name, sizeof(name), "%s", fos_films[film].name);
    for (char *p = name; *p; p++) if (*p >= 'a' && *p <= 'z') *p -= 32;
    fos_text_c(cv, &fos_font_xs, 360, 62, fos_films[film].brand, C_ACCENT, OPAQUE, 60);
    fos_text_c(cv, fit_font(name, 520), 360, 112, name, C_TEXT, OPAQUE, 0);
}

/* the six places on the arc */
static void orbit_arc()
{
    for (int k = 0; k < H_COUNT; k++)
    {
        int x = orbit_xy[k][0], y = orbit_xy[k][1];
        float d = absf(k - home_hl.x);
        int w = d < 1 ? (int) ((1 - d) * 256) : 0, r = 20 + 8 * w / 256;
        if (w) fos_disc(cv, x * 256, y * 256, (r + 9) * 256, C_ACCENT, w / 6);              /* glow */
        fos_disc(cv, x * 256, y * 256, (r + 3) * 256, FC(RAMP_GRAY, 78), OPAQUE);              /* the metal ring */
        fos_disc(cv, x * 256, y * 256 + 300, (r + 2) * 256, FC(RAMP_GRAY, 30), OPAQUE);
        fos_disc(cv, x * 256, y * 256, r * 256, FC(RAMP_GRAY, 14), OPAQUE);                  /* the glass face */
        if (w) fos_disc(cv, x * 256, y * 256, r * 256, C_ACCENT, w);
        ellipse(x, y - r * 45 / 100, r * 70 / 100, r * 40 / 100, C_TEXT, 22);                 /* light across its top */
        ui_icon(home_icons[k], x, y, w > 128 ? C_TEXT : C_TEXT2, OPAQUE);
        if (k == H_BAKE && bake_q > 0)
        {
            /* the bake under way as a ring, how many are waiting on a badge */
            int R = r + 7;
            fos_ring(cv, x * 256, y * 256, R * 256, 2 * 256, C_PANEL_HI, OPAQUE);
            int n = fos_clamp(bake_pct, 0, 100) * 48 / 100;
            for (int i = 0; i < n; i++)
            {
                int a0 = i * 65536 / 48 - 16384, a1 = (i + 1) * 65536 / 48 - 16384;
                fos_line(cv, x * 256 + fos_cos(a0) * R / 16, y * 256 + fos_sin(a0) * R / 16,
                         x * 256 + fos_cos(a1) * R / 16, y * 256 + fos_sin(a1) * R / 16, 640, C_ACCENT, OPAQUE);
            }
            int bx = x + (r + 4) * 72 / 100, by = y - (r + 4) * 72 / 100;
            char num[8];
            snprintf(num, sizeof(num), "%d", bake_q);
            fos_disc(cv, bx * 256, by * 256, 11 * 256, C_BG, OPAQUE);
            fos_disc(cv, bx * 256, by * 256, 9 * 256, C_ACCENT, OPAQUE);
            fos_text_c(cv, &fos_font_xs, bx, by + 5, num, C_TEXT, OPAQUE, 0);
        }
    }
}

static void orbit_label()
{
    int w = fos_text_w(&fos_font_mdb, home_titles[home_sel], 60);
    fos_text_c(cv, &fos_font_mdb, 360, 452, home_titles[home_sel], C_TEXT, OPAQUE, 60);
    fos_fill(cv, 360 - w / 2 - 52, 446, 36, 1, C_LINE);
    fos_fill(cv, 360 + w / 2 + 16, 446, 36, 1, C_LINE);
    fos_text_c(cv, &fos_font_sm, 360, 473, home_subs[home_sel], FC(RAMP_GRAY, 12), OPAQUE, 0);    /* dark on the red, like the hints */
}

/* ---- live tiles: flat colour tiles that show their own information; the film is the big one */

static void tiles_bake()
{
    static const unsigned char ramp[9] = { RAMP_RED, RAMP_BLUE, RAMP_ORANGE, RAMP_GREEN, RAMP_VIOLET, RAMP_GRAY, RAMP_GRAY, RAMP_GRAY, RAMP_GRAY };
    static const unsigned char top[9] = { 175, 150, 185, 130, 140, 74, 26, 26, 26 }, bot[9] = { 120, 105, 135, 90, 98, 48, 17, 17, 17 };
    for (int i = 0; i < 9; i++)
    {
        int x, y, w, h;
        tile_rect(i, &x, &y, &w, &h);
        fos_vgrad(cv, x, y, w, h, ramp[i], LV12(top[i]), LV12(bot[i]));
    }
    int x, y, w, h, film = cur_film();
    tile_rect(0, &x, &y, &w, &h);
    char b[40];
    fos_text(cv, &fos_font_xs, x + 16, y + 28, "LOADED", C_TEXT, OPAQUE, 40);
    fos_text(cv, &fos_font_xs, x + 16, y + 48, fos_films[film].brand, C_TEXT2, OPAQUE, 30);
    fos_text(cv, fit_font(fos_films[film].name, 150), x + 14, y + 112, fos_films[film].name, C_TEXT, OPAQUE, 0);
    snprintf(b, sizeof(b), "ISO %d  " T_DOT "  %s", fos_films[film].box_iso, fos_films[film].process);
    fos_text(cv, &fos_font_xs, x + 16, y + h - 18, b, C_TEXT2, OPAQUE, 16);
}

static void tiles_dyn()
{
    static const char *const names[H_COUNT] = { "Film", "Images", "Develop", "Viewfinder", "Lens", "System" };
    char b[40];
    int shots, batt;
    fos_port_camera_status(&shots, &batt);
    for (int i = 1; i < 9; i++)
    {
        int x, y, w, h;
        tile_rect(i, &x, &y, &w, &h);
        if (i <= H_SYSTEM)
        {
            if (i == H_BAKE && bake_q > 0)
            {
                snprintf(b, sizeof(b), "BAKING %d", bake_q);
                fos_text(cv, &fos_font_xs, x + 14, y + 26, b, C_TEXT, OPAQUE, 30);
                snprintf(b, sizeof(b), "%d%%", fos_clamp(bake_pct, 0, 100));
                fos_text(cv, &fos_font_xl, x + 12, y + 74, b, C_TEXT, OPAQUE, 0);
                fos_rrect(cv, x + 14, y + h - 40, w - 28, 5, 2, FC(RAMP_GRAY, 20), 160);
                fos_rrect(cv, x + 14, y + h - 40, fos_clamp(bake_pct, 4, 100) * (w - 28) / 100, 5, 2, C_TEXT, OPAQUE);
            }
            else if (i == H_LENS)
            {
                char ap[8];
                fos_format_fstop(ap, sizeof(ap), fos_port_get(FS_FSTOP));
                snprintf(b, sizeof(b), "f/%s", ap);
                fos_text(cv, &fos_font_xl, x + 12, y + 70, b, C_TEXT, OPAQUE, 0);
            }
            else
            {
                ui_icon(home_icons[i], x + w / 2, y + 46, C_TEXT, OPAQUE);
                if (i == H_BAKE) fos_text(cv, &fos_font_xs, x + 14, y + 26, "READY", C_TEXT, OPAQUE, 30);
                if (i == H_FINDER) fos_text(cv, &fos_font_xs, x + 14, y + 26, fos_port_get(FS_HUD) ? "HUD ON" : "HUD OFF", C_TEXT, OPAQUE, 30);
            }
            fos_text(cv, &fos_font_mdb, x + 14, y + h - 14, names[i], C_TEXT, OPAQUE, 0);
        }
        else if (i == 6)
        {
            fos_text(cv, &fos_font_xs, x + 14, y + 26, "SHOTS LEFT", C_TEXT3, OPAQUE, 30);
            if (shots < 0) snprintf(b, sizeof(b), "--");
            else if (shots >= 1000) snprintf(b, sizeof(b), "%d,%03d", shots / 1000, shots % 1000);
            else snprintf(b, sizeof(b), "%d", shots);
            fos_text(cv, &fos_font_lg, x + 14, y + 80, b, C_TEXT, OPAQUE, 0);
            fos_text(cv, &fos_font_sm, x + 14, y + h - 14, "on the card", C_TEXT3, OPAQUE, 0);
        }
        else if (i == 7)
        {
            fos_text(cv, &fos_font_xs, x + 14, y + 26, "BATTERY", C_TEXT3, OPAQUE, 30);
            snprintf(b, sizeof(b), batt < 0 ? "--" : "%d%%", batt);
            fos_text(cv, &fos_font_lg, x + 14, y + 80, b, C_TEXT, OPAQUE, 0);
            fos_rrect(cv, x + 14, y + h - 26, w - 28, 8, 4, FC(RAMP_GRAY, 40), OPAQUE);
            if (batt >= 0) fos_rrect(cv, x + 14, y + h - 26, fos_clamp(batt, 6, 100) * (w - 28) / 100, 8, 4, batt <= 15 ? C_ACCENT : C_TEXT, OPAQUE);
        }
        else
        {
            fos_text(cv, &fos_font_xs, x + 14, y + 26, "BAKING", C_TEXT3, OPAQUE, 30);
            if (bake_q > 0)
            {
                snprintf(b, sizeof(b), "%d queued", bake_q);
                fos_text(cv, &fos_font_lg, x + 14, y + 80, b, C_TEXT, OPAQUE, 0);
                fos_rrect(cv, x + 14, y + h - 26, w - 28, 6, 3, FC(RAMP_GRAY, 40), OPAQUE);
                fos_rrect(cv, x + 14, y + h - 26, fos_clamp(bake_pct, 6, 100) * (w - 28) / 100, 6, 3, C_ACCENT, OPAQUE);
            }
            else fos_text(cv, &fos_font_lg, x + 14, y + 80, "Ready", C_TEXT2, OPAQUE, 0);
        }
    }
    int s = fos_clamp((int) (home_hl.x + 0.5f), 0, H_COUNT - 1), x, y, w, h;
    tile_rect(s, &x, &y, &w, &h);
    fos_rrect_line(cv, x - 4, y - 4, w + 8, h + 8, 4, 3, C_TEXT, OPAQUE);
}

/* ---- PlayStation bar: the places across the top, the chosen one's list below, the canister turning at the right */

#define XM_ROW_Y   106
#define XM_IX      104
#define XM_PITCH   96
#define XM_LIST_Y  214
#define XM_ROW_H   46
#define XM_LX      74

static int xmb_count(int c)
{
    if (c == H_FILM) return 1 + FOS_NGROUPS;
    if (c == H_IMAGES) return 2;
    if (c == H_BAKE) return 1;
    return xmb_page_count(c - H_FINDER);
}

/* an item's name and the value shown at its right */
static void xmb_item_text(int c, int j, char *name, char *val, int n)
{
    val[0] = 0;
    if (c == H_FILM)
    {
        if (j == 0) { snprintf(name, n, "Loaded film"); snprintf(val, n, "%s", fos_films[cur_film()].name); }
        else
        {
            int g = fos_group_order[j - 1], count = 0;
            for (int i = 0; i < fos_nfilms; i++) count += fos_films[i].group == g;
            snprintf(name, n, "%s", fos_group_names[g]);
            snprintf(val, n, "%d films", count);
        }
    }
    else if (c == H_IMAGES) snprintf(name, n, "%s", j ? "Browse prints" : "Latest print");
    else if (c == H_BAKE) { snprintf(name, n, "Bake queue"); snprintf(val, n, "%s", bake_q > 0 ? "Baking" : "Ready"); }
    else { snprintf(name, n, "%s", xmb_page_label(c - H_FINDER, j)); xmb_page_value(c - H_FINDER, j, val, n); }
}

static void xmb_bake()
{
    int film = cur_film();
    ellipse(585 + 3, 340, 66, 9, FC(RAMP_GRAY, 0), 150);
    fos_text_c(cv, &fos_font_xs, 585, 372, fos_films[film].brand, C_TEXT, OPAQUE, 50);
    fos_text_c(cv, fit_font(fos_films[film].name, 200), 585, 410, fos_films[film].name, C_TEXT, OPAQUE, 0);
    char b[40];
    snprintf(b, sizeof(b), "ISO %d  " T_DOT "  %s", fos_films[film].box_iso, fos_films[film].process);
    fos_text_c(cv, &fos_font_xs, 585, 432, b, C_TEXT2, OPAQUE, 16);
}

static void xmb_dyn()
{
    char name[40], val[40];
    for (int k = 0; k < H_COUNT; k++)
    {
        float dk = k - home_hl.x;
        float w = 1 - absf(dk);
        int x = XM_IX + (int) (dk * XM_PITCH) + (int) (22 * clampf(dk, -1, 1));
        int a = (int) (clampf((x - 26) / 70.f, 0, 1) * 256), wa = w > 0 ? (int) (w * 256) : 0;
        if (a <= 8) continue;
        if (wa) fos_disc(cv, x * 256, XM_ROW_Y * 256, 27 * 256, C_ACCENT, wa * a / 256);
        ui_icon(home_icons[k], x, XM_ROW_Y, wa > 128 ? C_TEXT : C_TEXT2, a);
        if (wa > 100) fos_text_c(cv, &fos_font_xs, x, XM_ROW_Y + 48, home_titles[k], C_TEXT, wa * a / 256, 40);
    }
    struct fos_canvas save = *cv;
    fos_clip(cv, 0, 172, 450, FOS_H - 8);
    int n = xmb_count(home_sel);
    for (int j = 0; j < n; j++)
    {
        float dj = j - xmb_y.x, s = 1 - absf(dj);
        int y = XM_LIST_Y + (int) (dj * XM_ROW_H) + (dj > 0 ? (int) (10 * clampf(dj, 0, 1)) : 0);
        if (y < 176 || y > FOS_H - 12) continue;
        /* the chosen row in full, the others a little back, and the last rows fading out at the bottom */
        int a = s > 0.5f ? 256 : 200;
        if (y > FOS_H - 60) a = a * (FOS_H - 12 - y) / 48;
        if (a <= 8) continue;
        xmb_item_text(home_sel, j, name, val, sizeof(name));
        int sel = s > 0.5f;
        if (sel) fos_rrect(cv, XM_LX - 18, y - 15, 3, 22, 1, C_ACCENT, OPAQUE);
        fos_text(cv, sel ? &fos_font_mdb : &fos_font_md, XM_LX, y, name, C_TEXT, a, 0);
        if (val[0]) fos_text_r(cv, &fos_font_sm, 430, y, val, sel ? C_TEXT : C_TEXT2, a, 0);
    }
    *cv = save;
}

/* ---- every style */

static void pick_bar()
{
    /* in place of the status bar: where you are in the styles, and the keys */
    fos_text(cv, &fos_font_xs, 26, 24, "HOME STYLE", C_ACCENT, OPAQUE, 40);
    char b[16];
    snprintf(b, sizeof(b), "%d / %d", home_style + 1, HS_COUNT);
    fos_text(cv, &fos_font_xs, 26 + fos_text_w(&fos_font_xs, "HOME STYLE", 40) + 14, 24, b, C_TEXT3, OPAQUE, 30);
    int w = fos_text_w(&fos_font_mdb, home_style_names[home_style], 0);
    fos_tri(cv, 360 - w / 2 - 22, 18, 9, 2, home_style > 0 ? C_TEXT : C_TEXT3, OPAQUE);
    fos_text_c(cv, &fos_font_mdb, 360, 25, home_style_names[home_style], C_TEXT, OPAQUE, 0);
    fos_tri(cv, 360 + w / 2 + 22, 18, 9, 0, home_style < HS_COUNT - 1 ? C_TEXT : C_TEXT3, OPAQUE);
    int x = 500;
    x += ui_keycap(x, 24, "SET") + 6;
    x += fos_text(cv, &fos_font_xs, x, 24, "Use", C_TEXT2, OPAQUE, 16) + 14;
    x += ui_keycap(x, 24, "MENU") + 6;
    fos_text(cv, &fos_font_xs, x, 24, "Back", C_TEXT2, OPAQUE, 16);
}

static void home_bake()
{
    ui_bg_theme_rows(0, FOS_H);         /* the same red gradient as the other screens */
    ui_to_bg(1);
    if (home_style == HS_TILES) tiles_bake();
    else if (home_style == HS_XMB) xmb_bake();
    else orbit_bake();
    if (home_pick)
    {
        ui_bg_theme_rows(0, STATUS_H);
        pick_bar();
    }
    else
    {
        ui_status_live = 1;
        ui_status_bar("");
        ui_status_live = 0;
    }
    ui_to_bg(0);
}

/* a style chosen or changed: everything drawn again from the start */
static void home_restyle()
{
    home_hl.x = home_sel; home_hl.v = 0;
    xmb_y.x = xmb_item; xmb_y.v = 0;
    home_full = 1;
    home_bake();
}

void home_enter(int arg)
{
    fos_port_roll(&ui_roll);
    int s = fos_port_get(FS_HOMESTYLE);
    home_pick = arg >= 100 || s < 0;        /* never chosen: show them first */
    home_pick_sys = arg >= 100;
    home_style = s < 0 ? HS_ORBIT : fos_clamp(s, 0, HS_COUNT - 1);
    home_sel = arg >= 0 && arg < H_COUNT && !home_pick ? arg : 0;
    xmb_item = 0;
    home_t = home_spun = home_polled = 0;
    bake_q = bake_pct = bake_done = -1;
    pop_t = -100000; pop_on = pop_was = 0;
    ui_can(cur_film());
    home_restyle();
}

static void home_open(int i)
{
    if (i >= H_FINDER) { ui_go(SCR_PAGE, i - H_FINDER, GO_PUSH); return; }   /* pages 0 Viewfinder, 1 Lens, 2 System */
    ui_go(i == H_FILM ? SCR_SHELF : i == H_IMAGES ? SCR_PRINTS : SCR_BAKE_STATUS, 1, GO_PUSH);
}

static void xmb_open()
{
    if (home_sel >= H_FINDER) { ui_go(SCR_PAGE, (home_sel - H_FINDER) | xmb_item << 4, GO_PUSH); return; }
    if (home_sel == H_IMAGES && xmb_item == 0) { ui_go(SCR_PRINTS, 0, GO_FADE); return; }
    home_open(home_sel);
}

static void pick_key(int k)
{
    switch (k)
    {
        case FK_LEFT: case FK_UP: case FK_WHEEL_L:
            if (home_style > 0) { home_style--; home_restyle(); }
            break;
        case FK_RIGHT: case FK_DOWN: case FK_WHEEL_R:
            if (home_style < HS_COUNT - 1) { home_style++; home_restyle(); }
            break;
        case FK_SET:
            fos_port_set(FS_HOMESTYLE, home_style);
            home_pick = 0;
            home_restyle();
            ui_toast(home_style_names[home_style]);
            break;
        case FK_MENU: case FK_HOME:
            if (home_pick_sys) ui_go(SCR_PAGE, 2 | SYS_HOME_ROW << 4, GO_POP);      /* page 2 is System */
            else
            {
                fos_port_set(FS_HOMESTYLE, HS_ORBIT);      /* asked once */
                home_pick = 0; home_style = HS_ORBIT;
                home_restyle();
            }
            break;
    }
}

void home_key(int k)
{
    if (home_pick) { pick_key(k); return; }
    int prev = home_sel;
    if (home_style == HS_XMB)
    {
        switch (k)
        {
            case FK_LEFT: case FK_WHEEL_L: if (home_sel > 0) home_sel--; break;
            case FK_RIGHT: case FK_WHEEL_R: if (home_sel < H_COUNT - 1) home_sel++; break;
            case FK_UP: if (xmb_item > 0) xmb_item--; break;
            case FK_DOWN: if (xmb_item < xmb_count(home_sel) - 1) xmb_item++; break;
            case FK_SET: xmb_open(); break;
            case FK_MENU: case FK_HOME: ui_leave(); break;
            case FK_PLAY: ui_go(SCR_PRINTS, 0, GO_FADE); break;
        }
        if (home_sel != prev) { xmb_item = 0; xmb_y.x = 0; xmb_y.v = 0; }
    }
    else
    {
        switch (k)
        {
            case FK_LEFT: case FK_UP: case FK_WHEEL_L: if (home_sel > 0) home_sel--; break;
            case FK_RIGHT: case FK_DOWN: case FK_WHEEL_R: if (home_sel < H_COUNT - 1) home_sel++; break;
            case FK_SET: home_open(home_sel); break;
            case FK_MENU: case FK_HOME: ui_leave(); break;
            case FK_PLAY: ui_go(SCR_PRINTS, 0, GO_FADE); break;
        }
    }
    home_list = 1;
}

int home_update(int dt)
{
    int moving = 0;
    home_t += dt;
    if (spring_step(&home_hl, home_sel, dt, 3.4f, 0.82f)) { home_list = 1; moving = 1; }
    if (spring_step(&xmb_y, xmb_item, dt, 3.4f, 0.85f)) { home_list = 1; moving = 1; }
    /* the canister keeps turning, a dozen frames a second of only its own box */
    if (home_t - home_spun >= 80) { home_spun = home_t; home_spin = 1; moving = 1; }
    /* the bake: polled a few times a second, redrawn only when it changes */
    if (home_t - home_polled >= 300)
    {
        struct fos_bake_info bi;
        home_polled = home_t;
        fos_port_bake_info(&bi);
        if (bi.current[0]) snprintf(pop_name, sizeof(pop_name), "%s", bi.current);
        if (bake_done >= 0 && bi.completed > bake_done && !home_pick) pop_t = home_t;
        if (bi.queued != bake_q || bi.percent != bake_pct || bi.completed != bake_done)
        {
            bake_q = bi.queued; bake_pct = bi.percent; bake_done = bi.completed;
            home_status = 1; home_list = 1; moving = 1;
        }
    }
    if (home_t - pop_t < POP_LIFE + 40 || pop_on) moving = 1;
    return moving;
}

/* a finished bake: a card slides in from the left edge under the wordmark, stays, and slides back */
static void home_pop()
{
    int age = home_t - pop_t;
    pop_on = age >= 0 && age < POP_LIFE;
    if (!pop_on) return;
    float k = age < 380 ? ease3(age / 380.f) : age > POP_LIFE - 420 ? ease3((POP_LIFE - age) / 420.f) : 1;
    int x = -POP_W - 8 + (int) ((POP_W + 8 + 24) * k);
    fos_rrect(cv, x, POP_Y, POP_W, POP_H, 12, C_PANEL, OPAQUE);
    fos_rrect_line(cv, x, POP_Y, POP_W, POP_H, 12, 1, C_LINE, OPAQUE);
    fos_rrect(cv, x, POP_Y + 14, 3, POP_H - 28, 1, C_ACCENT, OPAQUE);
    fos_disc(cv, (x + 20) * 256, (POP_Y + 22) * 256, 4 * 256, C_ACCENT, OPAQUE);
    fos_text(cv, &fos_font_xs, x + 30, POP_Y + 27, "BAKED", C_ACCENT, OPAQUE, 50);
    fos_text(cv, &fos_font_mdb, x + 16, POP_Y + 54, fos_films[cur_film()].name, C_TEXT, OPAQUE, 0);
    fos_text(cv, &fos_font_xs, x + 16, POP_Y + 75, pop_name, C_TEXT3, OPAQUE, 10);
}

static void home_canister()
{
    struct can_spot s;
    can_spot_get(&s);
    struct fos_can *c = ui_can(cur_film());
    struct fos_can_pose p = { s.cx * 256, s.floor, s.scale, 0, 256, 256, 0, 0 };
    p.rot = (int) ((int64_t) home_t * 65536 / 12000);       /* a turn every 12 s */
    fos_can_draw(cv, c, &p);
}

/* one part of the screen, back to its background and drawn again */
static void redo(int x0, int y0, int x1, int y1, void (*draw)(void))
{
    struct fos_canvas save = *cv;
    ui_bg_restore(x0, y0, x1 - x0, y1 - y0);
    fos_clip(cv, x0, y0, x1, y1);
    draw();
    *cv = save;
    ui_damage(y0, y1);
}

static void arc_and_label()
{
    orbit_arc();
    orbit_label();
}

static void tiles_all()
{
    tiles_dyn();
    home_canister();
}

/* what the highlight moves over, for the style */
static void home_dynamic_redo(const struct can_spot *s)
{
    if (home_style == HS_TILES) redo(T_X - 6, T_Y - 6, T_X + 4 * T_W + 3 * T_G + 6, FOS_H, tiles_all);
    else if (home_style == HS_XMB) redo(0, 60, 470, FOS_H, xmb_dyn);
    else
    {
        /* the arc: below the canister across the width, and the two ends that rise beside it */
        redo(0, 344, FOS_W, FOS_H, arc_and_label);
        redo(0, 300, s->x0, 344, orbit_arc);
        redo(s->x1, 300, FOS_W, 344, orbit_arc);
    }
}

void home_draw()
{
    struct can_spot s;
    can_spot_get(&s);
    int right = !home_pick && home_style != HS_TILES;      /* baking, shots left, battery */
    if (ui_clobbered) home_full = 1;
    if (!home_full)
    {
        if (home_spin) { home_spin = 0; redo(s.x0, s.y0, s.x1, s.y1, home_canister); }
        if (home_list || (pop_was && !pop_on)) { home_list = 0; home_dynamic_redo(&s); }
        if (home_status && right) { home_status = 0; redo(456, 0, FOS_W, 40, ui_status_right); }
        if (pop_on || home_t - pop_t < POP_LIFE) redo(0, POP_Y - 4, POP_W + 40, POP_Y + POP_H + 4, home_pop);
        pop_was = pop_on;
        return;
    }
    home_full = home_list = home_spin = home_status = 0;
    ui_clobbered = 0;
    ui_damage_all();
    ui_bg_restore(0, 0, FOS_W, FOS_H);
    if (home_style == HS_TILES) tiles_dyn();
    else if (home_style == HS_XMB) xmb_dyn();
    else { arc_and_label(); orbit_arc(); }
    home_canister();
    if (right) ui_status_right();
    home_pop();
    pop_was = pop_on;
}

/* ---------------------------------------------------------------- settings pages */

enum { IT_TOGGLE, IT_CHOICE, IT_FSTOP, IT_ACTION, IT_INFO, IT_LEVEL, IT_PAGE };

#define PAGE_SYSTEM  2
#define PAGE_SCREEN  3
#define SYS_SCREEN_ROW 2                /* where Screen colour sits in System */
#define ACT_SCR_RESET 100               /* handled here, not by the port */

struct item
{
    const char *label;
    int kind;
    int setting;                /* FS_*, or FA_* for actions */
    const char *const *choices;
    int n;
    const char *help;
};

static const char *const wind_choices[] = { "Off", "Reminder", "Locks shutter" };
static const char *const apkey_choices[] = { "Dial in Av", "Up / Down", "Menu only" };
static const char *const start_choices[] = { "Off", "When no film", "Always" };
static const char *const theme_choices[] = { "Red", "Orange", "Neon green" };
static const char *const plate_style_choices[] = { "Classic", "Modern" };
static const char *const portrait_choices[] = { "Upright", "Fill screen" };
static const char *const effect_choices[] = { "Off", "Light", "Medium", "Strong" };

static const struct item finder_items[] =
{
    { "Viewfinder HUD", IT_TOGGLE, FS_HUD, 0, 0, "SLR-style meter needle and LED readout over LiveView." },
    { "LEDs on half-press", IT_TOGGLE, FS_LEDS, 0, 0, "Like a real SLR: the readout lights only while metering." },
    { "Back screen", IT_TOGGLE, FS_PLATE, 0, 0, "While LiveView is off the back screen shows a film camera's top plate: shutter, aperture, frames, meter, the bake queue." },
    { "Back screen style", IT_CHOICE, FS_PLATE_STYLE, plate_style_choices, 2, "Modern: raised cards on a dark red gradient. Classic: the seven-segment top plate." },
    { "LiveView screen", IT_TOGGLE, FS_LVUI, 0, 0, "With the modern back screen style: the shutter, aperture and ISO as cards over LiveView, a light meter, your look and the bake queue." },
    { "Focusing screen", IT_TOGGLE, FS_FOCUS, 0, 0, "A split-image circle and microprism collar (decoration only)." },
    { "Wind lever", IT_CHOICE, FS_WIND, wind_choices, 3, "After each frame press SET to wind on. Locking is experimental." },
};

static const struct item lens_items[] =
{
    { "Lens", IT_INFO, -1, 0, 0, "Adapted manual lenses report no aperture: set it here." },
    { "Aperture", IT_FSTOP, FS_FSTOP, 0, 0, "The f-stop on the lens ring. Shown in the HUD, logged for the lab." },
    { "Widest aperture", IT_FSTOP, FS_LENS_WIDE, 0, 0, "Your manual lens' widest f-stop: the ring stops there." },
    { "Aperture control", IT_CHOICE, FS_APKEYS, apkey_choices, 3, "How to turn the aperture ring in LiveView." },
};

static const struct item system_items[] =
{
    { "Start screen", IT_CHOICE, FS_STARTUP, start_choices, 3, "Off: the camera starts on the shooting screen with your look already chosen. Otherwise the film shelf opens when the camera turns on." },
    { "Boot animation", IT_TOGGLE, FS_BOOTANIM, 0, 0, "The aperture opening on the name at power on." },
    { "Screen colour", IT_PAGE, PAGE_SCREEN, 0, 0, "Match these colours to what you see around you." },
    { "Portrait review", IT_CHOICE, FS_PORTRAIT, portrait_choices, 2, "Pictures shot upright: Fill screen turns them to use the whole screen (tilt your head), Upright keeps them small." },
    { "Grain", IT_CHOICE, FS_GRAIN, effect_choices, 4, "Film grain baked into new pictures (mid tones most). The review does not show it." },
    { "Halation", IT_CHOICE, FS_HALATION, effect_choices, 4, "A warm glow around bright areas, baked into new pictures. Slower bakes." },
    { "Theme", IT_CHOICE, FS_THEME, theme_choices, 3, "The colour of the Home and Film menus and their accents." },
    { "Home style", IT_ACTION, ACT_HOME_STYLE, 0, 0, "See the Home styles live and choose one: orbit, live tiles or a PlayStation-style bar." },
    { "PLAY shows prints only", IT_TOGGLE, FS_PLAYLOCK, 0, 0, "Canon's playback would show frames the darkroom hasn't developed." },
    { "Re-apply film settings", IT_ACTION, FA_REAPPLY, 0, 0, "After changing picture style, white balance or ISO by hand." },
    { "Canon menu", IT_ACTION, FA_CANON_MENU, 0, 0, "Leave and open the camera's own menu (format card, RAW...)." },
    { "Debug log", IT_TOGGLE, FS_DEBUG, 0, 0, "Writes ML/FILMROLL.LOG for troubleshooting." },
    { "Self-test", IT_ACTION, FA_SELFTEST, 0, 0, "Measures memory and the bake's encode, decode and colour speed, about 20 seconds. Results go to ML/FILMROLL.LOG." },
    { "Support M-Film", IT_INFO, -3, 0, 0, "Scan the code to support the developer of M-Film, whose work this is built on." },
    { "About", IT_INFO, -2, 0, 0, FOS_NAME " " T_DOT " Barlow typeface by Jeremy Tribby (SIL OFL)" },
};

static const char *const std_choices[] = { "Canon", "Rec.709" };

static const struct item screen_items[] =
{
    { "Conversion", IT_CHOICE, FS_SCR_STD, std_choices, 2, "How colours are sent to the screen. Canon's way suits the EOS M." },
    { "Colour", IT_LEVEL, FS_SCR_SAT, 0, 0, "Less or more saturated." },
    { "Warmth", IT_LEVEL, FS_SCR_WARM, 0, 0, "Towards blue or towards amber, white included." },
    { "Brightness", IT_LEVEL, FS_SCR_BRIGHT, 0, 0, "Deeper or lighter mid tones; black and white stay." },
    { "Reset", IT_ACTION, ACT_SCR_RESET, 0, 0, "Back to the colours as designed." },
};

static const struct { const char *title; const char *sub; const struct item *items; int n; } pages[] =
{
    { "Viewfinder", "What you see in LiveView while you shoot", finder_items, 5 },
    { "Lens", "Aperture for manual lenses", lens_items, 4 },
    { "System", "Grain, halation, screen colour, theme, start up", system_items, (int) (sizeof(system_items) / sizeof(system_items[0])) },
    { "Screen colour", "Live: the whole film OS changes as you go", screen_items, 5 },
};

/* the rows of these pages, for the PlayStation-style Home */
static int xmb_page_count(int p) { return pages[p].n; }
static const char *xmb_page_label(int p, int i) { return pages[p].items[i].label; }
static void xmb_page_value(int p, int i, char *b, int n)
{
    const struct item *it = &pages[p].items[i];
    b[0] = 0;
    if (it->kind == IT_TOGGLE) snprintf(b, n, "%s", fos_port_get(it->setting) ? "On" : "Off");
    else if (it->kind == IT_CHOICE) snprintf(b, n, "%s", it->choices[fos_clamp(fos_port_get(it->setting), 0, it->n - 1)]);
    else if (it->setting == ACT_HOME_STYLE) snprintf(b, n, "%s", home_style_names[fos_clamp(fos_port_get(FS_HOMESTYLE), 0, HS_COUNT - 1)]);
}

static int page, page_sel, page_top;
static struct spring page_hl, page_scroll, knob[8];
static int help_fade;           /* ms since the selection changed */

#define P_LIST_Y  118
#define P_ROW_H   46
#define P_ROWS    6
#define P_X       24
#define P_W       404

/* the preview panel beside the list */
#define PV_X      444
#define PV_Y      P_LIST_Y
#define PV_W      252
#define PV_H      (P_ROWS * P_ROW_H)

static struct spring lens_open;     /* the aperture in the lens preview, 0..1 */

/* what the next frame redraws */
enum { D_LIST = 1, D_PREV = 2, D_HELP = 4, D_ALL = 8 };
static int pg_dirty = D_ALL;
#define LIST_RECT_Y0 (P_LIST_Y - 4)
#define LIST_RECT_Y1 (P_LIST_Y + P_ROWS * P_ROW_H + 16)
#define HELP_RECT_Y0 (HINTS_Y - 32)

/* how open the blades look for fos_fstops[index]: a stop closes the
 * opening by a constant factor, slower than real so f/16 still shows */
static float fstop_open(int index)
{
    float stops = (index - 1) / 3.0f;
    return 0.94f * expf(-0.30f * stops);
}

static void page_bake()
{
    ui_bg_plain();
    ui_to_bg(1);
    ui_status_bar("SETTINGS");
    fos_text(cv, &fos_font_lg, P_X + 4, 80, pages[page].title, C_TEXT, OPAQUE, 0);
    fos_text(cv, &fos_font_sm, P_X + 4, 104, pages[page].sub, C_TEXT3, OPAQUE, 0);
    struct hint h[] = { { "^v", "Select" }, { "<>", "Change" }, { "SET", "Toggle" }, { "MENU", "Back" } };
    struct hint hs[] = { { "^v", "Select" }, { "<>", "Adjust" }, { "MENU", "Back" } };
    if (page == PAGE_SCREEN) ui_hints(hs, 3);
    else ui_hints(h, 4);
    fos_rrect(cv, PV_X, PV_Y, PV_W, PV_H, 16, FC(RAMP_GRAY, 15), OPAQUE);
    static const char *captions[] = { "LIVEVIEW PREVIEW", "APERTURE", 0, "TEST CHART" };
    if (captions[page])             /* System's panel captions itself */
        fos_text_c(cv, &fos_font_xs, PV_X + PV_W / 2, PV_Y + PV_H - 14, captions[page], C_TEXT3, OPAQUE, 48);
    ui_to_bg(0);
}

static int item_value(const struct item *it)
{
    return it->setting >= 0 && it->kind != IT_ACTION && it->kind != IT_PAGE ? fos_port_get(it->setting) : 0;
}

/* where an item's knob springs to: a switch 0 / 1, a slider its value */
static float knob_target(const struct item *it)
{
    if (it->kind == IT_LEVEL) return item_value(it);
    return it->kind == IT_TOGGLE && item_value(it) ? 1 : 0;
}

void page_enter(int arg)
{
    /* from home: a page; between pages: page | row << 4 */
    if (ui_from() == SCR_HOME || ui_from() == SCR_PAGE)
    {
        page = fos_clamp(arg & 15, 0, PAGE_SCREEN);
        page_sel = fos_clamp(arg >> 4, 0, pages[page].n - 1);
    }
    page_top = page_sel >= P_ROWS ? page_sel - P_ROWS + 1 : 0;
    page_hl.x = page_sel; page_hl.v = 0;
    page_scroll.x = page_top; page_scroll.v = 0;
    for (int i = 0; i < pages[page].n && i < 8; i++)
    {
        knob[i].x = knob_target(&pages[page].items[i]);
        knob[i].v = 0;
    }
    help_fade = 1000;
    lens_open.x = fstop_open(fos_port_get(FS_FSTOP)); lens_open.v = 0;
    pg_dirty = D_ALL;
    page_bake();
}

static void change(const struct item *it, int dir)
{
    int v = fos_port_get(it->setting);
    switch (it->kind)
    {
        case IT_TOGGLE:
            fos_port_set(it->setting, !v);
            break;
        case IT_CHOICE:
            fos_port_set(it->setting, fos_clamp(v + dir, 0, it->n - 1));
            break;
        case IT_LEVEL:
            fos_port_set(it->setting, fos_clamp(v + dir, -FOS_SCR_STEPS, FOS_SCR_STEPS));
            break;
        case IT_FSTOP:
        {
            int lo = it->setting == FS_FSTOP ? fos_port_get(FS_LENS_WIDE) : 0;
            fos_port_set(it->setting, fos_clamp(v + dir, lo, fos_nfstops - 1));
            if (it->setting == FS_LENS_WIDE && fos_port_get(FS_FSTOP) < fos_port_get(FS_LENS_WIDE))
                fos_port_set(FS_FSTOP, fos_port_get(FS_LENS_WIDE));
            break;
        }
    }
}

static void page_damage(int what)
{
    pg_dirty |= what;
    if (what & D_ALL) ui_damage_all();
    if (what & (D_LIST | D_PREV)) ui_damage(LIST_RECT_Y0, LIST_RECT_Y1);
    if (what & D_HELP) ui_damage(HELP_RECT_Y0, HINTS_Y);
}

void page_key(int k)
{
    const struct item *items = pages[page].items;
    int n = pages[page].n;
    const struct item *it = &items[page_sel];
    /* moving the selection redraws the list and the help (and the lens,
     * which shows the selected f-stop); changing a value, list and preview */
    int dirty = k == FK_UP || k == FK_DOWN || k == FK_WHEEL_L || k == FK_WHEEL_R
              ? D_LIST | D_HELP | (page == 1 || page == PAGE_SYSTEM ? D_PREV : 0)
              : k == FK_LEFT || k == FK_RIGHT || k == FK_SET ? D_LIST | D_PREV : D_ALL;
    switch (k)
    {
        case FK_UP: case FK_WHEEL_L:
            if (page_sel > 0) { page_sel--; help_fade = 0; }
            break;
        case FK_DOWN: case FK_WHEEL_R:
            if (page_sel < n - 1) { page_sel++; help_fade = 0; }
            break;
        case FK_LEFT: case FK_RIGHT:
            if (it->kind == IT_TOGGLE) change(it, 0);
            else if (it->kind == IT_CHOICE || it->kind == IT_FSTOP || it->kind == IT_LEVEL)
                change(it, k == FK_RIGHT ? 1 : -1);
            else if (it->kind == IT_PAGE && k == FK_RIGHT)
                ui_go(SCR_PAGE, it->setting, GO_PUSH);
            break;
        case FK_SET:
            if (it->kind == IT_TOGGLE) change(it, 0);
            else if (it->kind == IT_CHOICE)
                fos_port_set(it->setting, (fos_port_get(it->setting) + 1) % it->n);
            else if (it->kind == IT_FSTOP) change(it, 1);
            else if (it->kind == IT_PAGE) ui_go(SCR_PAGE, it->setting, GO_PUSH);
            else if (it->kind == IT_ACTION && it->setting == ACT_HOME_STYLE) ui_go(SCR_HOME, 100, GO_PUSH);
            else if (it->kind == IT_ACTION && it->setting == ACT_SCR_RESET)
            {
                fos_port_set(FS_SCR_STD, 0);
                fos_port_set(FS_SCR_SAT, 0);
                fos_port_set(FS_SCR_WARM, 0);
                fos_port_set(FS_SCR_BRIGHT, 0);
                ui_toast("Screen colour as designed");
            }
            else if (it->kind == IT_ACTION)
            {
                fos_port_action(it->setting, 0, 0);
                if (it->setting == FA_CANON_MENU) ui_leave();
                if (it->setting == FA_SELFTEST) ui_toast("Self-test done: results are in ML/FILMROLL.LOG");
                if (it->setting == FA_REAPPLY)
                    ui_toast(ui_roll.loaded ? "Film settings go in when you return to the camera" : "No film loaded");
            }
            break;
        case FK_MENU:
            if (page == PAGE_SCREEN) ui_go(SCR_PAGE, PAGE_SYSTEM | SYS_SCREEN_ROW << 4, GO_POP);
            else ui_go(SCR_HOME, H_FINDER + page, GO_POP);       /* back to the row that opened this page */
            break;
        case FK_HOME: case FK_PLAY:
            ui_leave();
            break;
    }
    if (page_sel < page_top) page_top = page_sel;
    if (page_sel >= page_top + P_ROWS) page_top = page_sel - P_ROWS + 1;
    page_damage(dirty);
}

int page_update(int dt)
{
    int dirty = 0;
    if (spring_step(&page_hl, page_sel, dt, 3.6f, 0.82f)) dirty |= D_LIST;
    if (spring_step(&page_scroll, page_top, dt, 3.0f, 0.95f)) dirty |= D_LIST;
    for (int i = 0; i < pages[page].n && i < 8; i++)
        if (spring_step(&knob[i], knob_target(&pages[page].items[i]), dt, 4.0f, 0.75f))
            dirty |= D_LIST | (page == 0 ? D_PREV : 0);     /* the viewfinder preview follows the switches */
    if (help_fade < 400) { help_fade += dt; dirty |= D_HELP; }
    if (page == 1)
    {
        const struct item *it = &pages[page].items[page_sel];
        int idx = it->setting == FS_LENS_WIDE ? fos_port_get(FS_LENS_WIDE) : fos_port_get(FS_FSTOP);
        if (spring_step(&lens_open, fstop_open(idx), dt, 2.6f, 0.72f)) dirty |= D_PREV;
    }
    page_damage(dirty);
    return dirty != 0;
}

/* ---- the previews */

/* a dusk scene through the viewfinder, with the HUD as set */
static void preview_finder()
{
    int sx = PV_X + 12, sy = PV_Y + 14, sw = PV_W - 24, sh = 152;
    int horizon = sy + sh * 64 / 100;
    fos_vgrad(cv, sx, sy, sw, horizon - sy, RAMP_AMBER, LV12(64), LV12(178));
    fos_vgrad(cv, sx, horizon, sw, sy + sh - horizon, RAMP_GRAY, LV12(16), LV12(8));
    fos_disc(cv, (sx + 74) * 256, (horizon - 26) * 256, 24 * 256, FC(RAMP_AMBER, 214), 110);
    fos_disc(cv, (sx + 74) * 256, (horizon - 26) * 256, 15 * 256, FC(RAMP_GRAY, 246), OPAQUE);
    /* hills */
    int hills[][6] = {
        { sx - 20, horizon + 8, sx + 70, horizon - 16, sx + 150, horizon + 8 },
        { sx + 90, horizon + 8, sx + 170, horizon - 28, sx + sw + 30, horizon + 8 },
    };
    for (int i = 0; i < 2; i++)
    {
        int q[6];
        for (int j = 0; j < 6; j++) q[j] = hills[i][j] * 256;
        fos_convex(cv, q, 3, FC(RAMP_GRAY, 12), OPAQUE);
    }
    fos_fill(cv, sx, horizon + 8, sw, sy + sh - horizon - 8, FC(RAMP_GRAY, 12));

    float hud = knob[0].x, leds_half = knob[1].x, focus = knob[2].x;
    int wind = fos_port_get(FS_WIND);
    if (focus > 0.01f)
    {
        int cx = (sx + (sw - 20) / 2) * 256, cy = (sy + (sh - 14) / 2) * 256;
        fos_ring(cv, cx, cy, 21 * 256, 256, FC(RAMP_GRAY, 210), (int) (focus * 150));
        fos_ring(cv, cx, cy, 9 * 256, 300, FC(RAMP_GRAY, 250), (int) (focus * 230));
        fos_line(cv, cx - 9 * 256, cy, cx + 9 * 256, cy, 300, FC(RAMP_GRAY, 250), (int) (focus * 230));
    }
    if (hud > 0.01f)
    {
        int a = (int) (hud * 256);
        /* meter strip and LED strip, as on the camera but small */
        fos_blend(cv, sx + sw - 20, sy, 20, sh - 14, FC(RAMP_GRAY, 0), a);
        fos_blend(cv, sx, sy + sh - 14, sw, 14, FC(RAMP_GRAY, 0), a);
        for (int i = 0; i < 10; i++)
            fos_fill(cv, sx + sw - 12, sy + 8 + i * 12, 5, 1, FC(RAMP_GRAY, 120 * a / 256));
        fos_tri(cv, sx + sw - 16, sy + 8 + 5 * 12, 6, 0, FC(RAMP_RED, 150), a);
        int lit = (int) (150 - leds_half * 100);
        fos_text(cv, &fos_font_xs, sx + 50, sy + sh - 3, "125   f4   12", FC(RAMP_RED, lit), a, 16);
        if (wind)
            fos_text(cv, &fos_font_xs, sx + 6, sy + sh - 3, "WIND", FC(RAMP_RED, 150), a, 16);
    }
    /* what that means */
    const char *l1 = !fos_port_get(FS_HUD) ? "Canon's own screen only" :
                     fos_port_get(FS_LEDS) ? "LEDs light on half-press" : "LEDs always lit";
    const char *l2 = wind == 0 ? "No wind lever" : wind == 1 ? "SET winds on after each frame" : "Shutter locked until you wind";
    fos_text_c(cv, &fos_font_sm, PV_X + PV_W / 2, sy + sh + 32, l1, C_TEXT2, OPAQUE, 0);
    fos_text_c(cv, &fos_font_sm, PV_X + PV_W / 2, sy + sh + 54, l2, C_TEXT3, OPAQUE, 0);
}

static void preview_lens()
{
    int cx = PV_X + PV_W / 2, cy = PV_Y + 90;
    int open = (int) (clampf(lens_open.x, 0.02f, 1) * 4096);
    ui_aperture(cx, cy, 68, open, 3000 + (4096 - open) * 3);
    const struct item *it = &pages[page].items[page_sel];
    int idx = it->setting == FS_LENS_WIDE ? fos_port_get(FS_LENS_WIDE) : fos_port_get(FS_FSTOP);
    char ap[8], b[24];
    fos_format_fstop(ap, sizeof(ap), idx);
    snprintf(b, sizeof(b), "f/%s", ap);
    fos_text_c(cv, &fos_font_xl, cx, cy + 126, b, C_TEXT, OPAQUE, 0);
    if (it->setting == FS_LENS_WIDE)
        snprintf(b, sizeof(b), "WIDEST THE LENS OPENS");
    else
        snprintf(b, sizeof(b), "SET ON THE RING");
    fos_text_c(cv, &fos_font_xs, cx, cy + 148, b, C_ACCENT2, OPAQUE, 32);
}

/* swatches of the labels' inks and a grey wedge: compare with the boxes */
static void preview_chart()
{
    static const struct { int ramp, level; const char *name; } inks[8] =
    {
        { RAMP_AMBER, 190, "GOLD" }, { RAMP_RED, 150, "RED" }, { RAMP_ORANGE, 160, "PORTRA" }, { RAMP_CRIMSON, 128, "EKTAR" },
        { RAMP_GREEN, 140, "FUJI" }, { RAMP_VIOLET, 118, "VELVIA" }, { RAMP_BLUE, 160, "ILFORD" }, { RAMP_LEADER, 120, "FILM" },
    };
    int x0 = PV_X + 14, y0 = PV_Y + 16, sw = 50, gap = 6;
    for (int i = 0; i < 8; i++)
    {
        int x = x0 + (i % 4) * (sw + gap), y = y0 + (i / 4) * 74;
        fos_rrect(cv, x, y, sw, 44, 8, FC(inks[i].ramp, inks[i].level), OPAQUE);
        fos_text_c(cv, &fos_font_xs, x + sw / 2, y + 60, inks[i].name, C_TEXT3, OPAQUE, 16);
    }
    /* eleven steps from black to white: the darkest two should still differ */
    int wy = y0 + 160, ww = PV_W - 28;
    for (int i = 0; i < 11; i++)
    {
        int xa = x0 + i * ww / 11, xb = x0 + (i + 1) * ww / 11;
        fos_fill(cv, xa, wy, xb - xa, 36, FC(RAMP_GRAY, i * 255 / 10));
    }
    fos_rrect_line(cv, x0 - 1, wy - 1, ww + 2, 38, 2, 1, FC(RAMP_GRAY, 60), OPAQUE);
    fos_text(cv, &fos_font_xs, x0, wy + 54, "0", C_TEXT3, OPAQUE, 0);
    fos_text_r(cv, &fos_font_xs, x0 + ww, wy + 54, "100%", C_TEXT3, OPAQUE, 0);
}

/* the donation links as QR codes (ML/DATA/FOSQR.BIN, see tools/genqr.py),
 * read the first time they are shown */
struct qr { char label[48], url[80]; int n; const uint8_t *bits; };
static struct qr qrs[2];
static int nqr = -1;

static void qr_load()
{
    char path[64];
    snprintf(path, sizeof(path), "%sML/DATA/FOSQR.BIN", fos_port_card());
    nqr = 0;
    void *f = fos_port_open(path, 0);
    if (!f) return;
    static uint8_t blob[1024];
    int size = fos_port_read(f, blob, sizeof(blob));
    fos_port_close(f);
    if (size < 8 || memcmp(blob, "FOSQ", 4)) return;
    int n = blob[4], p = 8;
    for (int i = 0; i < n && i < 2; i++)
    {
        if (p + 132 > size) break;
        struct qr *q = &qrs[nqr];
        memcpy(q->label, blob + p, 48); q->label[47] = 0;
        memcpy(q->url, blob + p + 48, 80); q->url[79] = 0;
        q->n = blob[p + 128] | blob[p + 129] << 8;
        q->bits = blob + p + 132;
        p += 132 + (q->n * q->n + 7) / 8;
        if (q->n < 21 || q->n > 61 || p > size) break;
        nqr++;
    }
}

/* a code centred on (cx, cy), its label at base */
static void draw_qr(const struct qr *q, int cx, int cy, int mod, int base)
{
    int quiet = 2, side = (q->n + 2 * quiet) * mod, x0 = cx - side / 2, y = cy - side / 2;
    fos_fill(cv, x0, y, side, side, FC(RAMP_GRAY, 245));
    for (int r = 0; r < q->n; r++)
        for (int c = 0; c < q->n; c++)
        {
            int i = r * q->n + c;
            if (q->bits[i >> 3] >> (7 - (i & 7)) & 1)
                fos_fill(cv, x0 + (quiet + c) * mod, y + (quiet + r) * mod, mod, mod, FC(RAMP_GRAY, 8));
        }
    const struct fos_font *f = fos_text_w(&fos_font_mdb, q->label, 0) <= PV_W - 24 ? &fos_font_mdb : &fos_font_sm;
    fos_text_c(cv, f, cx, base, q->label, C_TEXT, OPAQUE, 0);
}

static void preview_support()
{
    int cx = PV_X + PV_W / 2;
    if (nqr < 0) qr_load();
    if (nqr == 0)
    {
        ui_aperture(cx, PV_Y + 80, 40, 1700, 5000);
        fos_text_c(cv, &fos_font_lg, cx, PV_Y + 162, "Thank you", C_TEXT, OPAQUE, 0);
        fos_text_c(cv, &fos_font_sm, cx, PV_Y + 186, "for shooting film with " FOS_NAME, C_TEXT2, OPAQUE, 0);
    }
    else if (nqr == 1)
        draw_qr(&qrs[0], cx, PV_Y + 116, 200 / (qrs[0].n + 4), PV_Y + 238);
    else
        for (int i = 0; i < 2; i++)
            draw_qr(&qrs[i], cx + (i ? 62 : -62), PV_Y + 116, 112 / (qrs[i].n + 4), PV_Y + 190);
    fos_text_c(cv, &fos_font_xs, cx, PV_Y + PV_H - 14, "SUPPORT", C_TEXT3, OPAQUE, 48);
}

static void preview_about()
{
    int cx = PV_X + PV_W / 2;
    fos_text_c(cv, &fos_font_xs, cx, PV_Y + PV_H - 14, "ABOUT", C_TEXT3, OPAQUE, 48);
    ui_aperture(cx, PV_Y + 64, 40, 1700, 5000);
    fos_text_c(cv, &fos_font_lg, cx, PV_Y + 142, FOS_NAME, C_TEXT, OPAQUE, 64);
    char m[48];
    snprintf(m, sizeof(m), "Film OS for the %s", fos_port_model());
    fos_text_c(cv, &fos_font_sm, cx, PV_Y + 166, m, C_TEXT2, OPAQUE, 0);
    char b[48];
    snprintf(b, sizeof(b), "VERSION %s " T_DOT " %s", fos_port_version(), __DATE__);
    fos_text_c(cv, &fos_font_xs, cx, PV_Y + 196, b, C_TEXT3, OPAQUE, 24);
    fos_text_c(cv, &fos_font_xs, cx, PV_Y + 214, "MAGIC LANTERN INSIDE", C_TEXT3, OPAQUE, 24);
    fos_text_c(cv, &fos_font_xs, cx, PV_Y + 232, "BARLOW TYPEFACE " T_DOT " SIL OFL", C_TEXT3, OPAQUE, 24);
}

/* an on / off switch; k = 0..1 where the knob is */
static void toggle_switch(int rx, int cy, float k)
{
    int w = 44, h = 24;
    int x = rx - w, y = cy - h / 2;
    int on_lv = (int) (k * 186);
    fos_rrect(cv, x, y, w, h, h / 2, k > 0.5f ? FC(RAMP_AMBER, 40 + on_lv * 146 / 186) : FC(RAMP_GRAY, 40 + (int) ((1 - k) * 12)), OPAQUE);
    int kx = x + 12 + (int) (k * (w - 24));
    fos_disc(cv, kx * 256, cy * 256, 9 * 256, FC(RAMP_GRAY, 244), OPAQUE);
}

/* a -6..6 slider ending at rx: notches, a knob at k, the value beside it */
static void level_slider(int rx, int cy, float k, int value, int selected)
{
    int w = 150, x0 = rx - w;
    fos_fill(cv, x0, cy, w, 2, FC(RAMP_GRAY, 40));
    for (int i = -FOS_SCR_STEPS; i <= FOS_SCR_STEPS; i++)
    {
        int x = x0 + (i + FOS_SCR_STEPS) * w / (2 * FOS_SCR_STEPS);
        int big = i == 0;
        fos_fill(cv, x, cy - (big ? 6 : 3), 1, big ? 13 : 7, FC(RAMP_GRAY, big ? 120 : 60));
    }
    /* from the middle to the knob, lit */
    int kx = x0 + (int) ((k + FOS_SCR_STEPS) * w / (2 * FOS_SCR_STEPS));
    int mid = x0 + w / 2;
    if (kx != mid)
        fos_fill(cv, kx < mid ? kx : mid, cy, kx < mid ? mid - kx : kx - mid, 2, selected ? C_ACCENT : C_ACCENT2);
    fos_disc(cv, kx * 256 + 128, cy * 256 + 128, 8 * 256, selected ? FC(RAMP_GRAY, 244) : FC(RAMP_GRAY, 170), OPAQUE);
    char b[16];
    if (value > 0) snprintf(b, sizeof(b), "+%d", value);
    else if (value < 0) snprintf(b, sizeof(b), T_NDASH "%d", -value);
    else snprintf(b, sizeof(b), "0");
    fos_text_r(cv, &fos_font_mdb, x0 - 16, cy + 7, b, selected ? C_TEXT : C_TEXT2, OPAQUE, 0);
}

static void page_row(const struct item *it, int i, int y, int selected)
{
    int base = y + 30;
    fos_text(cv, &fos_font_md, P_X + 22, base, it->label, selected ? C_TEXT : C_TEXT2, OPAQUE, 0);
    int rx = P_X + P_W - 20;
    char b[48];
    switch (it->kind)
    {
        case IT_TOGGLE:
            toggle_switch(rx, y + P_ROW_H / 2, knob[i].x);
            break;
        case IT_CHOICE:
        case IT_FSTOP:
        {
            int v = fos_port_get(it->setting);
            if (it->kind == IT_CHOICE)
                snprintf(b, sizeof(b), "%s", it->choices[fos_clamp(v, 0, it->n - 1)]);
            else
            {
                char ap[8];
                fos_format_fstop(ap, sizeof(ap), v);
                snprintf(b, sizeof(b), "f/%s", ap);
            }
            int w = fos_text_w(&fos_font_mdb, b, 0);
            fcol vc = selected ? C_ACCENT : C_TEXT2;
            if (selected)
            {
                fos_tri(cv, rx - w - 18, y + P_ROW_H / 2 - 1, 7, 2, C_TEXT3, OPAQUE);
                fos_tri(cv, rx - 4, y + P_ROW_H / 2 - 1, 7, 0, C_TEXT3, OPAQUE);
                rx -= 14;
            }
            fos_text_r(cv, &fos_font_mdb, rx, base, b, vc, OPAQUE, 0);
            break;
        }
        case IT_ACTION:
        case IT_PAGE:
            fos_tri(cv, rx - 4, y + P_ROW_H / 2 - 1, 8, 0, selected ? C_ACCENT : C_TEXT3, OPAQUE);
            break;
        case IT_LEVEL:
            level_slider(rx, y + P_ROW_H / 2, knob[i].x, fos_port_get(it->setting), selected);
            break;
        case IT_INFO:
            if (it->setting == -1)
                snprintf(b, sizeof(b), "%s", fos_port_lens_manual() ? "Manual" : fos_port_lens_name());
            else if (it->setting == -3)
            {
                if (nqr < 0) qr_load();
                snprintf(b, sizeof(b), "%s", nqr > 0 ? "Scan the code" : "");
            }
            else
                snprintf(b, sizeof(b), "%s", fos_port_version());
            fos_text_r(cv, &fos_font_md, rx, base, b, C_TEXT3, OPAQUE, 0);
            break;
    }
}

void page_draw()
{
    const struct item *items = pages[page].items;
    int n = pages[page].n;
    int what = ui_clobbered ? D_ALL : pg_dirty;
    pg_dirty = 0;
    struct fos_canvas save = *cv;
    if (what & D_ALL)
    {
        ui_clobbered = 0;
        ui_damage_all();
        ui_bg_restore(0, 0, FOS_W, FOS_H);
        what = D_LIST | D_PREV | D_HELP;
    }
    else
    {
        /* only the parts that change, each from the background */
        if (what & D_LIST) ui_bg_restore(0, LIST_RECT_Y0, PV_X - 4, LIST_RECT_Y1 - LIST_RECT_Y0);
        if (what & D_PREV) ui_bg_restore(PV_X, PV_Y, PV_W, PV_H);
        if (what & D_HELP) ui_bg_restore(0, HELP_RECT_Y0, FOS_W, HINTS_Y - HELP_RECT_Y0);
    }
    if (what & D_PREV)
    {
        fos_clip(cv, PV_X, PV_Y, PV_X + PV_W, PV_Y + PV_H);
        if (page == 0) preview_finder();
        else if (page == 1) preview_lens();
        else if (page == PAGE_SCREEN) preview_chart();
        else if (items[page_sel].setting == -3 && items[page_sel].kind == IT_INFO) preview_support();
        else preview_about();
        *cv = save;
    }
    if (what & D_HELP)
    {
        /* help for the selected row, fading in */
        float a = clampf(help_fade / 260.0f, 0, 1);
        if (!ui_toast_up())
            fos_text(cv, &fos_font_sm, P_X + 22, HINTS_Y - 14, items[page_sel].help, C_TEXT3, (int) (ease_out(a) * 256), 0);
    }
    if (!(what & D_LIST)) return;
    fos_clip(cv, 0, P_LIST_Y - 2, PV_X - 4, P_LIST_Y + P_ROWS * P_ROW_H + 2);
    float top = page_scroll.x;
    row_highlight(P_X, P_W, P_LIST_Y + (page_hl.x - top) * P_ROW_H, P_ROW_H);
    for (int i = 0; i < n; i++)
    {
        float y = P_LIST_Y + (i - top) * P_ROW_H;
        if (y < P_LIST_Y - P_ROW_H || y > P_LIST_Y + P_ROWS * P_ROW_H) continue;
        page_row(&items[i], i, (int) (y + 0.5f), i == page_sel);
        if (i < n - 1 && i != page_sel && i + 1 != page_sel)
            fos_fill(cv, P_X + 22, (int) (y + 0.5f) + P_ROW_H, P_W - 44, 1, FC(RAMP_GRAY, 22));
    }
    *cv = save;
    /* more below / above */
    if (page_top + P_ROWS < n)
        fos_tri(cv, P_X + P_W / 2, P_LIST_Y + P_ROWS * P_ROW_H + 8, 8, 1, C_TEXT3, OPAQUE);
}

/* ---------------------------------------------------------------- the roll */

static struct spring dial;      /* frames shown on the counter */
static int asking_rewind;
static struct spring sheet;
static int rewinding, rewind_t;
static int rewind_then;                 /* after rewinding: 1 develop it, 0 load a new roll */
static int rewind_number;
static int roll_sheet_drawn;            /* the last frame had the sheet on it */

#define DIAL_CX  176
#define DIAL_CY  244
#define DIAL_R   118

static void roll_bake()
{
    ui_bg_plain();
    ui_to_bg(1);
    ui_status_bar("ROLL");
    struct hint h1[] = { { "SET", "Rewind roll" }, { "MENU", "Back" } };
    struct hint h2[] = { { "SET", "Load film" }, { "MENU", "Back" } };
    if (ui_roll.loaded) ui_hints(h1, 2); else ui_hints(h2, 2);
    ui_to_bg(0);
}

void roll_enter(int arg)
{
    fos_port_roll(&ui_roll);
    dial.x = -1.5f; dial.v = 0;     /* from "S", like a fresh counter */
    roll_sheet_drawn = 0;
    asking_rewind = arg == 1 && ui_roll.loaded;     /* the roll has just been finished */
    sheet.x = 0; sheet.v = 0;
    rewinding = 0;
    roll_bake();
}

void roll_key(int k)
{
    if (rewinding) return;
    if (asking_rewind)
    {
        if (k == FK_SET || k == FK_INFO)
        {
            asking_rewind = 0;
            rewinding = 1;
            rewind_t = 0;
            rewind_then = k == FK_SET;
            rewind_number = ui_roll.number;
            fos_port_action(FA_REWIND, 0, 0);
        }
        else if (k == FK_MENU) asking_rewind = 0;
        ui_damage_all();
        return;
    }
    switch (k)
    {
        case FK_SET:
            if (ui_roll.loaded) asking_rewind = 1;
            else ui_go(SCR_SHELF, 1, GO_PUSH);
            break;
        case FK_MENU:
            ui_go(SCR_HOME, H_FILM, GO_POP);
            break;
        case FK_HOME: case FK_PLAY:
            ui_leave();
            break;
    }
    ui_damage_all();
}

int roll_update(int dt)
{
    int moving = 0;
    float target = ui_roll.loaded ? ui_roll.shot : -1.5f;
    if (rewinding)
    {
        rewind_t += dt;
        target = -1.5f;
        moving = 1;
        if (rewind_t > 1500)
        {
            fos_port_roll(&ui_roll);
            if (rewind_then)
            {
                dark_queue_clear();
                dark_queue_add(rewind_number);
                ui_go(SCR_DEVELOP, 0, GO_FADE);
            }
            else ui_go(SCR_SHELF, 1, GO_PUSH);
            return 1;
        }
    }
    moving |= spring_step(&dial, target, dt, rewinding ? 1.2f : 0.9f, rewinding ? 1.0f : 0.78f);
    moving |= spring_step(&sheet, asking_rewind ? 1 : 0, dt, 3.0f, 0.95f);
    if (moving) ui_damage_all();
    return moving;
}

/* the box the dial turns in */
#define DIAL_BOX_X0 (DIAL_CX - DIAL_R - 18)
#define DIAL_BOX_X1 (DIAL_CX + DIAL_R + 18)
#define DIAL_BOX_Y0 (DIAL_CY - DIAL_R - 22)
#define DIAL_BOX_Y1 (DIAL_CY + DIAL_R + 18)

/* the frame counter: a dial of numbers turning under a fixed mark, like
 * the little window on top of a film camera */
static void counter_dial(float frames)
{
    int cx = DIAL_CX * 256, cy = DIAL_CY * 256;
    fos_disc(cv, cx, cy, (DIAL_R + 14) * 256, FC(RAMP_GRAY, 15), OPAQUE);
    fos_disc(cv, cx, cy, DIAL_R * 256, FC(RAMP_METAL, 26), OPAQUE);
    fos_ring(cv, cx, cy, DIAL_R * 256, 512, FC(RAMP_METAL, 60), OPAQUE);
    fos_ring(cv, cx, cy, (DIAL_R - 30) * 256, 256, FC(RAMP_METAL, 40), OPAQUE);
    /* 7.5 degrees a frame; frame "frames" sits at the top */
    const int per = 65536 * 75 / 3600;
    for (int f = -2; f <= 40; f++)
    {
        float rel = f - frames;
        if (absf(rel) > 22) continue;
        int a = -16384 + (int) (rel * per);
        int r = f % 2 == 0 || f < 0 ? DIAL_R - 16 : DIAL_R - 10;
        int x = cx + fos_cos(a) * r / 16, y = cy + fos_sin(a) * r / 16;
        float near = clampf(1 - absf(rel) / 3.0f, 0, 1);
        if (f == -2)
            fos_text_c(cv, &fos_font_mdb, x >> 8, (y >> 8) + 7, "S", FC(RAMP_RED, 140 + (int) (near * 40)), OPAQUE, 0);
        else if (f >= 0 && f % 2 == 0)
        {
            char b[4];
            snprintf(b, sizeof(b), "%d", f);
            fcol c = near > 0.5f ? C_TEXT : FC(RAMP_GRAY, 120 + (int) (near * 100));
            fos_text_c(cv, &fos_font_mdb, x >> 8, (y >> 8) + 7, b, c, OPAQUE, 0);
        }
        else if (f > 0)
            fos_disc(cv, x, y, 2 * 256, FC(RAMP_GRAY, 120), OPAQUE);
        int t0 = DIAL_R - 4, t1 = DIAL_R;
        fos_line(cv, cx + fos_cos(a) * t0 / 16, cy + fos_sin(a) * t0 / 16, cx + fos_cos(a) * t1 / 16,
                 cy + fos_sin(a) * t1 / 16, 300, FC(RAMP_METAL, 90), OPAQUE);
    }
    /* the fixed mark */
    fos_tri(cv, DIAL_CX, DIAL_CY - DIAL_R - 6, 12, 1, C_ACCENT, OPAQUE);
    /* the middle: what the counter means */
    char b[16];
    int shown = (int) (frames + 0.5f);
    if (frames < -0.75f) snprintf(b, sizeof(b), "S");
    else snprintf(b, sizeof(b), "%d", shown < 0 ? 0 : shown);
    fos_text_c(cv, &fos_font_num, DIAL_CX, DIAL_CY + 26, b, C_TEXT, OPAQUE, 0);
    fos_text_c(cv, &fos_font_xs, DIAL_CX, DIAL_CY + 52, "FRAMES", C_TEXT3, OPAQUE, 48);
}

void roll_draw()
{
    if (!ui_clobbered && sheet.x <= 0 && !roll_sheet_drawn && !rewinding)
    {
        /* only the dial turns */
        struct fos_canvas save = *cv;
        ui_bg_restore(DIAL_BOX_X0, DIAL_BOX_Y0, DIAL_BOX_X1 - DIAL_BOX_X0, DIAL_BOX_Y1 - DIAL_BOX_Y0);
        fos_clip(cv, DIAL_BOX_X0, DIAL_BOX_Y0, DIAL_BOX_X1, DIAL_BOX_Y1);
        counter_dial(dial.x);
        *cv = save;
        return;
    }
    ui_clobbered = 0;
    roll_sheet_drawn = sheet.x > 0;
    ui_bg_restore(0, 0, FOS_W, FOS_H);
    counter_dial(dial.x);
    int x = 336;
    char b[96];
    if (!ui_roll.loaded)
    {
        fos_text(cv, &fos_font_xs, x, 96, "NO ROLL", C_ACCENT, OPAQUE, 64);
        fos_text(cv, &fos_font_lg, x, 132, "The camera is empty", C_TEXT, OPAQUE, 0);
        fos_text(cv, &fos_font_sm, x, 160, "Load a roll from the film shelf.", C_TEXT3, OPAQUE, 0);
        return;
    }
    const struct fos_film *f = &fos_films[ui_roll.film];
    snprintf(b, sizeof(b), "ROLL %03d", ui_roll.number);
    fos_text(cv, &fos_font_xs, x, 96, b, C_ACCENT, OPAQUE, 64);
    fos_text(cv, &fos_font_lg, x, 132, f->name, C_TEXT, OPAQUE, 0);
    snprintf(b, sizeof(b), "%s " T_DOT " ISO %d " T_DOT " %d exposures", f->process, f->box_iso, ui_roll.exposures);
    fos_text(cv, &fos_font_sm, x, 158, b, C_TEXT2, OPAQUE, 0);
    if (ui_roll.loaded_at[0])
    {
        snprintf(b, sizeof(b), "Loaded %s", ui_roll.loaded_at);
        fos_text(cv, &fos_font_sm, x, 180, b, C_TEXT3, OPAQUE, 0);
    }

    /* the last frames, newest first */
    int y = 220;
    fos_text(cv, &fos_font_xs, x, y, "LAST FRAMES", C_TEXT3, OPAQUE, 48);
    fos_fill(cv, x, y + 8, 340, 1, C_LINE);
    y += 34;
    if (!ui_roll.nrecent)
        fos_text(cv, &fos_font_sm, x, y, "Nothing shot yet " T_MDASH " the roll is fresh.", C_TEXT3, OPAQUE, 0);
    for (int i = 0; i < ui_roll.nrecent && i < FOS_RECENT; i++, y += 30)
    {
        snprintf(b, sizeof(b), "%d", ui_roll.recent[i].no);
        fos_text_r(cv, &fos_font_mdb, x + 30, y, b, i == 0 ? C_TEXT : C_TEXT2, OPAQUE, 0);
        fos_text(cv, &fos_font_md, x + 54, y, ui_roll.recent[i].time, C_TEXT2, OPAQUE, 0);
        snprintf(b, sizeof(b), "f/%s", ui_roll.recent[i].fstop);
        fos_text(cv, &fos_font_md, x + 140, y, b, C_TEXT3, OPAQUE, 0);
    }

    if (rewinding)
    {
        float t = clampf(rewind_t / 900.0f, 0, 1);
        fos_text_c(cv, &fos_font_lg, 360, 420, "Rewinding" T_ELLIPSIS, FC(RAMP_GRAY, (int) (240 * ease_out(t))), OPAQUE, 0);
    }
    char body[96];
    int left = ui_roll.exposures - ui_roll.shot;
    if (left > 0)
    {
        snprintf(b, sizeof(b), "Rewind roll %03d?", ui_roll.number);
        snprintf(body, sizeof(body), "%d frames stay unexposed. Develop it now, or load a new roll first.", left);
    }
    else
    {
        snprintf(b, sizeof(b), "Roll %03d is finished", ui_roll.number);
        snprintf(body, sizeof(body), "Rewind it, then develop it now or load a new roll first.");
    }
    ui_sheet3(sheet.x, b, body, "Develop now", "New roll", left > 0 ? "Cancel" : "Not now");
}
