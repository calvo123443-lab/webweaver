// WEB WEAVER - original GBA platformer (run, jump, web-swing, web-shot, punch, boss fight)
// Pure C, no libraries: only devkitARM (arm-none-eabi-gcc). All art is generated in code.
#include <stdint.h>

typedef uint8_t u8; typedef uint16_t u16; typedef uint32_t u32; typedef int32_t s32;

#define REG_DISPCNT  (*(volatile u16*)0x04000000)
#define REG_VCOUNT   (*(volatile u16*)0x04000006)
#define REG_BG0CNT   (*(volatile u16*)0x04000008)
#define REG_BG0HOFS  (*(volatile u16*)0x04000010)
#define REG_BG0VOFS  (*(volatile u16*)0x04000012)
#define REG_KEYINPUT (*(volatile u16*)0x04000130)
#define PAL_BG    ((volatile u16*)0x05000000)
#define PAL_OBJ   ((volatile u16*)0x05000200)
#define VRAM16    ((volatile u16*)0x06000000)
#define BG_TILES  ((volatile u32*)0x06000000)
#define OBJ_TILES ((volatile u32*)0x06010000)
#define OAM_MEM   ((volatile u16*)0x07000000)
#define RGB15(r,g,b) ((r)|((g)<<5)|((b)<<10))

#define KEY_A 1
#define KEY_B 2
#define KEY_START 8
#define KEY_RIGHT 16
#define KEY_LEFT 32
#define KEY_R 256
#define KEY_L 512

// ---------- TUNING (all in 8.8 fixed point unless noted) ----------
#define GRAVITY      56
#define JUMP_V      -1040
#define RUN_V        384
#define MAX_FALL     1536
#define SWING_PUMP   14      // extra push while holding left/right on the rope
#define ANCHOR_RANGE 130     // pixels
#define MAPW 64
#define NANCH 3
#define NDRONE 3
#define BOSS_HP 20
#define PLAYER_HP 5

// OBJ tile slots
#define T_HERO 0
#define T_SHOT 4
#define T_DOT  5
#define T_HUD  6
#define T_HOOK 7
#define T_BOSS 8
#define T_DRONE 24

// ---------- pixel helpers ----------
static void put_px(volatile u32 *tiles, int base, int wt, int x, int y, int c) {
    volatile u32 *t = tiles + (base + (y >> 3) * wt + (x >> 3)) * 8 + (y & 7);
    int sh = (x & 7) * 4;
    *t = (*t & ~(0xFu << sh)) | ((u32)c << sh);
}
static void rect(volatile u32 *tiles, int base, int wt, int x, int y, int w, int h, int c) {
    for (int j = 0; j < h; j++) for (int i = 0; i < w; i++) put_px(tiles, base, wt, x + i, y + j, c);
}
static int hexv(char ch) { return ch <= '9' ? ch - '0' : ch - 'a' + 10; }
static void blit(volatile u32 *tiles, int base, int wt, int w, int h, const char *const *rows) {
    for (int y = 0; y < h; y++) for (int x = 0; x < w; x++)
        put_px(tiles, base, wt, x, y, hexv(rows[y][x]));
}

// ---------- art (pixel strings: hex digit = palette index) ----------
static const char *const hero_art[16] = {
    "0000011111100000",
    "0000011111100000",
    "0000014444410000",
    "0000011111100000",
    "0011111111111100",
    "0011112222111100",
    "0011112222111100",
    "0011111111111100",
    "0000333333330000",
    "0000111111110000",
    "0000111111110000",
    "0000111001110000",
    "0000111001110000",
    "0000111001110000",
    "0002222002222000",
    "0002222002222000",
};
static const char *const t_pave[8]   = {"11111111","11111111","33343333","33343333","44444444","33333433","33333433","44444444"};
static const char *const t_brick[8]  = {"33343333","33343333","44444444","33333433","33333433","44444444","33343333","33343333"};
static const char *const t_wall[8]   = {"55555555","55555555","55555555","55555555","55555555","55555555","55555555","55555555"};
static const char *const t_window[8] = {"55555555","55666655","55666655","55666655","55666655","55555555","55555555","55555555"};
static const char *const t_shot[8]   = {"00099000","00999900","09999990","99944999","99944999","09999990","00999900","00099000"};
static const char *const t_dot[8]    = {"00000000","00000000","00044000","00444400","00444400","00044000","00000000","00000000"};
static const char *const t_hud[8]    = {"55555550","55555550","55555550","55555550","55555550","55555550","55555550","00000000"};
static const char *const t_hook[8]   = {"00044000","00444400","04400440","04000040","04400440","00444400","00044000","00000000"};

