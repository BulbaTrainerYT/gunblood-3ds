#include <3ds.h>
#include <3ds/services/csnd.h>

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "font5x7.h"

#define SW 400
#define SH 240
#define BOT_W 320
#define BOT_X ((SW - BOT_W) / 2)
#define YOU_X 86
#define FOE_X 318
#define FEET_Y g_feet_y
#define CHAMBER_X (BOT_X + 90)
#define CHAMBER_Y 166

enum { ST_TITLE, ST_PICK, ST_COUNT, ST_DUEL, ST_BONUS, ST_RESULT, ST_WIN, ST_RECORDS, ST_BRIEF, ST_PRACTICE, ST_PRAC_PICK };
enum { POS_STAND, POS_LEAN, POS_CROUCH, POS_GROUND, POS_FACE, POS_DEAD };
enum { Z_MISS, Z_LEG, Z_BODY, Z_HEAD };
/* bonusgo: 1 thrown bottles, 2 hanging bottles, 3 birds, 4 thrown knives. */
enum { B_NONE, B_KNIFE, B_BOTTLE, B_BIRD, B_THROW };

static const int k_order[11] = {1, 5, 9, 8, 10, 7, 4, 6, 3, 2, 0};
/* Hanging-bottle swings from the fight script, stage pixels, 26 steps. */
static const short k_px[4][26] = {
	{402, 402, 401, 400, 399, 398, 397, 396, 397, 398, 399, 400, 401, 402, 403, 404, 405, 406, 407, 408, 407, 406, 405, 404, 403, 402},
	{467, 467, 465, 463, 461, 459, 457, 455, 453, 455, 457, 459, 461, 463, 465, 467, 469, 471, 473, 475, 477, 475, 473, 471, 469, 467},
	{503, 503, 503, 503, 503, 503, 505, 507, 509, 511, 517, 523, 529, 535, 535, 535, 535, 535, 533, 531, 529, 527, 521, 515, 509, 503},
	{375, 375, 376, 377, 378, 379, 380, 381, 382, 383, 382, 381, 380, 379, 378, 377, 376, 375, 374, 373, 372, 371, 372, 373, 374, 375}
};
static const short k_py[4][26] = {
	{-55, -55, -56, -57, -58, -59, -62, -65, -68, -71, -76, -81, -86, -91, -89, -87, -85, -83, -80, -77, -74, -71, -67, -63, -59, -55},
	{-120, -120, -119, -118, -117, -116, -115, -114, -113, -114, -115, -116, -117, -118, -119, -120, -119, -118, -117, -116, -115, -116, -117, -118, -119, -120},
	{-145, -145, -143, -141, -139, -137, -134, -131, -128, -125, -120, -115, -110, -105, -106, -107, -108, -109, -113, -117, -121, -125, -130, -135, -140, -145},
	{10, 10, 20, 30, 38, 46, 52, 58, 54, 50, 46, 42, 38, 32, 26, 20, 14, 8, 2, -4, -10, -8, -6, -2, 4, 10}
};

typedef struct {
	u8 *px;
	int w, h;
	int ok;
} Img;

typedef struct {
	s16 *data;
	u32 samples;
	ndspWaveBuf buf;
	int ch;
	int ok;
} Sfx;

typedef struct {
	float x, y, vx, vy;
	int life;
	int glass;
} Drop;

typedef struct {
	float x, y, vx, vy, rot;
	int state; /* 0 empty, 1 in flight, 2 smashed, 3 stuck, 4 hanging, 7 falling */
	int knife;
	int path;
	int age;
	int stuck; /* 1: knife is a child of a body part, the way upbody.knife is */
	int atype;
	int aarm; /* 1: pinned to an arm bone rather than a body part */
	int abone;
	int aflags;
	int slx, sly; /* feet-relative fallback so a pinned knife cannot hang in the air */
	float lx, ly, atx, aty, aang;
} Bottle;

typedef struct {
	float x, y, vx, vy, rot;
	int live, drop, landed, wing;
} Flyer;

typedef struct {
	float x, y, vx, vy;
	int live;
	int from_you;
} Shot;

static u8 g_scene[SW * SH * 4];
static Img g_body[11], g_flash, g_prop_bot, g_prop_knife, g_prop_smash, g_prop_bird[4], g_tree, g_stylus, g_paper, g_prac;
static Img g_up[11], g_low[11], g_gunarm, g_prop_hold[2];
static short g_up_ox[11], g_up_oy[11], g_lo_ox[11], g_lo_oy[11];
static short g_gun_ox, g_gun_oy, g_hold_ox[2], g_hold_oy[2];
static float *g_arm_m;
static int g_arm_n, g_arm_nb, g_arms_ok;
static u16 *g_title;
static Sfx sfx_gun, sfx_cock, sfx_dry, sfx_hit, sfx_fall, sfx_heart, sfx_smash, sfx_click;
static Sfx sfx_chime, sfx_monitor, sfx_throw, sfx_knife, sfx_quack, sfx_whiz, sfx_spin, sfx_tick, sfx_music;
static Sfx sfx_throwv[4];
static Sfx sfx_stab[3];
static int g_csnd, g_audio, g_music, g_asleep, g_sound_cut;
static aptHookCookie g_apt_cookie;
static int g_state, g_level, g_you, g_foe, g_bonus, g_bonuslevel;
static int g_practice, g_endless, g_prac_i, g_force_bonus, g_prac_you, g_you_main, g_you_saved;
static int g_end_best[2][3];
static int g_hp, g_ehp, g_ammo, g_eammo;
static int g_shots, g_hits, g_time_ms, g_dry_ms, g_bonusfail, g_died;
static int g_banked, g_draw;
static int g_time_pts, g_acc_pts, g_life_pts, g_total, g_round_add;
static int g_diff; /* 0 easy, 1 normal, 2 hard. Normal is the source fight. */
static int g_title_i; /* 0 start, 1 difficulty, 2 records */
static int g_mult;
static int g_best_ms[9];
static int g_best_score, g_best_run, g_run_ms, g_wins[3];
static float g_toss_k = 0.65f;
static int g_down_you, g_down_foe;
static int g_aim_x = 200, g_aim_y = 120;
static int g_muzz_x, g_muzz_y;
static float g_foe_x = 86, g_foe_y = 140;
static int g_hold_ms, g_beat;
static int g_flash_you, g_flash_foe;
static int g_cool_you, g_cool_foe, g_foe_wait;
static int g_won;
static u64 g_prev;
static int g_pos_you, g_pos_foe;
static float g_xvel_you, g_xvel_foe;
static float g_slide_you, g_slide_foe;
static Drop g_drop[48];
static Bottle g_bot[8];
static Flyer g_bird[6];
static Shot g_shot[8];
static int g_spawned, g_broke, g_spawn_ms;
static int g_place_you, g_place_foe, g_arm, g_throw_queued, g_bake_foe;
static int g_hat_you; /* shot off once, stays off for the rest of a campaign run */
static int g_hat_hold;
static int g_feet_y = 198;
static int g_sky = 148, g_road = 200;
static float g_map_ox, g_map_sx, g_map_oy, g_map_sy;
static u32 g_rng = 0x6d2b79f5u;
static int g_acc;
static float g_spread;

#define RIG_FRAMES 320
#define RIG_MAXPL 16

typedef struct {
	u8 *px;
	int w, h;
	int ox, oy;
} RigImg;

typedef struct {
	u8 type, flags;
	float a, b, c, d, tx, ty;
} Place;

typedef struct {
	int n;
	Place p[RIG_MAXPL];
} RigFr;

static u8 *g_rigbuf;
static RigImg g_rimg[96];
static int g_look[9][12];
static RigFr g_rfr[RIG_FRAMES];
static float g_muz_dx, g_muz_dy;
static int g_rig_ok;
static int g_fr_you, g_fr_foe;
static int g_play_you, g_play_foe;
static int g_hold_you, g_hold_foe;

static int rnd(int n)
{
	g_rng = g_rng * 1664525u + 1013904223u;
	if (n <= 1)
		return 0;
	return (int)((g_rng >> 16) % (u32)n);
}

static int you_feet(void);
static int foe_feet(void);
static void note_target(void);

static void plot(int x, int y, int r, int g, int b, int a)
{
	u8 *p;
	if ((unsigned)x >= SW || (unsigned)y >= SH || a < 40)
		return;
	p = g_scene + ((y * SW + x) * 4);
	p[0] = (u8)r;
	p[1] = (u8)g;
	p[2] = (u8)b;
	p[3] = 255;
}

static void fill(int x, int y, int w, int h, int r, int g, int b)
{
	int yy, xx;
	for (yy = 0; yy < h; yy++)
		for (xx = 0; xx < w; xx++)
			plot(x + xx, y + yy, r, g, b, 255);
}

static void draw_glyph(int x, int y, char ch, int scale, int r, int g, int b)
{
	const unsigned char *rows;
	int row, col;
	if (ch < 32 || ch > 90)
		ch = ' ';
	rows = font5x7[ch - 32];
	for (row = 0; row < 7; row++) {
		unsigned bits = rows[row];
		for (col = 0; col < 5; col++) {
			if (bits & (1u << (4 - col)))
				fill(x + col * scale, y + row * scale, scale, scale, r, g, b);
		}
	}
}

static void draw_text(int x, int y, const char *s, int scale, int r, int g, int b)
{
	for (; *s; s++) {
		char c = *s;
		if (c >= 'a' && c <= 'z')
			c = (char)(c - 32);
		draw_glyph(x, y, c, scale, r, g, b);
		x += 6 * scale;
	}
}

static void draw_text_c(int y, const char *s, int scale, int r, int g, int b)
{
	draw_text((SW - (int)strlen(s) * 6 * scale) / 2, y, s, scale, r, g, b);
}

static void line(int x0, int y0, int x1, int y1, int r, int g, int b)
{
	int dx = abs(x1 - x0), sx = x0 < x1 ? 1 : -1;
	int dy = -abs(y1 - y0), sy = y0 < y1 ? 1 : -1;
	int err = dx + dy, n = 0;
	for (;;) {
		plot(x0, y0, r, g, b, 255);
		if (x0 == x1 && y0 == y1 || ++n > 500)
			break;
		{
			int e2 = 2 * err;
			if (e2 >= dy) {
				err += dy;
				x0 += sx;
			}
			if (e2 <= dx) {
				err += dx;
				y0 += sy;
			}
		}
	}
}

static bool load_rgba(const char *path, Img *s)
{
	u16 w, h;
	FILE *f = fopen(path, "rb");
	memset(s, 0, sizeof(*s));
	if (!f)
		return false;
	if (fread(&w, 2, 1, f) != 1 || fread(&h, 2, 1, f) != 1 || !w || !h || w > 400 || h > 240) {
		fclose(f);
		return false;
	}
	s->px = malloc((size_t)w * h * 4);
	if (!s->px || fread(s->px, 1, (size_t)w * h * 4, f) != (size_t)w * h * 4) {
		free(s->px);
		s->px = NULL;
		fclose(f);
		return false;
	}
	fclose(f);
	s->w = w;
	s->h = h;
	s->ok = 1;
	return true;
}

static u16 *load_565(const char *path)
{
	u16 w, h, *p;
	FILE *f = fopen(path, "rb");
	if (!f)
		return NULL;
	if (fread(&w, 2, 1, f) != 1 || fread(&h, 2, 1, f) != 1 || w != SW || h != SH) {
		fclose(f);
		return NULL;
	}
	p = malloc((size_t)SW * SH * 2);
	if (!p || fread(p, 2, (size_t)SW * SH, f) != (size_t)SW * SH) {
		free(p);
		fclose(f);
		return NULL;
	}
	fclose(f);
	return p;
}

static bool load_sfx(Sfx *s, const char *path, int ch)
{
	FILE *f;
	long sz;
	memset(s, 0, sizeof(*s));
	s->ch = ch;
	f = fopen(path, "rb");
	if (!f)
		return false;
	fseek(f, 0, SEEK_END);
	sz = ftell(f);
	fseek(f, 0, SEEK_SET);
	if (sz < 2) {
		fclose(f);
		return false;
	}
	s->data = linearAlloc((size_t)sz);
	if (!s->data || fread(s->data, 1, (size_t)sz, f) != (size_t)sz) {
		fclose(f);
		return false;
	}
	fclose(f);
	s->samples = (u32)(sz / 2);
	s->ok = 1;
	GSPGPU_FlushDataCache(s->data, (u32)sz);
	return true;
}

static void play_sfx_at(Sfx *s, float vol)
{
	u32 bytes;
	if (!s->ok || (!g_csnd && !g_audio))
		return;
	if (vol < 0.f)
		vol = 0.f;
	if (vol > 1.f)
		vol = 1.f;
	bytes = s->samples * 2;
	GSPGPU_FlushDataCache(s->data, bytes);
	if (g_csnd) {
		csndPlaySound(8 + (s->ch & 15), SOUND_FORMAT_16BIT | SOUND_ONE_SHOT,
			22050, vol, 0.0f, s->data, s->data, bytes);
		return;
	}
	ndspChnReset(s->ch);
	ndspChnSetInterp(s->ch, NDSP_INTERP_LINEAR);
	ndspChnSetRate(s->ch, 22050.f);
	ndspChnSetFormat(s->ch, NDSP_FORMAT_MONO_PCM16);
	{
		float mix[12];
		memset(mix, 0, sizeof(mix));
		mix[0] = mix[1] = vol;
		ndspChnSetMix(s->ch, mix);
	}
	s->buf.data_pcm16 = s->data;
	s->buf.nsamples = s->samples;
	s->buf.looping = false;
	s->buf.status = NDSP_WBUF_FREE;
	ndspChnWaveBufAdd(s->ch, &s->buf);
}

static void play_sfx(Sfx *s)
{
	play_sfx_at(s, 1.f);
}

static void music_start(void)
{
	u32 bytes;
	if (g_music || !sfx_music.ok || (!g_csnd && !g_audio))
		return;
	bytes = sfx_music.samples * 2;
	GSPGPU_FlushDataCache(sfx_music.data, bytes);
	g_music = 1;
	if (g_csnd) {
		csndPlaySound(22, SOUND_FORMAT_16BIT | SOUND_REPEAT, 22050, 0.55f, 0.0f,
			sfx_music.data, sfx_music.data, bytes);
		return;
	}
	ndspChnReset(22);
	ndspChnSetInterp(22, NDSP_INTERP_LINEAR);
	ndspChnSetRate(22, 22050.f);
	ndspChnSetFormat(22, NDSP_FORMAT_MONO_PCM16);
	{
		float mix[12];
		memset(mix, 0, sizeof(mix));
		mix[0] = mix[1] = 0.55f;
		ndspChnSetMix(22, mix);
	}
	sfx_music.buf.data_pcm16 = sfx_music.data;
	sfx_music.buf.nsamples = sfx_music.samples;
	sfx_music.buf.looping = true;
	sfx_music.buf.status = NDSP_WBUF_FREE;
	ndspChnWaveBufAdd(22, &sfx_music.buf);
}

static void music_stop(void)
{
	if (!g_music)
		return;
	g_music = 0;
	if (g_csnd) {
		CSND_SetPlayStateR(22, 0);
		csndExecCmds(true);
		return;
	}
	ndspChnWaveBufClear(22);
}

/* CSND keeps playing after Home or a closed lid unless the channels are cut.
   The command buffer is already unmapped on exit, and after the first cut,
   so a second halt is a write to nothing. */
static void sound_halt(void)
{
	int ch;
	g_music = 0;
	if (g_sound_cut)
		return;
	g_sound_cut = 1;
	if (g_csnd) {
		for (ch = 0; ch < 32; ch++)
			CSND_SetPlayStateR((u32)ch, 0);
		csndExecCmds(true);
	}
	if (g_audio) {
		for (ch = 0; ch < 24; ch++)
			ndspChnWaveBufClear(ch);
	}
}

static void apt_event(APT_HookType hook, void *param)
{
	(void)param;
	if (hook == APTHOOK_ONSUSPEND || hook == APTHOOK_ONSLEEP) {
		g_asleep = 1;
		sound_halt();
	} else if (hook == APTHOOK_ONRESTORE || hook == APTHOOK_ONWAKEUP) {
		g_asleep = 0;
		g_sound_cut = 0;
	} else if (hook == APTHOOK_ONEXIT) {
		g_asleep = 1;
		g_music = 0;
	}
}

static void fb_fill(u8 *fb, int dst_w, int x, int y, int w, int h, int r, int g, int b)
{
	int yy, xx;
	for (yy = 0; yy < h; yy++) {
		int py = y + yy;
		if ((unsigned)py >= (unsigned)SH)
			continue;
		for (xx = 0; xx < w; xx++) {
			int px = x + xx;
			u32 o;
			if ((unsigned)px >= (unsigned)dst_w)
				continue;
			o = ((u32)px * SH + (SH - 1 - (u32)py)) * 3;
			fb[o] = (u8)b;
			fb[o + 1] = (u8)g;
			fb[o + 2] = (u8)r;
		}
	}
}

static void fb_chambers(u8 *fb, int dst_w, int x, int y, int n, int pitch, int s)
{
	int i;
	for (i = 0; i < 6; i++) {
		int on = i < n;
		fb_fill(fb, dst_w, x + i * pitch, y, s, s, on ? 40 : 210, on ? 40 : 210, on ? 40 : 210);
	}
}

static void fb_life(u8 *fb, int dst_w, int x, int y, int hp, int inner, int bar_h)
{
	int w = hp * inner / 100;
	if (w < 0)
		w = 0;
	if (w > inner)
		w = inner;
	fb_fill(fb, dst_w, x, y, inner + 4, bar_h, 12, 8, 8);
	fb_fill(fb, dst_w, x + 2, y + 2, inner, bar_h - 4, 72, 16, 14);
	if (w > 0)
		fb_fill(fb, dst_w, x + 2, y + 2, w, bar_h - 4, 196, 24, 18);
}

/* Meters are painted per screen. The scene no longer carries them, so the
   bottom window cannot clip a bar that was drawn for the wide screen. */
static void paint_meters(u8 *fb, int dst_w, int full)
{
	if (full) {
		fb_life(fb, dst_w, 8, 8, g_hp, 56, 10);
		fb_chambers(fb, dst_w, 8, SH - 16, g_ammo, 10, 7);
		if (!g_bonus) {
			fb_life(fb, dst_w, SW - 68, 8, g_ehp, 56, 10);
			fb_chambers(fb, dst_w, SW - 68, SH - 16, g_eammo, 10, 7);
		}
		return;
	}
	/* Health stays in the top corners. Bullets sit in one row at the
	   bottom, inside the hold box, with a gap so the pips do not run
	   together or off the edge. */
	fb_life(fb, dst_w, 6, 4, g_hp, 44, 10);
	fb_chambers(fb, dst_w, 8, SH - 14, g_ammo, 8, 6);
	if (!g_bonus) {
		fb_life(fb, dst_w, dst_w - 54, 4, g_ehp, 44, 10);
		fb_chambers(fb, dst_w, dst_w - 54, SH - 14, g_eammo, 8, 6);
	}
}

static int meters_up(void)
{
	return g_state == ST_BRIEF || g_state == ST_COUNT || g_state == ST_DUEL
		|| g_state == ST_BONUS || g_state == ST_RESULT || g_state == ST_WIN;
}

static void present_screen(gfxScreen_t scr, int dst_w)
{
	int x, y;
	u8 *fb = gfxGetFramebuffer(scr, GFX_LEFT, NULL, NULL);
	for (y = 0; y < SH; y++) {
		for (x = 0; x < dst_w; x++) {
			int sx = x * SW / dst_w;
			u8 *s = g_scene + ((y * SW + sx) * 4);
			u32 off = ((u32)x * SH + (SH - 1 - (u32)y)) * 3;
			fb[off] = s[2];
			fb[off + 1] = s[1];
			fb[off + 2] = s[0];
		}
	}
	if (dst_w == SW && meters_up() && g_state != ST_RESULT && g_state != ST_WIN)
		paint_meters(fb, dst_w, 1);
}

