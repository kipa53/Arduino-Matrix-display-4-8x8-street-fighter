/*
  ========================================================
   STREET FIGHTER MATRIX DISPLAY — DOT EDITION v6
   AI: CHASE / FLEE / WANDER + Signature Moves
   4x MD_MAX72xx (FC16) @ 8x8 = 32x8 pixels

   Move types:
   PROJECTILE  — piksel leti horizontalno prema protivniku
   GRAB        — teleport blizu, instant damage
   MULTI       — 3 projektila spread (gore/sredina/dole)
   BEAM        — zrak koji drži N ms celu liniju osvetljenu
   DIVE        — dijagonalni skok, pogodak tokom leta
   SPIN        — zona oko tačke, oštećuje protivnika u blizini
   CHARGE      — brza horizontalna linija prema protivniku
  ========================================================
*/

#include <MD_Parola.h>
#include <MD_MAX72xx.h>
#include <SPI.h>

#define HARDWARE_TYPE MD_MAX72XX::FC16_HW
#define MAX_DEVICES   4
#define CS_PIN        10

MD_Parola display = MD_Parola(HARDWARE_TYPE, CS_PIN, MAX_DEVICES);
MD_MAX72XX* mx;

// ─── AI STATES ────────────────────────────────────────
#define STATE_WANDER 0
#define STATE_CHASE  1
#define STATE_FLEE   2

// ─── MOVE TYPES ───────────────────────────────────────
#define MOVE_PROJECTILE 0
#define MOVE_GRAB       1
#define MOVE_MULTI      2
#define MOVE_BEAM       3
#define MOVE_DIVE       4
#define MOVE_SPIN       5
#define MOVE_CHARGE     6

struct Fighter {
  const char* name;
  const char* moveName;
  uint8_t aggression;
  uint8_t ultiCharge;
  uint8_t ultiDuration;
  uint8_t moveType;
  uint8_t moveDamage;
  uint8_t moveCooldown;
};

const Fighter fighters[] = {
  {"RYU",      "HADOUKEN",       70, 25, 30, MOVE_PROJECTILE, 2, 18},
  {"KEN",      "SHORYUKEN",      80, 20, 20, MOVE_DIVE,       3, 22},
  {"CHUN-LI",  "KIKOKEN",        65, 30, 25, MOVE_MULTI,      1, 20},
  {"ZANGIEF",  "SPD",            85, 15, 50, MOVE_GRAB,       4, 30},
  {"AKUMA",    "SATSUI NO HADO", 95, 10, 40, MOVE_BEAM,       3, 25},
  {"GUILE",    "SONIC BOOM",     55, 35, 30, MOVE_PROJECTILE, 2, 15},
  {"BALROG",   "DASH PUNCH",     90, 12, 20, MOVE_CHARGE,     3, 20},
  {"VEGA",     "CLAW DIVE",      75, 22, 35, MOVE_DIVE,       3, 24},
  {"SAGAT",    "TIGER SHOT",     70, 28, 30, MOVE_PROJECTILE, 2, 14},
  {"M.BISON",  "PSYCHO CRUSH",   88, 18, 45, MOVE_CHARGE,     3, 18},
  {"BLANKA",   "LIGHTNING",      78, 20, 25, MOVE_SPIN,       2, 22},
  {"DHALSIM",  "YOGA FIRE",      50, 40, 40, MOVE_BEAM,       2, 28},
  {"E.HONDA",  "HEADBUTT",       82, 14, 15, MOVE_CHARGE,     3, 16},
  {"CAMMY",    "CANNON SPIKE",   72, 22, 20, MOVE_DIVE,       2, 20},
  {"FEILONG",  "REKKA",          68, 25, 25, MOVE_MULTI,      2, 22},
  {"DEEJAY",   "DREAD KICK",     60, 32, 30, MOVE_PROJECTILE, 2, 20},
  {"THAWK",    "TOMAHAWK",       80, 16, 50, MOVE_GRAB,       4, 28},
  {"ROSE",     "SOUL SPARK",     58, 38, 35, MOVE_PROJECTILE, 2, 22},
  {"SAKURA",   "SHO-OU-KEN",     73, 24, 20, MOVE_DIVE,       2, 20},
  {"DAN",      "GADOUKEN",       30, 60, 10, MOVE_PROJECTILE, 1, 40},
  {"CHARLIE",  "FLASH KICK",     65, 28, 30, MOVE_DIVE,       3, 22},
  {"ADON",     "JAGUAR KICK",    77, 20, 25, MOVE_DIVE,       2, 20},
  {"ROLENTO",  "MINE",           62, 33, 35, MOVE_SPIN,       2, 26},
  {"GUY",      "BUSHIN FLIP",    74, 22, 20, MOVE_DIVE,       2, 18},
  {"CODY",     "BAD STONE",      66, 27, 30, MOVE_MULTI,      2, 24},
};
const uint8_t NUM_FIGHTERS = sizeof(fighters) / sizeof(fighters[0]);

