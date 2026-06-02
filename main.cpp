/*
 * 飞机大战 - C++ Win32 桌面版
 * 使用 Windows GDI 原生绘制，无需任何第三方库
 * 
 * 编译方式:
 *   MSVC:  cl /EHsc /O2 main.cpp /Fe:飞机大战.exe user32.lib gdi32.lib
 *   MinGW: g++ -O2 main.cpp -o 飞机大战.exe -lgdi32 -mwindows
 */

#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <cstdlib>
#include <ctime>
#include <cmath>
#include <cstdio>
#include <vector>
#include <string>
#include <algorithm>
#include <thread>

#pragma comment(lib, "user32.lib")
#pragma comment(lib, "gdi32.lib")

// ==================== 常量 ====================
const int WIN_W = 480;
const int WIN_H = 720;
const int GAME_W = 480;
const int GAME_H = 720;
const int MAX_STARS = 80;
const int MAX_PARTICLES = 500;

const double PI = 3.14159265358979323846;

// ==================== 音效系统（异步Beep） ====================
// 音效节流：限制爆炸音效触发频率，避免同时创建过多线程
int g_sfxExplosionThrottle = 0;
int g_sfxShootThrottle = 0;

void PlayBeepAsync(int freq, int durationMs) {
    std::thread([freq, durationMs]() {
        Beep(freq, durationMs);
    }).detach();
}

void SfxShoot() {
    if (g_sfxShootThrottle > 0) return;
    g_sfxShootThrottle = 2;
    PlayBeepAsync(900, 25);
}

void SfxHit() {
    PlayBeepAsync(180, 45);
}

void SfxExplosion() {
    if (g_sfxExplosionThrottle > 0) return;
    g_sfxExplosionThrottle = 4;
    PlayBeepAsync(100, 80);
}

void SfxBossExplosion() {
    std::thread([]() {
        Beep(200, 60);
        Beep(120, 80);
        Beep(60, 150);
    }).detach();
}

void SfxPowerUp() {
    std::thread([]() {
        Beep(1000, 40);
        Beep(1400, 50);
    }).detach();
}

void SfxBomb() {
    std::thread([]() {
        Beep(300, 50);
        Beep(200, 60);
        Beep(100, 100);
        Beep(60, 150);
    }).detach();
}

void SfxGameOver() {
    std::thread([]() {
        Beep(300, 120);
        Beep(200, 150);
        Beep(100, 200);
        Beep(60, 300);
    }).detach();
}

void UpdateSfxThrottle() {
    if (g_sfxExplosionThrottle > 0) g_sfxExplosionThrottle--;
    if (g_sfxShootThrottle > 0) g_sfxShootThrottle--;
}

// ==================== 工具函数 ====================
inline double RandDouble(double min, double max) {
    return min + (double)rand() / RAND_MAX * (max - min);
}

inline int RandInt(int min, int max) {
    return min + rand() % (max - min + 1);
}

// ==================== 结构体 ====================
struct Star {
    double x, y, size, speed, alpha;
};

struct Bullet {
    double x, y, vy;
};

enum EnemyType { SMALL, MEDIUM, LARGE, BOSS };

struct Enemy {
    double x, y;
    EnemyType type;
    int hp, maxHp;
    double speed;
    double phase; // 用于横向摆动
};

struct PowerUp {
    double x, y;
    int type; // 0=doubleFire, 1=shield, 2=bomb
    double speed;
};

struct Particle {
    double x, y, vx, vy;
    int life, maxLife;
    COLORREF color;
    double size;
};

struct Player {
    double x, y;
    int w, h;
    double speed;
    int fireRate;
    int fireCooldown;
    bool doubleFire;
    int doubleTimer;
    bool shield;
    int shieldTimer;
};

// ==================== 全局状态 ====================
enum GameState { STATE_START, STATE_PLAYING, STATE_OVER };
GameState g_state = STATE_START;
int g_score = 0;
int g_level = 1;
int g_lives = 3;
int g_frameCount = 0;
int g_invincibleTimer = 0;

Player g_player;
std::vector<Bullet> g_bullets;
std::vector<Enemy> g_enemies;
std::vector<PowerUp> g_powerUps;
std::vector<Particle> g_particles;
Star g_stars[MAX_STARS];

// 窗口/绘图
HWND g_hwnd = nullptr;
HBITMAP g_backBuffer = nullptr;
HDC g_backDC = nullptr;
int g_backW = 0, g_backH = 0;
HFONT g_fontSmall = nullptr;
HFONT g_fontMid = nullptr;
HFONT g_fontBig = nullptr;

// 输入
bool g_keys[256] = { false };

// 计时
LARGE_INTEGER g_freq;
double g_deltaTime = 0.0;
LARGE_INTEGER g_lastTime;

// ==================== 敌人属性 ====================
struct EnemyProps {
    int w, h, hp, score;
    double speed;
    COLORREF color;
};
const EnemyProps ENEMY_DATA[4] = {
    { 32, 32, 1, 100,  3.0,  RGB(255, 100, 100) },  // SMALL
    { 44, 44, 2, 250,  2.2,  RGB(255, 170, 0)   },  // MEDIUM
    { 58, 58, 5, 500,  1.4,  RGB(255, 68, 255)  },  // LARGE
    { 72, 72, 15,2000, 0.8,  RGB(255, 0, 0)     }   // BOSS
};

const char* POWERUP_LABELS[3] = { "2X", "S", "B" };
const COLORREF POWERUP_COLORS[3] = {
    RGB(255, 120, 0),   // 双倍火力 - 橙
    RGB(0, 200, 255),   // 护盾 - 蓝
    RGB(255, 255, 0)    // 炸弹 - 黄
};
const int POWERUP_DURATIONS[3] = { 480, 600, 0 }; // 帧数