/* Minigames are wider than the touch screen. Fit the whole scene on the
   bottom only, evenly, so the tree stays in frame without stretching the
   top row. Duels stay 1:1. */
static int bottom_zoomed(void)
{
	return g_state == ST_BONUS
		|| (g_bonus && (g_state == ST_BRIEF || g_state == ST_RESULT));
}

static int zoom_dh(void)
{
	return SH * BOT_W / SW;
}

static int zoom_sy(int sy)
{
	return (SH - zoom_dh()) / 2 + sy * zoom_dh() / SH;
}

static void fb_glyph(u8 *fb, int x, int y, char ch, int scale, int r, int g, int b)
{
	const unsigned char *rows;
	int row, col;
	if (ch >= 'a' && ch <= 'z')
		ch = (char)(ch - 32);
	if (ch < 32 || ch > 90)
		ch = ' ';
	rows = font5x7[ch - 32];
	for (row = 0; row < 7; row++) {
		unsigned bits = rows[row];
		for (col = 0; col < 5; col++)
			if (bits & (1u << (4 - col)))
				fb_fill(fb, BOT_W, x + col * scale, y + row * scale, scale, scale, r, g, b);
	}
}

static void fb_text(u8 *fb, int x, int y, const char *s, int scale, int r, int g, int b)
{
	for (; *s; s++) {
		fb_glyph(fb, x, y, *s, scale, r, g, b);
		x += 6 * scale;
	}
}

/* Redraw a line at full pixel size on the touch screen. The scaled scene
   copy would otherwise leave it smaller than the top screen. */
static void fb_center_text(u8 *fb, int scene_y, const char *s, int scale, int r, int g, int b, int max_w, int clear, int cr, int cg, int cb)
{
	int n = (int)strlen(s);
	int w, h, x, y;
	if (max_w > BOT_W - 8)
		max_w = BOT_W - 8;
	while (scale > 1 && n * 6 * scale > max_w)
		scale--;
	w = n * 6 * scale;
	h = 7 * scale;
	x = (BOT_W - w) / 2;
	y = zoom_sy(scene_y);
	if (clear)
		fb_fill(fb, BOT_W, x - 2, y - 1, w + 4, h + 2, cr, cg, cb);
	fb_text(fb, x, y, s, scale, r, g, b);
}

static void fb_plot(u8 *fb, int x, int y, int r, int g, int b)
{
	u32 off;
	if ((unsigned)x >= (unsigned)BOT_W || (unsigned)y >= (unsigned)SH)
		return;
	off = ((u32)x * SH + (SH - 1 - (u32)y)) * 3;
	fb[off] = (u8)b;
	fb[off + 1] = (u8)g;
	fb[off + 2] = (u8)r;
}

static void fb_line(u8 *fb, int x0, int y0, int x1, int y1, int r, int g, int b)
{
	int dx = abs(x1 - x0), sx = x0 < x1 ? 1 : -1;
	int dy = -abs(y1 - y0), sy = y0 < y1 ? 1 : -1;
	int err = dx + dy, n = 0;
	for (;;) {
		fb_plot(fb, x0, y0, r, g, b);
		if ((x0 == x1 && y0 == y1) || ++n > 400)
			break;
		{
			int e2 = 2 * err;
			if (e2 >= dy) {
				err += dy;
				x0 += sx;
			}
			if (e2 <= dx) {
				err += dx;
				y0 += sy;
			}
		}
	}
}

static void paint_zoom_aim(u8 *fb)
{
	float ox, oy, dx, dy, len;
	int x1, y1, i, ax, ay;
	if (g_state != ST_BONUS)
		return;
	ox = (float)g_muzz_x;
	oy = (float)g_muzz_y;
	dx = (float)g_aim_x - ox;
	dy = (float)g_aim_y - oy;
	len = hypotf(dx, dy);
	if (len < 1.f)
		len = 1.f;
	dx /= len;
	dy /= len;
	x1 = (int)(ox + dx * 420.f);
	y1 = (int)(oy + dy * 420.f);
	fb_line(fb, g_muzz_x * BOT_W / SW, zoom_sy(g_muzz_y), x1 * BOT_W / SW, zoom_sy(y1), 170, 36, 36);
	ax = g_aim_x * BOT_W / SW;
	ay = zoom_sy(g_aim_y);
	for (i = -7; i <= 7; i++) {
		fb_plot(fb, ax + i, ay, 210, 30, 30);
		fb_plot(fb, ax, ay + i, 210, 30, 30);
	}
}

static void paint_zoom_text(u8 *fb)
{
	if (g_state == ST_BONUS) {
		const char *word = "BOTTLES";
		if (g_bonus == B_THROW)
			word = "KNIVES";
		else if (g_bonus == B_BIRD)
			word = "BIRDS";
		fb_center_text(fb, 28, word, 3, 170, 40, 28, 280, 0, 0, 0, 0);
		return;
	}
	if (g_state == ST_BRIEF) {
		const char *title = "BONUS ROUND 1";
		const char *line = "SHOOT THE BOTTLES";
		if (g_bonus == B_BOTTLE) {
			title = "BONUS ROUND 2";
		} else if (g_bonus == B_BIRD) {
			title = "BONUS ROUND 3";
			line = "SHOOT THE BIRDS";
		} else if (g_bonus == B_THROW) {
			title = "BONUS ROUND 4";
			line = "SHOOT THE KNIVES";
		}
		fb_center_text(fb, 48, title, 3, 0, 120, 0, 210, 1, 255, 255, 204);
		fb_center_text(fb, 84, line, 3, 20, 20, 20, 210, 1, 255, 255, 204);
		fb_center_text(fb, 112, "DO NOT SHOOT THE ASSISTANT", 2, 20, 20, 20, 210, 1, 255, 255, 204);
		fb_center_text(fb, 152, "START ROUND", 2, 40, 40, 30, 116, 1, 255, 255, 220);
	}
}

static void present_bottom(void)
{
	int x, y, zoom;
	u8 *fb = gfxGetFramebuffer(GFX_BOTTOM, GFX_LEFT, NULL, NULL);
	zoom = bottom_zoomed();
	if (zoom) {
		int dh = zoom_dh();
		int oy = (SH - dh) / 2;
		for (y = 0; y < SH; y++) {
			int sy0, sy1;
			if (y < oy || y >= oy + dh) {
				int sky = y < oy;
				for (x = 0; x < BOT_W; x++) {
					u32 off = ((u32)x * SH + (SH - 1 - (u32)y)) * 3;
					fb[off] = sky ? 246 : 244;
					fb[off + 1] = sky ? 250 : 246;
					fb[off + 2] = sky ? 252 : 246;
				}
				continue;
			}
			sy0 = (y - oy) * SH / dh;
			sy1 = (y + 1 - oy) * SH / dh;
			if (sy1 <= sy0)
				sy1 = sy0 + 1;
			if (sy0 < 0)
				sy0 = 0;
			if (sy1 > SH)
				sy1 = SH;
			for (x = 0; x < BOT_W; x++) {
				int sx0 = x * SW / BOT_W;
				int sx1 = (x + 1) * SW / BOT_W;
				int sy, sx, n = 0, rr = 0, gg = 0, bb = 0;
				u32 off;
				if (sx1 <= sx0)
					sx1 = sx0 + 1;
				if (sx1 > SW)
					sx1 = SW;
				for (sy = sy0; sy < sy1; sy++) {
					u8 *row = g_scene + (sy * SW * 4);
					for (sx = sx0; sx < sx1; sx++) {
						u8 *s = row + sx * 4;
						rr += s[0];
						gg += s[1];
						bb += s[2];
						n++;
					}
				}
				off = ((u32)x * SH + (SH - 1 - (u32)y)) * 3;
				fb[off] = (u8)(bb / n);
				fb[off + 1] = (u8)(gg / n);
				fb[off + 2] = (u8)(rr / n);
			}
		}
		paint_zoom_aim(fb);
		paint_zoom_text(fb);
	} else {
		for (y = 0; y < SH; y++) {
			for (x = 0; x < BOT_W; x++) {
				u8 *s = g_scene + ((y * SW + (x + BOT_X)) * 4);
				u32 off = ((u32)x * SH + (SH - 1 - (u32)y)) * 3;
				fb[off] = s[2];
				fb[off + 1] = s[1];
				fb[off + 2] = s[0];
			}
		}
	}
	if (meters_up())
		paint_meters(fb, BOT_W, 0);
}

static void blit(const Img *s, int x, int y, int flip)
{
	int sy, sx;
	if (!s || !s->ok)
		return;
	for (sy = 0; sy < s->h; sy++) {
		for (sx = 0; sx < s->w; sx++) {
			int si = flip ? (s->w - 1 - sx) : sx;
			const u8 *p = s->px + ((sy * s->w + si) * 4);
			plot(x + sx, y + sy, p[0], p[1], p[2], p[3]);
		}
	}
}

/* Spin a prop around its Flash registration point. Does not touch the rig. */
static void blit_spin(const Img *s, int cx, int cy, float deg, float ox, float oy)
{
	float rad, cs, sn;
	int radp, y, x;
	if (!s || !s->ok)
		return;
	rad = deg * 0.017453292f;
	cs = cosf(rad);
	sn = sinf(rad);
	radp = s->w + s->h;
	for (y = -radp; y <= radp; y++) {
		for (x = -radp; x <= radp; x++) {
			float dx = cs * (float)x + sn * (float)y;
			float dy = -sn * (float)x + cs * (float)y;
			int ix = (int)(dx + ox);
			int iy = (int)(dy + oy);
			const u8 *p;
			if ((unsigned)ix >= (unsigned)s->w || (unsigned)iy >= (unsigned)s->h)
				continue;
			p = s->px + ((iy * s->w + ix) * 4);
			plot(cx + x, cy + y, p[0], p[1], p[2], p[3]);
		}
	}
}

static float rd_f(const u8 *p)
{
	float f;
	memcpy(&f, p, 4);
	return f;
}

static int iround(float v)
{
	return (int)(v + (v >= 0.f ? 0.5f : -0.5f));
}

static int load_rig(void)
{
	FILE *f;
	long sz;
	u8 *buf;
	u32 off;
	int i, t, fr;
	u16 nframes, ntypes, nimages;
	f = fopen("romfs:/rig.bin", "rb");
	if (!f)
		return 0;
	fseek(f, 0, SEEK_END);
	sz = ftell(f);
	fseek(f, 0, SEEK_SET);
	buf = malloc((size_t)sz);
	if (!buf || sz < 64 || fread(buf, 1, (size_t)sz, f) != (size_t)sz) {
		free(buf);
		fclose(f);
		return 0;
	}
	fclose(f);
	if (memcmp(buf, "RIG3", 4) != 0) {
		free(buf);
		return 0;
	}
	nframes = (u16)(buf[4] | (buf[5] << 8));
	ntypes = (u16)(buf[8] | (buf[9] << 8));
	nimages = (u16)(buf[10] | (buf[11] << 8));
	g_muz_dx = rd_f(buf + 12);
	g_muz_dy = rd_f(buf + 16);
	if (nframes != RIG_FRAMES || ntypes != 9 || nimages == 0 || nimages > 96) {
		free(buf);
		return 0;
	}
	for (t = 0; t < 9; t++)
		for (fr = 0; fr < 12; fr++)
			g_look[t][fr] = -1;
	off = 22;
	for (i = 0; i < (int)nimages; i++) {
		u16 w, h;
		s16 ox, oy;
		u8 ty, fm;
		if (off + 10 > (u32)sz) {
			free(buf);
			return 0;
		}
		w = (u16)(buf[off] | (buf[off + 1] << 8));
		h = (u16)(buf[off + 2] | (buf[off + 3] << 8));
		ox = (s16)(buf[off + 4] | (buf[off + 5] << 8));
		oy = (s16)(buf[off + 6] | (buf[off + 7] << 8));
		ty = buf[off + 8];
		fm = buf[off + 9];
		off += 10;
		if (!w || !h || off + (u32)w * h * 4 > (u32)sz) {
			free(buf);
			return 0;
		}
		g_rimg[i].px = buf + off;
		g_rimg[i].w = w;
		g_rimg[i].h = h;
		g_rimg[i].ox = ox;
		g_rimg[i].oy = oy;
		/* Calf and thigh rasters carry a pure-black rectangle behind the
		   limb. It is not part of the shape. */
		if (ty == 1 || ty == 3) {
			u8 *p = g_rimg[i].px;
			u32 n = (u32)w * h, k;
			for (k = 0; k < n; k++, p += 4)
				if (p[0] == 0 && p[1] == 0 && p[2] == 0)
					p[3] = 0;
		}
		if (ty < 9 && fm < 12)
			g_look[ty][fm] = i;
		off += (u32)w * h * 4;
	}
	for (i = 0; i < RIG_FRAMES; i++) {
		int real, k, keep;
		if (off >= (u32)sz) {
			free(buf);
			return 0;
		}
		real = buf[off++];
		keep = real > RIG_MAXPL ? RIG_MAXPL : real;
		g_rfr[i].n = keep;
		for (k = 0; k < real; k++) {
			if (off + 26 > (u32)sz) {
				free(buf);
				return 0;
			}
			if (k < keep) {
				Place *pl = &g_rfr[i].p[k];
				pl->type = buf[off];
				pl->flags = buf[off + 1];
				pl->a = rd_f(buf + off + 2);
				pl->b = rd_f(buf + off + 6);
				pl->c = rd_f(buf + off + 10);
				pl->d = rd_f(buf + off + 14);
				pl->tx = rd_f(buf + off + 18);
				pl->ty = rd_f(buf + off + 22);
			}
			off += 26;
		}
		if (off + 48 > (u32)sz) {
			free(buf);
			return 0;
		}
		off += 48;
	}
	g_rigbuf = buf;
	g_rig_ok = g_rigbuf != NULL;
	return g_rig_ok;
}

static RigImg *skin_img(int type, int skin)
{
	int f = type == 0 ? 0 : skin;
	if (type < 0 || type > 8)
		return NULL;
	if (f > 11)
		f = 11;
	while (f > 0 && g_look[type][f] < 0)
		f--;
	if (f < 0 || g_look[type][f] < 0)
		return NULL;
	return &g_rimg[g_look[type][f]];
}

static int frame_stops(int f1)
{
	switch (f1) {
	case 1: case 175: case 183: case 217:
	case 227: case 252: case 280: case 294:
		return 1;
	}
	return 0;
}

static int frame_branch(int f1, int dead)
{
	switch (f1) {
	case 125: case 160: case 200: case 273: case 287:
		return dead ? 294 : 275;
	case 320:
		return 295;
	}
	return 0;
}

/* Hit clips from the sprite 494 scripts. Standing aim is not one of these. */
static void clip_begin(int foe, int oldpos, int newpos)
{
	int *fr = foe ? &g_fr_foe : &g_fr_you;
	int *play = foe ? &g_play_foe : &g_play_you;
	int *hold = foe ? &g_hold_foe : &g_hold_you;
	int start = 101;
	*hold = 1;
	*play = 1;
	if (newpos == POS_LEAN)
		start = 228;
	else if (newpos == POS_GROUND)
		start = 253;
	else if (newpos == POS_DEAD) {
		if (oldpos == POS_LEAN)
			start = 253;
		else if (oldpos == POS_GROUND)
			start = 281;
		else if (oldpos == POS_FACE)
			start = 218;
		else if (oldpos == POS_CROUCH)
			start = 184;
		else if (oldpos == POS_DEAD)
			start = 288;
		else
			start = 101;
	} else {
		*play = 0;
		*hold = 0;
		return;
	}
	*fr = start - 1;
}

static void clip_step_one(int foe)
{
	int *fr = foe ? &g_fr_foe : &g_fr_you;
	int *play = foe ? &g_play_foe : &g_play_you;
	int dead = (foe ? g_pos_foe : g_pos_you) == POS_DEAD;
	int f1, dest;
	if (!*play)
		return;
	f1 = *fr + 1;
	if (frame_stops(f1)) {
		*play = 0;
		return;
	}
	f1++;
	if (f1 > 320)
		f1 = 295;
	dest = frame_branch(f1, dead);
	if (dest)
		f1 = dest;
	*fr = f1 - 1;
	if (frame_stops(f1))
		*play = 0;
}

static void step_clips(void)
{
	clip_step_one(0);
	clip_step_one(1);
}

/* use(): deg = clamp(atan2, -90, 75); charframe = 65 - ceil(deg), max 100. */
static int aim_frame_of(int foe)
{
	int feet = foe ? foe_feet() : you_feet();
	int pos = foe ? g_pos_foe : g_pos_you;
	float aimx = foe ? g_foe_x : (float)g_aim_x;
	float aimy = foe ? g_foe_y : (float)g_aim_y;
	float yoff = 0.f;
	float dx, dy, deg;
	int cf;
	if (pos == POS_LEAN)
		yoff = 25.f * (240.f / 425.f);
	else if (pos == POS_CROUCH)
		yoff = 50.f * (240.f / 425.f);
	else if (pos == POS_DEAD)
		yoff = 125.f * (240.f / 425.f);
	else if (pos == POS_GROUND || pos == POS_FACE)
		yoff = 100.f * (240.f / 425.f);
	dx = aimx - (float)feet;
	dy = (aimy - yoff) - (float)FEET_Y;
	if (foe)
		dx = -dx;
	deg = atan2f(dy, dx) * 57.29578f;
	if (deg < -90.f)
		deg = -90.f;
	if (deg > 75.f)
		deg = 75.f;
	cf = 65 - (int)ceilf(deg);
	if (cf > 100)
		cf = 100;
	if (cf < 1)
		cf = 1;
	return cf - 1;
}

static int shown_frame(int foe, int holster)
{
	int fr;
	if (!g_rig_ok)
		return 0;
	if (holster)
		return 0;
	if (foe ? g_hold_foe : g_hold_you) {
		fr = foe ? g_fr_foe : g_fr_you;
		if (fr < 0)
			fr = 0;
		if (fr >= RIG_FRAMES)
			fr = RIG_FRAMES - 1;
		return fr;
	}
	/* Gallery is the only bonus that plays a body clip. Birds, thrown bottles
	   and thrown knives leave the assistant on frame 1 and animate the arm clips. */
	if (foe && g_bonus && g_bonus != B_BOTTLE)
		return 0;
	return aim_frame_of(foe);
}

static void rot_to(float *a, float *b, float *c, float *d, float ang)
{
	float old = atan2f(*b, *a);
	float da = ang - old;
	float ca = cosf(da), sa = sinf(da);
	float na = ca * *a - sa * *b;
	float nb = sa * *a + ca * *b;
	float nc = ca * *c - sa * *d;
	float nd = sa * *c + ca * *d;
	*a = na;
	*b = nb;
	*c = nc;
	*d = nd;
}

static void gun_matrix(const Place *p, int feet_x, int feet_y, int flip,
	float aimx, float aimy, int holster, int dead,
	float *a, float *b, float *c, float *d)
{
	float shx, shy, sdx, sdy, cdx;
	*a = p->a;
	*b = p->b;
	*c = p->c;
	*d = p->d;
	if (dead)
		return;
	if (holster) {
		rot_to(a, b, c, d, 1.05f);
		return;
	}
	shx = flip ? (float)feet_x - p->tx : (float)feet_x + p->tx;
	shy = (float)feet_y + p->ty;
	sdx = aimx - shx;
	sdy = aimy - shy;
	cdx = flip ? -sdx : sdx;
	rot_to(a, b, c, d, atan2f(sdy, cdx));
}

