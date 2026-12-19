#include <unity.h>

#include <string>
#include <vector>

#include "notification_worker.h"

using phantom::Event;
using phantom::Notification;
using phantom::NotificationSchedule;
using phantom::NotificationWorker;

namespace {
int64_t timestamp;
int clock_reads;

int64_t clockNs() {
  ++clock_reads;
  return timestamp;
}
}  // namespace

void setUp() {
  timestamp = 1700000000000000000LL;
  clock_reads = 0;
}
void tearDown() {}

void test_line_alone_needs_neither_heartbeat_nor_clock() {
  NotificationSchedule schedule(100);
  Notification item{Event::None, 0, 0, false};
  TEST_ASSERT_FALSE(schedule.prepare(item, true, false, clockNs));
  item.event = Event::MotionResumed;
  item.ready = true;
  TEST_ASSERT_FALSE(schedule.prepare(item, false, false, clockNs));
  TEST_ASSERT_TRUE(schedule.prepare(item, true, false, clockNs));
  TEST_ASSERT_EQUAL_STRING("motion", item.type());
  TEST_ASSERT_EQUAL(0, item.timestamp_ns);
  TEST_ASSERT_EQUAL(0, clock_reads);
}

void test_unsynced_clock_keeps_line_and_defers_first_heartbeat() {
  NotificationSchedule schedule(100);
  Notification item{Event::None, 3, 0, true};
  timestamp = 0;
  TEST_ASSERT_FALSE(schedule.prepare(item, true, true, clockNs));
  item.event = Event::Motion;
  TEST_ASSERT_FALSE(schedule.prepare(item, false, true, clockNs));
  TEST_ASSERT_TRUE(schedule.prepare(item, true, true, clockNs));
  TEST_ASSERT_EQUAL(0, item.timestamp_ns);
  item.event = Event::None;
  timestamp = 1700000000000000000LL;
  TEST_ASSERT_TRUE(schedule.prepare(item, false, true, clockNs));
  TEST_ASSERT_NULL(item.type());
}

void test_event_snapshot_precedes_heartbeat_and_survives_queue_delay() {
  NotificationSchedule schedule(100);
  Notification item{Event::PseudoLeaveContinued, 45, 0, true};
  TEST_ASSERT_TRUE(schedule.prepare(item, false, true, clockNs));
  const Notification queued = item;
  timestamp += 1000000000;
  item = {Event::None, 46, 0, false};
  TEST_ASSERT_TRUE(schedule.prepare(item, false, true, clockNs));
  TEST_ASSERT_EQUAL_STRING("pseudo_leave_continued", queued.type());
  TEST_ASSERT_TRUE(queued.ready);
  TEST_ASSERT_EQUAL_UINT32(45, queued.uptime_ms);
  TEST_ASSERT_TRUE(queued.timestamp_ns == 1700000000000000000LL);
  TEST_ASSERT_FALSE(item.ready);
  TEST_ASSERT_TRUE(item.timestamp_ns == timestamp);
}

void test_heartbeat_never_floods_a_full_queue_even_across_wrap() {
  NotificationSchedule schedule(100);
  Notification item{Event::None, UINT32_MAX - 49, 0, true};
  TEST_ASSERT_TRUE(schedule.prepare(item, false, true, clockNs));
  // Discard the first heartbeat as if the worker's queue were full.
  for (int i = 0; i < 99; ++i) {
    ++item.uptime_ms;
    TEST_ASSERT_FALSE(schedule.prepare(item, false, true, clockNs));
  }
  TEST_ASSERT_EQUAL(1, clock_reads);
  ++item.uptime_ms;
  TEST_ASSERT_TRUE(schedule.prepare(item, false, true, clockNs));
  TEST_ASSERT_EQUAL(2, clock_reads);
}

namespace {
// Advance only the worker's clock during a simulated HTTP request.
struct FakeDelivery {
  uint32_t now = 0;
  uint32_t wait_ms = 0;
  uint32_t loki_delay_ms = 0;
  bool connected = true;
  bool line_ok = true;
  bool queued = false;
  Notification next{};
  std::vector<Notification> loki;
  std::vector<std::string> line;
  std::vector<uint32_t> attempts;
  unsigned deferred = 0;
  unsigned suppressed = 0;