// ==================== 初始化 ====================
void InitGame() {
    srand((unsigned)time(nullptr));

    // 计时器
    QueryPerformanceFrequency(&g_freq);
    QueryPerformanceCounter(&g_lastTime);

    // 玩家
    g_player.x = GAME_W / 2.0;
    g_player.y = GAME_H - 120.0;
    g_player.w = 48;
    g_player.h = 56;
    g_player.speed = 320.0;
    g_player.fireRate = 10;
    g_player.fireCooldown = 0;
    g_player.doubleFire = false;
    g_player.doubleTimer = 0;
    g_player.shield = false;
    g_player.shieldTimer = 0;

    // 星星
    for (int i = 0; i < MAX_STARS; i++) {
        g_stars[i].x = RandDouble(0, GAME_W);
        g_stars[i].y = RandDouble(0, GAME_H);
        g_stars[i].size = RandDouble(0.5, 2.5);
        g_stars[i].speed = RandDouble(30.0, 120.0);
        g_stars[i].alpha = RandDouble(0.3, 1.0);
    }

    g_score = 0;
    g_level = 1;
    g_lives = 3;
    g_frameCount = 0;
    g_invincibleTimer = 0;
    g_bullets.clear();
    g_enemies.clear();
    g_powerUps.clear();
    g_particles.clear();
}

void StartPlaying() {
    g_state = STATE_PLAYING;
    g_score = 0;
    g_level = 1;
    g_lives = 3;
    g_bullets.clear();
    g_enemies.clear();
    g_powerUps.clear();
    g_particles.clear();
    g_player.x = GAME_W / 2.0;
    g_player.y = GAME_H - 120.0;
    g_player.doubleFire = false;
    g_player.doubleTimer = 0;
    g_player.shield = false;
    g_player.shieldTimer = 0;
    g_player.fireCooldown = 0;
    g_invincibleTimer = 60;
    g_sfxExplosionThrottle = 0;
    g_sfxShootThrottle = 0;
    g_frameCount = 0;
}

// ==================== 碰撞检测 ====================
bool RectCollision(double ax, double ay, double aw, double ah,
                   double bx, double by, double bw, double bh) {
    double ahw = aw / 2, ahh = ah / 2;
    double bhw = bw / 2, bhh = bh / 2;
    return (ax - ahw < bx + bhw) && (ax + ahw > bx - bhw) &&
           (ay - ahh < by + bhh) && (ay + ahh > by - bhh);
}

// ==================== 生成 ====================
void SpawnEnemy() {
    Enemy e;
    double r = RandDouble(0, 1);
    if (g_level >= 5 && RandDouble(0, 1) < 0.05) {
        e.type = BOSS;
    } else if (r < 0.15) {
        e.type = LARGE;
    } else if (r < 0.45) {
        e.type = MEDIUM;
    } else {
        e.type = SMALL;
    }

    const EnemyProps& p = ENEMY_DATA[e.type];
    double minX = p.w / 2.0;
    double maxX = GAME_W - p.w / 2.0;
    e.x = RandDouble(minX, maxX);
    e.y = -(double)p.h;
    e.hp = p.hp;
    e.maxHp = p.hp;
    e.speed = p.speed + g_level * 8.0;
    e.phase = RandDouble(0, PI * 2);
    g_enemies.push_back(e);
}

void SpawnPowerUp(double x, double y) {
    if (RandDouble(0, 1) >= 0.18) return;
    PowerUp p;
    p.x = x;
    p.y = y;
    p.type = RandInt(0, 2);
    p.speed = 100.0;
    g_powerUps.push_back(p);
}

void SpawnExplosion(double x, double y, int count, COLORREF color) {
    for (int i = 0; i < count; i++) {
        if ((int)g_particles.size() >= MAX_PARTICLES) break;
        Particle p;
        p.x = x;
        p.y = y;
        double angle = RandDouble(0, PI * 2);
        double speed = RandDouble(40, 200);
        p.vx = cos(angle) * speed;
        p.vy = sin(angle) * speed;
        p.life = RandInt(20, 45);
        p.maxLife = p.life;
        p.color = color;
        p.size = RandDouble(1.5, 4.5);
        g_particles.push_back(p);
    }
}

void Bomb() {
    for (auto& e : g_enemies) {
        SpawnExplosion(e.x, e.y, 12, ENEMY_DATA[e.type].color);
        g_score += ENEMY_DATA[e.type].score;
    }
    g_enemies.clear();
}