// ---------- level ----------
static u8 solid[20][MAPW];
static const int anch[NANCH][2] = { {144, 16}, {270, 16}, {326, 16} };
static int is_pit(int c) { return (c >= 12 && c <= 23) || (c >= 30 && c <= 43); }
static int solid_at(int x, int y) {
    if (x < 0 || x >= MAPW * 8) return 1;
    if (y < 0 || y >= 160) return 0;
    return solid[y >> 3][x >> 3];
}
static void set_map(int col, int row, int tile) {
    volatile u16 *sb = VRAM16 + (col < 32 ? 28 : 29) * 0x400;
    sb[row * 32 + (col & 31)] = (u16)tile;
}
static void build_level(void) {
    for (int c = 0; c < MAPW; c++) for (int r = 0; r < 32; r++) set_map(c, r, 0);
    for (int r = 0; r < 20; r++) for (int c = 0; c < MAPW; c++) solid[r][c] = 0;
    static const int bld[][3] = { {0,5,6}, {6,5,8}, {24,5,7}, {44,4,6}, {49,5,8}, {56,6,5} };
    for (int b = 0; b < 6; b++)
        for (int c = bld[b][0]; c < bld[b][0] + bld[b][1]; c++) {
            if (is_pit(c)) continue;
            for (int r = 17 - bld[b][2]; r <= 16; r++)
                set_map(c, r, (r % 2 == 0 && c % 2 == 1) ? 4 : 3);
        }
    for (int c = 0; c < MAPW; c++) {
        if (is_pit(c)) continue;
        set_map(c, 17, 1); solid[17][c] = 1;
        set_map(c, 18, 2); solid[18][c] = 1;
        set_map(c, 19, 2); solid[19][c] = 1;
    }
}

// ---------- OAM ----------
static u16 oam_buf[128 * 4];
static int oam_n;
static void spr(int x, int y, int size, int tile, int hflip) {
    int w = size == 0 ? 8 : size == 1 ? 16 : 32;
    if (oam_n >= 128) return;
    if (x <= -w || x >= 240 || y <= -w || y >= 160) return;
    oam_buf[oam_n * 4 + 0] = (u16)(y & 0xFF);
    oam_buf[oam_n * 4 + 1] = (u16)((x & 0x1FF) | (size << 14) | (hflip ? 0x1000 : 0));
    oam_buf[oam_n * 4 + 2] = (u16)tile;
    oam_n++;
}

// ---------- game state ----------
typedef struct { s32 x, y, vx, vy; int face, ground, hp, inv, swing, punch, cool, len6, ax, ay, safe_x; } Player;
typedef struct { int x, y, dir, alive, minx, maxx; } Drone;
typedef struct { int x, y, vx, life; } Shot;
enum { B_IDLE, B_CHARGE, B_TIRED };
typedef struct { int active, hp, x, y, state, timer, dir, cd; } Boss;

static Player p;
static Drone dr[NDRONE];
static Shot ps[3], bs[2];
static Boss boss;
static int state;      // 0 playing, 1 won, 2 dead
static int frame, camx;

static u32 isqrt(u32 n) {
    u32 r = 0, b = 1u << 30;
    while (b > n) b >>= 2;
    while (b) { if (n >= r + b) { n -= r + b; r = (r >> 1) + b; } else r >>= 1; b >>= 2; }
    return r;
}
static int hit(int ax, int ay, int aw, int ah, int bx, int by, int bw, int bh) {
    return ax < bx + bw && bx < ax + aw && ay < by + bh && by < ay + ah;
}