static void muzzle_of(float a, float b, float c, float d, float tx, float ty,
	int feet_x, int feet_y, int flip, int *mx, int *my)
{
	float X = a * g_muz_dx + c * g_muz_dy + tx;
	float Y = b * g_muz_dx + d * g_muz_dy + ty;
	if (flip)
		X = -X;
	*mx = feet_x + iround(X);
	*my = feet_y + iround(Y);
}

static void blit_part(const RigImg *im, float a, float b, float c, float d,
	float tx, float ty, int feet_x, int feet_y, int flip)
{
	int y, x;
	if (!im || !im->px)
		return;
	for (y = 0; y < im->h; y++) {
		const u8 *row = im->px + (y * im->w * 4);
		for (x = 0; x < im->w; x++) {
			const u8 *p = row + x * 4;
			float dx, dy, X, Y;
			if (p[3] < 40)
				continue;
			dx = (float)x + (float)im->ox;
			dy = (float)y + (float)im->oy;
			X = a * dx + c * dy + tx;
			Y = b * dx + d * dy + ty;
			if (flip)
				X = -X;
			plot(feet_x + iround(X), feet_y + iround(Y), p[0], p[1], p[2], p[3]);
		}
	}
}

static void gal_at(int i, float lx, float ly, int *ox, int *oy);

/* Bottle arms point at the bottles already placed. Birds raise arm1 the way
   the source does (frame 45, then -160 degrees). Nothing else moves. */
static void pose_bonus_arm(const Place *p, int feet_x, int feet_y, int flip, int dead,
	float aimx, float aimy, int holster, float *a, float *b, float *c, float *d)
{
	*a = p->a;
	*b = p->b;
	*c = p->c;
	*d = p->d;
	if (p->flags & 1)
		gun_matrix(p, feet_x, feet_y, flip, aimx, aimy, holster, dead, a, b, c, d);
}

/* Sprite 266. which: 0 uparm, 1 lowarm, 2 gun, 3 held bottle/knife. */
static const float *arm_bone(int swf_frame, int which)
{
	int i;
	if (!g_arm_m || swf_frame < 1 || swf_frame > g_arm_n)
		return NULL;
	if (which < 0 || which >= g_arm_nb)
		return NULL;
	i = ((swf_frame - 1) * g_arm_nb + which) * 6;
	if (g_arm_m[i] == 0.f && g_arm_m[i + 3] == 0.f)
		return NULL;
	return g_arm_m + i;
}

static void mat_mul(const float *A, const float *B, float *O)
{
	O[0] = A[0] * B[0] + A[2] * B[1];
	O[1] = A[1] * B[0] + A[3] * B[1];
	O[2] = A[0] * B[2] + A[2] * B[3];
	O[3] = A[1] * B[2] + A[3] * B[3];
	O[4] = A[0] * B[4] + A[2] * B[5] + A[4];
	O[5] = A[1] * B[4] + A[3] * B[5] + A[5];
}

static void blit_bone(const Img *im, int ox, int oy, const float *m, int feet_x, int feet_y, int flip)
{
	int y, x;
	if (!im || !im->px)
		return;
	for (y = 0; y < im->h; y++) {
		const u8 *row = im->px + (y * im->w * 4);
		for (x = 0; x < im->w; x++) {
			const u8 *p = row + x * 4;
			float dx, dy, X, Y;
			if (p[3] < 40)
				continue;
			dx = (float)x + (float)ox;
			dy = (float)y + (float)oy;
			X = m[0] * dx + m[2] * dy + m[4];
			Y = m[1] * dx + m[3] * dy + m[5];
			if (flip)
				X = -X;
			plot(feet_x + iround(X), feet_y + iround(Y), p[0], p[1], p[2], p[3]);
		}
	}
}

static int assistant_bonus(int flip)
{
	return flip && g_foe == 10 && g_bonus;
}

static int clip_dead(int flip)
{
	return (flip ? g_pos_foe : g_pos_you) == POS_DEAD;
}

/* Arm1 loops 165-190, arm2 loops 191-216, birds stop arm1 on 45 and turn -160,
   a toss plays 140-163 on arm2. Duels stay on frame 1 and aim the socket.
   The gallery sets g_bake_foe, which is not death: the arm clips still play. */
static int arm_swf_frame(int arm1, int body, int flip)
{
	int ph, f;
	if (!assistant_bonus(flip) || clip_dead(flip))
		return 1;
	if (g_bonus == B_BOTTLE) {
		ph = body - 294;
		if (ph < 0)
			ph = 0;
		return (arm1 ? 165 : 191) + (ph % 26);
	}
	if (g_bonus == B_BIRD && arm1)
		return 45;
	if ((g_bonus == B_KNIFE || g_bonus == B_THROW) && !arm1 && g_arm > 0) {
		f = 139 + g_arm;
		if (f > 163)
			return 1;
		return f;
	}
	return 1;
}

static void arm_setup(const Place *p, int body, int feet_x, int feet_y, int flip, int dead,
	float aimx, float aimy, int holster, float *sock, int *fr, int *hide_gun)
{
	int arm1 = (p->flags & 1) ? 1 : 0;
	float a, b, c, d;
	(void)dead;
	*fr = arm_swf_frame(arm1, body, flip);
	*hide_gun = assistant_bonus(flip) ? 1 : 0;
	sock[0] = p->a;
	sock[1] = p->b;
	sock[2] = p->c;
	sock[3] = p->d;
	sock[4] = p->tx;
	sock[5] = p->ty;
	if (assistant_bonus(flip) && !clip_dead(flip) && g_bonus == B_BIRD && arm1) {
		float cs = cosf(-160.f * 0.01745329252f);
		float sn = sinf(-160.f * 0.01745329252f);
		float rot[6], out[6];
		rot[0] = cs;
		rot[1] = sn;
		rot[2] = -sn;
		rot[3] = cs;
		rot[4] = 0.f;
		rot[5] = 0.f;
		mat_mul(sock, rot, out);
		memcpy(sock, out, sizeof(out));
	} else if (arm1 && !assistant_bonus(flip)) {
		gun_matrix(p, feet_x, feet_y, flip, aimx, aimy, holster, dead, &a, &b, &c, &d);
		sock[0] = a;
		sock[1] = b;
		sock[2] = c;
		sock[3] = d;
	}
}

static void draw_arm_place(int skin, const Place *p, int frame, int feet_x, int feet_y, int flip,
	int dead, float aimx, float aimy, int holster)
{
	float sock[6], M[6];
	int fr, hide, arm1, pi;
	const float *bone;
	arm1 = (p->flags & 1) ? 1 : 0;
	arm_setup(p, frame, feet_x, feet_y, flip, dead, aimx, aimy, holster, sock, &fr, &hide);
	/* Uparm, then the gun, then the forearm. Same order as sprite 266. */
	bone = arm_bone(fr, 0);
	if (bone) {
		mat_mul(sock, bone, M);
		blit_bone(&g_up[skin], g_up_ox[skin], g_up_oy[skin], M, feet_x, feet_y, flip);
	}
	if (!hide) {
		bone = arm_bone(fr, 2);
		if (bone) {
			mat_mul(sock, bone, M);
			blit_bone(&g_gunarm, g_gun_ox, g_gun_oy, M, feet_x, feet_y, flip);
		}
	}
	bone = arm_bone(fr, 1);
	if (bone) {
		mat_mul(sock, bone, M);
		blit_bone(&g_low[skin], g_lo_ox[skin], g_lo_oy[skin], M, feet_x, feet_y, flip);
	}
	/* Toss frames place sprite 265 in the hand. Frame 2 of that clip is the knife. */
	if (assistant_bonus(flip) && !arm1 && (g_bonus == B_KNIFE || g_bonus == B_THROW)) {
		bone = arm_bone(fr, 3);
		pi = (g_bonus == B_THROW) ? 1 : 0;
		if (bone && g_prop_hold[pi].ok) {
			mat_mul(sock, bone, M);
			blit_bone(&g_prop_hold[pi], g_hold_ox[pi], g_hold_oy[pi], M, feet_x, feet_y, flip);
		}
	}
}

/* Holster clip 493. A shaded holster is placed on frames 1, 2, 7 and 9
   (characters 0, 1, 6, 8). Frames 3, 4, 5, 6, 8 and 10 only carry shape
   490, the flat black fill, and the assistant has no holster frame. */
static int wears_holster(int skin)
{
	switch (skin) {
	case 0:
	case 1:
	case 6:
	case 8:
		return 1;
	default:
		return 0;
	}
}

static void draw_rig(int skin, int frame, int feet_x, int feet_y, int flip,
	float aimx, float aimy, int holster, int dead)
{
	RigFr *rf;
	int i;
	if (frame < 0)
		frame = 0;
	if (frame >= RIG_FRAMES)
		frame = RIG_FRAMES - 1;
	rf = &g_rfr[frame];
	for (i = 0; i < rf->n; i++) {
		Place *p = &rf->p[i];
		RigImg *im = skin_img(p->type, skin);
		float a, b, c, d;
		/* Hat comes off when it is shot. The flat black thigh shape is
		   not a holster, so only the shaded frames wear one. The
		   assistant also loses the hat for a bonus. */
		if (p->type == 8 && !wears_holster(skin))
			continue;
		if (assistant_bonus(flip) && p->type == 7)
			continue;
		if (!flip && g_hat_you && p->type == 7)
			continue;
		/* arm2 is depth 1, behind the body. arm1 is depth 103, in front of it.
		   Drawing both after the body put them on the same side. */
		if (g_arms_ok && p->type == 0) {
			draw_arm_place(skin, p, frame, feet_x, feet_y, flip, dead, aimx, aimy, holster);
			continue;
		}
		if (!im)
			continue;
		pose_bonus_arm(p, feet_x, feet_y, flip, dead, aimx, aimy, holster, &a, &b, &c, &d);
		blit_part(im, a, b, c, d, p->tx, p->ty, feet_x, feet_y, flip);
		if (p->flags & 1) {
			int mx, my;
			muzzle_of(a, b, c, d, p->tx, p->ty, feet_x, feet_y, flip, &mx, &my);
			if (!flip) {
				g_muzz_x = mx;
				g_muzz_y = my;
			}
			if (((!flip && g_flash_you) || (flip && g_flash_foe)) && g_flash.ok)
				blit(&g_flash, mx - g_flash.w / 2, my - g_flash.h / 2, 0);
		}
	}
}

static int img_opaque(const Img *im, int ix, int iy)
{
	int y, x;
	if (!im || !im->px)
		return 0;
	for (y = iy - 1; y <= iy + 1; y++) {
		if ((unsigned)y >= (unsigned)im->h)
			continue;
		for (x = ix - 1; x <= ix + 1; x++) {
			if ((unsigned)x >= (unsigned)im->w)
				continue;
			if (im->px[(y * im->w + x) * 4 + 3] > 30)
				return 1;
		}
	}
	return 0;
}

static int bone_px(const Img *im, int ox, int oy, const float *M, float cx, float cy)
{
	float det, inv, dx, dy;
	if (!im || !im->ok)
		return 0;
	det = M[0] * M[3] - M[2] * M[1];
	if (det > -0.0001f && det < 0.0001f)
		return 0;
	inv = 1.f / det;
	dx = (M[3] * (cx - M[4]) - M[2] * (cy - M[5])) * inv;
	dy = (-M[1] * (cx - M[4]) + M[0] * (cy - M[5])) * inv;
	return img_opaque(im, (int)(dx - (float)ox), (int)(dy - (float)oy));
}

static int arm_hit_body(int skin, int frame, const Place *p, int feet_x, int feet_y, int flip,
	int dead, float aimx, float aimy, float cx, float cy)
{
	float sock[6], M[6];
	int fr, hide, which;
	const float *bone;
	const Img *im;
	int ox, oy;
	if (!g_arms_ok)
		return 0;
	if (skin < 0)
		skin = 0;
	if (skin > 10)
		skin = 10;
	arm_setup(p, frame, feet_x, feet_y, flip, dead, aimx, aimy, 0, sock, &fr, &hide);
	for (which = 0; which < 3; which++) {
		if (which == 2 && hide)
			continue;
		bone = arm_bone(fr, which);
		if (!bone)
			continue;
		if (which == 0) {
			im = &g_up[skin];
			ox = g_up_ox[skin];
			oy = g_up_oy[skin];
		} else if (which == 1) {
			im = &g_low[skin];
			ox = g_lo_ox[skin];
			oy = g_lo_oy[skin];
		} else {
			im = &g_gunarm;
			ox = g_gun_ox;
			oy = g_gun_oy;
		}
		mat_mul(sock, bone, M);
		if (bone_px(im, ox, oy, M, cx, cy))
			return 1;
	}
	return 0;
}


static void fighter_muzzle(int foe, int holster, int *mx, int *my)
{
	int frame, feet, i, dead, flip;
	float aimx, aimy;
	RigFr *rf;
	feet = foe ? foe_feet() : you_feet();
	*mx = feet + (foe ? -18 : 18);
	*my = FEET_Y - 48;
	if (!g_rig_ok)
		return;
	flip = foe ? 1 : 0;
	frame = shown_frame(foe, holster);
	dead = (foe ? g_pos_foe : g_pos_you) == POS_DEAD;
	aimx = foe ? g_foe_x : (float)g_aim_x;
	aimy = foe ? g_foe_y : (float)g_aim_y;
	rf = &g_rfr[frame];
	for (i = 0; i < rf->n; i++) {
		Place *p = &rf->p[i];
		float a, b, c, d;
		if (!(p->flags & 1))
			continue;
		gun_matrix(p, feet, FEET_Y, flip, aimx, aimy, holster, dead, &a, &b, &c, &d);
		muzzle_of(a, b, c, d, p->tx, p->ty, feet, FEET_Y, flip, mx, my);
	}
	if (!foe) {
		g_muzz_x = *mx;
		g_muzz_y = *my;
	}
}

static void player_muzzle(void)
{
	int mx, my;
	fighter_muzzle(0, g_state == ST_COUNT, &mx, &my);
}

static void street(void)
{
	int y, x;
	for (y = 0; y < SH; y++) {
		u8 r, g, b;
		u8 *row = g_scene + (y * SW * 4);
		if (y < g_sky) {
			r = 252;
			g = 250;
			b = 246;
		} else if (y < g_road) {
			int t = y - g_sky;
			r = (u8)(214 - t / 3);
			g = (u8)(196 - t / 3);
			b = (u8)(176 - t / 4);
		} else {
			r = 246;
			g = 246;
			b = 244;
		}
		for (x = 0; x < SW; x++) {
			row[0] = r;
			row[1] = g;
			row[2] = b;
			row[3] = 255;
			row += 4;
		}
	}
}

static void shadow(int cx, int feet)
{
	int x;
	for (x = -16; x <= 16; x++)
		if (x * x < 200)
			plot(cx + x, feet + 1, 168, 156, 146, 255);
}

static void draw_fighter(int id, int feet_x, int feet_y, int flip, float aimx, float aimy, int holster)
{
	int pos = flip ? g_pos_foe : g_pos_you;
	int dead = pos == POS_DEAD;
	int baked = dead || (flip && g_bake_foe);
	shadow(feet_x, feet_y);
	if (g_rig_ok) {
		draw_rig(id, shown_frame(flip, holster), feet_x, feet_y, flip, aimx, aimy, holster, baked);
		return;
	}
	if (g_body[id].ok)
		blit(&g_body[id], feet_x - g_body[id].w / 2, feet_y - g_body[id].h, flip);
}

static void splat(float x, float y, float dir)
{
	int i, n = 0;
	for (i = 0; i < 48 && n < 10; i++) {
		if (g_drop[i].life > 0)
			continue;
		g_drop[i].x = x;
		g_drop[i].y = y;
		g_drop[i].vx = dir * (1.2f + (float)(n % 4));
		g_drop[i].vy = -2.2f - (float)(n % 3);
		g_drop[i].life = 28;
		g_drop[i].glass = 0;
		n++;
	}
}

/* bchunks: glass leaves the bottle in every direction, then falls. */
static void shatter(int x, int y)
{
	int i, n = 0;
	for (i = 0; i < 48 && n < 8; i++) {
		float ang, sp;
		if (g_drop[i].life > 0)
			continue;
		ang = (float)n * 0.785398f;
		sp = 1.6f + (float)(n % 3) * 0.7f;
		g_drop[i].x = (float)x;
		g_drop[i].y = (float)y;
		g_drop[i].vx = cosf(ang) * sp;
		g_drop[i].vy = sinf(ang) * sp - 2.4f;
		g_drop[i].life = 24;
		g_drop[i].glass = 1;
		n++;
	}
}

static void drops_tick(void)
{
	int i;
	for (i = 0; i < 48; i++) {
		Drop *d = &g_drop[i];
		if (d->life <= 0)
			continue;
		d->vy += 0.18f;
		d->x += d->vx;
		d->y += d->vy;
		d->life--;
		if (d->y > FEET_Y)
			d->life = 0;
	}
}

static void drops_draw(void)
{
	int i;
	for (i = 0; i < 48; i++) {
		if (g_drop[i].life > 0) {
			if (g_drop[i].glass)
				fill((int)g_drop[i].x, (int)g_drop[i].y, 3, 2, 210, 230, 190);
			else
				fill((int)g_drop[i].x, (int)g_drop[i].y, 2, 2, 150, 16, 14);
		}
	}
}

static int opaque_at(const RigImg *im, int ix, int iy)
{
	int y, x;
	for (y = iy - 1; y <= iy + 1; y++) {
		if ((unsigned)y >= (unsigned)im->h)
			continue;
		for (x = ix - 1; x <= ix + 1; x++) {
			if ((unsigned)x >= (unsigned)im->w)
				continue;
			if (im->px[(y * im->w + x) * 4 + 3] > 30)
				return 1;
		}
	}
	return 0;
}

static int hit_part(float a, float b, float c, float d, float tx, float ty,
	const RigImg *im, float cx, float cy)
{
	float det = a * d - c * b;
	float inv, dx, dy, px, py;
	if (det > -0.0001f && det < 0.0001f)
		return 0;
	inv = 1.f / det;
	dx = (d * (cx - tx) - c * (cy - ty)) * inv;
	dy = (-b * (cx - tx) + a * (cy - ty)) * inv;
	px = dx - (float)im->ox;
	py = dy - (float)im->oy;
	return opaque_at(im, (int)px, (int)py);
}

static int part_zone(int type)
{
	if (type == 6 || type == 7)
		return Z_HEAD;
	if (type == 1 || type == 2 || type == 3)
		return Z_LEG;
	if (type == 0 || type == 4 || type == 5 || type == 8)
		return Z_BODY;
	return Z_MISS;
}

static int zone_of(int foe, int px, int py)
{
	int frame, feet, skin, flip, i, dead, got;
	float aimx, aimy, cx, cy;
	RigFr *rf;
	if (!g_rig_ok) {
		int sy = FEET_Y - py;
		if (sy > 78)
			return Z_HEAD;
		if (sy > 40)
			return Z_BODY;
		if (sy > 4)
			return Z_LEG;
		return Z_MISS;
	}
	frame = shown_frame(foe, 0);
	feet = foe ? foe_feet() : you_feet();
	skin = foe ? g_foe : g_you;
	flip = foe ? 1 : 0;
	dead = (foe ? g_pos_foe : g_pos_you) == POS_DEAD;
	aimx = foe ? g_foe_x : (float)g_aim_x;
	aimy = foe ? g_foe_y : (float)g_aim_y;
	cx = flip ? (float)(feet - px) : (float)(px - feet);
	cy = (float)(py - FEET_Y);
	rf = &g_rfr[frame];
	got = Z_MISS;
	for (i = 0; i < rf->n; i++) {
		Place *p = &rf->p[i];
		RigImg *im = skin_img(p->type, skin);
		float a, b, c, d;
		int z;
		if (g_arms_ok && p->type == 0) {
			if (arm_hit_body(skin, frame, p, feet, FEET_Y, flip, dead, aimx, aimy, cx, cy)
				&& got == Z_MISS)
				got = Z_BODY;
			continue;
		}
		if ((p->type == 8 && !wears_holster(skin)) || !im)
			continue;
		z = part_zone(p->type);
		if (!z)
			continue;
		a = p->a;
		b = p->b;
		c = p->c;
		d = p->d;
		pose_bonus_arm(p, feet, FEET_Y, flip, dead, aimx, aimy, 0, &a, &b, &c, &d);
		if (!hit_part(a, b, c, d, p->tx, p->ty, im, cx, cy))
			continue;
		if (z == Z_HEAD)
			return Z_HEAD;
		if (z == Z_BODY)
			got = Z_BODY;
		else if (got == Z_MISS)
			got = Z_LEG;
	}
	return got;
}