// ─── CONSTANTS ────────────────────────────────────────
#define MAX_HP         10
#define FRAME_MS      100
#define HIT_COOLDOWN   18
#define FLEE_HP         3
#define CHASE_RANGE    12
#define MAX_PROJ        3

#define P1_BAR_START    0
#define P2_BAR_END     31
#define DOT_ROW_MIN     1
#define DOT_ROW_MAX     7
#define DOT_COL_MIN     0
#define DOT_COL_MAX    31

struct Proj {
  bool    active;
  int8_t  x, y, dx, dy;
  uint8_t owner;
  uint8_t dmg;
  uint8_t life;
};

// ─── GLOBALS ──────────────────────────────────────────
String  p1name, p2name;
uint8_t p1idx,  p2idx;
int     life1,  life2;

int8_t  gx1, gy1, gdx1, gdy1;
int8_t  gx2, gy2, gdx2, gdy2;
int8_t  ghitCD1, ghitCD2;
uint8_t gstate1, gstate2;
Proj    gproj[MAX_PROJ];

inline void px(int col, int row, bool on) {
  if (col < 0 || col > 31 || row < 0 || row > 7) return;
  mx->setPoint(row, col, on);
}

void drawBars() {
  for (int c = 0; c < 32; c++) px(c, 0, false);
  for (int i = 0; i < life1; i++) px(P1_BAR_START + i, 0, true);
  for (int i = 0; i < life2; i++) px(P2_BAR_END   - i, 0, true);
}

void showText(const char* txt, int holdMs) {
  display.displayText(txt, PA_CENTER, 60, 0, PA_SCROLL_LEFT, PA_SCROLL_LEFT);
  while (!display.displayAnimate()) {}
  display.displayReset();
  delay(holdMs);
}

void flashAll(uint8_t times, uint16_t ms) {
  for (uint8_t t = 0; t < times; t++) {
    for (int c = 0; c < 32; c++)
      for (int r = 0; r < 8; r++) px(c, r, true);
    mx->update(); delay(ms);
    display.displayClear(); delay(ms);
  }
}

void koEffect() {
  for (uint8_t t = 0; t < 6; t++) {
    for (int c = 0; c < 32; c++)
      for (int r = 0; r < 8; r++) px(c, r, (t % 2 == 0));
    mx->update(); delay(100);
  }
  display.displayClear();
}

uint8_t pickFighterIdx(uint8_t exclude) {
  uint8_t idx;
  do { idx = random(0, NUM_FIGHTERS); } while (idx == exclude);
  return idx;
}

int8_t clampAxis(int8_t v, int8_t lo, int8_t hi, int8_t &dv) {
  if (v < lo) { dv =  1; return lo; }
  if (v > hi) { dv = -1; return hi; }
  return v;
}

// ─── AI MOVE ──────────────────────────────────────────
void aiMove(int8_t &x, int8_t &y, int8_t &dx, int8_t &dy,
            uint8_t &state,
            int8_t tx, int8_t ty,
            int myLife, uint8_t aggression) {

  int dist = abs(x - tx) + abs(y - ty);

  if (myLife <= FLEE_HP) {
    state = STATE_FLEE;
  } else if (dist <= CHASE_RANGE && random(0, 100) < aggression) {
    state = STATE_CHASE;
  } else if (state == STATE_CHASE && random(0, 20) == 0) {
    state = STATE_WANDER;
  }

  if (state == STATE_CHASE) {
    dx = (x<tx)?1:(x>tx)?-1:0;
    dy = (y<ty)?1:(y>ty)?-1:0;
    if (random(0,4)==0) dx += random(0,3)-1;
    if (random(0,4)==0) dy += random(0,3)-1;
  } else if (state == STATE_FLEE) {
    dx = (x<tx)?-1:(x>tx)?1:(random(0,2)?1:-1);
    dy = (y<ty)?-1:(y>ty)?1:(random(0,2)?1:-1);
  } else {
    if (random(0,5)==0) dx = random(0,3)-1;
    if (random(0,5)==0) dy = random(0,3)-1;
  }

  if (!dx && !dy) dx = (random(0,2)==0)?1:-1;
  dx = constrain(dx, -1, 1);
  dy = constrain(dy, -1, 1);
  x += dx; y += dy;
  x = clampAxis(x, DOT_COL_MIN, DOT_COL_MAX, dx);
  y = clampAxis(y, DOT_ROW_MIN, DOT_ROW_MAX, dy);
}