static void reset_game(void) {
    p.x = 24 * 256; p.y = 100 * 256; p.vx = p.vy = 0; p.face = 1; p.ground = 0;
    p.hp = PLAYER_HP; p.inv = 0; p.swing = 0; p.punch = 0; p.cool = 0; p.safe_x = 24;
    static const int dx[NDRONE] = { 56, 208, 360 };
    static const int dmin[NDRONE] = { 32, 196, 352 };
    static const int dmax[NDRONE] = { 88, 228, 376 };
    for (int i = 0; i < NDRONE; i++) { dr[i].x = dx[i]; dr[i].y = 120; dr[i].dir = 1; dr[i].alive = 1; dr[i].minx = dmin[i]; dr[i].maxx = dmax[i]; }
    for (int i = 0; i < 3; i++) ps[i].life = 0;
    for (int i = 0; i < 2; i++) bs[i].life = 0;
    boss.active = 0; boss.hp = BOSS_HP; boss.cd = 0;
    state = 0; frame = 0;
}

static void hurt_player(void) {
    if (p.inv > 0 || state != 0) return;
    p.hp--; p.inv = 90; p.vy = -700; p.vx = -p.face * 400; p.swing = 0;
    if (p.hp <= 0) state = 2;
}
static void hurt_boss(int n) {
    if (boss.cd > 0 || boss.hp <= 0) return;
    if (boss.state == B_TIRED) n *= 2;
    boss.hp -= n; boss.cd = 10;
    if (boss.hp <= 0) { boss.hp = 0; state = 1; }
}

static void try_attach(void) {
    int hx = (p.x >> 8) + 8, hy = (p.y >> 8) + 8, best = -1, bd = ANCHOR_RANGE * ANCHOR_RANGE + 1;
    for (int i = 0; i < NANCH; i++) {
        int dx = anch[i][0] - hx, dy = anch[i][1] - hy;
        int d2 = dx * dx + dy * dy;
        if (dy < -24 && d2 < bd) { bd = d2; best = i; }
    }
    if (best < 0) return;
    p.swing = 1; p.ax = anch[best][0]; p.ay = anch[best][1];
    p.len6 = (int)isqrt((u32)bd << 12);   // length in 6-bit fixed point
}

static void rope(void) {   // pendulum constraint
    s32 cx = p.x + 2048, cy = p.y + 2048;
    s32 dx = cx - p.ax * 256, dy = cy - p.ay * 256;
    s32 ddx = dx >> 2, ddy = dy >> 2;
    s32 d6 = (s32)isqrt((u32)(ddx * ddx + ddy * ddy));
    if (d6 > p.len6 && d6 > 0) {
        p.x = p.ax * 256 + dx * p.len6 / d6 - 2048;
        p.y = p.ay * 256 + dy * p.len6 / d6 - 2048;
        s32 vr = (p.vx * ddx + p.vy * ddy) / d6;
        if (vr > 0) { p.vx -= vr * ddx / d6; p.vy -= vr * ddy / d6; }
    }
}

static void move_player(void) {
    int px, py;
    p.x += p.vx;
    px = p.x >> 8; py = p.y >> 8;
    if (p.vx > 0) {
        int ex = px + 11;
        if (solid_at(ex, py + 2) || solid_at(ex, py + 8) || solid_at(ex, py + 14)) { p.x = (((ex >> 3) << 3) - 12) * 256; p.vx = 0; }
    } else if (p.vx < 0) {
        int ex = px + 4;
        if (solid_at(ex, py + 2) || solid_at(ex, py + 8) || solid_at(ex, py + 14)) { p.x = ((((ex >> 3) + 1) << 3) - 4) * 256; p.vx = 0; }
    }
    px = p.x >> 8;
    p.y += p.vy; py = p.y >> 8; p.ground = 0;
    if (p.vy >= 0) {
        if (solid_at(px + 4, py + 16) || solid_at(px + 11, py + 16)) { py = (((py + 16) >> 3) << 3) - 16; p.y = py * 256; p.vy = 0; p.ground = 1; }
    } else if (solid_at(px + 4, py) || solid_at(px + 11, py)) { py = ((py >> 3) + 1) << 3; p.y = py * 256; p.vy = 0; }
}

