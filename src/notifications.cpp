#include "notifications.h"

#include <Arduino.h>
#include <WiFi.h>
#include <freertos/FreeRTOS.h>
#include <freertos/queue.h>
#include <freertos/task.h>
#include <sys/time.h>

#include "config.h"
#include "device_label.h"
#include "line_push_client.h"
#include "notification_worker.h"
#include "telemetry_client.h"

namespace notifications {
namespace {

LinePushClient s_line;
TelemetryClient s_telemetry;
bool s_line_enabled = false;
bool s_telemetry_enabled = false;
QueueHandle_t s_queue = nullptr;
phantom::NotificationSchedule s_schedule(kTelemetryHeartbeatIntervalMs);

int64_t timestampNs() {
  timeval tv{};
  if (gettimeofday(&tv, nullptr) != 0 || tv.tv_sec <= 1600000000) {
    return 0;
  }
  return tv.tv_sec * 1000000000LL + tv.tv_usec * 1000LL;
}

struct DeliveryIO {
  uint32_t nowMs() const { return millis(); }

  bool receive(phantom::Notification &item, uint32_t wait_ms) const {
    TickType_t ticks = portMAX_DELAY;
    if (wait_ms != UINT32_MAX) {
      ticks = pdMS_TO_TICKS(wait_ms);
      if (wait_ms && !ticks) ticks = 1;
    }
    return xQueueReceive(s_queue, &item, ticks) == pdTRUE;
  }

  bool online() const {
    if (WiFi.status() == WL_CONNECTED) return true;
    Serial.println("[notify] skipped (Wi-Fi disconnected)");
    return false;
  }

  void pushLoki(const phantom::Notification &item) const {
    if (item.event == phantom::Event::None) {
      s_telemetry.heartbeat(item.uptime_ms, DEVICE_LABEL, item.ready, item.timestamp_ns);
    } else if (s_telemetry.pushEvent(item.type(), DEVICE_LABEL, item.timestamp_ns)) {
      Serial.println("[telemetry] event posted");
    }
  }

  bool pushLine(const char *type) const { return s_line.push(type); }

  void lineLimited(const char *type, bool duplicate) const {
    Serial.printf("[line] %s %s (min interval)\n", duplicate ? "suppressed" : "deferred", type);
  }
};

// Only this task performs HTTPS. It never accesses the sensor or the display.
void deliver(void *) {
  DeliveryIO io;
  phantom::NotificationWorker worker(s_line_enabled, kLineMotionIntervalMs, kLineQuietIntervalMs);
  for (;;) worker.runOnce(io);
}

}  // namespace

void begin() {
  s_line_enabled = s_line.begin();
  s_telemetry_enabled = s_telemetry.begin();
  if (!s_line_enabled && !s_telemetry_enabled) {
    return;
  }
  s_queue = xQueueCreate(kNotificationQueueLength, sizeof(phantom::Notification));
  if (!s_queue) {
    Serial.println("[notify] queue allocation failed, notifications disabled");
    return;
  }
  if (xTaskCreate(deliver, "notify", kNotificationStackBytes, nullptr, 1, nullptr) != pdPASS) {
    vQueueDelete(s_queue);
    s_queue = nullptr;
    Serial.println("[notify] task allocation failed, notifications disabled");
  }
}

void update(phantom::Event event, unsigned long now, bool wifi, bool ready) {
  phantom::Notification item{event, static_cast<uint32_t>(now), 0, ready};
  if (event != phantom::Event::None) {
    Serial.printf("[event] %s (%lu ms)\n", item.type(), now);
  }
  if (!wifi || !s_queue) {
    return;
  }
  const bool send = s_schedule.prepare(item, s_line_enabled, s_telemetry_enabled, timestampNs);
  if (event != phantom::Event::None && s_telemetry_enabled && !item.timestamp_ns) {
    Serial.println("[telemetry] skipped (時刻未同期)");
  }
  if (send && xQueueSend(s_queue, &item, 0) != pdTRUE) {
    Serial.println("[notify] queue full, dropped newest notification");
  }
}

}  // namespace notifications
