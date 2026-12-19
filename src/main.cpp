// line-phantom-beacon: ESPectre 動作検知 → 疑似イベント → LINE Messaging API 直接 push
// - Wi-Fi (2.4GHz) に接続し、ESPectre で CSI 動き検知
// - 遷移イベント(motion / pseudo_leave / continued / sleep_suspected / motion_resumed)を生成
// - LINE Messaging API へ ESP32 から直接 push(サーバーレス構成)
// - シリアルログ + AtomS3 LCD に動作状態を表示
#include <Arduino.h>

#include "config.h"
#include "display.h"
#include "notifications.h"
#include "motion_sensor.h"
#include "phantom_events.h"
#include "secrets.h"

namespace {
MotionSensor s_motion;
StatusDisplay s_display;
// 疑似イベント状態機(純C++, ネイティブテスト済)。しきい値は secrets.h。
phantom::EventState s_events(PSEUDO_LEAVE_MS, PSEUDO_CONTINUED_MS, SLEEP_SUSPECTED_MS);
unsigned long s_last_status_ms = 0;
unsigned long s_last_display_ms = 0;

void feedEvents(unsigned long now) {
  const auto event = s_events.updateSensing(s_motion.ready(), s_motion.motion(), now);
  if (event == phantom::Event::Motion || event == phantom::Event::MotionResumed) {
    Serial.printf("[motion] edge (%lu)\n", now);
  }
  notifications::update(event, now, s_motion.wifiConnected(), s_motion.ready());
}

void logNextStatus(unsigned long now) {
  if (now - s_last_status_ms < kStatusLogIntervalMs) {
    return;
  }
  s_last_status_ms = now;
  s_motion.logStatus(now, s_events.msSinceLastMotion(now), s_events.motionCount());
}

DisplayStatus collectDisplayStatus(unsigned long now) {
  DisplayStatus s;
  s.wifi = s_motion.wifiConnected();
  s.ready = s_motion.ready();
  s.calibrating = s_motion.calibrating();
  s.motion = s_motion.motion();
  s.movement = s_motion.movement();
  const unsigned long idle = s_events.msSinceLastMotion(now);
  s.has_motion = (idle != UINT32_MAX);
  s.idle_ms = s.has_motion ? idle : 0;
  // 疑似イベントの位相を LCD の状態表示(暗青/紫)に反映
  const phantom::Phase ph = s_events.phase();
  s.state = (ph == phantom::Phase::Sleep) ? 2 : (ph == phantom::Phase::Leave) ? 1 : 0;
  s.count = s_events.motionCount();
  s.up_ms = now;
  return s;
}

void updateDisplay(unsigned long now) {
  if (now - s_last_display_ms < kDisplayUpdateIntervalMs) {
    return;
  }
  s_last_display_ms = now;
  s_display.update(collectDisplayStatus(now));
}
}  // namespace

void setup() {
  Serial.begin(kSerialBaud);
  delay(kSerialStartupDelayMs);  // 起動直後のみの短い待ち(シリアル安定化)
  Serial.println();
  Serial.println("[main] line-phantom-beacon (CSI 検知 + 疑似イベント + LINE直接push)");
  // 先に LCD を見えるようにして、どの段階で失敗しても画面に残す(診断用)
  s_display.begin();
  s_display.showBootStage(0, "BOOT");
  s_display.showBootStage(1, "WIFI");  // Wi-Fi 接続は begin() 内で最大20秒ブロック
  s_motion.begin();
  s_display.showBootStage(2, "RUN");
  notifications::begin();
  s_last_status_ms = millis();
  s_last_display_ms = millis();
}

void loop() {
  s_motion.loop();
  const unsigned long now = millis();
  feedEvents(now);
  logNextStatus(now);
  updateDisplay(now);
}