// ==================== 更新逻辑 ====================
void Update() {
    g_frameCount++;

    // 更新星星
    for (int i = 0; i < MAX_STARS; i++) {
        g_stars[i].y += g_stars[i].speed * g_deltaTime;
        if (g_stars[i].y > GAME_H + 10) {
            g_stars[i].y = -10;
            g_stars[i].x = RandDouble(0, GAME_W);
        }
    }

    if (g_state != STATE_PLAYING) return;

    // 音效节流更新
    UpdateSfxThrottle();

    // 无敌计时
    if (g_invincibleTimer > 0) g_invincibleTimer--;

    // 道具计时
    if (g_player.doubleTimer > 0) {
        g_player.doubleTimer--;
        if (g_player.doubleTimer == 0) g_player.doubleFire = false;
    }
    if (g_player.shieldTimer > 0) {
        g_player.shieldTimer--;
        if (g_player.shieldTimer == 0) g_player.shield = false;
    }

    // 玩家移动
    double dx = 0, dy = 0;
    if (g_keys[VK_LEFT]  || g_keys['A']) dx = -1;
    if (g_keys[VK_RIGHT] || g_keys['D']) dx = 1;
    if (g_keys[VK_UP]    || g_keys['W']) dy = -1;
    if (g_keys[VK_DOWN]  || g_keys['S']) dy = 1;

    if (dx != 0 || dy != 0) {
        double len = sqrt(dx * dx + dy * dy);
        dx = dx / len * g_player.speed * g_deltaTime;
        dy = dy / len * g_player.speed * g_deltaTime;
    }
    g_player.x += dx;
    g_player.y += dy;
    double hw = g_player.w / 2.0, hh = g_player.h / 2.0;
    if (g_player.x < hw) g_player.x = hw;
    if (g_player.x > GAME_W - hw) g_player.x = GAME_W - hw;
    if (g_player.y < hh) g_player.y = hh;
    if (g_player.y > GAME_H - hh) g_player.y = GAME_H - hh;

    // 自动射击
    g_player.fireCooldown--;
    if (g_player.fireCooldown <= 0) {
        Bullet b;
        b.x = g_player.x;
        b.y = g_player.y - g_player.h / 2 - 5;
        b.vy = -600.0;
        g_bullets.push_back(b);
        if (g_player.doubleFire) {
            Bullet bl, br;
            bl.x = g_player.x - 14; bl.y = g_player.y - g_player.h / 2 + 5; bl.vy = -600;
            br.x = g_player.x + 14; br.y = g_player.y - g_player.h / 2 + 5; br.vy = -600;
            g_bullets.push_back(bl);
            g_bullets.push_back(br);
        }
        g_player.fireCooldown = g_player.fireRate;
        SfxShoot();
    }

    // 生成敌人
    int spawnRate = 40 - g_level * 2;
    if (spawnRate < 15) spawnRate = 15;
    if (g_frameCount % spawnRate == 0) SpawnEnemy();

    // 更新子弹
    for (auto& b : g_bullets) b.y += b.vy * g_deltaTime;
    g_bullets.erase(
        std::remove_if(g_bullets.begin(), g_bullets.end(),
            [](const Bullet& b) { return b.y < -20; }),
        g_bullets.end());

    // 更新敌人
    for (auto& e : g_enemies) {
        e.y += e.speed * g_deltaTime;
        e.x += sin(g_frameCount * 0.02 + e.phase) * 30 * g_deltaTime;
    }

    // 更新道具
    for (auto& p : g_powerUps) p.y += p.speed * g_deltaTime;
    g_powerUps.erase(
        std::remove_if(g_powerUps.begin(), g_powerUps.end(),
            [](const PowerUp& p) { return p.y > GAME_H + 40; }),
        g_powerUps.end());

    // 更新粒子
    for (auto& p : g_particles) {
        p.x += p.vx * g_deltaTime;
        p.y += p.vy * g_deltaTime;
        p.life--;
    }
    g_particles.erase(
        std::remove_if(g_particles.begin(), g_particles.end(),
            [](const Particle& p) { return p.life <= 0; }),
        g_particles.end());

    // 子弹-敌人 碰撞
    for (int bi = (int)g_bullets.size() - 1; bi >= 0; bi--) {
        bool hit = false;
        for (int ei = (int)g_enemies.size() - 1; ei >= 0; ei--) {
            const EnemyProps& ep = ENEMY_DATA[g_enemies[ei].type];
            if (RectCollision(g_bullets[bi].x, g_bullets[bi].y, 4, 14,
                              g_enemies[ei].x, g_enemies[ei].y, (double)ep.w, (double)ep.h)) {
                g_enemies[ei].hp--;
                hit = true;
                if (g_enemies[ei].hp <= 0) {
                    SpawnExplosion(g_enemies[ei].x, g_enemies[ei].y, 16, ep.color);
                    g_score += ep.score;
                    SpawnPowerUp(g_enemies[ei].x, g_enemies[ei].y);
                    if (g_enemies[ei].type == BOSS) {
                        SfxBossExplosion();
                    } else {
                        SfxExplosion();
                    }
                    g_enemies.erase(g_enemies.begin() + ei);
                } else {
                    SpawnExplosion(g_bullets[bi].x, g_bullets[bi].y, 3, RGB(255, 255, 0));
                    SfxHit();
                }
                break;
            }
        }
        if (hit) g_bullets.erase(g_bullets.begin() + bi);
    }

    // 玩家-敌人 碰撞
    if (g_invincibleTimer <= 0) {
        for (int ei = (int)g_enemies.size() - 1; ei >= 0; ei--) {
            const EnemyProps& ep = ENEMY_DATA[g_enemies[ei].type];
            if (RectCollision(g_player.x, g_player.y, g_player.w * 0.7, g_player.h * 0.7,
                              g_enemies[ei].x, g_enemies[ei].y, (double)ep.w, (double)ep.h)) {
                if (g_player.shield) {
                    g_player.shield = false;
                    g_player.shieldTimer = 0;
                    SpawnExplosion(g_enemies[ei].x, g_enemies[ei].y, 20, RGB(0, 200, 255));
                    g_enemies.erase(g_enemies.begin() + ei);
                    g_invincibleTimer = 60;
                    SfxHit();
                } else {
                    SpawnExplosion(g_player.x, g_player.y, 30, RGB(68, 136, 255));
                    SpawnExplosion(g_enemies[ei].x, g_enemies[ei].y, 16, ep.color);
                    g_enemies.erase(g_enemies.begin() + ei);
                    g_lives--;
                    g_invincibleTimer = 90;
                    g_player.x = GAME_W / 2.0;
                    g_player.y = GAME_H - 120.0;
                    SfxExplosion();
                    if (g_lives <= 0) {
                        g_state = STATE_OVER;
                        SfxGameOver();
                    }
                }
                break;
            }
        }
    }

    // 玩家-道具 碰撞
    for (int pi = (int)g_powerUps.size() - 1; pi >= 0; pi--) {
        if (RectCollision(g_player.x, g_player.y, (double)g_player.w, (double)g_player.h,
                          g_powerUps[pi].x, g_powerUps[pi].y, 24, 24)) {
            if (g_powerUps[pi].type == 0) { // 双倍火力
                g_player.doubleFire = true;
                g_player.doubleTimer = 480;
            } else if (g_powerUps[pi].type == 1) { // 护盾
                g_player.shield = true;
                g_player.shieldTimer = 600;
            } else if (g_powerUps[pi].type == 2) { // 炸弹
                Bomb();
                SfxBomb();
            }
            SfxPowerUp();
            g_powerUps.erase(g_powerUps.begin() + pi);
        }
    }

    // 敌人出屏（Boss出屏扣命）
    for (int ei = (int)g_enemies.size() - 1; ei >= 0; ei--) {
        if (g_enemies[ei].y > GAME_H + 60) {
            if (g_enemies[ei].type == BOSS) {
                g_lives--;
                SfxExplosion();
                if (g_lives <= 0) {
                    g_state = STATE_OVER;
                    SfxGameOver();
                }
            }
            g_enemies.erase(g_enemies.begin() + ei);
        }
    }

    // 关卡升级
    int newLevel = g_score / 2000 + 1;
    if (newLevel > g_level && g_level > 0) {
        g_level = newLevel;
        if (g_level % 3 == 0 && g_lives < 5) g_lives++;
    }
}