// ─── HIT HELPER ───────────────────────────────────────
void dealDamage(uint8_t victim, uint8_t dmg) {
  if (victim == 1 && ghitCD1 == 0) {
    life1 -= dmg; if (life1 < 0) life1 = 0;
    ghitCD1 = HIT_COOLDOWN;
    gstate1 = STATE_FLEE;
  } else if (victim == 2 && ghitCD2 == 0) {
    life2 -= dmg; if (life2 < 0) life2 = 0;
    ghitCD2 = HIT_COOLDOWN;
    gstate2 = STATE_FLEE;
  }
}

// ─── SPAWN PROJECTILE ─────────────────────────────────
void spawnProj(int8_t x, int8_t y, int8_t dx, int8_t dy,
               uint8_t owner, uint8_t dmg) {
  for (uint8_t i = 0; i < MAX_PROJ; i++) {
    if (!gproj[i].active) {
      gproj[i] = {true, x, y, dx, dy, owner, dmg, 32};
      return;
    }
  }
}

// ─── FIRE SIGNATURE MOVE ──────────────────────────────
void fireMove(uint8_t player, uint8_t fighterIdx) {
  int8_t sx = (player==1) ? gx1 : gx2;
  int8_t sy = (player==1) ? gy1 : gy2;
  int8_t tx = (player==1) ? gx2 : gx1;
  int8_t ty = (player==1) ? gy2 : gy1;
  int8_t dir = (sx < tx) ? 1 : -1;
  uint8_t victim = (player==1) ? 2 : 1;
  const Fighter& f = fighters[fighterIdx];

  switch (f.moveType) {

    case MOVE_PROJECTILE:
      spawnProj(sx + dir, sy, dir, 0, player, f.moveDamage);
      break;

    case MOVE_GRAB: {
      int8_t landX = constrain((int8_t)(tx - dir*2), DOT_COL_MIN, DOT_COL_MAX);
      px(sx, sy, false);
      if (player==1) { gx1=landX; gy1=ty; }
      else           { gx2=landX; gy2=ty; }
      drawBars();
      px(landX, ty, true); mx->update(); delay(80);
      dealDamage(victim, f.moveDamage);
      break;
    }

    case MOVE_MULTI:
      spawnProj(sx+dir, constrain((int8_t)(sy-1), DOT_ROW_MIN, DOT_ROW_MAX), dir, -1, player, f.moveDamage);
      spawnProj(sx+dir, sy,                                                    dir,  0, player, f.moveDamage);
      spawnProj(sx+dir, constrain((int8_t)(sy+1), DOT_ROW_MIN, DOT_ROW_MAX), dir,  1, player, f.moveDamage);
      break;

    case MOVE_BEAM: {
      for (int8_t bx = sx+dir; bx >= DOT_COL_MIN && bx <= DOT_COL_MAX; bx += dir)
        px(bx, sy, true);
      mx->update();
      delay(fighters[fighterIdx].ultiDuration * 2 + 80);
      if (ty == sy) {
        bool inPath = (dir==1) ? (tx > sx) : (tx < sx);
        if (inPath) dealDamage(victim, f.moveDamage);
      }
      for (int8_t bx = sx+dir; bx >= DOT_COL_MIN && bx <= DOT_COL_MAX; bx += dir)
        px(bx, sy, false);
      break;
    }

    case MOVE_DIVE: {
      int8_t cx = sx, cy = sy;
      int8_t ddy = (sy < ty) ? 1 : -1;
      bool hit = false;
      for (uint8_t step = 0; step < 10 && !hit; step++) {
        px(cx, cy, false);
        cx = constrain((int8_t)(cx+dir), DOT_COL_MIN, DOT_COL_MAX);
        cy = constrain((int8_t)(cy+ddy), DOT_ROW_MIN, DOT_ROW_MAX);
        drawBars();
        px(cx, cy, true); mx->update(); delay(55);
        int8_t ex = (player==1)?gx2:gx1;
        int8_t ey = (player==1)?gy2:gy1;
        if (cx==ex && cy==ey) {
          dealDamage(victim, f.moveDamage);
          hit = true;
        }
        if (cx==DOT_COL_MIN || cx==DOT_COL_MAX) break;
      }
      if (player==1) { gx1=cx; gy1=cy; }
      else           { gx2=cx; gy2=cy; }
      break;
    }

    case MOVE_SPIN: {
      uint8_t spinTicks = f.ultiDuration / 3;
      for (uint8_t t = 0; t < spinTicks; t++) {
        bool on = (t%2==0);
        px(sx-1, sy,   on); px(sx+1, sy,   on);
        px(sx,   sy-1, on); px(sx,   sy+1, on);
        drawBars();
        px(sx, sy, true); mx->update(); delay(70);
        int8_t ex = (player==1)?gx2:gx1;
        int8_t ey = (player==1)?gy2:gy1;
        if (abs(ex-sx)<=1 && abs(ey-sy)<=1)
          dealDamage(victim, f.moveDamage);
      }
      px(sx-1, sy, false); px(sx+1, sy, false);
      px(sx, sy-1, false); px(sx, sy+1, false);
      break;
    }

    case MOVE_CHARGE: {
      int8_t cx = sx, cy = sy;
      bool hit = false;
      for (uint8_t step = 0; step < 24 && !hit; step++) {
        px(cx, cy, false);
        cx = constrain((int8_t)(cx+dir), DOT_COL_MIN, DOT_COL_MAX);
        drawBars();
        px(cx, cy, true); mx->update(); delay(28);
        int8_t ex = (player==1)?gx2:gx1;
        int8_t ey = (player==1)?gy2:gy1;
        if (abs(cx-ex)<=1 && cy==ey) {
          dealDamage(victim, f.moveDamage);
          hit = true;
        }
        if (cx==DOT_COL_MIN || cx==DOT_COL_MAX) break;
      }
      if (player==1) { gx1=cx; gy1=cy; }
      else           { gx2=cx; gy2=cy; }
      break;
    }
  }
}

