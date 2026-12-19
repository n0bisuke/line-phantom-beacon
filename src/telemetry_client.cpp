#include "telemetry_client.h"

#include <HTTPClient.h>
#include <WiFiClientSecure.h>

#include <WiFi.h>
#include <time.h>

#include "config.h"
#include "telemetry_root_ca.h"
#include "secrets.h"

// テレメトリはオプション機能: secrets.h に定義がなけれべ個別に空文字(トークンが空なら無効)
#if !defined(TELEMETRY_URL)
#define TELEMETRY_URL ""
#endif
#if !defined(TELEMETRY_LOKI_USER)
#define TELEMETRY_LOKI_USER ""
#endif
#if !defined(TELEMETRY_TOKEN)
#define TELEMETRY_TOKEN ""
#endif

namespace {

// 有効判定はトークンのみ。token ありで URL/USER が未設定の場合は begin() で
// 分かりやすい案内を出す(URL とインスタンス ID はアカウント固有で Secrets.h に必須)。
bool lokiConfigured() {
  return strlen(TELEMETRY_TOKEN) > 0;
}

bool lokiFullyConfigured() {
  return lokiConfigured() && strlen(TELEMETRY_URL) > 0 && strlen(TELEMETRY_LOKI_USER) > 0;
}

// Loki push の共通送信。成功は 204 (No Content)。Wi-Fi 未接続時は静かに諦める。
bool postLokiBody(const String &body) {
  if (WiFi.status() != WL_CONNECTED) {
    return false;
  }
  WiFiClientSecure tls;
  tls.setCACert(TELEMETRY_ROOT_CA_PEM);  // 公開 CA で検証(setInsecure は使わない)
  HTTPClient http;
  http.setConnectTimeout(kLineTimeoutMs);
  http.setTimeout(kLineTimeoutMs);
  if (!http.begin(tls, TELEMETRY_URL)) {
    Serial.println("[telemetry] http.begin() failed");
    return false;
  }
  http.addHeader("Content-Type", "application/json");
  http.setAuthorization(TELEMETRY_LOKI_USER, TELEMETRY_TOKEN);
  const int code = http.POST(body);
  http.end();

  if (code == 204 || code == 200) {
    return true;
  }
  Serial.printf("[telemetry] loki push failed: %d%s\n", code,
                code == 401 ? " (認証失敗? USER/TOKEN を確認)"
                            : code == 400 ? " (ペイロード/時刻を確認)"
                                          : "");
  return false;
}

// 1 リクエストに複数ストレージ(kind=label)を詰めて送る Loki ペイロードを組む
String buildStreamsPayload(const char *device_label, int64_t ns,
                           const char *kind1, const String &value1,
                           const char *kind2 = nullptr, const String &value2 = String()) {
  String body = "{\"streams\":[";
  body += "{\"stream\":{\"job\":\"line-phantom-beacon\",\"device\":\"";
  body += device_label;
  body += "\",\"kind\":\"";
  body += kind1;
  body += "\"},\"values\":[[\"";
  body += String((unsigned long long)ns);
  body += "\",\"";
  body += value1;
  body += "\"]]}";
  if (kind2 != nullptr) {
    body += ",{\"stream\":{\"job\":\"line-phantom-beacon\",\"device\":\"";
    body += device_label;
    body += "\",\"kind\":\"";
    body += kind2;
    body += "\"},\"values\":[[\"";
    body += String((unsigned long long)ns);
    body += "\",\"";
    body += value2;
    body += "\"]]}";
  }
  body += "]}";
  return body;
}

}  // namespace

bool TelemetryClient::begin() {
  if (!lokiConfigured()) {
    Serial.println("[telemetry] disabled (TELEMETRY_TOKEN 未設定)");
    return false;
  }
  if (!lokiFullyConfigured()) {
    Serial.println("[telemetry] TELEMETRY_TOKEN あり。あと URL と USER も secrets.h に設定すると有効");
    Serial.println("         TELEMETRY_URL=https://logs-prod-XXX.grafana.net/loki/api/v1/push");
    Serial.println("         TELEMETRY_LOKI_USER=<Loki のインスタンス ID(数字)>");
    return false;
  }
  configTime(9 * 3600, 0, "ntp.nict.jp", "time.google.com");
  Serial.println("[telemetry] Loki push enabled (Grafana Cloud)");
  return true;
}

bool TelemetryClient::pushEvent(const char *type, const char *device_label, int64_t ns) {
  // イベント行と、在室フラグ(presence)の遷移を 1 リクエストで送る。
  // motion / motion_resumed → presence=1、leave/continued/sleep → presence=0。
  String value = "event=";
  value += type;
  value += " (";
  value += device_label;
  value += ")";
  const bool occupied = (strcmp(type, "motion") == 0 || strcmp(type, "motion_resumed") == 0);
  String presence = "presence=";
  presence += occupied ? "1" : "0";
  presence += " (";
  presence += device_label;
  presence += ")";

  const String body =
      buildStreamsPayload(device_label, ns, "event", value, "presence", presence);
  // 失敗時は1回だけ再試行(タイムアウト/瞬断向け。それでもダメなら次のイベント時にもう一度)
  if (postLokiBody(body)) {
    return true;
  }
  return postLokiBody(body);
}

void TelemetryClient::heartbeat(unsigned long now, const char *device_label, bool ready,
                                int64_t ns) {
  String value = "status wifi=on ready=";
  value += ready ? "1" : "0";
  value += " uptime_h=";
  value += String(now / 3600000.0, 1);
  value += " (";
  value += device_label;
  value += ")";
  postLokiBody(buildStreamsPayload(device_label, ns, "status", value));
}
