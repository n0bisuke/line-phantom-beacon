#pragma once

#include "notification.h"

namespace phantom {

// Only the delivery task owns this state. A queue timeout wakes it even if
// continuous motion produces no further edges.
class NotificationWorker {
 public:
  NotificationWorker(bool line_enabled, uint32_t motion_ms, uint32_t quiet_ms)
      : line_enabled_(line_enabled),
        limits_{{Event::Motion, motion_ms, 0, false},
                {Event::PseudoLeave, quiet_ms, 0, false},
                {Event::PseudoLeaveContinued, quiet_ms, 0, false},
                {Event::SleepSuspected, quiet_ms, 0, false}} {}

  // Receive before flushing a due item so an already queued transition wins.
  // Heartbeats go only to Loki and never replace the pending LINE event.
  template <class IO>
  void runOnce(IO &io) {
    Notification item{};
    Limit *limit = limitFor(pending_);
    const uint32_t wait = limit ? limit->remaining(io.nowMs()) : UINT32_MAX;
    const bool received = io.receive(item, wait);
    if (!io.online()) {
      pending_ = Event::None;
      return;
    }

    // If Loki consumes the rest of the cooldown, poll the FIFO before
    // sending. A newer transition may have arrived during the request.
    const uint32_t received_ms = io.nowMs();
    if (received && item.timestamp_ns) {
      io.pushLoki(item);
      if (!io.online()) {
        pending_ = Event::None;
        return;
      }
    }
    if (received) {
      if (!line_enabled_ || item.event == Event::None) return;
      pending_ = item.normalizedEvent();
      limit = limitFor(pending_);
    }

    if (!limit) return;
    if (limit->remaining(received_ms)) {
      // Repeating the last delivered state would only consume LINE quota.
      if (received) io.lineLimited(eventName(pending_), pending_ == last_sent_);
      if (pending_ == last_sent_) pending_ = Event::None;
      return;
    }
    limit->attempted = true;
    limit->last_ms = io.nowMs();
    if (io.pushLine(eventName(pending_))) last_sent_ = pending_;
    pending_ = Event::None;
  }

 private:
  struct Limit {
    Event event;
    uint32_t interval_ms;
    uint32_t last_ms;
    bool attempted;

    uint32_t remaining(uint32_t now) const {
      const uint32_t elapsed = now - last_ms;
      return attempted && elapsed < interval_ms ? interval_ms - elapsed : 0;
    }
  };

  Limit *limitFor(Event event) {
    for (auto &limit : limits_) {
      if (limit.event == event) return &limit;
    }
    return nullptr;
  }

  const bool line_enabled_;
  Limit limits_[4];
  Event pending_ = Event::None;
  Event last_sent_ = Event::None;
};

}  // namespace phantom