  uint32_t nowMs() const { return now; }
  bool online() const { return connected; }

  bool receive(Notification &item, uint32_t wait) {
    wait_ms = wait;
    if (queued) {
      queued = false;
      item = next;
      return true;
    }
    if (wait != UINT32_MAX) now += wait;
    return false;
  }

  void pushLoki(const Notification &item) {
    loki.push_back(item);
    now += loki_delay_ms;
  }

  bool pushLine(const char *type) {
    line.emplace_back(type);
    attempts.push_back(now);
    return line_ok;
  }

  void lineLimited(const char *, bool duplicate) {
    if (duplicate) ++suppressed;
    else ++deferred;
  }

  void deliver(NotificationWorker &worker, Event event, uint32_t at, uint32_t delay = 0) {
    now = at;
    loki_delay_ms = delay;
    next = {event, at, timestamp, true};
    queued = true;
    worker.runOnce(*this);
  }
};
}  // namespace

void test_slow_loki_defers_resumed_motion_until_line_deadline_without_another_edge() {
  NotificationWorker worker(true, 10000, 30000);
  FakeDelivery io;
  io.deliver(worker, Event::Motion, 30000, 7500);
  io.deliver(worker, Event::PseudoLeave, 45000, 100);
  io.deliver(worker, Event::MotionResumed, 46000, 100);
  TEST_ASSERT_EQUAL(1, io.deferred);
  TEST_ASSERT_EQUAL(2, io.line.size());
  TEST_ASSERT_EQUAL(3, io.loki.size());
  TEST_ASSERT_EQUAL_UINT32(46000, io.loki[2].uptime_ms);
  TEST_ASSERT_EQUAL_UINT32(37500, io.attempts[0]);
  TEST_ASSERT_EQUAL_UINT32(45100, io.attempts[1]);

  worker.runOnce(io);  // Empty FIFO. The receive timeout must deliver the pending event.
  TEST_ASSERT_EQUAL_UINT32(1400, io.wait_ms);
  TEST_ASSERT_EQUAL(3, io.line.size());
  TEST_ASSERT_EQUAL_STRING("motion", io.line[0].c_str());
  TEST_ASSERT_EQUAL_STRING("pseudo_leave", io.line[1].c_str());
  TEST_ASSERT_EQUAL_STRING("motion", io.line[2].c_str());
  TEST_ASSERT_EQUAL_UINT32(47500, io.attempts[2]);
  worker.runOnce(io);
  TEST_ASSERT_EQUAL_UINT32(UINT32_MAX, io.wait_ms);
  TEST_ASSERT_EQUAL(3, io.line.size());
  TEST_ASSERT_EQUAL(3, io.loki.size());
}

void test_newer_stage_supersedes_deferred_leave_even_when_heartbeat_crosses_deadline() {
  NotificationWorker worker(true, 10000, 30000);
  FakeDelivery io;
  io.deliver(worker, Event::PseudoLeave, 10000);
  io.deliver(worker, Event::MotionResumed, 20000);
  io.deliver(worker, Event::PseudoLeave, 30000);
  io.deliver(worker, Event::None, 39000, 1500);
  TEST_ASSERT_EQUAL(2, io.line.size());
  io.deliver(worker, Event::PseudoLeaveContinued, 40500);
  TEST_ASSERT_EQUAL_UINT32(0, io.wait_ms);
  worker.runOnce(io);
  TEST_ASSERT_EQUAL_UINT32(UINT32_MAX, io.wait_ms);
  TEST_ASSERT_EQUAL(3, io.line.size());
  TEST_ASSERT_EQUAL_STRING("pseudo_leave_continued", io.line.back().c_str());
  TEST_ASSERT_EQUAL(5, io.loki.size());
}

void test_transition_queued_while_loki_crosses_deadline_cancels_stale_leave() {
  NotificationWorker worker(true, 10000, 30000);
  FakeDelivery io;
  io.deliver(worker, Event::PseudoLeave, 10000);
  io.deliver(worker, Event::MotionResumed, 20000);
  io.deliver(worker, Event::PseudoLeave, 30000, 11000);
  TEST_ASSERT_EQUAL(2, io.line.size());
  // The new edge was queued at 32 s while Loki kept the worker busy until 41 s.
  io.next = {Event::MotionResumed, 32000, timestamp, true};
  io.queued = true;
  io.loki_delay_ms = 0;
  worker.runOnce(io);
  TEST_ASSERT_EQUAL_UINT32(0, io.wait_ms);
  TEST_ASSERT_EQUAL(4, io.loki.size());
  TEST_ASSERT_EQUAL_UINT32(32000, io.loki.back().uptime_ms);
  TEST_ASSERT_EQUAL(3, io.line.size());
  TEST_ASSERT_EQUAL_STRING("motion", io.line.back().c_str());
  TEST_ASSERT_EQUAL_UINT32(41000, io.attempts.back());
}