// ==================== 绘制函数 ====================
void DrawPlayer(HDC dc, double x, double y, bool alpha) {
    // 无敌闪烁
    if (g_invincibleTimer > 0 && (g_invincibleTimer / 4) % 2 == 0 && g_state == STATE_PLAYING) return;

    int ix = (int)x, iy = (int)y;
    int hw = 24, hh = 28;

    // 护盾光晕
    if (g_player.shield) {
        HPEN shieldPen = CreatePen(PS_SOLID, 2, RGB(0, 200, 255));
        HBRUSH shieldBrush = CreateSolidBrush(RGB(0, 150, 220));
        HPEN oldPen = (HPEN)SelectObject(dc, shieldPen);
        HBRUSH oldBrush = (HBRUSH)SelectObject(dc, shieldBrush);
        Ellipse(dc, ix - 38, iy - 34, ix + 38, iy + 42);
        SelectObject(dc, oldPen);
        SelectObject(dc, oldBrush);
        DeleteObject(shieldPen);
        DeleteObject(shieldBrush);
    }

    // 引擎火焰
    int flameLen = 14 + (int)(sin(g_frameCount * 0.1) * 6);
    HPEN flamePen = CreatePen(PS_SOLID, 1, RGB(255, 100, 0));
    HBRUSH flameBrush = CreateSolidBrush(RGB(255, 170, 0));
    HPEN oldPen = (HPEN)SelectObject(dc, flamePen);
    HBRUSH oldBrush = (HBRUSH)SelectObject(dc, flameBrush);

    POINT flame1[3] = { {ix - 11, iy + hh}, {ix, iy + hh + flameLen}, {ix + 11, iy + hh} };
    Polygon(dc, flame1, 3);

    // 小火焰
    HBRUSH flameBrush2 = CreateSolidBrush(RGB(255, 200, 0));
    SelectObject(dc, flameBrush2);
    int flame2 = (int)(flameLen * 0.6);
    POINT flameL[3] = { {ix - 17, iy + hh - 6}, {ix - 14, iy + hh - 6 + flame2}, {ix - 7, iy + hh - 6} };
    POINT flameR[3] = { {ix + 7, iy + hh - 6}, {ix + 14, iy + hh - 6 + flame2}, {ix + 17, iy + hh - 6} };
    Polygon(dc, flameL, 3);
    Polygon(dc, flameR, 3);
    DeleteObject(flameBrush2);

    // 机身
    HBRUSH bodyBrush = CreateSolidBrush(RGB(34, 102, 221));
    SelectObject(dc, bodyBrush);
    POINT body[10] = {
        {ix, iy - hh},
        {ix - 14, iy - 8},
        {ix - 18, iy + 20},
        {ix - 9, iy + hh},
        {ix, iy + hh - 4},
        {ix + 9, iy + hh},
        {ix + 18, iy + 20},
        {ix + 14, iy - 8},
    };
    Polygon(dc, body, 8);

    // 机身高光
    HBRUSH hlBrush = CreateSolidBrush(RGB(100, 160, 240));
    SelectObject(dc, hlBrush);
    POINT hl[4] = {
        {ix, iy - hh + 4},
        {ix - 8, iy - 6},
        {ix, iy + 10},
        {ix + 8, iy - 6}
    };
    Polygon(dc, hl, 4);

    // 驾驶舱
    HBRUSH cockpitBrush = CreateSolidBrush(RGB(170, 220, 255));
    SelectObject(dc, cockpitBrush);
    Ellipse(dc, ix - 6, iy - 14, ix + 7, iy + 4);
    HBRUSH cockpitInner = CreateSolidBrush(RGB(255, 255, 255));
    SelectObject(dc, cockpitInner);
    Ellipse(dc, ix - 3, iy - 12, ix + 3, iy);

    // 机翼
    HBRUSH wingBrush = CreateSolidBrush(RGB(51, 119, 204));
    SelectObject(dc, wingBrush);
    POINT wingL[4] = { {ix - 14, iy - 8}, {ix - 24, iy + 4}, {ix - 24, iy + 12}, {ix - 10, iy + 8} };
    POINT wingR[4] = { {ix + 14, iy - 8}, {ix + 24, iy + 4}, {ix + 24, iy + 12}, {ix + 10, iy + 8} };
    Polygon(dc, wingL, 4);
    Polygon(dc, wingR, 4);

    // 恢复
    SelectObject(dc, oldPen);
    SelectObject(dc, oldBrush);
    DeleteObject(flamePen);
    DeleteObject(flameBrush);
    DeleteObject(bodyBrush);
    DeleteObject(hlBrush);
    DeleteObject(cockpitBrush);
    DeleteObject(cockpitInner);
    DeleteObject(wingBrush);
}