/* SubStomach / SubCrotch / !%  life starts at 100.
 * A hit leans you. A leg, or a second hit, drops you on the ground still firing.
 * Head, or life hitting 0, lays you out. xvel is 30*side on the 720-wide stage. */
static void hurt(int foe, int zone, int x, int y, float dir)
{
	int *hp = foe ? &g_ehp : &g_hp;
	int *pos = foe ? &g_pos_foe : &g_pos_you;
	float *xv = foe ? &g_xvel_foe : &g_xvel_you;
	int dmg = 20 + rnd(20);
	int old = *pos;
	if (zone == Z_HEAD)
		dmg = 100;
	else if (old == POS_GROUND || old == POS_FACE)
		dmg = 60;
	*hp -= dmg;
	if (*hp < 0)
		*hp = 0;
	if (foe && !g_bonus)
		g_hits++;
	splat((float)x, (float)y, dir);
	play_sfx(&sfx_hit);
	if (!foe && (zone == Z_HEAD || zone == Z_BODY))
		g_hat_you = 1;
	*xv = 30.f * (foe ? 1.f : -1.f);
	if (*hp <= 0 || zone == Z_HEAD) {
		*hp = 0;
		*pos = POS_DEAD;
		play_sfx(&sfx_fall);
	} else if (zone == Z_LEG || old == POS_LEAN || old == POS_CROUCH || old == POS_GROUND) {
		*pos = POS_GROUND;
		if (old != POS_GROUND)
			play_sfx(&sfx_fall);
	} else
		*pos = POS_LEAN;
	if (*pos != old)
		clip_begin(foe, old, *pos);
}

static int you_feet(void)
{
	int x = (g_bonus ? g_place_you : YOU_X) + (int)g_slide_you;
	if (x < 36)
		x = 36;
	if (x > 160)
		x = 160;
	return x;
}

static int foe_feet(void)
{
	int x = (g_bonus ? g_place_foe : FOE_X) + (int)g_slide_foe;
	if (x < 240)
		x = 240;
	if (x > SW - 28)
		x = SW - 28;
	return x;
}

/* scaleclip sits at (361.9, 214.5) and the fight script sets it to 50%.
   A bonus then shifts that clip and both fighters. Screen x keeps the two
   of them inside the 400px view; y puts the feet on the street. */
static void bonus_camera(int kind)
{
	float cdx = 0.f, c2 = 0.f;
	float player_lx, foe_lx, span, feet_ly;
	if (kind == B_KNIFE || kind == B_BIRD) {
		cdx = -310.f;
		c2 = 310.f;
	} else if (kind == B_BOTTLE || kind == B_THROW) {
		cdx = -180.f;
		c2 = 180.f;
	}
	player_lx = -278.55f + cdx;
	foe_lx = 270.75f + c2;
	span = foe_lx - player_lx;
	g_map_sx = 250.f / span;
	g_map_sy = g_map_sx;
	g_map_ox = 70.f - player_lx * g_map_sx;
	feet_ly = -47.15f + 119.f;
	g_map_oy = (float)FEET_Y - feet_ly * g_map_sy;
	g_place_you = 70;
	g_place_foe = 320;
}

/* Local pixels of the fight clip, after the 50% scaleclip. */
static int mapx(float lx)
{
	if (g_map_sx == 0.f)
		return (int)(lx * (400.f / 720.f));
	return (int)(g_map_ox + lx * g_map_sx);
}

static int mapy(float ly)
{
	if (g_map_sy == 0.f)
		return (int)((ly + 380.f) * (230.f / 500.f));
	return (int)(g_map_oy + ly * g_map_sy);
}

static float unx(float px)
{
	if (g_map_sx == 0.f)
		return px * (720.f / 400.f);
	return (px - g_map_ox) / g_map_sx;
}

static float uny(float py)
{
	if (g_map_sy == 0.f)
		return py * (500.f / 230.f) - 380.f;
	return (py - g_map_oy) / g_map_sy;
}

/* compnum = ]![gamelevel]. The same costume as the player takes the next slot,
   and _root["null "] stays set so every later level stays shifted. A 0 is not a costume. */
static int foe_index(void)
{
	int lv = g_level;
	int n, i, shift = 0;
	if (lv < 1)
		lv = 1;
	if (lv > 9)
		lv = 9;
	if (!g_practice) {
		for (i = 1; i <= lv; i++) {
			if (k_order[i] == g_you + 1) {
				shift = 1;
				break;
			}
		}
	}
	n = k_order[lv];
	if (n == g_you + 1 || shift)
		n = k_order[lv + 1];
	if (n <= 0 || n > 10 || n == g_you + 1) {
		for (i = 1; i <= 10; i++) {
			if (i != g_you + 1) {
				n = i;
				break;
			}
		}
	}
	return n - 1;
}

/* First visit to levels 3, 5, 7 and 9. bonuslevel is the gate from the fight script. */
static int bonus_due(void)
{
	if (g_force_bonus)
		return g_force_bonus;
	if (g_level == 3 && g_bonuslevel == 0)
		return B_KNIFE;
	if (g_level == 5 && g_bonuslevel == 1)
		return B_BOTTLE;
	if (g_level == 7 && g_bonuslevel == 2)
		return B_BIRD;
	if (g_level == 9 && g_bonuslevel == 3)
		return B_THROW;
	return B_NONE;
}

static void reset_fight(void)
{
	g_hp = 100;
	g_ehp = 100;
	g_ammo = 6;
	g_eammo = 6;
	g_pos_you = g_pos_foe = POS_STAND;
	g_down_you = g_down_foe = 0;
	g_play_you = g_play_foe = 0;
	g_hold_you = g_hold_foe = 0;
	g_fr_you = g_fr_foe = 0;
	g_xvel_you = g_xvel_foe = 0.f;
	g_slide_you = g_slide_foe = 0.f;
	g_hold_ms = 0;
	g_beat = 0;
	g_flash_you = g_flash_foe = 0;
	g_cool_you = g_cool_foe = 0;
	g_foe_wait = 0;
	g_spread = (float)(20 - g_level);
	g_acc = 0;
	g_shots = g_hits = g_time_ms = g_dry_ms = g_bonusfail = g_died = 0;
	g_banked = 0;
	g_draw = 0;
	g_time_pts = g_acc_pts = g_life_pts = 0;
	g_spawned = 0;
	g_broke = 0;
	g_spawn_ms = 0;
	g_arm = 0;
	g_throw_queued = 0;
	g_bake_foe = 0;
	g_map_sx = g_map_sy = 0.f;
	g_won = 0;
	g_feet_y = 198;
	g_sky = 148;
	g_road = 200;
	memset(g_shot, 0, sizeof(g_shot));
	memset(g_drop, 0, sizeof(g_drop));
	memset(g_bot, 0, sizeof(g_bot));
	memset(g_bird, 0, sizeof(g_bird));
	g_foe_x = (float)YOU_X;
	g_foe_y = 150.f;
	g_aim_x = 40;
	g_aim_y = 208;
}

static void begin_round(void)
{
	int kind = bonus_due();
	int i;
	g_force_bonus = 0;
	reset_fight();
	g_bonus = kind;
	if (kind == B_NONE) {
		g_foe = foe_index();
		g_state = ST_COUNT;
		play_sfx(&sfx_spin);
		return;
	}
	/* A bonus does not run the chamber countdown. The foe is the assistant.
	   The round itself waits on the START ROUND card. */
	g_foe = 10;
	g_state = ST_BRIEF;
	g_aim_x = 250;
	g_aim_y = 90;
	bonus_camera(kind);
	if (kind == B_BOTTLE) {
		static const float hx[6] = {402.f, 467.f, 503.f, 375.f, 440.f, 560.f};
		static const float hy[6] = {-55.f, -120.f, -145.f, 10.f, 80.f, -220.f};
		static const int hp[6] = {0, 1, 2, 3, -1, -1};
		g_bake_foe = 1;
		g_pos_foe = POS_STAND;
		g_hold_foe = 1;
		g_play_foe = 1;
		g_fr_foe = 294;
		g_spawned = 6;
		/* Stand him on the right so the source offsets, including the far bottle, stay on screen. */
		g_place_foe = 328;
		for (i = 0; i < 6; i++) {
			g_bot[i].state = 4;
			g_bot[i].x = hx[i];
			g_bot[i].y = hy[i];
			g_bot[i].path = hp[i];
			g_bot[i].rot = (i == 5) ? 165.f : 0.f;
		}
	} else if (kind == B_KNIFE || kind == B_THROW) {
		g_spawned = 0;
		g_arm = 0;
		g_throw_queued = 0;
		/* BottleSet peaks near local y -510. Drop the floor so that arc fits. */
		g_feet_y = 226;
		g_sky = 176;
		g_road = 228;
	} else if (kind == B_BIRD) {
		g_foe_x = (float)g_place_foe - 10.f;
		g_foe_y = 28.f;
		for (i = 0; i < 6; i++) {
			Flyer *b = &g_bird[i];
			b->x = 260.f + (float)i * 55.f + (float)rnd(24);
			b->y = 84.f + (float)rnd(8);
			b->vx = -(1.05f + (float)rnd(2));
			b->vy = -(1.65f + (float)rnd(2));
			b->live = 1;
			b->wing = rnd(4);
		}
	}
}

static void start_bonus(void)
{
	if (!g_practice)
		g_bonuslevel++;
	g_state = ST_BONUS;
	g_time_ms = 0;
	g_aim_x = 250;
	g_aim_y = 90;
	if (g_bonus == B_KNIFE || g_bonus == B_THROW)
		g_arm = 1;
	play_sfx(&sfx_tick);
}

static void start_practice(int item)
{
	g_practice = 1;
	g_endless = 0;
	g_total = 0;
	g_bonuslevel = 0;
	if (!g_you_saved) {
		g_you_main = g_you;
		g_you_saved = 1;
		g_hat_hold = g_hat_you;
	}
	g_you = g_prac_you;
	g_hat_you = 0;
	if (item < 0)
		item = 0;
	if (item > 14)
		item = 14;
	/* Endless sits at the top of the level block, so the cursor is not item + 2. */
	g_prac_i = item >= 13 ? item - 11 : item + 4;
	if (item < 9) {
		g_level = item + 1;
		g_bonuslevel = 9;
		g_force_bonus = 0;
		begin_round();
		return;
	}
	g_level = 1;
	if (item >= 13) {
		g_endless = 1;
		g_force_bonus = item == 13 ? B_KNIFE : B_THROW;
	} else {
		static const int kind[4] = {B_KNIFE, B_BOTTLE, B_BIRD, B_THROW};
		g_force_bonus = kind[item - 9];
	}
	begin_round();
}

static void save_records(void)
{
	FILE *f = fopen("sdmc:/gunblood.sav", "wb");
	if (!f)
		f = fopen("gunblood.sav", "wb");
	if (!f)
		return;
	fwrite("GBR4", 1, 4, f);
	fwrite(g_best_ms, sizeof(int), 9, f);
	fwrite(&g_best_score, sizeof(int), 1, f);
	fwrite(&g_best_run, sizeof(int), 1, f);
	fwrite(g_wins, sizeof(int), 3, f);
	fwrite(g_end_best, sizeof(int), 6, f);
	fclose(f);
}

static void load_records(void)
{
	char mag[4];
	FILE *f = fopen("sdmc:/gunblood.sav", "rb");
	if (!f)
		f = fopen("gunblood.sav", "rb");
	if (!f)
		return;
	if (fread(mag, 1, 4, f) == 4 && (memcmp(mag, "GBR1", 4) == 0 || memcmp(mag, "GBR2", 4) == 0 || memcmp(mag, "GBR3", 4) == 0 || memcmp(mag, "GBR4", 4) == 0)) {
		fread(g_best_ms, sizeof(int), 9, f);
		fread(&g_best_score, sizeof(int), 1, f);
		if (g_best_score > 430)
			g_best_score = 0;
		fread(&g_best_run, sizeof(int), 1, f);
		if (mag[3] == '2')
			fread(&g_wins[1], sizeof(int), 1, f);
		else if (mag[3] == '3' || mag[3] == '4')
			fread(g_wins, sizeof(int), 3, f);
		if (mag[3] == '4')
			fread(g_end_best, sizeof(int), 6, f);
	}
	fclose(f);
}

static float diff_spread(void)
{
	if (g_diff == 0)
		return 1.8f;
	if (g_diff == 2)
		return 0.55f;
	return 1.f;
}

static float diff_wait(void)
{
	if (g_diff == 0)
		return 1.6f;
	if (g_diff == 2)
		return 0.7f;
	return 1.f;
}

/* BottleSet. Normal and hard use the source toss. Easy is slower, so the arc is lower. */
static float toss_k(void)
{
	if (g_diff == 0)
		return 0.55f;
	return 1.f;
}

static void back_to_start(void)
{
	g_level = 1;
	g_bonus = 0;
	g_bonuslevel = 0;
	g_total = 0;
	g_run_ms = 0;
	g_hat_you = 0;
	g_died = 0;
	g_mult = 1 + rnd(99);
	g_state = ST_TITLE;
}

/* levelload frame 50. gametime is (getTimer() - starttime) / 600.
   The clock starts when FIRE is shown, and the card reads it once.
   A duel, and only while the player is still alive and it was not a draw:
     time = clamp(round(10 - gametime), 0, 10)
     accuracy = round(hits / shots * 10)
     health = ceil(life / 10)
   A bonus uses 14 for the gallery, 12 for birds, and 18 for thrown
   bottles and knives, still clamped to 0..10, plus 5 per break.
   Shooting the assistant or dying zeros that bonus. A draw is scored
   on the card and then not added. The running total is the raw sum.
   The <% product pushed into the null array is not the score.
   The +1000 in the name-submit button is only applied to the two
   checksum copies sent to the scoreboard. It is not round points. */
static void note_best(void)
{
	if (g_total > g_best_score) {
		g_best_score = g_total;
		save_records();
	}
}

static int as_round(float x)
{
	if (x >= 0.f)
		return (int)floorf(x + 0.5f);
	return (int)ceilf(x - 0.5f);
}

static int clock_pts(int base)
{
	int t = as_round((float)base - (float)g_time_ms / 600.f);
	if (t < 0)
		t = 0;
	if (t > 10)
		t = 10;
	return t;
}

static void bank_round(int pts)
{
	if (g_banked)
		return;
	g_banked = 1;
	if (pts < 0)
		pts = 0;
	g_round_add = pts;
	g_total += pts;
	note_best();
}

static void finish(int won)
{
	int pts;
	if (g_state == ST_RESULT || g_state == ST_WIN || g_banked)
		return;
	if (g_practice) {
		int which;
		g_won = (won && !g_bonusfail && !g_died) ? 1 : 0;
		g_state = ST_RESULT;
		g_hold_ms = 0;
		g_time_pts = g_acc_pts = g_life_pts = g_round_add = 0;
		if (g_endless) {
			which = g_bonus == B_THROW ? 1 : 0;
			g_acc_pts = g_broke * 5;
			g_round_add = g_acc_pts;
			if (g_broke > g_end_best[which][g_diff]) {
				g_end_best[which][g_diff] = g_broke;
				save_records();
			}
			return;
		}
		if (g_bonus) {
			if (!g_bonusfail && !g_died) {
				int base = 18;
				if (g_bonus == B_BOTTLE)
					base = 14;
				else if (g_bonus == B_BIRD)
					base = 12;
				g_time_pts = clock_pts(base);
				g_acc_pts = g_broke * 5;
			}
			g_round_add = g_time_pts + g_acc_pts;
			return;
		}
		if (g_won && g_hp > 0 && !g_draw) {
			g_time_pts = clock_pts(10);
			if (g_shots > 0)
				g_acc_pts = as_round(10.f * (float)g_hits / (float)g_shots);
			g_life_pts = (g_hp + 9) / 10;
			if (g_life_pts > 10)
				g_life_pts = 10;
			g_round_add = g_time_pts + g_acc_pts + g_life_pts;
		}
		return;
	}
	if (g_bonus && g_bonusfail)
		won = 0;
	g_won = won ? 1 : 0;
	g_state = ST_RESULT;
	g_hold_ms = 0;
	g_time_pts = 0;
	g_acc_pts = 0;
	g_life_pts = 0;
	g_round_add = 0;
	g_run_ms += g_time_ms;
	if (g_bonus) {
		int base = 18;
		if (g_bonus == B_BOTTLE)
			base = 14;
		else if (g_bonus == B_BIRD)
			base = 12;
		if (!g_bonusfail && !g_died) {
			g_time_pts = clock_pts(base);
			g_acc_pts = g_broke * 5;
		}
		bank_round(g_time_pts + g_acc_pts);
		return;
	}
	if (g_draw && g_hp > 0) {
		g_time_pts = clock_pts(10);
		if (g_shots > 0)
			g_acc_pts = as_round(10.f * (float)g_hits / (float)g_shots);
		g_life_pts = (g_hp + 9) / 10;
		if (g_life_pts > 10)
			g_life_pts = 10;
	}
	if (g_draw || !g_won || g_hp <= 0) {
		bank_round(0);
		return;
	}
	g_time_pts = clock_pts(10);
	if (g_shots <= 0)
		g_acc_pts = 0;
	else
		g_acc_pts = as_round(10.f * (float)g_hits / (float)g_shots);
	g_life_pts = (g_hp + 9) / 10;
	if (g_life_pts > 10)
		g_life_pts = 10;
	if (g_level >= 1 && g_level <= 9) {
		int li = g_level - 1;
		if (g_best_ms[li] == 0 || g_time_ms < g_best_ms[li])
			g_best_ms[li] = g_time_ms;
	}
	pts = g_time_pts + g_acc_pts + g_life_pts;
	if (g_level >= 9) {
		g_wins[g_diff]++;
		if (g_best_run == 0 || g_run_ms < g_best_run)
			g_best_run = g_run_ms;
		play_sfx(&sfx_chime);
	}
	bank_round(pts);
}

/* '#': the slug steps ax*12, twelve times a frame, on the 720-wide stage. */
static void spawn_shot(float x, float y, float dx, float dy, int from_you)
{
	int i;
	float len = hypotf(dx, dy);
	float step = 12.f * (400.f / 720.f);
	if (len < 1.f)
		len = 1.f;
	dx = dx / len * step;
	dy = dy / len * step;
	for (i = 0; i < 8; i++) {
		if (g_shot[i].live)
			continue;
		g_shot[i].x = x + dx;
		g_shot[i].y = y + dy;
		g_shot[i].vx = dx;
		g_shot[i].vy = dy;
		g_shot[i].live = 1;
		g_shot[i].from_you = from_you;
		return;
	}
}

static void fire_player(void)
{
	float ox, oy, dx, dy;
	if (g_pos_you == POS_DEAD)
		return;
	if (g_ammo <= 0) {
		play_sfx(&sfx_dry);
		g_cool_you = 8;
		return;
	}
	g_ammo--;
	g_shots++;
	g_flash_you = 3;
	/* '`' : shotdelay = 8 frames (5 only with the cheat). */
	g_cool_you = 8;
	play_sfx(&sfx_gun);
	if (sfx_whiz.ok)
		play_sfx(&sfx_whiz);
	player_muzzle();
	ox = (float)g_muzz_x;
	oy = (float)g_muzz_y;
	dx = (float)g_aim_x - ox;
	dy = (float)g_aim_y - oy;
	spawn_shot(ox, oy, dx, dy, 1);
}

