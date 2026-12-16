#pragma once

#include "phantom_events.h"

namespace phantom {

// Copied into the outbound FIFO. A heartbeat has no event. A zero timestamp
// means Loki is disabled or the clock was not synchronized at capture time.
struct Notification {
  Event event;
  uint32_t uptime_ms;
  int64_t timestamp_ns;
  bool ready;

  Event normalizedEvent() const {
    return event == Event::MotionResumed ? Event::Motion : event;
  }

  const char *type() const { return eventName(normalizedEvent()); }
};

class NotificationSchedule {
 public:
  explicit NotificationSchedule(uint32_t heartbeat_ms) : heartbeat_ms_(heartbeat_ms) {}

  // Give an event priority over a due heartbeat. Even a dropped heartbeat
  // consumes its interval so a full queue cannot trigger a retry on each loop.
  bool prepare(Notification &item, bool line, bool telemetry, int64_t (*clock_ns)()) {
    const bool heartbeat = item.event == Event::None;
    if (heartbeat && (!telemetry || (started_ && item.uptime_ms - last_ms_ < heartbeat_ms_))) {
      return false;
    }
    const int64_t ns = telemetry ? clock_ns() : 0;
    if (ns == 0 && (heartbeat || !line)) {
      return false;
    }
    if (heartbeat) {
      started_ = true;
      last_ms_ = item.uptime_ms;
    }
    item.timestamp_ns = ns;
    return true;
  }

 private:
  const uint32_t heartbeat_ms_;
  uint32_t last_ms_ = 0;
  bool started_ = false;
};

}  // namespace phantom