void DrawEnemy(HDC dc, double x, double y, EnemyType type) {
    const EnemyProps& p = ENEMY_DATA[type];
    int ix = (int)x, iy = (int)y;
    int hw = p.w / 2, hh = p.h / 2;

    if (type == SMALL) {
        HBRUSH brush = CreateSolidBrush(p.color);
        HBRUSH old = (HBRUSH)SelectObject(dc, brush);
        POINT pts[5] = {
            {ix, iy - hh},
            {ix + hw, iy + (int)(hh * 0.3)},
            {ix + (int)(hw * 0.3), iy + hh},
            {ix - (int)(hw * 0.3), iy + hh},
            {ix - hw, iy + (int)(hh * 0.3)}
        };
        Polygon(dc, pts, 5);
        SelectObject(dc, old);
        DeleteObject(brush);
        // 小眼
        HBRUSH eye = CreateSolidBrush(RGB(255, 255, 255));
        SelectObject(dc, eye);
        Ellipse(dc, ix - 3, iy - 5, ix + 4, iy + 2);
        SelectObject(dc, old);
        DeleteObject(eye);
    } else if (type == MEDIUM) {
        HBRUSH brush = CreateSolidBrush(p.color);
        HBRUSH old = (HBRUSH)SelectObject(dc, brush);
        POINT pts[9] = {
            {ix, iy - hh},
            {ix + (int)(hw * 0.4), iy - (int)(hh * 0.3)},
            {ix + hw, iy + (int)(hh * 0.1)},
            {ix + (int)(hw * 0.7), iy + (int)(hh * 0.5)},
            {ix + (int)(hw * 0.4), iy + hh},
            {ix - (int)(hw * 0.4), iy + hh},
            {ix - (int)(hw * 0.7), iy + (int)(hh * 0.5)},
            {ix - hw, iy + (int)(hh * 0.1)},
            {ix - (int)(hw * 0.4), iy - (int)(hh * 0.3)}
        };
        Polygon(dc, pts, 9);
        SelectObject(dc, old);
        DeleteObject(brush);
        // 双眼
        HBRUSH eyeW = CreateSolidBrush(RGB(255, 255, 255));
        SelectObject(dc, eyeW);
        Ellipse(dc, ix - 12, iy - 5, ix - 2, iy + 5);
        Ellipse(dc, ix + 2, iy - 5, ix + 12, iy + 5);
        SelectObject(dc, old);
        DeleteObject(eyeW);
        HBRUSH eyeR = CreateSolidBrush(RGB(255, 0, 0));
        SelectObject(dc, eyeR);
        Ellipse(dc, ix - 3, iy + 1, ix + 4, iy + 8);
        SelectObject(dc, old);
        DeleteObject(eyeR);
    } else if (type == LARGE) {
        HBRUSH brush = CreateSolidBrush(p.color);
        HBRUSH old = (HBRUSH)SelectObject(dc, brush);
        POINT pts[9] = {
            {ix, iy - hh},
            {ix + hw / 2, iy - (int)(hh * 0.4)},
            {ix + hw, iy},
            {ix + (int)(hw * 0.7), iy + (int)(hh * 0.4)},
            {ix + (int)(hw * 0.3), iy + hh},
            {ix - (int)(hw * 0.3), iy + hh},
            {ix - (int)(hw * 0.7), iy + (int)(hh * 0.4)},
            {ix - hw, iy},
            {ix - hw / 2, iy - (int)(hh * 0.4)}
        };
        Polygon(dc, pts, 9);
        SelectObject(dc, old);
        DeleteObject(brush);
        HBRUSH darkEye = CreateSolidBrush(RGB(30, 30, 30));
        SelectObject(dc, darkEye);
        Ellipse(dc, ix - 14, iy - 4, ix, iy + 8);
        Ellipse(dc, ix + 1, iy - 4, ix + 15, iy + 8);
        SelectObject(dc, old);
        DeleteObject(darkEye);
        HBRUSH redEye = CreateSolidBrush(RGB(255, 0, 0));
        SelectObject(dc, redEye);
        Ellipse(dc, ix - 10, iy, ix - 4, iy + 4);
        Ellipse(dc, ix + 5, iy, ix + 11, iy + 4);
        SelectObject(dc, old);
        DeleteObject(redEye);
    } else if (type == BOSS) {
        // Boss 六角形
        HBRUSH brush = CreateSolidBrush(RGB(180, 0, 0));
        HPEN pen = CreatePen(PS_SOLID, 3, RGB(255, 80, 80));
        HBRUSH oldBr = (HBRUSH)SelectObject(dc, brush);
        HPEN oldPn = (HPEN)SelectObject(dc, pen);
        POINT pts[6];
        for (int i = 0; i < 6; i++) {
            double angle = PI * 2 / 6 * i - PI / 2;
            double r = (i % 2 == 0) ? hh : hh * 0.75;
            pts[i].x = ix + (int)(cos(angle) * r);
            pts[i].y = iy + (int)(sin(angle) * r);
        }
        Polygon(dc, pts, 6);
        SelectObject(dc, oldBr);
        SelectObject(dc, oldPn);
        DeleteObject(brush);
        DeleteObject(pen);

        HBRUSH eyeW = CreateSolidBrush(RGB(255, 255, 255));
        SelectObject(dc, eyeW);
        Ellipse(dc, ix - 18, iy - 14, ix, iy + 2);
        Ellipse(dc, ix + 1, iy - 14, ix + 19, iy + 2);
        SelectObject(dc, oldBr);
        DeleteObject(eyeW);
        HBRUSH black = CreateSolidBrush(RGB(0, 0, 0));
        SelectObject(dc, black);
        Ellipse(dc, ix - 14, iy - 10, ix - 4, iy);
        Ellipse(dc, ix + 5, iy - 10, ix + 15, iy);
        SelectObject(dc, oldBr);
        DeleteObject(black);
    }
}