static void update_player(u16 keys, u16 press) {
    if (p.inv > 0) p.inv--;
    if (p.cool > 0) p.cool--;
    int dir = ((keys & KEY_RIGHT) ? 1 : 0) - ((keys & KEY_LEFT) ? 1 : 0);
    if (dir) p.face = dir;

    if ((press & KEY_R) && !p.swing) try_attach();
    if (!(keys & KEY_R) && p.swing) { p.swing = 0; if (p.vy < 0) p.vy -= 96; }

    if (p.swing) {
        p.vx += dir * SWING_PUMP;
    } else if (p.ground) {
        p.vx = dir * RUN_V;
        if (press & KEY_A) { p.vy = JUMP_V; p.ground = 0; }
    } else {
        if (dir > 0 && p.vx < RUN_V) p.vx += 24;
        if (dir < 0 && p.vx > -RUN_V) p.vx -= 24;
    }
    p.vy += GRAVITY; if (p.vy > MAX_FALL) p.vy = MAX_FALL;
    move_player();
    if (p.swing) rope();

    if ((press & KEY_B) && p.cool == 0) {   // web shot
        for (int i = 0; i < 3; i++) if (!ps[i].life) {
            ps[i].x = (p.x >> 8) + (p.face > 0 ? 14 : -6); ps[i].y = (p.y >> 8) + 4;
            ps[i].vx = p.face * 4; ps[i].life = 40; p.cool = 14; break;
        }
    }
    if ((press & KEY_L) && p.punch == 0) p.punch = 10;
    if (p.punch > 0) p.punch--;

    int px = p.x >> 8;
    if (p.ground && solid_at(px - 12, 136) && solid_at(px + 27, 136)) p.safe_x = px;
    if ((p.y >> 8) > 180) {   // fell in a pit
        p.hp--; if (p.hp <= 0) state = 2;
        p.x = p.safe_x * 256; p.y = 100 * 256; p.vx = p.vy = 0; p.swing = 0; p.inv = 60;
    }
}

static void update_shots(void) {
    for (int i = 0; i < 3; i++) if (ps[i].life) {
        ps[i].x += ps[i].vx; ps[i].life--;
        if (solid_at(ps[i].x + 4, ps[i].y + 4)) ps[i].life = 0;
    }
}

static void update_enemies(void) {
    int px = p.x >> 8, py = p.y >> 8;
    int fx = p.face > 0 ? px + 12 : px - 10;
    for (int i = 0; i < NDRONE; i++) {
        Drone *d = &dr[i];
        if (!d->alive) continue;
        if (frame & 1) { d->x += d->dir; if (d->x <= d->minx || d->x >= d->maxx) d->dir = -d->dir; }
        if (hit(px + 4, py + 2, 8, 14, d->x + 2, d->y + 4, 12, 12)) hurt_player();
        if (p.punch > 0 && hit(fx, py, 14, 16, d->x, d->y, 16, 16)) d->alive = 0;
        for (int j = 0; j < 3; j++)
            if (ps[j].life && hit(ps[j].x, ps[j].y, 8, 8, d->x, d->y, 16, 16)) { d->alive = 0; ps[j].life = 0; }
    }
}