void test_heartbeat_preserves_deferred_motion_across_millis_wrap() {
  NotificationWorker worker(true, 10000, 30000);
  FakeDelivery io;
  io.deliver(worker, Event::Motion, UINT32_MAX - 4999);
  io.deliver(worker, Event::PseudoLeave, UINT32_MAX - 1000);
  io.deliver(worker, Event::MotionResumed, 200);
  io.deliver(worker, Event::None, 4999);
  TEST_ASSERT_EQUAL(2, io.line.size());
  worker.runOnce(io);
  TEST_ASSERT_EQUAL_UINT32(1, io.wait_ms);
  TEST_ASSERT_EQUAL_UINT32(5000, io.attempts.back());
  TEST_ASSERT_EQUAL_STRING("motion", io.line.back().c_str());
}

void test_line_only_suppresses_duplicate_at_boot_and_discards_pending_when_offline() {
  NotificationWorker worker(true, 10000, 30000);
  FakeDelivery io;
  timestamp = 0;
  io.deliver(worker, Event::Motion, 0);
  io.deliver(worker, Event::Motion, 1);
  TEST_ASSERT_EQUAL(1, io.suppressed);
  worker.runOnce(io);
  TEST_ASSERT_EQUAL_UINT32(UINT32_MAX, io.wait_ms);
  TEST_ASSERT_EQUAL(1, io.line.size());
  io.deliver(worker, Event::PseudoLeave, 5000);
  io.deliver(worker, Event::MotionResumed, 6000);
  io.connected = false;
  worker.runOnce(io);
  TEST_ASSERT_EQUAL_UINT32(4000, io.wait_ms);
  io.connected = true;
  worker.runOnce(io);
  TEST_ASSERT_EQUAL_UINT32(UINT32_MAX, io.wait_ms);
  TEST_ASSERT_EQUAL(2, io.line.size());
  TEST_ASSERT_TRUE(io.loki.empty());
}

void test_worker_does_not_retry_failed_requests_or_send_when_line_disabled() {
  NotificationWorker worker(true, 10000, 30000);
  FakeDelivery io;
  io.line_ok = false;
  io.deliver(worker, Event::Motion, 30000);
  worker.runOnce(io);
  TEST_ASSERT_EQUAL_UINT32(UINT32_MAX, io.wait_ms);
  NotificationWorker loki_only(false, 10000, 30000);
  io.deliver(loki_only, Event::Motion, 50000);
  io.deliver(loki_only, Event::None, 50001);
  TEST_ASSERT_EQUAL(1, io.line.size());
  TEST_ASSERT_EQUAL(3, io.loki.size());
}

int main() {
  UNITY_BEGIN();
  RUN_TEST(test_line_alone_needs_neither_heartbeat_nor_clock);
  RUN_TEST(test_unsynced_clock_keeps_line_and_defers_first_heartbeat);
  RUN_TEST(test_event_snapshot_precedes_heartbeat_and_survives_queue_delay);
  RUN_TEST(test_heartbeat_never_floods_a_full_queue_even_across_wrap);
  RUN_TEST(test_slow_loki_defers_resumed_motion_until_line_deadline_without_another_edge);
  RUN_TEST(test_newer_stage_supersedes_deferred_leave_even_when_heartbeat_crosses_deadline);
  RUN_TEST(test_transition_queued_while_loki_crosses_deadline_cancels_stale_leave);
  RUN_TEST(test_heartbeat_preserves_deferred_motion_across_millis_wrap);
  RUN_TEST(test_line_only_suppresses_duplicate_at_boot_and_discards_pending_when_offline);
  RUN_TEST(test_worker_does_not_retry_failed_requests_or_send_when_line_disabled);
  return UNITY_END();
}
