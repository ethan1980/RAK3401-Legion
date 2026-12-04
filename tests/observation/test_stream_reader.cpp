// Compile the exact production readStream() definition against a byte transport.
// Verify yield boundaries preserve framing, unread bytes and partial receive state.
#include "LegionApiBudget.h"
#include <cassert>
#include <cstdint>
#include <iostream>
#include <vector>

namespace Time {
uint32_t now = 0;
uint32_t getMillis() { return now; }
}
uint32_t millis() { return Time::getMillis(); }
struct Throttle {
    static bool isWithinTimespanMs(uint32_t stamp, uint32_t interval) { return uint32_t(Time::now - stamp) < interval; }
};
struct ByteStream {
    std::vector<uint8_t> bytes;
    size_t cursor = 0;
    uint32_t msPerByte = 0;
    bool eofOnce = false;
    int available() const { return bytes.size() - cursor; }
    int read() {
        if (eofOnce) { eofOnce = false; return -1; }
        Time::now += msPerByte;
        return cursor < bytes.size() ? bytes[cursor++] : -1;
    }
};
constexpr uint8_t START1 = 0x94, START2 = 0xc3;
constexpr size_t HEADER_LEN = 4, MAX_TO_FROM_RADIO_SIZE = 512;
#define LEGION_API_READ_BUDGET 1
#define LEGION_PROFILE_SCOPE(stage) ((void)0)
class StreamAPI {
  public:
    ByteStream *stream;
    uint8_t rxBuf[MAX_TO_FROM_RADIO_SIZE + HEADER_LEN]{};
    size_t rxPtr = 0;
    uint32_t lastRxMsec = 0;
    std::vector<std::vector<uint8_t>> received;
    explicit StreamAPI(ByteStream &stream) : stream(&stream) {}
    int32_t readStream();
    void handleToRadio(const uint8_t *data, size_t size) { received.emplace_back(data, data + size); }
};
#include "production_reader.inc"

static void frame(ByteStream &stream, const std::vector<uint8_t> &payload)
{
    stream.bytes.insert(stream.bytes.end(), {START1, START2, uint8_t(payload.size() >> 8), uint8_t(payload.size())});
    stream.bytes.insert(stream.bytes.end(), payload.begin(), payload.end());
}

int main()
{
    ByteStream stream;
    StreamAPI api(stream);
    frame(stream, {0, 0x80, START1, 0xff});
    frame(stream, {});
    assert(api.readStream() == 0 && api.received.size() == 1 && stream.available() == 4);
    api.readStream();
    assert(api.received.size() == 2 && api.received[0] == std::vector<uint8_t>({0, 0x80, START1, 0xff}));
    assert(api.received[1].empty() && !stream.available());

    ByteStream partial;
    partial.bytes.assign(1022, 0); // Budget ends after START1/START2 of the real frame.
    frame(partial, {1, 2, 3});
    StreamAPI split(partial);
    split.readStream();
    assert(split.rxPtr == 2 && split.received.empty() && partial.cursor == 1024);
    split.readStream();
    assert(split.rxPtr == 0 && split.received == std::vector<std::vector<uint8_t>>({{1, 2, 3}}));

    ByteStream timed;
    timed.msPerByte = 1;
    frame(timed, {1, 2, 3, 4});
    StreamAPI slow(timed);
    Time::now = UINT32_MAX - 2;
    slow.readStream();
    assert(slow.received.empty() && timed.cursor == 5 && slow.rxPtr == 5);
    slow.readStream();
    assert(slow.received == std::vector<std::vector<uint8_t>>({{1, 2, 3, 4}}));

    ByteStream markers;
    markers.bytes = {START1, START1}; // Recovery from an overlapping start marker.
    frame(markers, {42});
    markers.eofOnce = true;
    StreamAPI recovery(markers);
    recovery.readStream();
    assert(markers.cursor == 0 && recovery.received.empty());
    recovery.readStream();
    assert(recovery.received == std::vector<std::vector<uint8_t>>({{42}}));
    Time::now += 2001;
    assert(recovery.readStream() == 250);
    std::cout << "Production serial reader: framing, byte/time/frame budgets and rollover passed\n";
}