static void aim_foe(void)
{
	float tx = (float)you_feet();
	float ty = (float)FEET_Y - (g_pos_you == POS_GROUND || g_pos_you == POS_DEAD ? 16.f : 62.f);
	float ox = (float)foe_feet();
	float oy = (float)FEET_Y - 48.f;
	float dx = tx - ox;
	float dy = ty - oy;
	float len = hypotf(dx, dy);
	float px, py;
	if (len < 1.f)
		len = 1.f;
	/* random() * (20 - gamelevel), in pixels of miss off the chest. */
	px = -dy / len;
	py = dx / len;
	g_foe_x = tx + px * g_spread;
	g_foe_y = ty + py * g_spread;
}

static void fire_foe(void)
{
	int mx, my;
	int lv;
	if (g_bonus || g_eammo <= 0 || g_pos_foe == POS_DEAD || g_hp <= 0)
		return;
	lv = g_level;
	if (lv < 1)
		lv = 1;
	if (lv > 9)
		lv = 9;
	g_eammo--;
	g_flash_foe = 3;
	/* Shoot2: (8+(7-gamelevel)) + random(9-gamelevel) frames, scaled by difficulty. */
	g_cool_foe = (int)(((8 + (7 - lv)) + rnd(9 - lv)) * diff_wait());
	if (g_cool_foe < 2)
		g_cool_foe = 2;
	g_spread = ((float)rnd(1000) / 1000.f) * (float)(20 - lv) * (400.f / 720.f) * diff_spread();
	play_sfx(&sfx_gun);
	aim_foe();
	fighter_muzzle(1, 0, &mx, &my);
	spawn_shot((float)mx, (float)my, g_foe_x - (float)mx, g_foe_y - (float)my, 0);
}

/* InitArray pops the count first, so the fight script's arrays are the
   reverse of the order they were pushed. Bottles, from the planted foot:
   0 bot1 (402,-55) swings, 1 bot2 (467,-120) swings, 2 bot3 (503,-145) swings,
   3 bot4 (375,10) the raised foot, 4 (440,80) still on the ground,
   5 (560,-220) still, tilted, in the fork of the tree.
   Screen offsets are those parent pixels minus the planted foot (479.3, 71.85),
   times 0.55 so they sit on the drawn assistant and the tree tip stays on screen. */
static const float k_rx[6] = {402.f, 467.f, 503.f, 375.f, 440.f, 560.f};
static const float k_ry[6] = {-55.f, -120.f, -145.f, 10.f, 80.f, -220.f};
static const int k_ax[6] = {-28, 0, 14, -44, -14, 44};
static const int k_ay[6] = {-77, -119, -96, -54, -13, -160};

/* Raised foot is the type-2 part sitting highest. Head is type 6.
   Screen x is flipped because the assistant faces left. */
static int limb_pose(int frame, int kind, float *ax, float *ay, float *ang)
{
	RigFr *rf;
	int n, found = 0;
	float best = 0.f, tx = 0.f, ty = 0.f, a = 1.f, b = 0.f;
	if (frame < 0)
		frame = 0;
	if (frame >= RIG_FRAMES)
		frame = RIG_FRAMES - 1;
	rf = &g_rfr[frame];
	for (n = 0; n < rf->n; n++) {
		Place *p = &rf->p[n];
		if (p->type != kind)
			continue;
		if (kind == 2 && found && p->ty >= best)
			continue;
		found = 1;
		best = p->ty;
		tx = p->tx;
		ty = p->ty;
		a = p->a;
		b = p->b;
	}
	if (!found)
		return 0;
	*ax = (float)foe_feet() - tx;
	*ay = (float)FEET_Y + ty;
	*ang = atan2f(b, -a);
	return 1;
}

/* which = 0 is the hand toward the player, 1 is the other. */
static int arm_hand(int frame, int which, float *hx, float *hy)
{
	RigImg *im = skin_img(0, 0);
	RigFr *rf;
	float xs[2], ys[2];
	int n, cnt = 0;
	if (!im || frame < 0 || frame >= RIG_FRAMES)
		return 0;
	rf = &g_rfr[frame];
	for (n = 0; n < rf->n && cnt < 2; n++) {
		Place *p = &rf->p[n];
		float best, bx, by;
		int x, y;
		if (p->type != 0)
			continue;
		best = -1.f;
		bx = p->tx;
		by = p->ty;
		for (y = 0; y < im->h; y += im->h - 1) {
			for (x = 0; x < im->w; x += im->w - 1) {
				float dx = (float)x + (float)im->ox;
				float dy = (float)y + (float)im->oy;
				float X = p->a * dx + p->c * dy + p->tx;
				float Y = p->b * dx + p->d * dy + p->ty;
				float d2 = (X - p->tx) * (X - p->tx) + (Y - p->ty) * (Y - p->ty);
				if (d2 > best) {
					best = d2;
					bx = X;
					by = Y;
				}
			}
		}
		xs[cnt] = (float)foe_feet() - bx;
		ys[cnt] = (float)FEET_Y + by;
		cnt++;
	}
	if (cnt < 2)
		return 0;
	if (xs[1] < xs[0]) {
		float t = xs[0];
		xs[0] = xs[1];
		xs[1] = t;
		t = ys[0];
		ys[0] = ys[1];
		ys[1] = t;
	}
	*hx = xs[which];
	*hy = ys[which];
	return 1;
}

/* Lowarm-local point of the bottle that rests in that hand at gallery frame 295.
   arm1 is his left hand, the one toward the tree. */
static int hand_bottle(int frame, int arm1, int *ox, int *oy)
{
	RigFr *rf;
	int i, fr;
	float gx = arm1 ? 43.656f : 26.346f;
	float gy = arm1 ? 8.621f : -10.039f;
	const float *bone;
	if (!g_arms_ok)
		return 0;
	if (frame < 294)
		frame = 294;
	if (frame > 319)
		frame = 319;
	fr = (arm1 ? 165 : 191) + ((frame - 294) % 26);
	bone = arm_bone(fr, 1);
	if (!bone)
		return 0;
	rf = &g_rfr[frame];
	for (i = 0; i < rf->n; i++) {
		Place *p = &rf->p[i];
		float sock[6], M[6], X, Y;
		if (p->type != 0)
			continue;
		if (arm1) {
			if (!(p->flags & 1))
				continue;
		} else if (p->flags & 1)
			continue;
		sock[0] = p->a;
		sock[1] = p->b;
		sock[2] = p->c;
		sock[3] = p->d;
		sock[4] = p->tx;
		sock[5] = p->ty;
		mat_mul(sock, bone, M);
		X = M[0] * gx + M[2] * gy + M[4];
		Y = M[1] * gx + M[3] * gy + M[5];
		*ox = foe_feet() - iround(X);
		*oy = FEET_Y + iround(Y);
		return 1;
	}
	return 0;
}

static void gal_at(int i, float lx, float ly, int *ox, int *oy)
{
	int frame;
	if (i < 0)
		i = 0;
	if (i > 5)
		i = 5;
	*ox = foe_feet() + k_ax[i];
	*oy = FEET_Y + k_ay[i];
	/* Ground bottle and the one in the tree fork stay put. The other four
	   are balanced on him, so they take that limb's motion from the pose. */
	if (i == 4 || i == 5 || !g_rig_ok)
		return;
	frame = g_fr_foe;
	if (frame < 294)
		frame = 294;
	if (frame > 319)
		frame = 319;
	/* His left hand (arm1, toward the tree) holds bottle 2. The other hand holds
	   bottle 0. Both stay on the hand as the clip plays. */
	if (i == 2) {
		hand_bottle(frame, 1, ox, oy);
		return;
	}
	if (i == 0) {
		hand_bottle(frame, 0, ox, oy);
		return;
	}
	if (i == 3 || i == 1) {
		float ax0, ay0, an0, ax1, ay1, an1;
		int kind = (i == 3) ? 2 : 6;
		if (!limb_pose(294, kind, &ax0, &ay0, &an0) || !limb_pose(frame, kind, &ax1, &ay1, &an1))
			return;
		*ox += (int)(ax1 - ax0);
		*oy += (int)(ay1 - ay0);
		return;
	}
	{
		float x0, y0, x1, y1;
		int which = (i == 0) ? 0 : 1;
		if (!arm_hand(294, which, &x0, &y0) || !arm_hand(frame, which, &x1, &y1))
			return;
		*ox += (int)(x1 - x0);
		*oy += (int)(y1 - y0);
	}
	(void)lx;
	(void)ly;
}

/* BottleSet arc. Local y -150 is his hand, local y 110 is the ground. */
static int toss_x(float lx)
{
	float t = (550.f - lx) / (550.f - (-240.f));
	float a = (float)foe_feet() - 6.f;
	float b = (float)you_feet() + 24.f;
	return (int)(a + (b - a) * t);
}

static int toss_y(float ly)
{
	/* Ground is local 110. The highest BottleSet (vy -45, gravity 3) peaks at -510.
	   0.345 puts that peak on screen once the throw rounds drop the floor. */
	return (int)((float)FEET_Y - (110.f - ly) * 0.345f);
}

static int bird_sx(float lx)
{
	return (int)(24.f + lx * 0.46f);
}

static int bird_sy(float ly)
{
	/* Local 90 is the ground. No cap: they keep climbing until they leave the screen. */
	float t = (90.f - ly) / 130.f;
	if (t < 0.f)
		t = 0.f;
	return (int)((float)(FEET_Y - 2) - t * 150.f);
}

static const float k_bot_ox = 3.84f, k_bot_oy = 13.73f;
static const float k_kn_ox = 3.32f, k_kn_oy = 19.34f;
static const float k_bird_ox[4] = {10.37f, 10.37f, 10.37f, 10.37f};
static const float k_bird_oy[4] = {30.55f, 3.68f, 3.68f, 11.73f};

/* A stuck knife is a child of the part it hit, so the lean and the slide carry it. */
static void stuck_at(Bottle *b, int *ox, int *oy, float *extra_deg)
{
	int frame, feet, i;
	RigFr *rf;
	Place *best = NULL;
	float best_d = 1e9f, X, Y, ang;
	frame = shown_frame(0, 0);
	feet = you_feet();
	if (!g_rig_ok || frame < 0 || frame >= RIG_FRAMES) {
		*ox = feet + b->slx;
		*oy = FEET_Y + b->sly;
		*extra_deg = 0.f;
		return;
	}
	rf = &g_rfr[frame];
	if (b->aarm) {
		for (i = 0; i < rf->n; i++) {
			Place *p = &rf->p[i];
			float sock[6], M[6];
			int fr, hide;
			const float *bone;
			if (p->type != 0 || ((p->flags & 1) != (b->aflags & 1)))
				continue;
			arm_setup(p, frame, feet, FEET_Y, 0, 0, (float)g_aim_x, (float)g_aim_y, 0, sock, &fr, &hide);
			bone = arm_bone(fr, b->abone);
			if (!bone)
				break;
			mat_mul(sock, bone, M);
			X = M[0] * b->lx + M[2] * b->ly + M[4];
			Y = M[1] * b->lx + M[3] * b->ly + M[5];
			ang = atan2f(M[1], M[0]);
			*ox = feet + iround(X);
			*oy = FEET_Y + iround(Y);
			*extra_deg = (ang - b->aang) * 57.29578f;
			return;
		}
	}
	for (i = 0; i < rf->n; i++) {
		Place *p = &rf->p[i];
		float d;
		if (p->type != b->atype)
			continue;
		d = (p->tx - b->atx) * (p->tx - b->atx) + (p->ty - b->aty) * (p->ty - b->aty);
		if (d < best_d) {
			best_d = d;
			best = p;
		}
	}
	if (!best) {
		*ox = feet + b->slx;
		*oy = FEET_Y + b->sly;
		*extra_deg = 0.f;
		return;
	}
	X = best->a * b->lx + best->c * b->ly + best->tx;
	Y = best->b * b->lx + best->d * b->ly + best->ty;
	ang = atan2f(best->b, best->a);
	*ox = feet + iround(X);
	*oy = FEET_Y + iround(Y);
	*extra_deg = (ang - b->aang) * 57.29578f;
}

static void draw_props(void)
{
	int i;
	if (g_bonus == B_BOTTLE || g_bonus == B_KNIFE || g_bonus == B_THROW) {
		for (i = 0; i < 8; i++) {
			Bottle *b = &g_bot[i];
			int x, y;
			const Img *im;
			float ox, oy, draw_rot;
			if (b->state == 0)
				continue;
			if (g_bonus == B_BOTTLE && b->path != -2) {
				gal_at(i, b->x, b->y, &x, &y);
			} else if (g_bonus == B_BOTTLE) {
				x = (int)b->x;
				y = (int)b->y;
			} else if (g_bonus == B_KNIFE || g_bonus == B_THROW) {
				x = toss_x(b->x);
				y = toss_y(b->y);
			} else {
				x = mapx(b->x);
				y = mapy(b->y);
			}
			draw_rot = b->rot;
			if (b->state == 3 && b->stuck) {
				float extra = 0.f;
				stuck_at(b, &x, &y, &extra);
				draw_rot += extra;
			} else if (b->state == 3)
				fill(x - 6, y + 8, 12, 3, 70, 60, 50);
			if (b->state == 2 && g_prop_smash.ok) {
				blit_spin(&g_prop_smash, x, y, 0.f, k_bot_ox, k_bot_oy);
				continue;
			}
			im = b->knife ? &g_prop_knife : &g_prop_bot;
			ox = b->knife ? k_kn_ox : k_bot_ox;
			oy = b->knife ? k_kn_oy : k_bot_oy;
			if (im->ok)
				blit_spin(im, x, y, draw_rot, ox, oy);
			else
				fill(x - 2, y - 6, 5, 12, b->knife ? 70 : 120, b->knife ? 72 : 70, b->knife ? 80 : 60);
		}
	}
	if (g_bonus == B_BIRD) {
		for (i = 0; i < 6; i++) {
			Flyer *b = &g_bird[i];
			int fr, x, y;
			if (!b->live)
				continue;
			fr = b->wing;
			if (fr < 0 || fr > 3)
				fr = 0;
			x = bird_sx(b->x);
			y = bird_sy(b->y);
			fill(x - 5, y + 6, 10, 2, 180, 170, 160);
			if (g_prop_bird[fr].ok)
				blit_spin(&g_prop_bird[fr], x, y, b->rot, k_bird_ox[fr], k_bird_oy[fr]);
			else
				fill(x - 6, y - 3, 12, 5, 140, 140, 140);
		}
	}
}

static void draw_world(int holster)
{
	int i, foe_holster;
	street();
	if (g_bonus == B_BOTTLE && g_tree.ok)
		blit(&g_tree, foe_feet() + 38, FEET_Y - 166, 0);
	draw_fighter(g_you, you_feet(), FEET_Y, 0, (float)g_aim_x, (float)g_aim_y, holster);
	/* The bottle toss is not a shot. His revolver stays down for that whole round. */
	foe_holster = holster;
	if (g_bonus == B_KNIFE || ((g_bonus == B_THROW) && g_arm == 0))
		foe_holster = 1;
	draw_fighter(g_foe, foe_feet(), FEET_Y, 1, g_foe_x, g_foe_y, foe_holster);
	draw_props();
	for (i = 0; i < 8; i++) {
		if (!g_shot[i].live)
			continue;
		fill((int)g_shot[i].x - 1, (int)g_shot[i].y - 1, 3, 3, 40, 40, 40);
		line((int)(g_shot[i].x - g_shot[i].vx * 4.f), (int)(g_shot[i].y - g_shot[i].vy * 4.f),
			(int)g_shot[i].x, (int)g_shot[i].y, 80, 70, 60);
	}
	drops_draw();
}

static void draw_logo(void)
{
	const int sx0 = 95, sy0 = 10, lw = 211, lh = 85;
	int dx = (SW - lw) / 2;
	int dy = (SH - lh) / 2;
	int x, y;
	memset(g_scene, 255, sizeof(g_scene));
	if (!g_title) {
		draw_text_c(100, "GUNBLOOD", 3, 20, 20, 20);
		return;
	}
	for (y = 0; y < lh; y++) {
		for (x = 0; x < lw; x++) {
			u16 v = g_title[(sy0 + y) * SW + (sx0 + x)];
			plot(dx + x, dy + y, ((v >> 11) & 31) << 3, ((v >> 5) & 63) << 2, (v & 31) << 3, 255);
		}
	}
}

static void draw_stylus(int x, int y)
{
	if (g_stylus.ok) {
		blit(&g_stylus, x, y, 0);
		return;
	}
	{
		int i;
		for (i = 0; i < 34; i++) {
			int px = x + i / 3;
			int py = y + i;
			fill(px, py, 5, 2, 168, 168, 172);
		}
		fill(x + 11, y + 32, 7, 6, 40, 40, 44);
		fill(x - 1, y, 8, 5, 90, 90, 96);
	}
}

static void draw_brief(int glyphs)
{
	const char *title = "BONUS ROUND 1";
	const char *line = "SHOOT THE BOTTLES";
	int n = 1;
	if (g_bonus == B_BOTTLE) {
		n = 2;
		title = "BONUS ROUND 2";
	} else if (g_bonus == B_BIRD) {
		n = 3;
		title = "BONUS ROUND 3";
		line = "SHOOT THE BIRDS";
	} else if (g_bonus == B_THROW) {
		n = 4;
		title = "BONUS ROUND 4";
		line = "SHOOT THE KNIVES";
	}
	(void)n;
	if (!glyphs) {
		fill(54, 28, 292, 184, 0, 153, 0);
		fill(62, 36, 276, 168, 255, 255, 204);
		fill(118, 142, 164, 32, 80, 80, 60);
		fill(122, 146, 156, 24, 255, 255, 220);
		return;
	}
	draw_text_c(48, title, 2, 0, 120, 0);
	draw_text_c(84, line, 2, 20, 20, 20);
	draw_text_c(112, "DO NOT SHOOT THE ASSISTANT", 1, 20, 20, 20);
	draw_text_c(152, "START ROUND", 1, 40, 40, 30);
}

static void fmt_time(char *buf, int ms)
{
	int s, t;
	if (ms <= 0) {
		strcpy(buf, "--");
		return;
	}
	s = ms / 1000;
	t = (ms % 1000) / 100;
	sprintf(buf, "%d:%02d.%d", s / 60, s % 60, t);
}

static void draw_paper(void)
{
	if (g_paper.ok)
		blit(&g_paper, 0, 0, 0);
	else
		fill(0, 0, SW, SH, 214, 186, 140);
}

static void draw_start(void)
{
	int i;
	draw_paper();
	fill(86, 24, 228, 60, 20, 16, 12);
	if (g_title_i == 0)
		fill(92, 30, 216, 48, 255, 214, 150);
	else
		fill(92, 30, 216, 48, 255, 248, 236);
	draw_text_c(42, "START", 3, 120, 28, 16);
	draw_text_c(96, "DIFFICULTY", 1, 40, 24, 16);
	for (i = 0; i < 3; i++) {
		int x = 48 + i * 104;
		const char *lab = i == 0 ? "EASY" : (i == 1 ? "NORMAL" : "HARD");
		int tw = (int)strlen(lab) * 6;
		fill(x, 110, 96, 32, 20, 16, 12);
		if (i == g_diff && g_title_i == 1)
			fill(x + 2, 112, 92, 28, 255, 214, 150);
		else if (i == g_diff)
			fill(x + 2, 112, 92, 28, 236, 214, 170);
		else
			fill(x + 2, 112, 92, 28, 255, 248, 236);
		draw_text(x + (96 - tw) / 2, 120, lab, 1, 30, 22, 16);
	}
	fill(86, 164, 228, 44, 20, 16, 12);
	if (g_title_i == 2)
		fill(92, 168, 216, 36, 255, 214, 150);
	else
		fill(92, 168, 216, 36, 255, 248, 236);
	draw_text_c(178, "RECORDS", 2, 40, 24, 16);
}