void DrawBullet(HDC dc, double x, double y) {
    int ix = (int)x, iy = (int)y;
    HBRUSH outer = CreateSolidBrush(RGB(255, 255, 60));
    HBRUSH old = (HBRUSH)SelectObject(dc, outer);
    Rectangle(dc, ix - 2, iy - 8, ix + 3, iy + 8);
    SelectObject(dc, old);
    DeleteObject(outer);
    HBRUSH inner = CreateSolidBrush(RGB(255, 255, 255));
    SelectObject(dc, inner);
    Rectangle(dc, ix - 1, iy - 5, ix + 2, iy + 5);
    SelectObject(dc, old);
    DeleteObject(inner);
}

void DrawPowerUp(HDC dc, double x, double y, int type) {
    int ix = (int)x, iy = (int)y;
    HPEN pen = CreatePen(PS_SOLID, 2, POWERUP_COLORS[type]);
    HBRUSH brush = CreateSolidBrush(POWERUP_COLORS[type]);
    HPEN oldPn = (HPEN)SelectObject(dc, pen);
    HBRUSH oldBr = (HBRUSH)SelectObject(dc, brush);
    Rectangle(dc, ix - 12, iy - 12, ix + 13, iy + 13);
    SelectObject(dc, oldPn);
    SelectObject(dc, oldBr);
    DeleteObject(pen);
    DeleteObject(brush);
    // 文字
    SetBkMode(dc, TRANSPARENT);
    SetTextColor(dc, RGB(0, 0, 0));
    SelectObject(dc, g_fontSmall);
    RECT r = { ix - 12, iy - 10, ix + 13, iy + 13 };
    DrawTextA(dc, POWERUP_LABELS[type], -1, &r, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
}

void DrawStar(HDC dc, const Star& s) {
    int alpha = (int)(s.alpha * 255);
    COLORREF c = RGB(alpha, alpha, alpha);
    HBRUSH brush = CreateSolidBrush(c);
    HBRUSH old = (HBRUSH)SelectObject(dc, brush);
    HPEN pen = CreatePen(PS_SOLID, 0, c);
    HPEN oldPn = (HPEN)SelectObject(dc, pen);
    int sz = (int)s.size;
    Ellipse(dc, (int)s.x - sz, (int)s.y - sz, (int)s.x + sz + 1, (int)s.y + sz + 1);
    SelectObject(dc, old);
    SelectObject(dc, oldPn);
    DeleteObject(brush);
    DeleteObject(pen);
}

void DrawHPBar(HDC dc, double x, double y, int w, int hp, int maxHp) {
    double ratio = (double)hp / maxHp;
    int barW = w;
    int barH = 4;
    int barX = (int)(x - barW / 2);
    int barY = (int)(y - barH / 2);

    HBRUSH bg = CreateSolidBrush(RGB(40, 40, 40));
    HBRUSH old = (HBRUSH)SelectObject(dc, bg);
    Rectangle(dc, barX, barY, barX + barW, barY + barH);
    SelectObject(dc, old);
    DeleteObject(bg);

    COLORREF hpColor;
    if (ratio > 0.5) hpColor = RGB(68, 255, 68);
    else if (ratio > 0.25) hpColor = RGB(255, 170, 0);
    else hpColor = RGB(255, 68, 68);
    HBRUSH hpBrush = CreateSolidBrush(hpColor);
    SelectObject(dc, hpBrush);
    Rectangle(dc, barX, barY, barX + (int)(barW * ratio), barY + barH);
    SelectObject(dc, old);
    DeleteObject(hpBrush);
}

// ==================== 主渲染 ====================
void Render(HDC hdc) {
    // 背景
    HBRUSH bgBrush = CreateSolidBrush(RGB(6, 6, 24));
    HBRUSH oldBr = (HBRUSH)SelectObject(hdc, bgBrush);
    Rectangle(hdc, 0, 0, GAME_W, GAME_H);
    SelectObject(hdc, oldBr);
    DeleteObject(bgBrush);

    // 星星
    for (int i = 0; i < MAX_STARS; i++) {
        DrawStar(hdc, g_stars[i]);
    }

    if (g_state == STATE_START) {
        // 标题
        SetBkMode(hdc, TRANSPARENT);
        SetTextColor(hdc, RGB(0, 200, 255));
        SelectObject(hdc, g_fontBig);
        RECT titleR = { 0, 150, GAME_W, 230 };
        DrawTextA(hdc, "飞机大战", -1, &titleR, DT_CENTER | DT_VCENTER | DT_SINGLELINE);

        SetTextColor(hdc, RGB(120, 170, 220));
        SelectObject(hdc, g_fontMid);
        RECT subR = { 0, 240, GAME_W, 280 };
        DrawTextA(hdc, "经典街机射击游戏", -1, &subR, DT_CENTER | DT_VCENTER | DT_SINGLELINE);

        // 提示
        SetTextColor(hdc, RGB(100, 140, 180));
        SelectObject(hdc, g_fontSmall);
        RECT keyR = { 0, 380, GAME_W, 500 };
        DrawTextA(hdc, "方向键 / WASD  移动飞机\r\n\r\n自动射击，收集道具增强火力\r\n\r\n按 ENTER 开始游戏", -1, &keyR, DT_CENTER | DT_VCENTER);

        // 预览飞机
        DrawPlayer(hdc, GAME_W / 2.0, GAME_H - 220, false);
        if (g_frameCount % 100 < 50) {
            DrawEnemy(hdc, GAME_W * 0.3, 200, SMALL);
            DrawEnemy(hdc, GAME_W * 0.7, 180, MEDIUM);
        }
        if (g_frameCount % 160 < 80) {
            DrawEnemy(hdc, GAME_W / 2.0, 100, LARGE);
        }

        // 闪烁提示
        if ((g_frameCount / 30) % 2 == 0) {
            SetTextColor(hdc, RGB(255, 200, 50));
            RECT pressR = { 0, 520, GAME_W, 560 };
            DrawTextA(hdc, "按 ENTER 开始", -1, &pressR, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
        }

        return;
    }

    if (g_state == STATE_OVER) {
        // 游戏结束覆盖层
        SetBkMode(hdc, TRANSPARENT);

        HBRUSH overlay = CreateSolidBrush(RGB(0, 0, 0));
        // 这里不用半透明，直接文本
        SetTextColor(hdc, RGB(255, 50, 50));
        SelectObject(hdc, g_fontBig);
        RECT overR = { 0, 220, GAME_W, 300 };
        DrawTextA(hdc, "游戏结束", -1, &overR, DT_CENTER | DT_VCENTER | DT_SINGLELINE);

        SetTextColor(hdc, RGB(255, 215, 0));
        SelectObject(hdc, g_fontMid);
        char scoreBuf[64];
        sprintf(scoreBuf, "最终得分: %d", g_score);
        RECT scoreR = { 0, 310, GAME_W, 360 };
        DrawTextA(hdc, scoreBuf, -1, &scoreR, DT_CENTER | DT_VCENTER | DT_SINGLELINE);

        if ((g_frameCount / 30) % 2 == 0) {
            SetTextColor(hdc, RGB(255, 200, 100));
            SelectObject(hdc, g_fontSmall);
            RECT restartR = { 0, 420, GAME_W, 460 };
            DrawTextA(hdc, "按 ENTER 重新开始", -1, &restartR, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
        }

        DeleteObject(overlay);
        return;
    }

    // === 游戏进行中 ===
    // 道具
    for (auto& p : g_powerUps) DrawPowerUp(hdc, p.x, p.y, p.type);
    // 子弹
    for (auto& b : g_bullets) DrawBullet(hdc, b.x, b.y);
    // 敌人
    for (auto& e : g_enemies) DrawEnemy(hdc, e.x, e.y, e.type);
    // 玩家
    DrawPlayer(hdc, g_player.x, g_player.y, false);
    // 粒子
    for (auto& p : g_particles) {
        double alpha = (double)p.life / p.maxLife;
        int r = GetRValue(p.color), g = GetGValue(p.color), b = GetBValue(p.color);
        HBRUSH pBrush = CreateSolidBrush(RGB((int)(r * alpha), (int)(g * alpha), (int)(b * alpha)));
        HBRUSH old = (HBRUSH)SelectObject(hdc, pBrush);
        int sz = (int)p.size;
        Ellipse(hdc, (int)p.x - sz, (int)p.y - sz, (int)p.x + sz + 1, (int)p.y + sz + 1);
        SelectObject(hdc, old);
        DeleteObject(pBrush);
    }
    // 敌人血条
    for (auto& e : g_enemies) {
        const EnemyProps& ep = ENEMY_DATA[e.type];
        if (ep.hp > 3) {
            DrawHPBar(hdc, e.x, e.y - ep.h / 2 - 8, ep.w, e.hp, ep.hp);
        }
    }

    // ===== UI =====
    SetBkMode(hdc, TRANSPARENT);

    // 分数
    SetTextColor(hdc, RGB(255, 215, 0));
    SelectObject(hdc, g_fontMid);
    char buf[128];
    sprintf(buf, "分数: %d", g_score);
    TextOutA(hdc, 15, 12, buf, (int)strlen(buf));

    // 关卡
    SetTextColor(hdc, RGB(68, 170, 255));
    SelectObject(hdc, g_fontSmall);
    sprintf(buf, "关卡: %d", g_level);
    TextOutA(hdc, 15, 42, buf, (int)strlen(buf));

    // 生命
    SetTextColor(hdc, RGB(255, 68, 68));
    sprintf(buf, "HP: %d", g_lives);
    TextOutA(hdc, GAME_W - 65, 12, buf, (int)strlen(buf));

    // 道具状态
    if (g_player.shield) {
        SetTextColor(hdc, RGB(0, 200, 255));
        sprintf(buf, "护盾 %ds", g_player.shieldTimer / 60);
        TextOutA(hdc, GAME_W / 2 - 40, GAME_H - 20, buf, (int)strlen(buf));
    }
    if (g_player.doubleFire) {
        SetTextColor(hdc, RGB(255, 150, 0));
        sprintf(buf, "双倍 %ds", g_player.doubleTimer / 60);
        int offset = g_player.shield ? 100 : 0;
        TextOutA(hdc, GAME_W / 2 - 40 + offset, GAME_H - 20, buf, (int)strlen(buf));
    }
}

// ==================== 窗口过程 ====================
void EnsureBackBuffer(HDC hdc, int w, int h) {
    if (g_backBuffer && g_backW == w && g_backH == h) return;
    if (g_backBuffer) { DeleteObject(g_backBuffer); g_backBuffer = nullptr; }
    if (g_backDC) { DeleteDC(g_backDC); g_backDC = nullptr; }
    g_backDC = CreateCompatibleDC(hdc);
    g_backBuffer = CreateCompatibleBitmap(hdc, w, h);
    SelectObject(g_backDC, g_backBuffer);
    g_backW = w; g_backH = h;
}

LRESULT CALLBACK WndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    switch (msg) {
    case WM_CREATE: {
        InitGame();
        g_hwnd = hwnd;
        // 创建字体
        g_fontSmall = CreateFontA(14, 0, 0, 0, FW_BOLD, FALSE, FALSE, FALSE,
            DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
            DEFAULT_QUALITY, DEFAULT_PITCH | FF_DONTCARE, "Microsoft YaHei");
        g_fontMid = CreateFontA(22, 0, 0, 0, FW_BOLD, FALSE, FALSE, FALSE,
            DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
            DEFAULT_QUALITY, DEFAULT_PITCH | FF_DONTCARE, "Microsoft YaHei");
        g_fontBig = CreateFontA(42, 0, 0, 0, FW_BOLD, FALSE, FALSE, FALSE,
            DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
            DEFAULT_QUALITY, DEFAULT_PITCH | FF_DONTCARE, "Microsoft YaHei");

        // 确保窗口获得键盘焦点
        SetFocus(hwnd);
        break;
    }
    case WM_DESTROY: {
        if (g_backBuffer) DeleteObject(g_backBuffer);
        if (g_backDC) DeleteDC(g_backDC);
        if (g_fontSmall) DeleteObject(g_fontSmall);
        if (g_fontMid) DeleteObject(g_fontMid);
        if (g_fontBig) DeleteObject(g_fontBig);
        PostQuitMessage(0);
        break;
    }
    case WM_KEYDOWN: {
        g_keys[(int)wParam] = true;

        if (wParam == VK_RETURN || wParam == VK_SPACE) {
            if (g_state == STATE_START || g_state == STATE_OVER) {
                StartPlaying();
            }
        }
        if (wParam == VK_ESCAPE) {
            if (g_state == STATE_PLAYING) {
                g_state = STATE_OVER;
            }
        }
        break;
    }
    case WM_KEYUP: {
        g_keys[(int)wParam] = false;
        break;
    }
    case WM_PAINT: {
        PAINTSTRUCT ps;
        HDC hdc = BeginPaint(hwnd, &ps);
        RECT rc;
        GetClientRect(hwnd, &rc);
        int w = rc.right - rc.left, h = rc.bottom - rc.top;
        if (w > 0 && h > 0) {
            EnsureBackBuffer(hdc, w, h);
            Render(g_backDC);
            BitBlt(hdc, 0, 0, w, h, g_backDC, 0, 0, SRCCOPY);
        }
        EndPaint(hwnd, &ps);
        break;
    }
    case WM_ERASEBKGND:
        return 1; // 不擦除背景，避免闪烁
    case WM_SETFOCUS:
        // 窗口获得焦点时清除按键状态
        memset(g_keys, 0, sizeof(g_keys));
        break;
    }
    return DefWindowProc(hwnd, msg, wParam, lParam);
}

// ==================== WinMain ====================
int WINAPI WinMain(HINSTANCE hInstance, HINSTANCE hPrevInstance,
                   LPSTR lpCmdLine, int nCmdShow) {
    UNREFERENCED_PARAMETER(hPrevInstance);
    UNREFERENCED_PARAMETER(lpCmdLine);

    // 注册窗口类
    WNDCLASSA wc = {};
    wc.lpfnWndProc = WndProc;
    wc.hInstance = hInstance;
    wc.hCursor = LoadCursor(nullptr, IDC_ARROW);
    wc.hbrBackground = (HBRUSH)(COLOR_WINDOW + 1);
    wc.lpszClassName = "PlaneWarClass";

    if (!RegisterClassA(&wc)) {
        MessageBoxA(nullptr, "窗口注册失败!", "错误", MB_ICONERROR);
        return 1;
    }

    // 计算窗口大小（包含边框）
    RECT wr = { 0, 0, WIN_W, WIN_H };
    AdjustWindowRect(&wr, WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX, FALSE);

    HWND hwnd = CreateWindowA("PlaneWarClass", "飞机大战",
        WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX,
        CW_USEDEFAULT, CW_USEDEFAULT,
        wr.right - wr.left, wr.bottom - wr.top,
        nullptr, nullptr, hInstance, nullptr);

    if (!hwnd) {
        MessageBoxA(nullptr, "窗口创建失败!", "错误", MB_ICONERROR);
        return 1;
    }

    ShowWindow(hwnd, nCmdShow);
    UpdateWindow(hwnd);

    // 游戏主循环
    MSG msg = {};
    while (true) {
        while (PeekMessage(&msg, nullptr, 0, 0, PM_REMOVE)) {
            if (msg.message == WM_QUIT) return (int)msg.wParam;
            TranslateMessage(&msg);
            DispatchMessage(&msg);
        }

        // 计算 deltaTime
        LARGE_INTEGER now;
        QueryPerformanceCounter(&now);
        g_deltaTime = (double)(now.QuadPart - g_lastTime.QuadPart) / g_freq.QuadPart;
        if (g_deltaTime > 0.05) g_deltaTime = 0.05; // 防止大帧跳跃
        g_lastTime = now;

        // 更新
        Update();

        // 渲染
        HDC hdc = GetDC(hwnd);
        RECT rc;
        GetClientRect(hwnd, &rc);
        int w = rc.right - rc.left, h = rc.bottom - rc.top;
        if (w > 0 && h > 0) {
            EnsureBackBuffer(hdc, w, h);
            Render(g_backDC);
            BitBlt(hdc, 0, 0, w, h, g_backDC, 0, 0, SRCCOPY);
        }
        ReleaseDC(hwnd, hdc);

        // 帧率限制 ~200 FPS
        Sleep(5);
    }

    return 0;
}
