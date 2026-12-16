// Grafana Cloud Loki. The sensing loop captures timestamps before queueing.
#pragma once

#include <Arduino.h>

class TelemetryClient {
 public:
  bool begin();
  bool pushEvent(const char *type, const char *device_label, int64_t ns);
  void heartbeat(unsigned long now, const char *device_label, bool ready, int64_t ns);
};