// ─── FIGHT (jedna runda) ──────────────────────────────
int fight() {
  life1 = MAX_HP; life2 = MAX_HP;

  gx1=3;  gy1=4; gdx1=1;  gdy1=1;
  gx2=28; gy2=4; gdx2=-1; gdy2=-1;
  gstate1 = STATE_WANDER;
  gstate2 = STATE_WANDER;
  ghitCD1 = 0; ghitCD2 = 0;

  for (uint8_t i=0;i<MAX_PROJ;i++) gproj[i].active=false;

  // Ulti: 25% sansa da se desi jednom tokom runde, na random frejmu 40-120
  bool    ultiUsed1 = (random(0,2) != 0); // true=nece se desiti (75%)
  bool    ultiUsed2 = (random(0,2) != 0);
  int     ultiTrigger1 = random(40, 120);
  int     ultiTrigger2 = random(40, 120);
  int     frameNum = 0;
  int8_t  mCD1=fighters[p1idx].moveCooldown;
  int8_t  mCD2=fighters[p2idx].moveCooldown;

  display.displayClear();
  mx = display.getGraphicObject();

  while (life1>0 && life2>0) {

    px(gx1,gy1,false); px(gx2,gy2,false);
    for (uint8_t i=0;i<MAX_PROJ;i++)
      if (gproj[i].active) px(gproj[i].x, gproj[i].y, false);

    aiMove(gx1,gy1,gdx1,gdy1,gstate1,gx2,gy2,life1,fighters[p1idx].aggression);
    aiMove(gx2,gy2,gdx2,gdy2,gstate2,gx1,gy1,life2,fighters[p2idx].aggression);

    // Ulti provjera P1
    if (!ultiUsed1 && frameNum == ultiTrigger1 && life2 > 0) {
      ultiUsed1 = true;
      display.displayClear();
      showText(fighters[p1idx].moveName, 800);
      flashAll(3, 80);
      life2 = 0;
      break;
    }
    // Ulti provjera P2
    if (!ultiUsed2 && frameNum == ultiTrigger2 && life1 > 0) {
      ultiUsed2 = true;
      display.displayClear();
      showText(fighters[p2idx].moveName, 800);
      flashAll(3, 80);
      life1 = 0;
      break;
    }
    frameNum++;

    if (mCD1<=0 && gstate1==STATE_CHASE) {
      fireMove(1, p1idx);
      mCD1 = fighters[p1idx].moveCooldown;
      if (life1<=0||life2<=0) break;
    }
    if (mCD2<=0 && gstate2==STATE_CHASE) {
      fireMove(2, p2idx);
      mCD2 = fighters[p2idx].moveCooldown;
      if (life1<=0||life2<=0) break;
    }
    if (mCD1>0) mCD1--;
    if (mCD2>0) mCD2--;

    for (uint8_t i=0;i<MAX_PROJ;i++) {
      if (!gproj[i].active) continue;
      gproj[i].x += gproj[i].dx;
      gproj[i].y += gproj[i].dy;
      gproj[i].life--;
      if (gproj[i].x<DOT_COL_MIN||gproj[i].x>DOT_COL_MAX||
          gproj[i].y<DOT_ROW_MIN||gproj[i].y>DOT_ROW_MAX||
          !gproj[i].life) { gproj[i].active=false; continue; }
      int8_t ex=(gproj[i].owner==1)?gx2:gx1;
      int8_t ey=(gproj[i].owner==1)?gy2:gy1;
      if (gproj[i].x==ex && gproj[i].y==ey) {
        dealDamage((gproj[i].owner==1)?2:1, gproj[i].dmg);
        gproj[i].active=false; continue;
      }
      for (uint8_t j=i+1;j<MAX_PROJ;j++) {
        if (!gproj[j].active) continue;
        if (gproj[i].x==gproj[j].x && gproj[i].y==gproj[j].y) {
          gproj[i].active=false; gproj[j].active=false;
        }
      }
    }

    if (gx1==gx2 && gy1==gy2) {
      gdx1=-gdx1; gdy1=-gdy1; gdx2=-gdx2; gdy2=-gdy2;
      if (!gdx1&&!gdy1) gdx1=1;
      if (!gdx2&&!gdy2) gdx2=-1;
      int attacker;
      if (gstate1==STATE_CHASE && gstate2!=STATE_CHASE) attacker=1;
      else if (gstate2==STATE_CHASE && gstate1!=STATE_CHASE) attacker=2;
      else attacker=random(0,2)+1;
      dealDamage((attacker==1)?2:1, random(1,4));
      drawBars();
      px(gx1,gy1,true); mx->update(); delay(50);
      px(gx1,gy1,false); mx->update(); delay(30);
    }

    if (ghitCD1>0) ghitCD1--;
    if (ghitCD2>0) ghitCD2--;

    drawBars();
    px(gx1,gy1,true); px(gx2,gy2,true);
    for (uint8_t i=0;i<MAX_PROJ;i++)
      if (gproj[i].active) px(gproj[i].x, gproj[i].y, true);
    mx->update();

    delay(FRAME_MS);
  }

  koEffect();
  if (life1<=0&&life2<=0) return (random(0,2)==0)?1:2;
  return (life1<=0)?2:1;
}