static void update_boss(void) {
    int px = p.x >> 8, py = p.y >> 8;
    if (!boss.active) {
        if (px > 320) { boss.active = 1; boss.hp = BOSS_HP; boss.x = 450; boss.y = 104; boss.state = B_IDLE; boss.timer = 50; boss.dir = -1; }
        return;
    }
    if (boss.cd > 0) boss.cd--;
    int rage = boss.hp <= BOSS_HP / 2;
    switch (boss.state) {
    case B_IDLE:
        boss.dir = (px + 8 < boss.x + 16) ? -1 : 1;
        if (--boss.timer <= 0) {
            if (rage) for (int j = 0; j < 2; j++) if (!bs[j].life) {
                bs[j].x = boss.x + (boss.dir < 0 ? -8 : 32); bs[j].y = boss.y + 12; bs[j].vx = boss.dir * 2; bs[j].life = 120; break;
            }
            boss.state = B_CHARGE; boss.timer = 80;
        }
        break;
    case B_CHARGE:
        boss.x += boss.dir * (rage ? 3 : 2);
        if (boss.x < 392) { boss.x = 392; boss.state = B_TIRED; boss.timer = 70; }
        else if (boss.x > 476) { boss.x = 476; boss.state = B_TIRED; boss.timer = 70; }
        else if (--boss.timer <= 0) { boss.state = B_IDLE; boss.timer = 40; }
        break;
    default:
        if (--boss.timer <= 0) { boss.state = B_IDLE; boss.timer = 40; }
    }
    if (hit(px + 4, py + 2, 8, 14, boss.x + 4, boss.y + 4, 24, 28)) hurt_player();
    int fx = p.face > 0 ? px + 12 : px - 10;
    if (p.punch > 0 && hit(fx, py, 14, 16, boss.x, boss.y, 32, 32)) hurt_boss(2);
    for (int j = 0; j < 3; j++)
        if (ps[j].life && hit(ps[j].x, ps[j].y, 8, 8, boss.x, boss.y, 32, 32)) { hurt_boss(1); ps[j].life = 0; }
    for (int j = 0; j < 2; j++) if (bs[j].life) {
        bs[j].x += bs[j].vx; bs[j].life--;
        if (hit(px + 4, py + 2, 8, 14, bs[j].x, bs[j].y, 8, 8)) { hurt_player(); bs[j].life = 0; }
    }
}

static void draw_all(void) {
    int cx = camx, px = p.x >> 8, py = p.y >> 8;
    oam_n = 0;
    for (int i = 0; i < NANCH; i++) spr(anch[i][0] - 4 - cx, anch[i][1] - 4, 0, T_HOOK, 0);
    if (p.swing) {
        int hx = px + 8, hy = py + 8;
        for (int k = 1; k < 10; k++) spr(hx + (p.ax - hx) * k / 10 - 4 - cx, hy + (p.ay - hy) * k / 10 - 4, 0, T_DOT, 0);
    }
    if (!(p.inv > 0 && (frame & 4))) spr(px - cx, py, 1, T_HERO, p.face < 0);
    if (p.punch > 0) spr((p.face > 0 ? px + 14 : px - 6) - cx, py + 4, 0, T_SHOT, 0);
    for (int i = 0; i < NDRONE; i++) if (dr[i].alive) spr(dr[i].x - cx, dr[i].y, 1, T_DRONE, dr[i].dir < 0);
    for (int i = 0; i < 3; i++) if (ps[i].life) spr(ps[i].x - cx, ps[i].y, 0, T_SHOT, 0);
    if (boss.active && boss.hp > 0 && !(boss.cd > 0 && (frame & 2))) spr(boss.x - cx, boss.y, 2, T_BOSS, boss.dir < 0);
    for (int i = 0; i < 2; i++) if (bs[i].life) spr(bs[i].x - cx, bs[i].y, 0, T_SHOT, 0);
    for (int i = 0; i < p.hp; i++) spr(4 + i * 10, 4, 0, T_HUD, 0);
    if (boss.active) for (int i = 0; i < (boss.hp + 1) / 2; i++) spr(150 + i * 8, 4, 0, T_HUD, 0);
    for (int i = oam_n; i < 128; i++) oam_buf[i * 4] = 0x200;
}

