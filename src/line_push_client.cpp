#include "line_push_client.h"

#include <HTTPClient.h>
#include <WiFiClientSecure.h>

#include <WiFi.h>

#include "config.h"
#include "line_root_ca.h"
#include "secrets.h"
#include "device_label.h"

// LINE を使わない運用(secrets からコメントアウト)でもビルドと動作が壊れないようにする
#if !defined(LINE_CHANNEL_TOKEN)
#define LINE_CHANNEL_TOKEN ""
#endif
#if !defined(LINE_USER_ID)
#define LINE_USER_ID ""
#endif

namespace {
// 通知テキスト(完全に独自の疑似イベント。公式の leave イベントを偽装しない)
// push 文言。秒数は secrets.h のしきい値から自動で付く(しきい値を変えても文言が追従)。
String makeText(const char *type) {
  if (strcmp(type, "motion") == 0) {
    return String("\xF0\x9F\x8F\x83 動きを検知しました(擬似)");
  }
  if (strcmp(type, "pseudo_leave") == 0) {
    return String("\xF0\x9F\x9A\xAA 動きがなくなりました(") + (PSEUDO_LEAVE_MS / 1000) + "秒無動作・擬似)";
  }
  if (strcmp(type, "pseudo_leave_continued") == 0) {
    return String("\xF0\x9F\x9A\xAA 継続して動きがありません(") + (PSEUDO_CONTINUED_MS / 1000) + "秒無動作・擬似)";
  }
  if (strcmp(type, "sleep_suspected") == 0) {
    return String("\xF0\x9F\x98\xB4 寝落ちの可能性(") + (SLEEP_SUSPECTED_MS / 1000) + "秒無動作・擬似)";
  }
  return String("\xE2\x9D\x93 unknown event: ") + type;
}

String makeBody(const String &text) {
  String body = "{\"to\":\"";
  body += LINE_USER_ID;
  body += "\",\"messages\":[{\"type\":\"text\",\"text\":\"";
  body += text;
  body += "(";
  body += DEVICE_LABEL;
  body += ")\"}]}";
  return body;
}
}  // namespace

bool LinePushClient::begin() {
  if (strlen(LINE_CHANNEL_TOKEN) == 0 || strlen(LINE_USER_ID) == 0) {
    Serial.println("[line] disabled (secrets.h に LINE_CHANNEL_TOKEN/USER_ID がない:LINE push を行わない)");
    return false;
  }
  Serial.println("[line] direct push (api.line.me, サーバーレス構成)");
  return true;
}

bool LinePushClient::push(const char *type) {
  if (strlen(LINE_CHANNEL_TOKEN) == 0 || strlen(LINE_USER_ID) == 0) {
    return false;  // LINE 無効運用。テレメトリは別経路で送られる
  }
  if (WiFi.status() != WL_CONNECTED) {
    Serial.println("[line] skipped (Wi-Fi 未接続)");
    return false;
  }

  WiFiClientSecure tls;
  tls.setCACert(LINE_ROOT_CA_PEM);  // 公開CAで検証(setInsecure は使わない)
  HTTPClient http;
  http.setConnectTimeout(kLineTimeoutMs);
  http.setTimeout(kLineTimeoutMs);
  if (!http.begin(tls, "https://api.line.me/v2/bot/message/push")) {
    Serial.println("[line] http.begin() failed");
    return false;
  }
  http.addHeader("Content-Type", "application/json");
  http.addHeader("Authorization", String("Bearer ") + LINE_CHANNEL_TOKEN);

  const int code = http.POST(makeBody(makeText(type)));
  http.end();

  if (code == 200) {
    Serial.printf("[line] pushed %s\n", type);
    return true;
  }
  Serial.printf("[line] push %s failed: %d%s\n", type, code,
                code == 401 ? " (トークン失効?)" : code < 0 ? " (TLS 接続失敗?)" : "");
  return false;
}