static void draw_records(void)
{
	int i;
	char buf[40], tm[16];
	const char *mode[3] = {"EASY WINS", "NORMAL WINS", "HARD WINS"};
	draw_paper();
	fill(78, 6, 244, 222, 255, 248, 236);
	draw_text_c(10, "RECORDS", 2, 30, 18, 12);
	fmt_time(tm, g_best_run);
	sprintf(buf, "BEST TIME  %s", tm);
	draw_text_c(30, buf, 1, 120, 48, 24);
	for (i = 0; i < 9; i++) {
		fmt_time(tm, g_best_ms[i]);
		sprintf(buf, "LEVEL %d   %s", i + 1, tm);
		draw_text_c(46 + i * 13, buf, 1, 40, 28, 18);
	}
	for (i = 0; i < 3; i++) {
		sprintf(buf, "%s  %d", mode[i], g_wins[i]);
		draw_text_c(168 + i * 13, buf, 1, 40, 28, 18);
	}
	draw_text_c(214, "B TO BACK", 1, 80, 50, 30);
}

/* The burst baked into the portrait: pure red and the yellow core, to the
   right of the barrel. Hats and boots sit outside this band. */
static int pick_flash(int r, int g, int b, int a, int x, int y, int w, int h)
{
	if (a < 40)
		return 0;
	if (x * 5 < w * 3)
		return 0;
	if (y < h * 2 / 5 || y > h * 7 / 10)
		return 0;
	if (r > 190 && g < 70 && b < 60)
		return 1;
	if (r > 210 && g > 50 && b < 170 && r + 10 >= g)
		return 1;
	if (x * 4 > w * 3 && r > 160 && g > 160 && b > 140 && r - g < 40 && g - r < 40)
		return 1;
	return 0;
}

static void draw_pick(void)
{
	int i, sel;
	sel = (g_state == ST_PRAC_PICK) ? g_prac_you : g_you;
	draw_paper();
	fill(48, 2, 304, 22, 255, 248, 236);
	draw_text_c(6, g_state == ST_PRAC_PICK ? "CHARACTER" : "CHOOSE CHARACTER", 2, 30, 18, 12);
	for (i = 0; i < 10; i++) {
		int col = i % 5;
		int row = i / 5;
		int x = 46 + col * 62;
		int y = 32 + row * 96;
		int x0, y0, x1, y1, dw, dh, dx, dy, yy, xx;
		fill(x, y, 58, 88, 20, 16, 12);
		if (i == sel)
			fill(x + 2, y + 2, 54, 84, 255, 214, 150);
		else
			fill(x + 2, y + 2, 54, 84, 255, 248, 236);
		if (!g_body[i].ok)
			continue;
		x0 = g_body[i].w;
		y0 = g_body[i].h;
		x1 = 0;
		y1 = 0;
		for (yy = 0; yy < g_body[i].h; yy++) {
			for (xx = 0; xx < g_body[i].w; xx++) {
				const u8 *p = g_body[i].px + ((yy * g_body[i].w + xx) * 4);
				if (p[3] < 40)
					continue;
				if (pick_flash(p[0], p[1], p[2], p[3], xx, yy, g_body[i].w, g_body[i].h))
					continue;
				if (xx < x0)
					x0 = xx;
				if (yy < y0)
					y0 = yy;
				if (xx > x1)
					x1 = xx;
				if (yy > y1)
					y1 = yy;
			}
		}
		if (x1 < x0)
			continue;
		dw = (x1 - x0) / 2 + 1;
		dh = (y1 - y0) / 2 + 1;
		dx = x + 2 + (54 - dw) / 2;
		dy = y + 2 + (84 - dh) / 2;
		for (yy = y0; yy <= y1; yy += 2) {
			for (xx = x0; xx <= x1; xx += 2) {
				const u8 *p = g_body[i].px + ((yy * g_body[i].w + xx) * 4);
				if (p[3] < 40)
					continue;
				if (pick_flash(p[0], p[1], p[2], p[3], xx, yy, g_body[i].w, g_body[i].h))
					continue;
				plot(dx + (xx - x0) / 2, dy + (yy - y0) / 2, p[0], p[1], p[2], p[3]);
			}
		}
	}
	if (g_state != ST_PRAC_PICK)
		draw_text_c(224, "TAP AGAIN TO DUEL", 1, 80, 80, 80);
}

static int touch_xy(int *x, int *y)
{
	touchPosition tp;
	if (!(hidKeysHeld() & KEY_TOUCH))
		return 0;
	hidTouchRead(&tp);
	if (bottom_zoomed()) {
		int dh = zoom_dh();
		int oy = (SH - dh) / 2;
		int py = tp.py;
		*x = tp.px * SW / BOT_W;
		if (py < oy)
			py = oy;
		if (py > oy + dh - 1)
			py = oy + dh - 1;
		*y = (py - oy) * SH / dh;
	} else {
		*x = tp.px + BOT_X;
		*y = tp.py;
	}
	if (*x < 0)
		*x = 0;
	if (*x >= SW)
		*x = SW - 1;
	if (*y < 0)
		*y = 0;
	if (*y >= SH)
		*y = SH - 1;
	return 1;
}

static int in_chamber(void)
{
	int x, y;
	if (!touch_xy(&x, &y))
		return 0;
	return x < CHAMBER_X && y >= CHAMBER_Y;
}

static void aim_from_pad(u32 held)
{
	int x, y;
	circlePosition pad;
	if (touch_xy(&x, &y)) {
		g_aim_x = x;
		g_aim_y = y;
		return;
	}
	hidCircleRead(&pad);
	if (abs(pad.dx) > 18)
		g_aim_x += pad.dx / 14;
	if (abs(pad.dy) > 18)
		g_aim_y -= pad.dy / 14;
	if (held & KEY_DRIGHT)
		g_aim_x += 3;
	if (held & KEY_DLEFT)
		g_aim_x -= 3;
	if (held & KEY_DUP)
		g_aim_y -= 3;
	if (held & KEY_DDOWN)
		g_aim_y += 3;
	if (g_aim_x < 4)
		g_aim_x = 4;
	if (g_aim_x > SW - 5)
		g_aim_x = SW - 5;
	if (g_aim_y < 4)
		g_aim_y = 4;
	if (g_aim_y > SH - 5)
		g_aim_y = SH - 5;
}

static int shots_flying(void)
{
	int i;
	for (i = 0; i < 8; i++)
		if (g_shot[i].live)
			return 1;
	return 0;
}

static void throw_next(void)
{
	if (!g_endless && g_spawned >= 6)
		return;
	/* The arm clip may still be on the toss that just resolved. */
	if (g_arm == 0)
		g_arm = 1;
	else
		g_throw_queued = 1;
}

/* BottleSet. One projectile, in fight-clip pixels. Knives are the same toss with frame 2. */
static void bottle_set(void)
{
	Bottle *b = &g_bot[0];
	float u = (float)rnd(1000) / 1000.f;
	float v = (float)rnd(1000) / 1000.f;
	int n;
	/* A stuck knife or a shattered bottle stays on the ground. The next toss uses slot 0. */
	if (b->state == 2 || b->state == 3 || b->state == 6) {
		for (n = 1; n < 8; n++) {
			if (g_bot[n].state == 0) {
				g_bot[n] = *b;
				break;
			}
		}
	}
	memset(b, 0, sizeof(*b));
	b->state = 1;
	b->knife = (g_bonus == B_THROW);
	g_toss_k = toss_k();
	b->vx = -(35.f + u * 15.f) * g_toss_k;
	b->vy = -(30.f + v * 15.f) * g_toss_k;
	b->x = 550.f;
	b->y = -150.f;
	if (b->knife) {
		/* Same toss as a bottle, started 110px closer, with the source knife loft. */
		b->x -= 110.f;
		b->vy = -(20.f + ((float)rnd(1000) / 1000.f) * 10.f) * g_toss_k;
	}
	g_spawned++;
	/* BottleSet: knifethrow 1-4, volume 25..49. Same roll for bottles and knives. */
	{
		int k = rnd(4);
		float vol = (25.f + (float)rnd(25)) / 100.f;
		if (sfx_throwv[k].ok)
			play_sfx_at(&sfx_throwv[k], vol);
		else if (sfx_throw.ok)
			play_sfx_at(&sfx_throw, vol);
	}
}

static int pin_knife(int px, int py, Bottle *b)
{
	int frame, feet, i, found, bestz;
	float cx, cy;
	RigFr *rf;
	if (!g_rig_ok)
		return 0;
	frame = shown_frame(0, 0);
	feet = you_feet();
	cx = (float)(px - feet);
	cy = (float)(py - FEET_Y);
	rf = &g_rfr[frame];
	found = 0;
	bestz = Z_MISS;
	for (i = 0; i < rf->n; i++) {
		Place *p = &rf->p[i];
		RigImg *im = skin_img(p->type, g_you);
		float a, b1, c, d, det, inv, dx, dy;
		int z = part_zone(p->type);
		if (!im || !z || p->type == 0)
			continue;
		a = p->a;
		b1 = p->b;
		c = p->c;
		d = p->d;
		if (!hit_part(a, b1, c, d, p->tx, p->ty, im, cx, cy))
			continue;
		if (found && z < bestz)
			continue;
		det = a * d - c * b1;
		if (det > -0.0001f && det < 0.0001f)
			continue;
		inv = 1.f / det;
		dx = (d * (cx - p->tx) - c * (cy - p->ty)) * inv;
		dy = (-b1 * (cx - p->tx) + a * (cy - p->ty)) * inv;
		b->atype = p->type;
		b->atx = p->tx;
		b->aty = p->ty;
		b->aang = atan2f(b1, a);
		b->lx = dx;
		b->ly = dy;
		b->stuck = 1;
		b->aarm = 0;
		b->slx = px - feet;
		b->sly = py - FEET_Y;
		found = 1;
		bestz = z;
		if (z == Z_HEAD)
			break;
	}
	/* The arm is not a body part. A hit there still has to parent the knife
	   or it stays where the toss left it. */
	if (!found && g_arms_ok) {
		for (i = 0; i < rf->n && !found; i++) {
			Place *p = &rf->p[i];
			float sock[6], M[6];
			int fr, hide, which;
			if (p->type != 0)
				continue;
			arm_setup(p, frame, feet, FEET_Y, 0, 0, (float)g_aim_x, (float)g_aim_y, 0, sock, &fr, &hide);
			for (which = 0; which < 3; which++) {
				const float *bone;
				const Img *im;
				float det, inv, dx, dy;
				int ox, oy;
				if (which == 2 && hide)
					continue;
				bone = arm_bone(fr, which);
				if (!bone)
					continue;
				if (which == 0) {
					im = &g_up[g_you];
					ox = g_up_ox[g_you];
					oy = g_up_oy[g_you];
				} else if (which == 1) {
					im = &g_low[g_you];
					ox = g_lo_ox[g_you];
					oy = g_lo_oy[g_you];
				} else {
					im = &g_gunarm;
					ox = g_gun_ox;
					oy = g_gun_oy;
				}
				mat_mul(sock, bone, M);
				if (!bone_px(im, ox, oy, M, cx, cy))
					continue;
				det = M[0] * M[3] - M[2] * M[1];
				if (det > -0.0001f && det < 0.0001f)
					continue;
				inv = 1.f / det;
				dx = (M[3] * (cx - M[4]) - M[2] * (cy - M[5])) * inv;
				dy = (-M[1] * (cx - M[4]) + M[0] * (cy - M[5])) * inv;
				b->aarm = 1;
				b->abone = which;
				b->aflags = p->flags;
				b->lx = dx;
				b->ly = dy;
				b->aang = atan2f(M[1], M[0]);
				b->slx = px - feet;
				b->sly = py - FEET_Y;
				b->stuck = 1;
				found = 1;
				break;
			}
		}
	}
	return found;
}

static int prop_hits_you(Bottle *b, float ox, float oy)
{
	int s, old, zone;
	for (s = 0; s < 5; s++) {
		float t = (float)s / 4.f;
		int px = toss_x(ox + (b->x - ox) * t);
		int py = toss_y(oy + (b->y - oy) * t);
		zone = zone_of(0, px, py);
		if (!zone)
			continue;
		/* A bullet on the knife as it arrives knocks it down. Leaving it at
		   zero speed here is what froze one in the air. */
		if (b->knife) {
			int s;
			for (s = 0; s < 8; s++) {
				Shot *sh = &g_shot[s];
				if (!sh->live || !sh->from_you)
					continue;
				if (abs((int)sh->x - px) > 16 || abs((int)sh->y - py) > 16)
					continue;
				sh->live = 0;
				b->state = 6;
				b->stuck = 0;
				b->vx *= 0.2f;
				b->vy = 6.f;
				b->rot = -20.f + (float)rnd(41);
				note_target();
				if (sfx_knife.ok)
					play_sfx(&sfx_knife);
				else
					play_sfx(&sfx_hit);
				throw_next();
				return 1;
			}
		}
		/* bottle1 always takes 20. Not the duel damage roll. */
		g_hp -= 20;
		if (g_hp < 0)
			g_hp = 0;
		splat((float)px, (float)py, -1.f);
		b->vx = 0.f;
		b->vy = 0.f;
		if (zone == Z_HEAD || zone == Z_BODY)
			g_hat_you = 1;
		if (b->knife) {
			b->state = 3;
			b->stuck = 0;
			b->aarm = 0;
			b->rot = -20.f + (float)rnd(41);
			b->slx = px - you_feet();
			b->sly = py - FEET_Y;
			if (!pin_knife(px, py, b)) {
				b->state = 6;
				b->vy = 6.f;
				b->vx *= 0.2f;
			}
			if (sfx_stab[0].ok || sfx_stab[1].ok || sfx_stab[2].ok) {
				int k = rnd(3);
				if (!sfx_stab[k].ok)
					k = sfx_stab[0].ok ? 0 : (sfx_stab[1].ok ? 1 : 2);
				play_sfx(&sfx_stab[k]);
			} else if (sfx_knife.ok)
				play_sfx(&sfx_knife);
			else
				play_sfx(&sfx_hit);
		} else {
			b->state = 2;
			b->age = 18;
			b->rot = 0.f;
			play_sfx(&sfx_smash);
			shatter(px, py);
		}
		old = g_pos_you;
		if (g_hp <= 0) {
			/* Losing the last of his health ends the run. A normal miss does not. */
			g_bonusfail = 1;
			g_died = 1;
			g_hp = 100;
			g_pos_you = POS_STAND;
			g_hold_you = 0;
			g_play_you = 0;
			g_fr_you = 0;
			g_xvel_you = 0.f;
			g_slide_you = 0.f;
			finish(0);
			return 1;
		}
		/* Same lean / drop the duel uses, so the hit clip carries the knife. */
		g_xvel_you = -30.f;
		if (zone == Z_LEG || old == POS_LEAN || old == POS_CROUCH || old == POS_GROUND) {
			g_pos_you = POS_GROUND;
			if (old != POS_GROUND)
				play_sfx(&sfx_fall);
		} else
			g_pos_you = POS_LEAN;
		if (g_pos_you != old)
			clip_begin(0, old, g_pos_you);
		throw_next();
		return 1;
	}
	return 0;
}

static void drop_gallery(void)
{
	int i;
	for (i = 0; i < 6; i++) {
		Bottle *b = &g_bot[i];
		int sx, sy;
		if (b->state != 4)
			continue;
		gal_at(i, b->x, b->y, &sx, &sy);
		b->x = (float)sx;
		b->y = (float)sy;
		b->vx = 1.1f + (float)(i % 3) * 0.35f;
		b->vy = 0.2f;
		b->path = -2;
		b->state = 7;
	}
}

static void tick_gallery(void)
{
	/* The 26-frame paths are the same loop as his pose, so the foot and head bottles stay with him. */
	int ph = g_fr_foe - 294;
	int i, live = 0, busy = 0;
	static const signed char k_pr[4][26] = {
		{0, 1, 1, 1, 1, 1, 1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, 1, 1, 1, 1, 1, 1, 0, 0},
		{0, 2, 2, 2, 2, 2, 2, 2, -2, -2, -2, -2, -2, -2, -2, -2, -2, -2, -2, 2, 2, 2, 2, 2, 0, 0},
		{0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0},
		{0, -1, -1, -1, -1, -1, -1, -1, -1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, -1, -1, -1, -1, 0}
	};
	if (ph < 0)
		ph = 0;
	ph %= 26;
	for (i = 0; i < 6; i++) {
		Bottle *b = &g_bot[i];
		if (b->state == 4) {
			live++;
			busy = 1;
			if (b->path >= 0) {
				b->x = (float)k_px[b->path][ph];
				b->y = (float)k_py[b->path][ph];
				if (i != 5)
					b->rot = (float)k_pr[b->path][ph];
			}
		} else if (b->state == 7) {
			b->vy += 0.55f;
			b->x += b->vx;
			b->y += b->vy;
			b->rot += 10.f;
			if (b->y >= (float)(FEET_Y - 2)) {
				b->y = (float)(FEET_Y - 2);
				b->state = 2;
				b->age = 12;
				b->path = -2;
				play_sfx(&sfx_smash);
				shatter((int)b->x, (int)b->y);
			} else
				busy = 1;
		} else if (b->state == 2 && --b->age <= 0)
			b->state = 0;
		else if (b->state == 2)
			busy = 1;
	}
	if (g_bonusfail) {
		if (!busy)
			finish(0);
	} else if (!live)
		finish(1);
}

static void tick_throws(void)
{
	Bottle *b = &g_bot[0];
	int i, flying;
	if (g_state != ST_BONUS)
		return;
	/* Arm clip 140 plays, frame 155 (15 later) calls BottleSet, frame 164 stops. */
	if (g_arm > 0) {
		if (g_bonus != B_KNIFE) {
			float t = g_arm < 15 ? (float)g_arm / 15.f : 1.f;
			float sx = (float)g_place_foe + 36.f;
			float sy = (float)FEET_Y - 118.f;
			float ex = (float)g_place_you;
			float ey = (float)FEET_Y - 78.f;
			g_foe_x = sx + (ex - sx) * t;
			g_foe_y = sy + (ey - sy) * t;
		}
		if (g_arm == 15 && b->state != 1)
			bottle_set();
		if (++g_arm > 24) {
			g_arm = 0;
			if (g_throw_queued && (g_endless || g_spawned < 6)) {
				g_throw_queued = 0;
				g_arm = 1;
			} else
				g_throw_queued = 0;
		}
	}
	if (b->state == 1) {
		float ox = b->x;
		float oy = b->y;
		b->x += b->vx;
		b->y += b->vy;
		b->vy += 3.f * g_toss_k;
		b->age++;
		/* The clip spins with its own vertical speed, so a high toss tumbles differently. */
		b->rot += b->vy * 2.f;
		if (prop_hits_you(b, ox, oy)) {
			if (g_state != ST_BONUS)
				return;
		} else if (b->y > 110.f) {
			b->vx = 0.f;
			b->vy = 0.f;
			if (b->knife) {
				b->state = 3;
				b->rot = -20.f + (float)rnd(41);
			} else {
				b->state = 2;
				b->age = 18;
				b->rot = 0.f;
				play_sfx(&sfx_smash);
				shatter(toss_x(b->x), toss_y(b->y));
			}
			throw_next();
		}
	}
	if (g_state != ST_BONUS)
		return;
	for (i = 1; i < 8; i++) {
		Bottle *d = &g_bot[i];
		float ox, oy;
		if (d->state != 1)
			continue;
		ox = d->x;
		oy = d->y;
		d->x += d->vx;
		d->y += d->vy;
		d->vy += 3.f * g_toss_k;
		d->rot += d->vy * 2.f;
		if (prop_hits_you(d, ox, oy)) {
			if (g_state != ST_BONUS)
				return;
			continue;
		}
		if (d->y > 110.f) {
			d->state = 3;
			d->vx = 0.f;
			d->vy = 0.f;
			d->rot = -20.f + (float)rnd(41);
		}
	}
	for (i = 0; i < 8; i++) {
		Bottle *d = &g_bot[i];
		if (d->state != 6)
			continue;
		d->x += d->vx;
		d->y += d->vy;
		d->vy += 2.4f;
		d->rot += 14.f;
		if (d->y > 110.f) {
			d->state = 3;
			d->y = 110.f;
			d->vx = 0.f;
			d->vy = 0.f;
			d->rot = -20.f + (float)rnd(41);
		}
	}
	for (i = 0; i < 8; i++) {
		if (g_bot[i].state == 2 && --g_bot[i].age <= 0)
			g_bot[i].state = 0;
	}
	flying = 0;
	for (i = 0; i < 8; i++)
		if (g_bot[i].state == 1 || g_bot[i].state == 6)
			flying = 1;
	/* A knife stuck in the player is state 3, so it does not hold the round open. */
	if (!g_endless && !flying && g_spawned >= 6)
		finish(1);
	else if (!flying && g_arm == 0 && g_spawned > 0 && (g_endless || g_spawned < 6))
		g_arm = 1;
}