// ─── SETUP ────────────────────────────────────────────
void setup() {
  display.begin();
  display.setIntensity(6);
  randomSeed(analogRead(A0)^analogRead(A1)^micros());
  mx = display.getGraphicObject();
}

// ─── LOOP ─────────────────────────────────────────────
void loop() {
  showText("HERE COMES A NEW CHALLENGER", 500);

  while (true) {
    // Svaki put random par likova
    p1idx = random(0, NUM_FIGHTERS);
    do { p2idx = random(0, NUM_FIGHTERS); } while (p2idx == p1idx);
    p1name = String(fighters[p1idx].name);
    p2name = String(fighters[p2idx].name);

    showText((p1name + " VS " + p2name).c_str(), 1200);

    // ─── Best of 3 ──────────────────────────────────
    int r1 = 0, r2 = 0, rNum = 1;

    while (r1 < 2 && r2 < 2) {
      if      (rNum == 1) showText("ROUND 1", 500);
      else if (rNum == 2) showText("ROUND 2", 500);
      else                showText("FINAL ROUND!", 600);

      showText("FIGHT!", 150);

      int rw = fight();
      if (rw == 1) r1++; else r2++;

      String winnerName = (rw == 1) ? p1name : p2name;
      int    winnerLife = (rw == 1) ? life1  : life2;

      showText("K.O.!", 350);

      bool perfect = (winnerLife >= MAX_HP);
      showText((winnerName + (perfect ? " PERFECT" : " WINS")).c_str(), 1000);
      if (perfect) flashAll(3, 100);

      if (r1 < 2 && r2 < 2) {
        String sc = String(r1) + "-" + String(r2);
        showText(sc.c_str(), 350);
      }

      rNum++;
    }

    // ─── Kraj meča ──────────────────────────────────
    String matchWinner = (r1 > r2) ? p1name : p2name;
    showText((matchWinner + " WINS THE MATCH!").c_str(), 1200);
  }
}
