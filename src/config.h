// ピン番号・定数を1か所にまとめる (AGENTS.md コード方針)
#pragma once

// ---- Wi-Fi ----
// ESPectre が CSI を取得するため 2.4GHz 802.11n 必須。SSID/パスワードは secrets.h。
static const unsigned long kWifiConnectTimeoutMs = 20000UL;   // 初回接続の待ち時間
static const unsigned long kWifiRetryIntervalMs = 10000UL;    // 切断時の再接続試行間隔

// ---- ESPectre ----
// 検知しきい値・CSI取得レートはライブラリ既定値に任せる(Phase 1 では未調整)。
// キャリブレーションは設置後に静止状態で行われる(onReady 参照)。

// ---- シリアルログ / LCD ----
static const unsigned long kStatusLogIntervalMs = 5000UL;     // 定期ステータス表示間隔
static const unsigned long kSerialStartupDelayMs = 1000UL;    // 起動直後のシリアル安定待ち
static const unsigned long kDisplayUpdateIntervalMs = 250UL;  // LCD 更新間隔
static const constexpr uint32_t kSerialBaud = 115200U;

// ---- LINE Messaging API への直接 push (Phase 5・サーバーレス) ----
// One worker serializes TLS connections. ESP-IDF specifies task stack size in bytes.
static constexpr uint32_t kNotificationQueueLength = 8;
static constexpr uint32_t kNotificationStackBytes = 8192;
static const unsigned long kLineTimeoutMs = 8000UL;          // 接続+応答タイムアウト
static const unsigned long kLineMotionIntervalMs = 10000UL;  // 同一動き系イベントの再送抑制
static const unsigned long kTelemetryHeartbeatIntervalMs = 300000UL;  // テレメトリ状態送信の間隔(5分)
static const unsigned long kLineQuietIntervalMs = 30000UL;   // 静止系イベントの再送抑制(メッセージ枠保護)