static void init_video(void) {
    PAL_BG[0] = RGB15(6, 10, 20);   PAL_BG[1] = RGB15(20, 20, 22); PAL_BG[2] = RGB15(12, 12, 14);
    PAL_BG[3] = RGB15(18, 8, 6);    PAL_BG[4] = RGB15(12, 5, 4);   PAL_BG[5] = RGB15(6, 8, 14);
    PAL_BG[6] = RGB15(28, 26, 10);  PAL_BG[7] = RGB15(9, 11, 18);
    PAL_OBJ[0] = 0;                  PAL_OBJ[1] = RGB15(2, 14, 8);  PAL_OBJ[2] = RGB15(30, 24, 4);
    PAL_OBJ[3] = RGB15(1, 1, 2);     PAL_OBJ[4] = RGB15(31, 31, 31); PAL_OBJ[5] = RGB15(28, 4, 4);
    PAL_OBJ[6] = RGB15(16, 16, 18);  PAL_OBJ[7] = RGB15(8, 8, 10);  PAL_OBJ[8] = RGB15(18, 6, 24);
    PAL_OBJ[9] = RGB15(24, 31, 31);

    blit(BG_TILES, 1, 1, 8, 8, t_pave);  blit(BG_TILES, 2, 1, 8, 8, t_brick);
    blit(BG_TILES, 3, 1, 8, 8, t_wall);  blit(BG_TILES, 4, 1, 8, 8, t_window);
    for (int i = 0; i < 8; i++) BG_TILES[i] = 0;   // tile 0 = transparent

    for (int i = 0; i < 32 * 8; i++) OBJ_TILES[i] = 0;
    blit(OBJ_TILES, T_HERO, 2, 16, 16, hero_art);
    blit(OBJ_TILES, T_SHOT, 1, 8, 8, t_shot);  blit(OBJ_TILES, T_DOT, 1, 8, 8, t_dot);
    blit(OBJ_TILES, T_HUD, 1, 8, 8, t_hud);    blit(OBJ_TILES, T_HOOK, 1, 8, 8, t_hook);
    // boss (32x32): armored brute robot
    rect(OBJ_TILES, T_BOSS, 4, 4, 2, 24, 20, 6);  rect(OBJ_TILES, T_BOSS, 4, 8, 6, 16, 8, 7);
    rect(OBJ_TILES, T_BOSS, 4, 10, 8, 4, 4, 5);   rect(OBJ_TILES, T_BOSS, 4, 18, 8, 4, 4, 5);
    for (int i = 0; i < 4; i++) rect(OBJ_TILES, T_BOSS, 4, 8 + i * 4, 16, 2, 4, 4);
    rect(OBJ_TILES, T_BOSS, 4, 15, 0, 2, 2, 2);   rect(OBJ_TILES, T_BOSS, 4, 2, 24, 28, 8, 7);
    rect(OBJ_TILES, T_BOSS, 4, 4, 26, 6, 6, 6);   rect(OBJ_TILES, T_BOSS, 4, 13, 26, 6, 6, 6);
    rect(OBJ_TILES, T_BOSS, 4, 22, 26, 6, 6, 6);
    // drone (16x16)
    rect(OBJ_TILES, T_DRONE, 2, 2, 4, 12, 8, 8);  rect(OBJ_TILES, T_DRONE, 2, 6, 6, 4, 3, 5);
    rect(OBJ_TILES, T_DRONE, 2, 0, 2, 3, 4, 6);   rect(OBJ_TILES, T_DRONE, 2, 13, 2, 3, 4, 6);
    rect(OBJ_TILES, T_DRONE, 2, 4, 12, 2, 3, 7);  rect(OBJ_TILES, T_DRONE, 2, 10, 12, 2, 3, 7);

    REG_BG0CNT = (28 << 8) | (1 << 14);   // charblock 0, screenblock 28, 512x256
    REG_BG0VOFS = 0;
    REG_DISPCNT = (1 << 8) | (1 << 12) | (1 << 6);   // mode 0, BG0 + OBJ, 1D sprite mapping
    for (int i = 0; i < 128; i++) { oam_buf[i * 4] = 0x200; OAM_MEM[i * 4] = 0x200; }
    build_level();
}

int main(void) {
    u16 prev = 0;
    init_video();
    reset_game();
    for (;;) {
        while (REG_VCOUNT >= 160) {}
        while (REG_VCOUNT < 160) {}
        for (int i = 0; i < 512; i++) OAM_MEM[i] = oam_buf[i];
        REG_BG0HOFS = (u16)camx;
        PAL_BG[0] = state == 1 ? RGB15(28, 22, 4) : state == 2 ? RGB15(18, 2, 2) : RGB15(6, 10, 20);

        u16 keys = (~REG_KEYINPUT) & 0x3FF, press = keys & ~prev;
        prev = keys; frame++;
        if (state == 0) { update_player(keys, press); update_shots(); update_enemies(); update_boss(); }
        else if (press & KEY_START) reset_game();

        camx = (p.x >> 8) - 112;
        if (camx < 0) camx = 0;
        if (camx > MAPW * 8 - 240) camx = MAPW * 8 - 240;
        draw_all();
    }
}
