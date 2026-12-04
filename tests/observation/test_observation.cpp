// Tests LegionObservationPolicy.h's RF frame accounting, bounded WATCH state and
// captured reports. Unknown hops must never become direct links; FIFO copies
// count as physical receptions. Saturation and full-width values guard against
// counter wrap and replies overrunning Legion's 199-byte radio text limit.
#include "LegionObservationPolicy.h"
#include "LegionApiBudget.h"
#include <cassert>
#include <cstring>
#include <limits>
#include <iostream>

using namespace legion;

static void test_rf_categories_and_capture()
{
    RfObservationState state;
    assert(state.advance(1, 0));
    state.observe(10, 10, 0, 0, 0);
    state.observe(10, 10, 1, 0x44, 1);
    state.observe(10, 10, 1, 0x44, 2);
    state.observe(10, 10, 7, 0, 3);
    state.observe(10, 10, -1, 0x55, 4);
    state.observe(10, 10, 8, 0x55, 5);
    assert(state.counters.total == 6);
    assert(state.counters.hops[0] == 1 && state.counters.hops[1] == 2);
    assert(state.counters.hops[7] == 1 && state.counters.hops[8] == 2);
    assert(state.counters.relays[0x44] == 2 && state.counters.relays[0] == 1);
    assert(state.counters.relays[0x55] == 0);
    RelayObservationCapture capture;
    capture.capture(state.counters, 12, 6);
    assert(capture.count == 1 && capture.rows[0].relay == 0x44 && capture.rows[0].count == 2);
    assert(capture.direct == 1 && capture.unknownHops == 2 && capture.unknownRelay == 1);
    state.observe(11, 5, 1, 0x44, 7);
    assert(capture.rows[0].count == 2);
    char out[200];
    assert(capture.format(out, sizeof(out), 0xabcdef01, 1));
    assert(std::strstr(out, "0x44 ? 2"));
    assert(!capture.format(out, sizeof(out), 0xabcdef01, 0));
    assert(!capture.format(out, sizeof(out), 0xabcdef01, 2));
}

static void test_top_relays_ties_other_and_overflow()
{
    RfObservationCounters source;
    for (unsigned i = 1; i <= 20; ++i)
        source.relays[i] = 100;
    RelayObservationCapture capture;
    capture.capture(source, UINT16_MAX, 0);
    assert(capture.count == RELAY_REPORT_MAX && capture.pages() == 8 && capture.other == 400);
    for (unsigned i = 0; i < RELAY_REPORT_MAX; ++i)
        assert(capture.rows[i].relay == i + 1);
    source.relays[255] = 101;
    capture.capture(source, 1, 0);
    assert(capture.rows[0].relay == 255 && capture.other == 500);
    for (auto &value : source.relays)
        value = UINT32_MAX;
    for (auto &value : source.hops)
        value = UINT32_MAX;
    source.total = UINT32_MAX;
    source.saturated = true;
    capture.capture(source, UINT16_MAX, UINT32_MAX);
    assert(capture.saturated && capture.other == UINT32_MAX);
    for (auto &row : capture.rows)
        row.ambiguous = true;
    char out[200];
    for (uint16_t p = 1; p <= capture.pages(); ++p) {
        assert(capture.format(out, sizeof(out), UINT32_MAX - 1, p));
        assert(std::strlen(out) <= 199);
    }
    assert(source.format(out, sizeof(out), UINT32_MAX - 1, UINT32_MAX));
    assert(std::strlen(out) <= 199);
    source.observe(0, 0);
    assert(source.total == UINT32_MAX && source.hops[0] == UINT32_MAX && source.saturated);
}

static void test_watch_lifecycle_context_and_intervals()
{
    RfObservationState state;
    state.advance(1, 0);
    assert(!state.add(0, 0) && !state.add(3, 0) && !state.add(UINT32_MAX, 0));
    assert(state.add(10, 0));
    state.observe(10, 12, -1, 0x22, 0);
    auto *entry = state.find(10);
    assert(entry && entry->heard && entry->packets == 1 && entry->lastSeenSec == 0);
    assert(entry->minInterval == UINT32_MAX && entry->lastHops == -1 && entry->lastRelay == 0);
    assert(state.add(10, 2) && entry->packets == 1);
    state.observe(10, 12, 1, 0x33, 5);
    state.observe(10, 12, 1, 0x33, 5);
    assert(entry->packets == 3 && entry->bytes == 36);
    assert(entry->minInterval == 0 && entry->maxInterval == 5 && entry->lastRelay == 0x33);
    assert(state.add(11, 5) && state.add(12, 5) && state.add(13, 5));
    assert(!state.add(14, 5));
    const auto revision = state.stateRevision();
    assert(!state.advance(1, 9) && state.stateRevision() == revision);
    assert(state.advance(2, 10));
    assert(state.find(10) && state.find(13) && !state.counters.total);
    assert(!entry->heard && !entry->packets && entry->startedSec == 10);
    state.observe(10, 5, 0, 0, 11);
    assert(state.reset(10, 12) && entry->packets == 0 && entry->startedSec == 12);
    assert(state.remove(10) && !state.remove(10));
    assert(state.add(14, 12));
    assert(!state.reset(10, 12));
}

