// Wi-Fi 接続 + ESPectre (Wi-Fi CSI 動作検知) のラッパ。
// ESPectre 公式サンプル (espectre-arduino examples/MotionDetection) を母体に
// millis() ベースの再接続・ステータス記録を加えたもの。
#pragma once

#include <Arduino.h>

// 動作検知の状態と統計を保持し、シリアルログに出力する。
class MotionSensor {
 public:
  void begin();  // Wi-Fi 接続(ブロック付き) + ESPectre 初期化
  void loop();   // 毎ループ呼び出し: ESPectre ポンプ + Wi-Fi 再接続

  bool wifiConnected() const { return wifi_connected_; };
  bool ready() const;
  bool motion() const;
  float movement() const;
  bool calibrating() const;
  void logStatus(unsigned long now, unsigned long idle, unsigned long motion_count);

 private:
  static void onReadyCb(bool ready);
  static void onFaultCb(const char *message);

  // 複数AP対応の切断時リカバリ: 非同期スキャン → 最強の登録APへ接続
  enum class WifiRecovery { Idle, Scanning, Connecting };
  void tryReconnect(unsigned long now);

  bool wifi_connected_ = false;
  unsigned long last_loop_ms_ = 0;
  unsigned long max_loop_ms_ = 0;
  unsigned long last_wifi_retry_ms_ = 0;
  WifiRecovery recovery_ = WifiRecovery::Idle;
  unsigned long recovery_started_ms_ = 0;
};
