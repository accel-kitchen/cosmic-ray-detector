// OLED の「顔」画面（128x64・白黒 1 ビット）。
// 何を描くか (draw) と、いつどの顔にするか (Mood) だけを持つ。I2C も測定の変数も触らない。
#pragma once

#include <Adafruit_GFX.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

namespace face {

// 検出 1 件ごとに loop() が立てるビット。大きいビットほど優先して表示する。
// GAMMA / COSMIC は波高だけで分けた目安。検出器 1 台では粒子の種類は確かめられないので、
// 画面の文字にも "?" を付ける。
static constexpr uint32_t EV_GAMMA  = 1;   // 波高が小さい → ガンマ線らしい
static constexpr uint32_t EV_COSMIC = 2;   // 波高が大きい → 宇宙線らしい
static constexpr uint32_t EV_COIN   = 4;   // 外部検出器と同時
static constexpr uint32_t EV_PARTY  = 8;   // 区切りの件数
static constexpr unsigned long PARTY_EVERY = 100;
static constexpr uint32_t PARTY_GAP_MS = 30000;     // 件数の多い検出器でお祝いばかりにならないように

enum Kind : uint8_t { NORMAL, BLINK, GLANCE_LEFT, GLANCE_RIGHT, SLEEP, SMILE, WINK, COSMIC, COIN, PARTY };

static constexpr uint32_t SMILE_MS = 1000;       // ガンマ線: 次が来なければ、この長さ笑う
static constexpr uint32_t SMILE_MIN_MS = 400;    // ガンマ線: 次が来ていたら、ここで一度ふだんの顔に戻る
static constexpr uint32_t COSMIC_MS = 1500;      // 宇宙線・同時: 途中で切らずに見せる
static constexpr uint32_t PARTY_MS = 2000;
static constexpr uint32_t REST_MS = 300;         // 次に笑うまでの、ふだんの顔の時間
static constexpr uint32_t BLINK_MS = 150;
static constexpr uint32_t GLANCE_MS = 800;
static constexpr uint32_t IDLE_GAP_MIN_MS = 4000;   // まばたき・きょろきょろの間隔は 4〜7 秒
static constexpr uint32_t IDLE_GAP_SPAN_MS = 3000;
static constexpr uint32_t SLEEP_AFTER_MS = 30000;   // この長さ何も来なければ眠る

// 検出の知らせと時刻から、今の顔を決める。
//  - 強い知らせ（宇宙線・同時・区切り）は、弱い顔の途中でもすぐ割り込む。
//  - ガンマ線の笑顔は延ばさない。延ばすと、毎秒何件も来る検出器では笑ったままになる。
//  - count が 0 に戻ったとき (RESET) は、最初の状態に戻す。
struct Mood {
  unsigned long lastCount = 0;
  uint32_t pending = 0;        // まだ見せていない知らせ
  uint32_t showing = 0;        // いま見せている知らせ (0 = 見せていない)
  uint32_t shownFromMs = 0;
  uint32_t restFromMs = 0;
  uint32_t lastEventMs = 0;
  uint32_t lastPartyMs = 0;
  bool partied = false;
  uint32_t idleFromMs = 0;     // まばたき・きょろきょろを始めた時刻
  uint32_t nextIdleMs = 0;
  Kind idle = NORMAL;          // いまのしぐさ (NORMAL = していない)
  bool resting = false;
  uint8_t smiles = 0;          // 笑顔とウインクを交互に出す
  uint8_t idles = 0;           // まばたきと左右を順に出す

  void reset(uint32_t nowMs, unsigned long count) {
    lastCount = count;
    pending = 0;
    showing = 0;
    resting = false;
    partied = false;
    idle = NORMAL;
    lastEventMs = nowMs;
    nextIdleMs = nowMs + IDLE_GAP_MIN_MS;
  }

  static uint32_t top(uint32_t bits) {
    if (bits & EV_PARTY) return EV_PARTY;
    if (bits & EV_COIN) return EV_COIN;
    if (bits & EV_COSMIC) return EV_COSMIC;
    return bits & EV_GAMMA;
  }

  Kind faceFor(uint32_t ev) const {
    if (ev == EV_PARTY) return PARTY;
    if (ev == EV_COIN) return COIN;
    if (ev == EV_COSMIC) return COSMIC;
    return (smiles % 3 == 0) ? WINK : SMILE;
  }