static void test_signal_samples_and_reports()
{
    WatchObservationStats entry;
    entry.node = 10;
    entry.observe(0, 20, -1, 0);
    entry.observe(5, 20, 1, 0x44);
    assert(entry.directSamples == 0 && entry.decoded == 0);
    entry.observeSignal(-100, 0);
    entry.observeSignal(-80, 10);
    assert(entry.directSamples == 2 && entry.meanRssi == -90 && entry.meanSnr == 5);
    assert(entry.minRssi == -100 && entry.maxRssi == -80);
    assert(std::fabs(entry.m2Rssi - 200) < 0.001f && std::fabs(entry.m2Snr - 50) < 0.001f);
    entry.observeSignal(-90, std::numeric_limits<float>::quiet_NaN());
    entry.observeSignal(-201, 0);
    assert(entry.directSamples == 2);
    entry.observeDecoded(0);
    entry.observeDecoded(255);
    assert(entry.decoded == 2 && entry.ports[0] == 1 && entry.ports[7] == 1);
    char out[200];
    for (uint16_t p = 1; p <= WATCH_REPORT_PAGES; ++p) {
        assert(entry.format(out, sizeof(out), 0xabcdef01, 12, p, 10));
        assert(std::strlen(out) <= 199);
    }
    assert(entry.format(out, sizeof(out), 10, 12, 2, 10));
    assert(std::strstr(out, "sd:14.1"));
    assert(!entry.format(out, sizeof(out), 10, 12, 0, 10));
    assert(!entry.format(out, sizeof(out), 10, 12, 5, 10));
    char tiny[12];
    assert(!entry.format(tiny, sizeof(tiny), 10, 12, 1, 10));
    entry.reset(20);
    assert(entry.node == 10 && entry.directSamples == 0 && entry.minRssi == INT16_MAX);
    assert(entry.format(out, sizeof(out), 10, 12, 1, 20) && std::strstr(out, "age:NAs"));
}

static void test_full_width_watch_and_saturation()
{
    WatchObservationStats entry;
    entry.node = UINT32_MAX - 1;
    entry.packets = entry.bytes = entry.directSamples = entry.decoded = UINT32_MAX;
    entry.heard = entry.saturated = true;
    entry.minInterval = entry.maxInterval = UINT32_MAX - 1;
    entry.minRssi = -200;
    entry.maxRssi = 100;
    entry.minSnrQ4 = -512;
    entry.maxSnrQ4 = 508;
    entry.meanRssi = -200;
    entry.meanSnr = -128;
    for (auto &n : entry.hops)
        n = UINT32_MAX;
    for (auto &n : entry.ports)
        n = UINT32_MAX;
    char out[200];
    for (uint16_t p = 1; p <= WATCH_REPORT_PAGES; ++p) {
        assert(entry.format(out, sizeof(out), UINT32_MAX - 1, UINT16_MAX, p, UINT32_MAX));
        assert(std::strlen(out) <= 199);
    }
    entry.observe(1, UINT32_MAX, 0, 0);
    entry.observeDecoded(7);
    entry.observeSignal(-90, 10);
    assert(entry.packets == UINT32_MAX && entry.bytes == UINT32_MAX);
    assert(entry.directSamples == UINT32_MAX && entry.decoded == UINT32_MAX && entry.ports[7] == UINT32_MAX);
}

int main()
{
    char literal[32];
    size_t literalSize = 0;
    assert(observationAppend(literal, sizeof(literal), literalSize, "100% %n literal"));
    assert(std::strcmp(literal, "100% %n literal") == 0);
    ApiReadBudget bytes(UINT32_MAX - 2);
    assert(bytes.allow(0)); // Unsigned elapsed time across the millis wrap.
    for (unsigned i = 0; i < 1024; ++i) {
        assert(bytes.allow(0));
        bytes.readByte();
    }
    assert(!bytes.allow(0));
    ApiReadBudget time(UINT32_MAX - 2);
    assert(time.allow(1) && !time.allow(2));
    ApiReadBudget frame(0);
    frame.completedFrame();
    assert(!frame.allow(0));
    test_rf_categories_and_capture();
    test_top_relays_ties_other_and_overflow();
    test_watch_lifecycle_context_and_intervals();
    test_signal_samples_and_reports();
    test_full_width_watch_and_saturation();
    std::cout << "RF observation policy: all checks passed\n";
}
