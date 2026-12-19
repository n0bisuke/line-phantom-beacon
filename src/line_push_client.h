// LINE Messaging API へ ESP32 から直接 push するクライアント(Phase 5・サーバーレス構成)。
// チャネルアクセストークンは include/secrets.h に置き、Git にはコミットしない。
// api.line.me は TLS 証明書検証あり(公開CA証明書 src/line_root_ca.h)。
#pragma once

#include <Arduino.h>

class LinePushClient {
 public:
  bool begin();  // True when LINE delivery is enabled.
  // The notification worker normalizes the event and enforces the send interval.
  bool push(const char *type);
};