  void show(uint32_t ev, uint32_t nowMs) {
    if (ev == EV_GAMMA) smiles++;
    showing = ev;
    pending &= ~((ev << 1) - 1);   // この知らせと、それより弱いものは見せたことにする
    shownFromMs = nowMs;
    resting = false;
    idle = NORMAL;
  }

  Kind update(uint32_t nowMs, unsigned long count, uint32_t events, uint32_t random) {
    if (count == 0 && lastCount != 0) reset(nowMs, 0);
    lastCount = count;
    if (events & EV_PARTY) {
      if (partied && nowMs - lastPartyMs < PARTY_GAP_MS) events &= ~EV_PARTY;
      else { partied = true; lastPartyMs = nowMs; }
    }
    if (events) {
      pending |= events;
      lastEventMs = nowMs;
      idle = NORMAL;
    }
    const uint32_t next = top(pending);

    if (showing) {
      if (next > showing) { show(next, nowMs); return faceFor(showing); }
      const uint32_t age = nowMs - shownFromMs;
      const uint32_t length = showing == EV_GAMMA ? SMILE_MS : showing == EV_PARTY ? PARTY_MS : COSMIC_MS;
      const bool cutShort = showing == EV_GAMMA && (pending & EV_GAMMA) && age >= SMILE_MIN_MS;
      if (age < length && !cutShort) return faceFor(showing);
      showing = 0;
      resting = true;
      restFromMs = nowMs;
      nextIdleMs = nowMs + IDLE_GAP_MIN_MS + random % IDLE_GAP_SPAN_MS;
    }
    if (resting && (next > EV_GAMMA || nowMs - restFromMs >= REST_MS)) resting = false;
    if (resting) return NORMAL;
    if (next) { show(next, nowMs); return faceFor(showing); }

    if (nowMs - lastEventMs >= SLEEP_AFTER_MS) {
      lastEventMs = nowMs - SLEEP_AFTER_MS;   // 何日眠っても millis() の桁あふれで起きないように
      idle = NORMAL;
      return SLEEP;
    }
    if (idle != NORMAL) {
      const uint32_t length = idle == BLINK ? BLINK_MS : GLANCE_MS;
      if (nowMs - idleFromMs < length) return idle;
      idle = NORMAL;
      nextIdleMs = nowMs + IDLE_GAP_MIN_MS + random % IDLE_GAP_SPAN_MS;
    }
    if ((int32_t)(nowMs - nextIdleMs) >= 0) {
      static const Kind order[4] = { BLINK, GLANCE_LEFT, BLINK, GLANCE_RIGHT };
      idle = order[idles++ % 4];
      idleFromMs = nowMs;
      return idle;
    }
    return NORMAL;
  }
};

// ---------- 描画 ----------
static constexpr uint16_t ON = 1;       // SSD1306_WHITE
static constexpr uint16_t OFF = 0;      // SSD1306_BLACK
static constexpr int LEFT_X = 38;       // 目の中心
static constexpr int RIGHT_X = 90;
static constexpr int EYE_Y = 29;
static constexpr int LABEL_Y = 56;      // 下の 1 行

// 上の 1 行。左に件数、右に経過時間。上下 2 色の OLED でも色の境目 (16 行目) より上に収まる。
inline void drawHeader(Adafruit_GFX& g, unsigned long count, uint32_t elapsedSec) {
  char buf[24];
  g.setTextSize(1);
  g.setTextColor(ON);
  snprintf(buf, sizeof(buf), "#%lu", count);
  g.setCursor(0, 0);
  g.print(buf);
  snprintf(buf, sizeof(buf), "%lu:%02lu:%02lu",
           (unsigned long)(elapsedSec / 3600), (unsigned long)(elapsedSec / 60 % 60),
           (unsigned long)(elapsedSec % 60));
  // 右端は 6 ドット分ぴったりで置く。1 ドットでもはみ出すと GFX が最後の字を次の行へ折り返す。
  g.setCursor(g.width() - 6 * (int)strlen(buf), 0);
  g.print(buf);
}

// 下の 1 行。何が来たかを中央に書く。
inline void drawLabel(Adafruit_GFX& g, const char* text) {
  g.setTextSize(1);
  g.setTextColor(ON);
  g.setCursor((g.width() - 6 * (int)strlen(text)) / 2, LABEL_Y);
  g.print(text);
}

// ほっぺの斜線。strong なら太くする。
inline void drawCheeks(Adafruit_GFX& g, bool strong) {
  static const int cx[2] = { 15, 112 };
  for (int i = 0; i < 2; i++) {
    for (int k = -6; k <= 6; k += 6) {
      g.drawLine(cx[i] + k - 2, 46, cx[i] + k + 1, 41, ON);
      if (strong) g.drawLine(cx[i] + k - 1, 46, cx[i] + k + 2, 41, ON);
    }
  }
}

inline void drawRoundEye(Adafruit_GFX& g, int x) {
  g.fillCircle(x, EYE_Y, 9, ON);
  g.fillCircle(x + 3, EYE_Y - 3, 3, OFF);   // ハイライト
  g.fillCircle(x - 3, EYE_Y + 4, 1, OFF);
}

// よそ見の目。dir は -1 で左、+1 で右。
inline void drawGlanceEye(Adafruit_GFX& g, int x, int dir) {
  g.fillCircle(x + 5 * dir, EYE_Y, 9, ON);
  g.fillCircle(x + 9 * dir, EYE_Y - 2, 3, OFF);
}

// 笑った目 (^)
inline void drawSmileEye(Adafruit_GFX& g, int x) {
  for (int k = 0; k < 4; k++) {
    g.drawLine(x - 10, EYE_Y + 4 + k, x, EYE_Y - 5 + k, ON);
    g.drawLine(x, EYE_Y - 5 + k, x + 10, EYE_Y + 4 + k, ON);
  }
}

inline void drawBlinkEye(Adafruit_GFX& g, int x) {
  g.fillRoundRect(x - 9, EYE_Y, 19, 3, 1, ON);
}

// 眠った目
inline void drawSleepEye(Adafruit_GFX& g, int x) {
  for (int k = 0; k < 3; k++) {
    g.drawLine(x - 9, EYE_Y + k, x - 4, EYE_Y + 4 + k, ON);
    g.drawLine(x - 4, EYE_Y + 4 + k, x + 4, EYE_Y + 4 + k, ON);
    g.drawLine(x + 4, EYE_Y + 4 + k, x + 9, EYE_Y + k, ON);
  }
}

// 星の目
inline void drawStarEye(Adafruit_GFX& g, int x) {
  static const int8_t px[10] = { 0, 3, 11, 5, 7, 0, -7, -5, -11, -3 };
  static const int8_t py[10] = { -12, -4, -4, 2, 10, 5, 10, 2, -4, -4 };
  for (int i = 0; i < 10; i++) {
    const int j = (i + 1) % 10;
    g.fillTriangle(x, EYE_Y, x + px[i], EYE_Y + py[i], x + px[j], EYE_Y + py[j], ON);
  }
}

inline void drawHeartEye(Adafruit_GFX& g, int x) {
  g.fillCircle(x - 5, EYE_Y - 3, 5, ON);
  g.fillCircle(x + 5, EYE_Y - 3, 5, ON);
  g.fillTriangle(x - 10, EYE_Y - 1, x + 10, EYE_Y - 1, x, EYE_Y + 10, ON);
  g.fillRect(x - 5, EYE_Y - 3, 11, 5, ON);
}

// ふだんの口 (ω)
inline void drawSmallMouth(Adafruit_GFX& g) {
  static const int8_t dx[6] = { -5, -4, -2, 2, 4, 5 };
  static const int8_t y[6] = { 41, 44, 45, 45, 44, 41 };
  for (int cx = 59; cx <= 69; cx += 10) {
    for (int i = 0; i < 5; i++) {
      g.drawLine(cx + dx[i], y[i], cx + dx[i + 1], y[i + 1], ON);
      g.drawLine(cx + dx[i], y[i] + 1, cx + dx[i + 1], y[i + 1] + 1, ON);
    }
  }
}

// 開いた口（下半分の円）と、市松模様の舌
inline void drawOpenMouth(Adafruit_GFX& g, int r) {
  const int cx = 64, top = 40;
  g.fillCircle(cx, top, r, ON);
  g.fillRect(cx - r, top - r, 2 * r + 1, r, OFF);
  const int ty = top + r, tr = r - 4;
  for (int yy = ty - tr; yy <= top + r - 2; yy++) {
    for (int xx = cx - tr; xx <= cx + tr; xx++) {
      if ((xx - cx) * (xx - cx) + (yy - ty) * (yy - ty) <= tr * tr && ((xx + yy) & 1)) {
        g.drawPixel(xx, yy, OFF);
      }
    }
  }
}

// きらきら（十字と 3x3 の中心）
inline void drawSparkle(Adafruit_GFX& g, int x, int y, int r) {
  g.drawFastHLine(x - r, y, 2 * r + 1, ON);
  g.drawFastVLine(x, y - r, 2 * r + 1, ON);
  g.fillRect(x - 1, y - 1, 3, 3, ON);
}

// 画面全体を描く。バッファの消去と転送は呼ぶ側で行う。
inline void draw(Adafruit_GFX& g, Kind kind, unsigned long count, uint32_t elapsedSec) {
  drawHeader(g, count, elapsedSec);
  switch (kind) {
    case SMILE:
    case WINK:
      if (kind == WINK) drawRoundEye(g, LEFT_X); else drawSmileEye(g, LEFT_X);
      drawSmileEye(g, RIGHT_X);
      drawOpenMouth(g, 11);
      drawCheeks(g, true);
      drawSparkle(g, 115, 16, 4);
      drawLabel(g, "GAMMA?");
      break;
    case COSMIC: {
      drawStarEye(g, LEFT_X);
      drawStarEye(g, RIGHT_X);
      drawOpenMouth(g, 14);
      drawCheeks(g, true);
      drawSparkle(g, 12, 17, 6);
      drawSparkle(g, 115, 15, 5);
      drawSparkle(g, 64, 16, 5);
      drawSparkle(g, 119, 30, 3);
      drawSparkle(g, 9, 30, 3);
      drawLabel(g, "COSMIC RAY?");
      break;
    }
    case COIN:
      drawHeartEye(g, LEFT_X);
      drawHeartEye(g, RIGHT_X);
      drawOpenMouth(g, 12);
      drawCheeks(g, true);
      drawLabel(g, "COINCIDENCE!");
      break;
    case PARTY: {
      drawSmileEye(g, LEFT_X);
      drawSmileEye(g, RIGHT_X);
      drawOpenMouth(g, 14);
      drawCheeks(g, true);
      // 紙吹雪
      static const uint8_t cx[14] = { 4, 14, 24, 9, 20, 52, 64, 76, 104, 118, 108, 123, 97, 4 };
      static const uint8_t cy[14] = { 13, 22, 12, 33, 49, 14, 20, 12, 13, 24, 49, 34, 21, 52 };
      for (int i = 0; i < 14; i++) {
        if (i % 3 == 0) drawSparkle(g, cx[i], cy[i], 3);
        else g.fillRect(cx[i], cy[i], 3, 3, ON);
      }
      // 件数の写しは少し遅れるので、近い区切りに丸めて書く
      char buf[32];
      snprintf(buf, sizeof(buf), "%lu COUNTS!", (count + PARTY_EVERY / 2) / PARTY_EVERY * PARTY_EVERY);
      drawLabel(g, buf);
      break;
    }
    case SLEEP:
      drawSleepEye(g, LEFT_X);
      drawSleepEye(g, RIGHT_X);
      g.fillCircle(64, 45, 4, ON);
      g.fillCircle(64, 45, 2, OFF);
      g.setCursor(104, 24);
      g.print("z");
      g.setCursor(112, 14);
      g.print("Z");
      break;
    case BLINK:
      drawBlinkEye(g, LEFT_X);
      drawBlinkEye(g, RIGHT_X);
      drawSmallMouth(g);
      drawCheeks(g, false);
      break;
    case GLANCE_LEFT:
    case GLANCE_RIGHT: {
      const int dir = kind == GLANCE_LEFT ? -1 : 1;
      drawGlanceEye(g, LEFT_X, dir);
      drawGlanceEye(g, RIGHT_X, dir);
      drawSmallMouth(g);
      drawCheeks(g, false);
      break;
    }
    default:
      drawRoundEye(g, LEFT_X);
      drawRoundEye(g, RIGHT_X);
      drawSmallMouth(g);
      drawCheeks(g, false);
      break;
  }
}

}  // namespace face