static void tick_birds(void)
{
	int i, pending = 0;
	for (i = 0; i < 6; i++) {
		Flyer *b = &g_bird[i];
		int sx, sy;
		if (!b->live)
			continue;
		if (!b->drop)
			b->wing = (int)((g_time_ms / 80 + i) & 3);
		if (b->drop && !b->landed)
			b->vy += 3.f;
		/* Source: move while above the ground, or until shot. */
		if (b->y < 90.f || !b->drop) {
			b->x += b->vx;
			b->y += b->vy;
		}
		if (b->y > 90.f && b->drop) {
			b->landed = 1;
			b->y = 90.f;
			b->vx = 0.f;
			b->vy = 0.f;
		}
		sx = bird_sx(b->x);
		sy = bird_sy(b->y);
		if (!b->landed && (sx < -30 || sx > SW + 40 || sy < -36))
			b->live = 0;
		else if (!b->landed)
			pending++;
	}
	if (!pending)
		finish(1);
}

static void settle_frame(void)
{
	step_clips();
	g_slide_you += g_xvel_you * (400.f / 720.f);
	g_slide_foe += g_xvel_foe * (400.f / 720.f);
	g_xvel_you *= 0.82f;
	g_xvel_foe *= 0.82f;
	drops_tick();
}

static void fly_shots(void);

static void sim_frame(void)
{
	if (g_state != ST_DUEL && g_state != ST_BONUS)
		return;
	step_clips();
	g_time_ms += 33;
	if (g_flash_you > 0)
		g_flash_you--;
	if (g_flash_foe > 0)
		g_flash_foe--;
	if (g_cool_you > 0)
		g_cool_you--;
	if (g_cool_foe > 0)
		g_cool_foe--;
	else if (!g_bonus && g_pos_foe != POS_DEAD && g_ehp > 0 && g_hp > 0)
		fire_foe();
	if (!g_bonus)
		aim_foe();
	fly_shots();
	g_slide_you += g_xvel_you * (400.f / 720.f);
	g_slide_foe += g_xvel_foe * (400.f / 720.f);
	g_xvel_you *= 0.82f;
	g_xvel_foe *= 0.82f;
	drops_tick();
	if (g_state != ST_DUEL && g_state != ST_BONUS)
		return;
	if (g_bonus == B_BOTTLE)
		tick_gallery();
	else if (g_bonus == B_KNIFE || g_bonus == B_THROW)
		tick_throws();
	else if (g_bonus == B_BIRD)
		tick_birds();
	/* Thrown rounds end after six shots. The gallery scores whatever broke
	   once the cylinder is empty. Only shooting the assistant fails it. */
	if (g_endless) {
		if (g_ammo <= 0 && !shots_flying())
			g_ammo = 6;
	} else if (g_state == ST_BONUS && g_bonus != B_BOTTLE && g_shots >= 6 && !shots_flying())
		finish(1);
	else if (g_state == ST_BONUS && g_bonus == B_BOTTLE && !g_bonusfail && g_ammo <= 0 && !shots_flying()) {
		g_dry_ms += 33;
		if (g_dry_ms >= 700)
			finish(1);
	} else if (g_state == ST_BONUS && g_time_ms > 22000)
		finish(1);
	else
		g_dry_ms = 0;
	if (!g_bonus && g_state == ST_DUEL && g_shots >= 6 && g_ammo <= 0 && !shots_flying()
		&& g_hp > 0 && g_ehp > 0 && g_pos_you != POS_DEAD && g_pos_foe != POS_DEAD) {
		g_draw = 1;
		finish(0);
	}
}

static void note_target(void)
{
	g_broke++;
}

static void fly_shots(void)
{
	int s, k, i;
	for (s = 0; s < 8; s++) {
		Shot *b = &g_shot[s];
		if (!b->live)
			continue;
		for (k = 0; k < 12 && b->live; k++) {
			int hx = (int)b->x;
			int hy = (int)b->y;
			int zone;
			b->x += b->vx;
			b->y += b->vy;
			if (b->x < -8 || b->x > SW + 8 || b->y < -8 || b->y > SH + 8) {
				b->live = 0;
				break;
			}
			if (b->from_you && (g_bonus == B_KNIFE || g_bonus == B_THROW) && g_bot[0].state == 1
				&& g_bot[0].age >= 8) {
				int bx = toss_x(g_bot[0].x);
				int by = toss_y(g_bot[0].y);
				if (bx < foe_feet() - 28 && abs((int)b->x - bx) <= 14 && abs((int)b->y - by) <= 14) {
					note_target();
					b->live = 0;
					if (g_bonus == B_THROW) {
						/* A shot knife keeps falling until it hits the ground. */
						if (sfx_knife.ok)
							play_sfx(&sfx_knife);
						else
							play_sfx(&sfx_hit);
						g_bot[0].state = 6;
						g_bot[0].stuck = 0;
						g_bot[0].vx *= 0.2f;
						g_bot[0].vy = 5.f;
						g_bot[0].rot = -20.f + (float)rnd(41);
					} else {
						g_bot[0].state = 2;
						g_bot[0].age = 18;
						g_bot[0].rot = 0.f;
						g_bot[0].vx = 0.f;
						g_bot[0].vy = 0.f;
						play_sfx(&sfx_smash);
						shatter(toss_x(g_bot[0].x), toss_y(g_bot[0].y));
					}
					throw_next();
				}
			}
			if (b->live && b->from_you && g_bonus == B_BOTTLE) {
				for (i = 0; i < 6; i++) {
					int bx, by;
					if (g_bot[i].state != 4)
						continue;
					gal_at(i, g_bot[i].x, g_bot[i].y, &bx, &by);
					if (abs((int)b->x - bx) <= 12 && abs((int)b->y - by) <= 16) {
						g_bot[i].state = 2;
						g_bot[i].age = 18;
						g_bot[i].rot = 0.f;
						note_target();
						b->live = 0;
						play_sfx(&sfx_smash);
						shatter(bx, by);
						break;
					}
				}
			}
			if (b->live && b->from_you && g_bonus == B_BIRD) {
				for (i = 0; i < 6; i++) {
					int bx, by;
					Flyer *bird = &g_bird[i];
					if (!bird->live || bird->drop)
						continue;
					bx = bird_sx(bird->x);
					by = bird_sy(bird->y);
					if (abs((int)b->x - bx) <= 18 && abs((int)b->y - by) <= 16) {
						bird->drop = 1;
						bird->rot -= 20.f;
						bird->vx += 25.f * ((float)rnd(1000) / 1000.f);
						bird->vy -= 25.f * ((float)rnd(1000) / 1000.f);
						note_target();
						b->live = 0;
						if (sfx_quack.ok)
							play_sfx(&sfx_quack);
						else
							play_sfx(&sfx_hit);
						break;
					}
				}
			}
			if (!b->live)
				break;
			if (b->from_you)
				zone = zone_of(1, (int)b->x, (int)b->y);
			else
				zone = zone_of(0, (int)b->x, (int)b->y);
			if (!zone)
				continue;
			hx = (int)b->x;
			hy = (int)b->y;
			b->live = 0;
			if (b->from_you && g_bonus) {
				/* Any shot on the assistant fails the bonus. In the gallery
				   the bottles still up fall with him and shatter for free. */
				g_bonusfail = 1;
				if (g_bonus == B_BOTTLE)
					drop_gallery();
				hurt(1, zone, hx, hy, 1.f);
				if (g_bonus != B_BOTTLE)
					finish(0);
			} else if (b->from_you) {
				hurt(1, zone, hx, hy, 1.f);
				if (g_ehp <= 0)
					finish(1);
			} else {
				hurt(0, zone, hx, hy, -1.f);
				if (g_hp <= 0) {
					if (g_bonus)
						g_died = 1;
					finish(0);
				}
			}
			break;
		}
	}
}

static void tick_play(int dt, u32 down, u32 held)
{
	int frames = 0;
	if (g_state == ST_COUNT) {
		g_aim_x = 48;
		g_aim_y = 210;
		/* 9!: off the cylinder, starttime resets and the 3-2-1 starts over. */
		if (!in_chamber()) {
			g_hold_ms = 0;
			g_beat = 0;
			return;
		}
		g_hold_ms += dt;
		/* One second on 3, on 2, and on 1. Heartbeat on each, same as sound 120. */
		if (g_hold_ms < 1000) {
			if (g_beat != 1) {
				g_beat = 1;
				play_sfx(&sfx_heart);
			}
		} else if (g_hold_ms < 2000) {
			if (g_beat != 2) {
				g_beat = 2;
				play_sfx(&sfx_heart);
			}
		} else if (g_hold_ms < 3000) {
			if (g_beat != 3) {
				g_beat = 3;
				play_sfx(&sfx_heart);
			}
		} else {
			g_state = ST_DUEL;
			g_aim_x = 250;
			g_aim_y = 110;
			g_cool_foe = 0;
			if (sfx_monitor.ok)
				play_sfx(&sfx_monitor);
			else
				play_sfx(&sfx_heart);
		}
		return;
	}
	aim_from_pad(held);
	g_acc += dt;
	while (g_acc >= 33 && frames < 3 && (g_state == ST_DUEL || g_state == ST_BONUS)) {
		g_acc -= 33;
		sim_frame();
		frames++;
	}
	if (g_acc > 100)
		g_acc = 0;
	if (g_state != ST_DUEL && g_state != ST_BONUS)
		return;
	if (g_hp > 0 && g_pos_you != POS_DEAD && g_cool_you <= 0) {
		int tap = (down & KEY_TOUCH) != 0;
		int l = (down & KEY_L) != 0;
		int r = (down & KEY_R) != 0;
		if (tap || l || r)
			fire_player();
	}
}

static void leave_practice(void)
{
	if (g_you_saved) {
		g_you = g_you_main;
		g_you_saved = 0;
		g_hat_you = g_hat_hold;
	}
	g_practice = 0;
	g_endless = 0;
	g_force_bonus = 0;
	g_bonus = 0;
	g_bonuslevel = 0;
	g_state = ST_PRACTICE;
}

static void advance(void)
{
	play_sfx(&sfx_tick);
	if (g_practice) {
		leave_practice();
		return;
	}
	if (g_draw) {
		begin_round();
		return;
	}
	if (!g_won) {
		/* A duel death restarts the run. A failed bonus does not:
		   bonusgo is still set, so the continue button leaves gamelevel alone
		   and the next load is that level's duel. */
		if (g_bonus && !g_died) {
			begin_round();
			return;
		}
		back_to_start();
		return;
	}
	if (g_bonus) {
		begin_round();
		return;
	}
	if (g_level >= 9) {
		g_state = ST_WIN;
		return;
	}
	g_level++;
	begin_round();
}

static void draw_play_text(void)
{
	const char *word = "HOLD GUN";
	if (g_state == ST_COUNT) {
		if (g_beat == 1)
			word = "3";
		else if (g_beat == 2)
			word = "2";
		else if (g_beat == 3)
			word = "1";
		else if (g_hold_ms > 0)
			word = "3";
		draw_text_c(46, word, g_beat ? 4 : 2, 170, 28, 22);
		if (in_chamber())
			draw_text_c(92, "KEEP HOLDING", 1, 40, 120, 40);
		else
			draw_text_c(92, "HOLD THE GUN", 1, 160, 40, 30);
		return;
	}
	if (g_state == ST_DUEL || g_state == ST_BONUS) {
		if (g_state == ST_BONUS) {
			word = "BOTTLES";
			if (g_bonus == B_THROW)
				word = "KNIVES";
			else if (g_bonus == B_BIRD)
				word = "BIRDS";
			draw_text_c(28, word, 2, 170, 40, 28);
		} else
			draw_text_c(40, "FIRE!", 3, 190, 24, 18);
	}
}

static void render_play(void)
{
	int holster = g_state == ST_COUNT;
	draw_world(holster);
	if (g_state == ST_COUNT) {
		if (!bottom_zoomed())
			draw_play_text();
		return;
	}
	if (g_state == ST_DUEL || g_state == ST_BONUS) {
		float ox = (float)g_muzz_x;
		float oy = (float)g_muzz_y;
		float dx = (float)g_aim_x - ox;
		float dy = (float)g_aim_y - oy;
		float len = hypotf(dx, dy);
		if (len < 1.f)
			len = 1.f;
		dx /= len;
		dy /= len;
		line(g_muzz_x, g_muzz_y, (int)(ox + dx * 420.f), (int)(oy + dy * 420.f), 170, 36, 36);
		{
			int i;
			for (i = -8; i <= 8; i++) {
				plot(g_aim_x + i, g_aim_y, 210, 30, 30, 255);
				plot(g_aim_x, g_aim_y + i, 210, 30, 30, 255);
			}
		}
		if (!bottom_zoomed())
			draw_play_text();
	}
}

static void draw_card(void)
{
	char buf[32];
	const char *title = "YOU DIED";
	int tr = 160, tg = 24, tb = 18;
	fill(18, 22, 364, 196, 92, 52, 28);
	fill(26, 30, 348, 180, 255, 255, 204);
	if (g_state == ST_WIN) {
		title = "MOST FEARED";
		tr = 20;
		tg = 110;
		tb = 30;
	} else if (g_draw) {
		title = "DRAW";
		tr = 120;
		tg = 80;
		tb = 20;
	} else if (g_bonus && !g_won) {
		title = "BONUS FAILED";
	} else if (g_bonus == B_BIRD) {
		title = g_won ? "BIRDS CLEARED" : "BIRD ROUND";
		tr = 20; tg = 90; tb = 40;
	} else if (g_bonus == B_THROW) {
		title = g_won ? "KNIVES CLEARED" : "KNIFE ROUND";
		tr = 20; tg = 90; tb = 40;
	} else if (g_bonus == B_KNIFE || g_bonus == B_BOTTLE) {
		title = g_won ? "BOTTLES CLEARED" : "BOTTLE ROUND";
		tr = 20; tg = 90; tb = 40;
	} else if (g_won) {
		title = "ROUND WON";
		tr = 20;
		tg = 110;
		tb = 30;
	}
	draw_text_c(40, title, 2, tr, tg, tb);
	if (g_state == ST_WIN) {
		sprintf(buf, "TOTAL %d PTS", g_total);
		draw_text_c(96, buf, 2, 40, 32, 28);
		draw_text_c(150, "A TO CONTINUE", 1, 90, 80, 70);
		return;
	}
	sprintf(buf, "LEVEL %d/9", g_level);
	if (g_practice)
		draw_text_c(70, g_endless ? "ENDLESS" : "PRACTICE", 2, 40, 32, 28);
	else
		draw_text_c(70, buf, 2, 40, 32, 28);
	if (g_bonus) {
		const char *unit = "BOTTLES";
		if (g_bonus == B_THROW)
			unit = "KNIVES";
		else if (g_bonus == B_BIRD)
			unit = "BIRDS";
		sprintf(buf, "%s %d PTS", unit, g_acc_pts);
		draw_text_c(110, buf, 2, 30, 30, 30);
		sprintf(buf, "SPEED %d PTS", g_time_pts);
		draw_text_c(140, buf, 2, 30, 30, 30);
	} else if (g_won || g_draw) {
		sprintf(buf, "SPEED %d PTS", g_time_pts);
		draw_text_c(96, buf, 2, 30, 30, 30);
		sprintf(buf, "ACCURACY %d PTS", g_acc_pts);
		draw_text_c(120, buf, 2, 30, 30, 30);
		sprintf(buf, "HEALTH %d PTS", g_life_pts);
		draw_text_c(144, buf, 2, 30, 30, 30);
	}
	sprintf(buf, "+%d PTS", g_round_add);
	draw_text_c(168, buf, 1, 110, 70, 50);
	if (g_practice && g_endless) {
		int which = g_bonus == B_THROW ? 1 : 0;
		sprintf(buf, "BEST %d SHOT", g_end_best[which][g_diff]);
		draw_text_c(190, buf, 1, 80, 60, 40);
	} else if (g_practice) {
		draw_text_c(190, "NOT ON THE RECORD", 1, 80, 60, 40);
	} else {
		sprintf(buf, "TOTAL %d PTS", g_total);
		draw_text_c(190, buf, 1, 80, 60, 40);
	}
}

static const char *prac_name(int i)
{
	static const char *bonus[6] = {
		"BOTTLES", "GALLERY", "BIRDS", "KNIVES",
		"ENDLESS BOTTLES", "ENDLESS KNIVES"
	};
	static char buf[12];
	if (i < 9) {
		sprintf(buf, "LEVEL %d", i + 1);
		return buf;
	}
	if (i > 14)
		i = 14;
	return bonus[i - 9];
}

static int prac_round(int menu)
{
	int i = menu - 2;
	if (i <= 0)
		return 13;
	if (i == 1)
		return 14;
	return i - 2;
}

static const char *prac_line(int i)
{
	static char buf[24];
	const char *d;
	if (i <= 0) {
		d = g_diff == 0 ? "EASY" : (g_diff == 1 ? "NORMAL" : "HARD");
		sprintf(buf, "DIFFICULTY %s", d);
		return buf;
	}
	if (i == 1)
		return "CHARACTER";
	return prac_name(prac_round(i));
}

static int level_top(void)
{
	int i, top;
	if (g_prac_i < 2)
		return 0;
	if (g_prac_i > 16)
		g_prac_i = 16;
	i = g_prac_i - 2;
	top = i - 2;
	if (top < 0)
		top = 0;
	if (top > 10)
		top = 10;
	return top;
}

static void prac_activate(int i)
{
	if (i <= 0) {
		g_diff = (g_diff + 1) % 3;
		return;
	}
	if (i == 1) {
		g_state = ST_PRAC_PICK;
		return;
	}
	start_practice(prac_round(i));
}

static void draw_prac_row(int menu, int y)
{
	fill(BOT_X + 16, y - 2, 288, 16, 20, 16, 12);
	if (menu == g_prac_i)
		fill(BOT_X + 18, y, 284, 12, 255, 214, 150);
	else
		fill(BOT_X + 18, y, 284, 12, 255, 248, 236);
	draw_text(BOT_X + 24, y + 2, prac_line(menu), 1, 30, 22, 16);
}

