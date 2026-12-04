#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <vector>

#define RAK3401_LEGION_TELEMETRY 1
#define RAK3401_LEGION_CONTROL 1
#define RAK3401_LEGION_BOOT 1
#define RAK3401_LEGION_APC 1
#define RAK3401_LEGION_TRAFFIC 1
#define RAK3401_LEGION_COMPONENTS 1
#define MESHTASTIC_EXCLUDE_BEACON 0
#define MESHTASTIC_EXCLUDE_ADMIN 0
#define RAK3401_LEGION_POWER 1
#define RAK3401_LEGION_RECOVERY 1
#define APP_VERSION 2.8.2.Legion0.4.0
#define str(s) #s
#define xstr(s) str(s)
#define optstr(s) xstr(s)
#define ARCH_NRF52 1
#define RAK3401 1
#define RAK13302 1
constexpr uint32_t NODENUM_BROADCAST = UINT32_MAX;
constexpr int meshtastic_MeshPacket_decoded_tag = 1;
constexpr int meshtastic_MeshPacket_encrypted_tag = 2;
constexpr int meshtastic_PortNum_TEXT_MESSAGE_COMPRESSED_APP = 7;
constexpr int meshtastic_PortNum_NODEINFO_APP = 4;
constexpr int meshtastic_PortNum_ADMIN_APP = 6;
constexpr int RX_SRC_RADIO = 0;
using RxSource = int;
constexpr int meshtastic_PortNum_TEXT_MESSAGE_APP = 1;
constexpr int meshtastic_PortNum_TRACEROUTE_APP = 70;
constexpr int meshtastic_PortNum_ROUTING_APP = 5;
constexpr int meshtastic_PortNum_POSITION_APP = 3;
constexpr int meshtastic_PortNum_TELEMETRY_APP = 67;
constexpr int meshtastic_Config_DeviceConfig_Role_CLIENT = 0;
constexpr int meshtastic_MeshPacket_Priority_BACKGROUND = 10;
constexpr int meshtastic_MeshPacket_Priority_DEFAULT = 64;
constexpr int meshtastic_MeshPacket_Priority_HIGH = 100;
constexpr int meshtastic_MeshPacket_TransportMechanism_TRANSPORT_LORA = 1;
constexpr int meshtastic_Channel_Role_DISABLED = 0;
constexpr int meshtastic_Channel_Role_PRIMARY = 1;
constexpr int meshtastic_Channel_Role_SECONDARY = 2;
constexpr int RX_SRC_LOCAL = 2;
constexpr int RX_SRC_USER = 1;
enum meshtastic_Routing_Error {
    meshtastic_Routing_Error_NONE = 0,
    meshtastic_Routing_Error_NO_ROUTE = 1,
    meshtastic_Routing_Error_TIMEOUT = 3,
    meshtastic_Routing_Error_NO_INTERFACE = 4,
    meshtastic_Routing_Error_MAX_RETRANSMIT = 5,
    meshtastic_Routing_Error_NO_RESPONSE = 8,
    meshtastic_Routing_Error_DUTY_CYCLE_LIMIT = 9
};
struct meshtastic_RouteDiscovery {
    size_t route_count = 0;
    uint32_t route[8]{};
    size_t snr_towards_count = 0;
    int8_t snr_towards[8]{};
    size_t route_back_count = 0;
    uint32_t route_back[8]{};
    size_t snr_back_count = 0;
    int8_t snr_back[8]{};
};
struct Payload {
    size_t size = 0;
    uint8_t bytes[240]{};
};
struct meshtastic_Config_LoRaConfig {
    bool use_preset = false, tx_enabled = true, override_duty_cycle = false, sx126x_rx_boosted_gain = false;
    bool serial_hal_only = false;
    int modem_preset = 0, region = 3, fem_lna_mode = 0, tx_power = 27;
    uint16_t bandwidth = 62, channel_num = 0;
    uint32_t spread_factor = 7, coding_rate = 5, hop_limit = 3;
    float frequency_offset = 0, override_frequency = 869.618f;
    size_t ignore_incoming_count = 0;
    uint32_t ignore_incoming[3]{};
};
struct Decoded {
    int portnum = meshtastic_PortNum_TEXT_MESSAGE_APP;
    bool want_response = false;
    uint32_t request_id = 0;
    uint32_t reply_id = 0;
    Payload payload;
};
struct _meshtastic_MeshPacket {
    uint32_t from = 0, to = NODENUM_BROADCAST, id = 0;
    uint8_t channel = 0;
    uint8_t hop_limit = 3;
    int which_payload_variant = meshtastic_MeshPacket_decoded_tag;
    int priority = 0;
    bool want_ack = false, xeddsa_signed = false;
    int transport_mechanism = 0;
    bool has_rx_rssi = false, via_mqtt = false;
    float rx_snr = 0;
    int32_t rx_rssi = -90;
    uint8_t relay_node = 0;
    Payload encrypted;
    Decoded decoded;
};
using meshtastic_MeshPacket = _meshtastic_MeshPacket;
struct meshtastic_User {
    char long_name[40]{};
    bool is_licensed = false;
};
struct ChannelSettings {
    bool has_module_settings = false;
    struct { uint32_t position_precision = 0; } module_settings;
    char name[12]{};
    struct {
        size_t size = 0;
        uint8_t bytes[32]{};
    } psk;
    bool uplink_enabled = false, downlink_enabled = false, use_aead = false;
};
struct FakeChannel {
    int32_t index = 0;
    bool has_settings = false;
    int role = meshtastic_Channel_Role_DISABLED;
    ChannelSettings settings;
};
using meshtastic_Channel = FakeChannel;
#define meshtastic_Channel_init_zero {}
class FakeChannels
{
  public:
    std::array<FakeChannel, 8> entries{};
    std::array<bool, 8> publicKeys{}, aead{};
    uint8_t getNumChannels() const { return entries.size(); }
    uint8_t getPrimaryIndex() const { return 0; }
    FakeChannel &getByIndex(size_t index) { return entries.at(index); }
    bool usesPublicKey(size_t index) const { return publicKeys.at(index); }
    bool isAEADEnabled(size_t index) const { return aead.at(index); }
    const char *getName(size_t index) const { return entries.at(index).settings.name; }
    void setChannel(const FakeChannel &channel) { entries.at(channel.index) = channel; }
    void onConfigChanged() {}
};
extern FakeChannels channels;
struct Owner {
    char short_name[5] = "PSVR";
    bool is_licensed = false;
    struct {
        size_t size = 32;
    } public_key;
};
extern Owner owner;
extern uint32_t ownNode;
extern bool allocationFails;
inline bool isBroadcast(uint32_t to)
{
    return to == NODENUM_BROADCAST;
}
inline uint32_t getFrom(const meshtastic_MeshPacket *p)
{
    return p->from ? p->from : ownNode;
}
inline long random(long low, long)
{
    return low;
}

inline bool isFromUs(const meshtastic_MeshPacket *p) { return getFrom(p) == ownNode; }
inline bool isToUs(const meshtastic_MeshPacket *p) { return p->to == ownNode; }

struct FakeLocalPosition { int32_t latitude_i = 0, longitude_i = 0; };
inline FakeLocalPosition localPosition;
inline struct FakeModuleConfig {
    struct { bool enabled = false, map_reporting_enabled = false; } mqtt;
} moduleConfig;