static void draw_prac_scores(void)
{
	int i;
	const char *mode[3] = {"EASY", "NORMAL", "HARD"};
	const char *row[2] = {"ENDLESS BOTTLES", "ENDLESS KNIVES"};
	char buf[24];
	fill(0, 0, SW, SH, 244, 168, 72);
	fill(36, 16, 328, 208, 20, 16, 12);
	fill(44, 24, 312, 192, 255, 248, 236);
	draw_text_c(32, "PRACTICE", 2, 30, 18, 12);
	for (i = 0; i < 2; i++) {
		int d, y = 62 + i * 70;
		draw_text_c(y, row[i], 1, 120, 48, 24);
		for (d = 0; d < 3; d++) {
			sprintf(buf, "%s %d SHOT", mode[d], g_end_best[i][d]);
			draw_text_c(y + 16 + d * 14, buf, 1, 40, 28, 18);
		}
	}
}

static void draw_practice(void)
{
	int r, top;
	if (g_prac.ok)
		blit(&g_prac, BOT_X, 0, 0);
	else
		fill(BOT_X, 0, BOT_W, SH, 196, 140, 84);
	/* Difficulty and character stay put. The level list under them scrolls. */
	draw_prac_row(0, 96);
	draw_prac_row(1, 114);
	top = level_top();
	for (r = 0; r < 5; r++) {
		draw_prac_row(top + r + 2, 142 + r * 16);
	}
	fill(BOT_X + 16, 226, 288, 12, 20, 16, 12);
	draw_text(BOT_X + 24, 228, "A START    B BACK", 1, 255, 236, 210);
}

static void show(void)
{
	if (g_state == ST_TITLE) {
		char buf[32];
		draw_logo();
		sprintf(buf, "HIGH SCORE %d PTS", g_best_score);
		draw_text_c(176, buf, 2, 40, 24, 16);
		fill(4, SH - 20, 78, 16, 20, 16, 12);
		fill(6, SH - 18, 74, 12, 255, 248, 236);
		draw_text(8, SH - 16, "L PRACTICE", 1, 30, 22, 16);
		present_screen(GFX_TOP, SW);
		draw_start();
		present_bottom();
		return;
	}
	if (g_state == ST_PICK) {
		draw_logo();
		present_screen(GFX_TOP, SW);
		draw_pick();
		present_bottom();
		return;
	}
	if (g_state == ST_RECORDS) {
		draw_logo();
		present_screen(GFX_TOP, SW);
		draw_records();
		present_bottom();
		return;
	}
	if (g_state == ST_PRACTICE) {
		draw_prac_scores();
		present_screen(GFX_TOP, SW);
		draw_practice();
		present_bottom();
		return;
	}
	if (g_state == ST_PRAC_PICK) {
		draw_logo();
		present_screen(GFX_TOP, SW);
		draw_pick();
		present_bottom();
		return;
	}
	if (g_state == ST_BRIEF) {
		draw_world(0);
		draw_brief(0);
		present_bottom();
		draw_brief(1);
		present_screen(GFX_TOP, SW);
		return;
	}
	render_play();
	if (g_state == ST_RESULT || g_state == ST_WIN) {
		present_bottom();
		draw_card();
		present_screen(GFX_TOP, SW);
		return;
	}
	if (bottom_zoomed()) {
		present_bottom();
		draw_play_text();
		present_screen(GFX_TOP, SW);
		return;
	}
	present_screen(GFX_TOP, SW);
	if (g_state == ST_COUNT) {
		fill(BOT_X, 164, 90, 2, 180, 40, 30);
		fill(BOT_X, 238, 90, 2, 180, 40, 30);
		fill(BOT_X, 164, 2, 76, 180, 40, 30);
		fill(BOT_X + 88, 164, 2, 76, 180, 40, 30);
		draw_stylus(BOT_X + 28, 176);
	}
	present_bottom();
}

static int read_arm_img(FILE *f, Img *s, short *ox, short *oy)
{
	u16 w, h;
	s16 sox, soy;
	if (fread(&w, 2, 1, f) != 1 || fread(&h, 2, 1, f) != 1)
		return 0;
	if (fread(&sox, 2, 1, f) != 1 || fread(&soy, 2, 1, f) != 1)
		return 0;
	if (!w || !h || w > 400 || h > 240)
		return 0;
	s->px = malloc((size_t)w * h * 4);
	if (!s->px || fread(s->px, 1, (size_t)w * h * 4, f) != (size_t)w * h * 4) {
		free(s->px);
		s->px = NULL;
		return 0;
	}
	s->w = w;
	s->h = h;
	s->ok = 1;
	*ox = sox;
	*oy = soy;
	return 1;
}

static void load_arms(void)
{
	FILE *f;
	char mag[4];
	u16 nskins, mark, nframes, nbones;
	int i;
	f = fopen("romfs:/armart.bin", "rb");
	if (!f)
		return;
	if (fread(mag, 1, 4, f) != 4 || memcmp(mag, "ARM1", 4) != 0
		|| fread(&nskins, 2, 1, f) != 1 || fread(&mark, 2, 1, f) != 1
		|| nskins != 11) {
		fclose(f);
		return;
	}
	for (i = 0; i < 11; i++) {
		if (!read_arm_img(f, &g_up[i], &g_up_ox[i], &g_up_oy[i])
			|| !read_arm_img(f, &g_low[i], &g_lo_ox[i], &g_lo_oy[i])) {
			fclose(f);
			return;
		}
	}
	if (!read_arm_img(f, &g_gunarm, &g_gun_ox, &g_gun_oy)
		|| !read_arm_img(f, &g_prop_hold[0], &g_hold_ox[0], &g_hold_oy[0])
		|| !read_arm_img(f, &g_prop_hold[1], &g_hold_ox[1], &g_hold_oy[1])) {
		fclose(f);
		return;
	}
	fclose(f);
	f = fopen("romfs:/armbone.bin", "rb");
	if (!f)
		return;
	if (fread(&nframes, 2, 1, f) != 1 || fread(&nbones, 2, 1, f) != 1
		|| nframes < 200 || nframes > 400 || nbones < 3 || nbones > 4) {
		fclose(f);
		return;
	}
	g_arm_m = malloc((size_t)nframes * nbones * 6 * sizeof(float));
	if (!g_arm_m || fread(g_arm_m, sizeof(float), (size_t)nframes * nbones * 6, f)
		!= (size_t)nframes * nbones * 6) {
		free(g_arm_m);
		g_arm_m = NULL;
		fclose(f);
		return;
	}
	fclose(f);
	g_arm_n = (int)nframes;
	g_arm_nb = (int)nbones;
	g_arms_ok = 1;
}

/* Circle pad repeats the D-pad directions. Stick up is positive dy, same as aim. */
static u32 circle_menu(u32 down, int dt)
{
	static int prev, acc;
	circlePosition c;
	int dir = 0;
	hidCircleRead(&c);
	if (c.dy > 90)
		dir |= KEY_DUP;
	else if (c.dy < -90)
		dir |= KEY_DDOWN;
	if (c.dx > 90)
		dir |= KEY_DRIGHT;
	else if (c.dx < -90)
		dir |= KEY_DLEFT;
	if (!dir) {
		prev = 0;
		acc = 0;
		return down;
	}
	if (dir != prev) {
		prev = dir;
		acc = 0;
		return down | dir;
	}
	acc += dt;
	if (acc >= 200) {
		acc = 0;
		return down | dir;
	}
	return down;
}

int main(int argc, char **argv)
{
	int i;
	char path[32];
	(void)argc;
	(void)argv;
	gfxInitDefault();
	aptHook(&g_apt_cookie, apt_event, NULL);
	romfsInit();
	if (R_SUCCEEDED(csndInit()))
		g_csnd = 1;
	else if (R_SUCCEEDED(ndspInit())) {
		g_audio = 1;
		ndspSetOutputMode(NDSP_OUTPUT_STEREO);
		ndspSetMasterVol(1.0f);
	}
	for (i = 0; i < 11; i++) {
		snprintf(path, sizeof(path), "romfs:/c%d.rgba", i);
		load_rgba(path, &g_body[i]);
	}
	load_rig();
	load_rgba("romfs:/flash.rgba", &g_flash);
	load_rgba("romfs:/bottle.rgba", &g_prop_bot);
	load_rgba("romfs:/smash.rgba", &g_prop_smash);
	load_rgba("romfs:/tree.rgba", &g_tree);
	load_rgba("romfs:/stylus.rgba", &g_stylus);
	load_rgba("romfs:/paper.rgba", &g_paper);
	load_rgba("romfs:/practice.rgba", &g_prac);
	load_rgba("romfs:/knife.rgba", &g_prop_knife);
	load_arms();
	for (i = 0; i < 4; i++) {
		snprintf(path, sizeof(path), "romfs:/bird%d.rgba", i);
		load_rgba(path, &g_prop_bird[i]);
	}
	g_title = load_565("romfs:/title.565");
	if (g_csnd || g_audio) {
		load_sfx(&sfx_gun, "romfs:/gunshot.pcm", 0);
		load_sfx(&sfx_cock, "romfs:/cock.pcm", 1);
		load_sfx(&sfx_dry, "romfs:/dry.pcm", 2);
		load_sfx(&sfx_hit, "romfs:/hit.pcm", 3);
		load_sfx(&sfx_fall, "romfs:/fall.pcm", 4);
		load_sfx(&sfx_heart, "romfs:/heartbeat.pcm", 5);
		load_sfx(&sfx_smash, "romfs:/smash.pcm", 6);
		load_sfx(&sfx_click, "romfs:/click.pcm", 7);
		load_sfx(&sfx_chime, "romfs:/chime.pcm", 8);
		load_sfx(&sfx_monitor, "romfs:/monitor.pcm", 9);
		load_sfx(&sfx_throw, "romfs:/throw.pcm", 10);
		load_sfx(&sfx_throwv[0], "romfs:/throw1.pcm", 10);
		load_sfx(&sfx_throwv[1], "romfs:/throw2.pcm", 10);
		load_sfx(&sfx_throwv[2], "romfs:/throw3.pcm", 10);
		load_sfx(&sfx_throwv[3], "romfs:/throw4.pcm", 10);
		load_sfx(&sfx_knife, "romfs:/knife.pcm", 11);
		load_sfx(&sfx_stab[0], "romfs:/knifehit1.pcm", 21);
		load_sfx(&sfx_stab[1], "romfs:/knifehit2.pcm", 21);
		load_sfx(&sfx_stab[2], "romfs:/knifehit3.pcm", 21);
		load_sfx(&sfx_quack, "romfs:/quack.pcm", 12);
		load_sfx(&sfx_whiz, "romfs:/whiz.pcm", 13);
		load_sfx(&sfx_spin, "romfs:/spin.pcm", 14);
		load_sfx(&sfx_tick, "romfs:/tick.pcm", 15);
		load_sfx(&sfx_music, "romfs:/menu.pcm", 22);
	}
	load_records();
	g_state = ST_TITLE;
	g_level = 1;
	g_you = 1;
	g_prac_you = 1;
	g_diff = 1;
	g_mult = 1 + rnd(99);
	g_prev = osGetTime();

	while (aptMainLoop()) {
		u32 down, held;
		u64 now;
		int dt;
		hidScanInput();
		down = hidKeysDown();
		held = hidKeysHeld();
		now = osGetTime();
		dt = (int)(now - g_prev);
		g_prev = now;
		if (dt < 0)
			dt = 0;
		if (dt > 50)
			dt = 50;
		if (g_asleep)
			music_stop();
		else if (g_state == ST_TITLE || g_state == ST_PICK || g_state == ST_RECORDS || g_state == ST_PRACTICE || g_state == ST_PRAC_PICK)
			music_start();
		else
			music_stop();
		if (down & KEY_START)
			break;
		if (g_state == ST_TITLE) {
			int x, y;
			down = circle_menu(down, dt);
			if (down & KEY_DUP) {
				g_title_i = (g_title_i + 2) % 3;
				play_sfx(&sfx_tick);
			}
			if (down & KEY_DDOWN) {
				g_title_i = (g_title_i + 1) % 3;
				play_sfx(&sfx_tick);
			}
			if (down & KEY_DLEFT) {
				g_title_i = 1;
				g_diff = (g_diff + 2) % 3;
				play_sfx(&sfx_tick);
			}
			if (down & KEY_DRIGHT) {
				g_title_i = 1;
				g_diff = (g_diff + 1) % 3;
				play_sfx(&sfx_tick);
			}
			if (down & KEY_Y) {
				play_sfx(&sfx_tick);
				g_state = ST_RECORDS;
			}
			if (down & KEY_L) {
				play_sfx(&sfx_tick);
				g_state = ST_PRACTICE;
			}
			if ((down & KEY_TOUCH) && touch_xy(&x, &y)) {
				if (y >= 28 && y < 84 && x >= 90 && x < 310) {
					play_sfx(&sfx_tick);
					g_title_i = 0;
					g_state = ST_PICK;
				} else if (y >= 108 && y < 146) {
					int col = (x - 48) / 104;
					if (x >= 48 && col >= 0 && col < 3) {
						g_title_i = 1;
						g_diff = col;
						play_sfx(&sfx_tick);
					}
				} else if (y >= 168 && y < 210 && x >= 90 && x < 310) {
					play_sfx(&sfx_tick);
					g_title_i = 2;
					g_state = ST_RECORDS;
				}
			}
			if (down & KEY_A) {
				play_sfx(&sfx_tick);
				if (g_title_i == 2)
					g_state = ST_RECORDS;
				else if (g_title_i == 1)
					g_diff = (g_diff + 1) % 3;
				else
					g_state = ST_PICK;
			}
		} else if (g_state == ST_RECORDS) {
			if (down & (KEY_B | KEY_A | KEY_TOUCH)) {
				play_sfx(&sfx_tick);
				g_state = ST_TITLE;
			}
		} else if (g_state == ST_PRACTICE) {
			int x, y, top, r;
			down = circle_menu(down, dt);
			if (down & KEY_B) {
				play_sfx(&sfx_tick);
				g_state = ST_TITLE;
			}
			if (down & KEY_X) {
				play_sfx(&sfx_tick);
				g_state = ST_PRAC_PICK;
			}
			if (down & KEY_DUP) {
				g_prac_i = (g_prac_i + 16) % 17;
				play_sfx(&sfx_tick);
			}
			if (down & KEY_DDOWN) {
				g_prac_i = (g_prac_i + 1) % 17;
				play_sfx(&sfx_tick);
			}
			if (down & KEY_DLEFT) {
				g_diff = (g_diff + 2) % 3;
				play_sfx(&sfx_tick);
			}
			if (down & KEY_DRIGHT) {
				g_diff = (g_diff + 1) % 3;
				play_sfx(&sfx_tick);
			}
			if (down & KEY_A) {
				play_sfx(&sfx_tick);
				prac_activate(g_prac_i);
			}
			if ((down & KEY_TOUCH) && touch_xy(&x, &y)) {
				if (y >= 94 && y < 112 && x >= BOT_X + 16 && x < BOT_X + 304) {
					g_prac_i = 0;
					play_sfx(&sfx_tick);
					prac_activate(0);
				} else if (y >= 112 && y < 130 && x >= BOT_X + 16 && x < BOT_X + 304) {
					g_prac_i = 1;
					play_sfx(&sfx_tick);
					prac_activate(1);
				} else {
					top = level_top();
					for (r = 0; r < 5; r++) {
						int ry = 142 + r * 16;
						if (y >= ry - 2 && y < ry + 14 && x >= BOT_X + 16 && x < BOT_X + 304) {
							g_prac_i = top + r + 2;
							play_sfx(&sfx_tick);
							prac_activate(g_prac_i);
						}
					}
				}
			}
		} else if (g_state == ST_PRAC_PICK) {
			down = circle_menu(down, dt);
			if (down & KEY_DLEFT) {
				g_prac_you = (g_prac_you + 9) % 10;
				play_sfx(&sfx_tick);
			}
			if (down & KEY_DRIGHT) {
				g_prac_you = (g_prac_you + 1) % 10;
				play_sfx(&sfx_tick);
			}
			if (down & KEY_DUP) {
				g_prac_you = (g_prac_you + 5) % 10;
				play_sfx(&sfx_tick);
			}
			if (down & KEY_DDOWN) {
				g_prac_you = (g_prac_you + 5) % 10;
				play_sfx(&sfx_tick);
			}
			if (down & KEY_TOUCH) {
				int x, y, col, row, pick;
				if (touch_xy(&x, &y)) {
					col = (x - 46) / 62;
					row = (y >= 32 && y < 124) ? 0 : ((y >= 128 && y < 220) ? 1 : -1);
					if (col >= 0 && col < 5 && row >= 0 && ((x - 46) % 62) < 58) {
						pick = row * 5 + col;
						play_sfx(&sfx_tick);
						if (pick == g_prac_you)
							g_state = ST_PRACTICE;
						else
							g_prac_you = pick;
					}
				}
			}
			if (down & KEY_B) {
				play_sfx(&sfx_tick);
				g_state = ST_PRACTICE;
			} else if (down & KEY_A) {
				play_sfx(&sfx_tick);
				g_state = ST_PRACTICE;
			}
		} else if (g_state == ST_PICK) {
			down = circle_menu(down, dt);
			if (down & KEY_DLEFT) {
				g_you = (g_you + 9) % 10;
				play_sfx(&sfx_tick);
			}
			if (down & KEY_DRIGHT) {
				g_you = (g_you + 1) % 10;
				play_sfx(&sfx_tick);
			}
			if (down & KEY_DUP) {
				g_you = (g_you + 5) % 10;
				play_sfx(&sfx_tick);
			}
			if (down & KEY_DDOWN) {
				g_you = (g_you + 5) % 10;
				play_sfx(&sfx_tick);
			}
			if (down & KEY_TOUCH) {
				int x, y, col, row, pick;
				if (touch_xy(&x, &y)) {
					col = (x - 46) / 62;
					row = (y >= 32 && y < 124) ? 0 : ((y >= 128 && y < 220) ? 1 : -1);
					if (col >= 0 && col < 5 && row >= 0 && ((x - 46) % 62) < 58) {
						pick = row * 5 + col;
						play_sfx(&sfx_tick);
						if (pick == g_you)
							begin_round();
						else
							g_you = pick;
					}
				}
			}
			if (down & KEY_B) {
				play_sfx(&sfx_tick);
				g_state = ST_TITLE;
			} else if (down & KEY_A) {
				play_sfx(&sfx_tick);
				begin_round();
			}
		} else if (g_state == ST_BRIEF) {
			int x, y;
			clip_step_one(1);
			if (down & KEY_B) {
				play_sfx(&sfx_tick);
				if (g_practice) {
					leave_practice();
				} else {
					g_bonus = 0;
					g_state = ST_PICK;
				}
			} else if (down & KEY_A)
				start_bonus();
			else if ((down & KEY_TOUCH) && touch_xy(&x, &y)) {
				if (x >= 118 && x < 282 && y >= 142 && y < 174)
					start_bonus();
			}
		} else if (g_state == ST_COUNT || g_state == ST_DUEL || g_state == ST_BONUS)
			tick_play(dt, down, held);
		else if (g_state == ST_RESULT) {
			int frames = 0;
			g_hold_ms += dt;
			g_acc += dt;
			while (g_acc >= 33 && frames < 3) {
				g_acc -= 33;
				settle_frame();
				frames++;
			}
			if (g_acc > 100)
				g_acc = 0;
			if (g_hold_ms > 1600 && (down & (KEY_A | KEY_TOUCH)))
				advance();
			else if (g_hold_ms > 2400)
				advance();
		} else if (g_state == ST_WIN) {
			if (down & (KEY_A | KEY_TOUCH)) {
				play_sfx(&sfx_tick);
				back_to_start();
			}
		}
		show();
		gfxFlushBuffers();
		gfxSwapBuffers();
		gspWaitForVBlank();
	}
	if (g_audio)
		ndspExit();
	if (g_csnd)
		csndExit();
	romfsExit();
	gfxExit();
	return 0;
}
