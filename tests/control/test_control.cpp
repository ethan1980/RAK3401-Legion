// Compile the actual LegionControlModule.cpp, LegionControlPolicy.h and LegionIgnore.cpp.
// Commands must select the correct executor, originate one message only after channel revalidation,
// retain coherent paginated reports, and never claim durable ignore changes after a deferred save.
// These tests guard queue-vs-delivery confusion, command recursion, stale-hop SNR and legacy blocks.
// Trace requests must correlate by packet, target and channel, preserve both route directions,
// remain asynchronous, respect the 90s deadline across rollover, and stop exposing results after key changes.
// SDK, radio, NodeDB storage and scheduler boundaries are simulated; hardware RF delivery is not tested.
#include "MeshService.h"
#include "NodeDB.h"
#include "PowerStatus.h"
#include "RadioLibInterface.h"
#include "SafeFile.h"
#include "UptimeClock.h"
#include "mesh/Router.h"
#include "mesh/LegionRecovery.h"
#include "modules/MeshBeaconModule.h"
#include "modules/LegionSecretText.h"
#include "platform/nrf52/LegionComponents.h"
#include "platform/nrf52/LegionBoot.h"
#include "modules/AdminModule.h"
#include "modules/LegionControlModule.h"
#include "modules/LegionAutoArm.h"
#include "modules/LegionScramble.h"
#include "xmodem.h"
#include <cassert>
#include <iostream>
#include <set>
#include <string>

FakeChannels channels;
Owner owner;
Config config;
uint32_t ownNode = 0xabcdef01, rebootAtMsec = 0, shutdownAtMsec = 0, radioGeneration = 0;
bool allocationFails = false, supplyReady = true, flashSafe = true, recoveryBlocked = false;
unsigned bootReports = 0;
LegionBootSnapshot bootSnapshot;
LegionBootSnapshot legionBootSnapshot() { return bootSnapshot; }
bool legionSystemFormat(char *out, size_t size, uint32_t node)
{
    return std::snprintf(out, size, "!%08lx SYS test", (unsigned long)node) > 0;
}
PowerStatus batteryStatus;
PowerStatus *powerStatus = &batteryStatus;
uint16_t batteryMv = 4010;
uint16_t legionPowerBatteryMv() { return batteryMv; }
bool legionBootFormat(char *output, size_t size, uint32_t node)
{
    ++bootReports;
    return std::snprintf(output, size, "!%08lx BOOT reset:watchdog(00000002) prev:unknown", (unsigned long)node) > 0;
}
NodeDB database;
NodeDB *nodeDB = &database;
MeshService meshService;
MeshService *service = &meshService;
Router testRouter;
Router *router = &testRouter;
XModem xModem;
AdminModule admin;
AdminModule *adminModule = &admin;
bool legionPowerTxReady()
{
    return supplyReady;
}
bool legionBatterySafeForFlash()
{
    return flashSafe;
}

class TestModule : public LegionControlModule
{
  public:
    using LegionControlModule::handleReceived;
    using LegionControlModule::runOnce;
    bool localLoopback() const { return loopbackOk; }
};

void channel(unsigned index, const char *name)
{
    auto &ch = channels.entries[index];
    ch.index = index;
    ch.has_settings = true;
    ch.role = index ? meshtastic_Channel_Role_SECONDARY : meshtastic_Channel_Role_PRIMARY;
    std::strcpy(ch.settings.name, name);
    ch.settings.psk.size = 32;
    std::memset(ch.settings.psk.bytes, 0x42, 32);
}
void reset()
{
    autoArmFile.clear();
    autoArmSaveFails = false;
    localPosition = {};
    moduleConfig = {};
    batteryStatus = {};
    batteryMv = 4010;
    bootSnapshot = {};
    legionApcDisarm();
    channels = {};
    owner = {};
    config = {};
    database = {};
    meshService = {};
    testRouter = {};
    admin = {};
    xModem = {};
    Time::now = rebootAtMsec = shutdownAtMsec = 0;
    ++radioGeneration;
    allocationFails = recoveryBlocked = false;
    supplyReady = flashSafe = true;
    bootReports = 0;
    componentsReports = channelSaveCalls = backupStatusReads = 0;
    channelSaveResult = LegionChannelSave::Saved;
    simulatedBackupStatus = {};
    persistedChannel = {};
    Time::monotonic = 0;
    MeshBeaconModule::channelEditAllowed = true;
    MeshBeaconModule::changes = 0;
    channel(2, "LegionRF");
    channel(0, "SFNarrow");
    legionTrafficSetGuard(legion::GuardMode::Off);
    legionTrafficSetGuard(legion::GuardMode::Observe);
    legionTrafficRfResetFault();
}
meshtastic_MeshPacket packet(const std::string &text, uint32_t id = 1, uint32_t from = 0x12345678)
{
    meshtastic_MeshPacket result;
    result.from = from;
    result.id = id;
    result.channel = 2;
    assert(text.size() <= sizeof(result.decoded.payload.bytes));
    result.decoded.payload.size = text.size();
    std::memcpy(result.decoded.payload.bytes, text.data(), text.size());
    return result;
}
std::string text(size_t index)
{
    const auto &p = meshService.sent.at(index).packet.decoded.payload;
    return {reinterpret_cast<const char *>(p.bytes), p.size};
}
std::string last()
{
    return text(meshService.sent.size() - 1);
}
void deliver(TestModule &module, const std::string &text, uint32_t id = 1, uint32_t from = 0x12345678)
{
    module.handleReceived(packet(text, id, from));
    Time::now += 10000;
    module.runOnce();
}
void next()
{
    Time::now += 5000;
}

void test_parser_targets_and_utf8()
{
    auto parse = [](const std::string &s) {
        return legion::parseControl(reinterpret_cast<const uint8_t *>(s.data()), s.size(), ownNode);
    };
    for (const auto &s : {"/msg", "/msg !bad hi text", "/msg !00000001 SFNarrow hi", "/reboot !12345678", "/zerohop"})
        assert(parse(s).command == legion::ControlCommand::None);
    for (const auto &s : {"/msg !abcdef01", "/msg !abcdef01 SFNarrow", "/reboot !abcdef01 extra", "/zerohop !abcdef01 0",
                          "/zerohop !abcdef01 -1", "/ignore !abcdef01 !bad", "/ignorelist !abcdef01 0", "/ignorelist !abcdef01 x"})
        assert(!parse(s).valid && parse(s).command != legion::ControlCommand::None);
    const auto quoted = parse(" /msg !ABCDEF01 \"My channel\" hola 🌍\n");
    assert(quoted.valid && !std::strcmp(quoted.channel, "My channel") && !std::strcmp(quoted.text, "hola 🌍\n"));
    assert(!parse(std::string("/msg !abcdef01 SFNarrow ") + std::string(200, 'x')).valid);
    assert(parse(std::string("/msg !abcdef01 S ") + std::string(199, 'x')).valid);
    assert(!parse(std::string("/msg !abcdef01 S a") + std::string(1, '\0') + "b").valid);
    assert(!parse("/msg !abcdef01 S \xc0\x80").valid);
    assert(!parse("/msg !abcdef01 S \xed\xa0\x80").valid);
    assert(parse("/ignore !12345678").command == legion::ControlCommand::None);
    const auto individual = parse("/ignore !abcdef01 !12345678");
    assert(individual.valid && individual.node == ownNode && individual.target == 0x12345678);
    assert(parse("/ignorelist !abcdef01 2").page == 2);
}

void test_message_queue_channel_and_duplicates()
{
    reset();
    TestModule module;
    assert(!module.localLoopback());
    deliver(module, "/msg !abcdef01 sfnarrow Hola mundo");
    assert(meshService.sent.size() == 2 && text(0) == "Hola mundo");
    assert(meshService.sent[0].packet.channel == 0 && meshService.sent[1].packet.channel == 2);
    assert(last() == "!abcdef01: Message queued to SFNarrow");
    for (const auto &sent : meshService.sent) {
        assert(sent.source == RX_SRC_LOCAL && sent.toPhone && !sent.packet.want_ack && !sent.packet.decoded.want_response);
    }
    next();
    deliver(module, "/msg !abcdef01 sfnarrow Hola mundo");
    assert(meshService.sent.size() == 2);
    next();
    deliver(module, "/msg !abcdef01 missing text", 2);
    assert(last().find("not found") != std::string::npos && meshService.sent.size() == 3);
    channel(1, "SFNarrow");
    next();
    deliver(module, "/msg !abcdef01 SFNarrow ambiguous", 3);
    assert(last().find("Ambiguous") != std::string::npos);
    channels.entries[1].role = meshtastic_Channel_Role_DISABLED;
    meshService.result = 1;
    next();
    deliver(module, "/msg !abcdef01 SFNarrow rejected", 4);
    assert(last().find("queue rejected") != std::string::npos);
    for (size_t i = 2; i < meshService.sent.size(); ++i)
        assert(text(i).find("Message queued") == std::string::npos);
}

// Only the requested packet uses 30 dBm and seven hops. Completion produces one
// LegionRF reply, including when the node normally transmits at EU_868 power.
void test_drakarys_command_and_rf_isolation()
{
    reset();
    TestModule module;
    const std::string cry = "Dracarys! Pōntes valar! - Dracarys!, flame them all!";
    const auto parse = [](const std::string &text) {
        return legion::parseControl(reinterpret_cast<const uint8_t *>(text.data()), text.size(), ownNode);
    };
    assert(parse("/dracarys !abcdef01 SFNarrow one").valid);
    assert(parse("/drakarys !abcdef01 SFNarrow one").command == legion::ControlCommand::None);
    const std::string namedCommand = "/dracarys PSVR SFNarrow one";
    assert(legion::parseControl(reinterpret_cast<const uint8_t *>(namedCommand.data()), namedCommand.size(), ownNode, owner.short_name).valid);
    assert(parse("/drakaris !abcdef01 SFNarrow one").command == legion::ControlCommand::None);
    assert(!parse("/dracarys !abcdef01 SFNarrow").valid);
    config.lora.tx_power = 27;
    std::vector<int> targets;
    meshService.onSend = [&](const meshtastic_MeshPacket &p) {
        legionTrafficTagOutgoing(&p);
        assert(legionTrafficAllowQueued(&p));
        targets.push_back(legionTrafficTxPower(&p, 27));
        assert(legionTrafficTxPlanCurrent(&p, 27));
        legionTrafficTxStarted(&p);
        legionTrafficTxEnded(&p, false);
        legionTrafficTxEnded(&p, true);
        legionTrafficForget(&p);
    };
    deliver(module, "/dracarys !abcdef01 SFNarrow one", 2);
    assert(meshService.sent.size() == 1 && text(0) == "one");
    assert(meshService.sent[0].packet.hop_limit == HOP_MAX);
    next();
    module.runOnce();
    assert(meshService.sent.size() == 2 && last().find(cry) != std::string::npos);
    assert(meshService.sent[1].packet.channel == 2 && meshService.sent[1].packet.hop_limit == 3);
    assert((targets == std::vector<int>{30, 27}));
    next();
    module.runOnce();
    assert(meshService.sent.size() == 2);
    deliver(module, "/dracarys !abcdef01 SFNarrow one", 2);
    assert(meshService.sent.size() == 2);
    next();
    deliver(module, "/msg !abcdef01 SFNarrow two", 3);
    assert((targets == std::vector<int>{30, 27, 27, 27}) && meshService.sent[2].packet.hop_limit == 3);
    assert(config.lora.tx_power == 27 && config.lora.hop_limit == 3);

    auto marked = packet("one", 501, ownNode);
    auto ordinary = packet("two", 502, ownNode);
    assert(legionTrafficMarkDrakarys(&marked));
    legionTrafficTagOutgoing(&marked);
    legionTrafficTagOutgoing(&ordinary);
    assert(legionTrafficIsDrakarys(&marked) && !legionTrafficIsDrakarys(&ordinary));
    assert(legionTrafficTxPower(&marked, 27) == 30);
    assert(!legionTrafficTxPlanCurrent(&ordinary, 27));
    legionTrafficForget(&marked, 500);
    assert(legionTrafficTxPower(&marked, 27) == 30);
    ++radioGeneration;
    assert(!legionTrafficAllowQueued(&marked));
    legionTrafficForget(&marked);
    ++marked.id;
    assert(legionTrafficTxPower(&marked, 27) == 27);
    assert(legionTrafficMarkDrakarys(&marked));
    assert(legionTrafficTxPower(&marked, 27) == 30);
    legionTrafficPowerProgrammed(0, false);
    legionTrafficPowerFallback(&marked, 27);
    assert(!legionTrafficAllowQueued(&marked) && !legionTrafficTxPlanCurrent(&marked, 27));
    legionTrafficTxEnded(&marked, false);
    next();
    module.runOnce();
    assert(meshService.sent.size() == 4);
    assert(legionTrafficTxPower(&ordinary, 27) == 27);
    legionTrafficForget(&marked);
    legionTrafficForget(&ordinary);
}

void test_072_aliases_queries_and_peer_revalidation()
{
    reset();
    TestModule module;
    const auto parse = [](const std::string &text) {
        return legion::parseControl(reinterpret_cast<const uint8_t *>(text.data()), text.size(), ownNode, "PSVR");
    };
    for (const auto &command : {"/daily", "/position", "/listchannels", "/components", "/boot", "/reboot", "/arm", "/disarm", "/scramble"}) {
        if (std::string(command) == "/scramble")
            continue;
        assert(parse(std::string(command) + " psvr").valid);
        assert(parse(std::string(command) + " OTHER").command == legion::ControlCommand::None);
    }
    assert(parse("/arm permanent PSVR").permanent);
    assert(parse("/guard clear PSVR NEXU").valid);
    assert(parse("/trace PSVR NEXU").valid);
    const std::string telemetry = "/telemetry psvr";
    bool targeted = false;
    assert(legion::parseTelemetryCommand(reinterpret_cast<const uint8_t *>(telemetry.data()), telemetry.size(), ownNode, targeted, "PSVR") && targeted);
    const std::string backup = "/backup status PSVR";
    assert(legionParseBackup(reinterpret_cast<const uint8_t *>(backup.data()), backup.size(), ownNode, "PSVR") == LegionBackupCommand::Status);
    const std::string createBackup = "/backup psvr";
    assert(legionParseBackup(reinterpret_cast<const uint8_t *>(createBackup.data()), createBackup.size(), ownNode, "PSVR") == LegionBackupCommand::Create);
    const std::string scramble = "/scramble psvr";
    assert(legion::isScrambleCommand(reinterpret_cast<const uint8_t *>(scramble.data()), scramble.size(), ownNode, "PSVR"));

    channel(1, "Iberia");
    channel(4, "Madrid");
    deliver(module, "/listchannels psvr");
    assert(last() == "!abcdef01: 1:SFNarrow, 2:Iberia, 3:LegionRF, 5:Madrid");
    next();
    config.position.fixed_position = true;
    localPosition.latitude_i = 404167750;
    localPosition.longitude_i = -37037900;
    channels.entries[0].settings.module_settings.position_precision = 13;
    deliver(module, "/position PSVR", 2);
    assert(last().find("POSITION FIXED valid:1") != std::string::npos);
    assert(last().find("lat:40.4167750 lon:-3.7037900") != std::string::npos);
    assert(last().find("LoRa_cfg:ON ch:1 p:13bits") != std::string::npos);
    assert(last().find("MQTT_cfg:OFF") != std::string::npos && last().size() <= 199);
    next();
    deliver(module, "/daily PSVR", 3);
    assert(last().find("first 24-hour period") != std::string::npos);
    Time::monotonic = legion::DailySchedule::DAY_MS + 1000;
    next();
    deliver(module, "/daily PSVR", 4);
    assert(last().find("DAILY age:") != std::string::npos && last().find("MeshHealth ") != std::string::npos);

    meshtastic_NodeInfoLite peer{};
    peer.num = 0x12345678;
    std::strcpy(peer.short_name, "NEXU");
    database.nodes.push_back(peer);
    next();
    deliver(module, "/ignore PSVR nexu", 5);
    assert(database.nodes[0].bitfield & NODEINFO_BITFIELD_IS_IGNORED_MASK);
    peer.num = 0x12345679;
    database.nodes.push_back(peer);
    next();
    deliver(module, "/unignore PSVR NEXU", 6);
    assert(last().find("Ambiguous node short name") != std::string::npos);
    assert(database.nodes[0].bitfield & NODEINFO_BITFIELD_IS_IGNORED_MASK);
    database.nodes.pop_back();
    next();
    module.handleReceived(packet("/unignore PSVR NEXU", 7));
    std::strcpy(database.nodes[0].short_name, "NEW");
    Time::now += 10000;
    module.runOnce();
    assert(last().find("short name changed") != std::string::npos);
    next();
    deliver(module, "/unignore PSVR !12345678", 8);
    assert(!(database.nodes[0].bitfield & NODEINFO_BITFIELD_IS_IGNORED_MASK));
}

void test_074_preferences_across_filesystem_repair()
{
    reset();
    nameRuleFile.clear();
    assert(legionResaveNameIgnores() && nameRuleFile.empty());
    assert(legionReadAutoArmLocked() == LegionAutoArmState::Missing);
    {
        TestModule module;
        deliver(module, "/arm PSVR");
        assert(legionReadAutoArmLocked() != LegionAutoArmState::On);
    }

    assert(legionSetNameIgnored("Repair test", true) == LegionIgnoreResult::Saved);
    assert(legionWriteAutoArm(true));
    const auto savedNames = nameRuleFile;
    const auto savedArm = autoArmFile;
    assert(legionReadAutoArmLocked() == LegionAutoArmState::On);

    // Simulate the format between capture under spiLock and the subsequent SafeFile writes.
    nameRuleFile.clear();
    autoArmFile.clear();
    flashSafe = false;
    assert(!legionResaveNameIgnores() && !legionWriteAutoArm(true));
    assert(nameRuleFile.empty() && autoArmFile.empty());
    flashSafe = true;
    nameRuleSaveFails = true;
    assert(!legionResaveNameIgnores() && nameRuleFile.empty());
    nameRuleSaveFails = false;
    assert(legionResaveNameIgnores() && nameRuleFile == savedNames);
    assert(legionWriteAutoArm(true) && autoArmFile == savedArm);
    autoArmFile[0] ^= 1;
    assert(legionReadAutoArmLocked() == LegionAutoArmState::Invalid);
    assert(legionSetNameIgnored("Repair test", false) == LegionIgnoreResult::Saved);
    nameRuleFile.clear();
    reset();
}

void test_072_permanent_arm_restart_and_save_failures()
{
    reset();
    {
        TestModule module;
        deliver(module, "/arm permanent PSVR");
        assert(last().find("AUTOARM saved") != std::string::npos);
        assert(legionReadAutoArm() == LegionAutoArmState::On);
        assert(legionApcControlSnapshot().mode == legion::ApcMode::On);
        assert(legionTrafficGuardStatus().mode == legion::GuardMode::On);
    }
    const auto stored = autoArmFile;
    reset();
    autoArmFile = stored;
    {
        TestModule module;
        module.runOnce();
        assert(legionApcControlSnapshot().mode == legion::ApcMode::On);
        assert(legionTrafficGuardStatus().mode == legion::GuardMode::On);
        next();
        deliver(module, "/disarm PSVR", 2);
        assert(legionReadAutoArm() == LegionAutoArmState::Off);
        assert(legionApcControlSnapshot().mode == legion::ApcMode::Off);
        autoArmSaveFails = true;
        next();
        deliver(module, "/arm permanent PSVR", 3);
        assert(last().find("save failed") != std::string::npos);
        assert(legionReadAutoArm() == LegionAutoArmState::Off);
        assert(legionApcControlSnapshot().mode == legion::ApcMode::Off);
        autoArmSaveFails = false;
        next();
        deliver(module, "/arm permanent PSVR", 4);
        next();
        deliver(module, "/arm PSVR", 5);
        assert(legionReadAutoArm() == LegionAutoArmState::Off);
        assert(legionApcControlSnapshot().mode == legion::ApcMode::On);
    }
    // A manual OFF while startup restoration is delayed must remain OFF even
    // when the blocking transfer ends. The next-boot preference stays saved.
    reset();
    autoArmFile = stored;
    {
        TestModule delayed;
        xModem.busy = true;
        delayed.runOnce();
        assert(legionApcControlSnapshot().mode == legion::ApcMode::Off);
        deliver(delayed, "/apc off PSVR");
        assert(last().find("APC OFF") != std::string::npos);
        xModem.busy = false;
        delayed.runOnce();
        assert(legionApcControlSnapshot().mode == legion::ApcMode::Off);
        assert(legionTrafficGuardStatus().mode == legion::GuardMode::Observe);
        assert(legionReadAutoArm() == LegionAutoArmState::On);
    }
    reset();
    autoArmFile = stored;
    autoArmFile[0] ^= 1;
    TestModule module;
    module.runOnce();
    assert(legionApcControlSnapshot().mode == legion::ApcMode::Off);
    assert(legionReadAutoArm() == LegionAutoArmState::Invalid);
}

void test_changed_keys_and_pending_destination()
{
    for (int change = 0; change < 5; ++change) {
        reset();
        TestModule module;
        module.handleReceived(packet("/msg !abcdef01 SFNarrow once"));
        if (change == 0)
            channels.entries[2].settings.psk.bytes[0]++;
        if (change == 1)
            channels.entries[0].settings.psk.bytes[0]++;
        if (change == 2)
            channels.entries[0].role = meshtastic_Channel_Role_DISABLED;
        if (change == 3)
            owner.is_licensed = true;
        if (change == 4)
            channels.aead[2] = true;
        Time::now = 1000;
        module.runOnce();
        for (size_t i = 0; i < meshService.sent.size(); ++i)
            assert(text(i) != "once" && text(i).find("Message queued") == std::string::npos);
    }
}

void test_control_authorization_and_power()
{
    for (int invalid = 0; invalid < 10; ++invalid) {
        reset();
        TestModule module;
        auto p = packet("/reboot !abcdef01");
        if (invalid == 0)
            p.channel = 0;
        if (invalid == 1)
            channels.entries[2].settings.psk.size = 1;
        if (invalid == 2)
            channels.entries[2].settings.psk.bytes[0] = 0, std::memset(channels.entries[2].settings.psk.bytes, 0, 32);
        if (invalid == 3)
            channels.publicKeys[2] = true;
        if (invalid == 4)
            channel(3, "LegionRF");
        if (invalid == 5)
            p.to = ownNode;
        if (invalid == 6)
            owner.is_licensed = true;
        if (invalid == 7)
            supplyReady = false;
        if (invalid == 8)
            p.decoded.portnum = 99;
        if (invalid == 9)
            p.decoded.payload.size = 999;
        module.handleReceived(p);
        Time::now = 10000;
        module.runOnce();
        assert(!rebootAtMsec && meshService.sent.empty());
    }
    reset();
    TestModule module;
    admin.editing = true;
    deliver(module, "/reboot !abcdef01");
    assert(!rebootAtMsec && last().find("Busy") != std::string::npos);
    reset();
    TestModule noMemory;
    allocationFails = true;
    deliver(noMemory, "/msg !abcdef01 SFNarrow text");
    assert(meshService.sent.empty());
}

void test_reboot_deadline_rollover_and_failure()
{
    reset();
    TestModule module;
    Time::now = UINT32_MAX - 10000;
    const auto accepted = Time::now;
    deliver(module, "/reboot !abcdef01");
    assert(rebootAtMsec == accepted + 20000 && last().find("20s") != std::string::npos);
    const auto deadline = rebootAtMsec;
    next();
    deliver(module, "/reboot !abcdef01", 2);
    assert(rebootAtMsec == deadline && last().find("already scheduled") != std::string::npos);
    reset();
    TestModule failedReply;
    allocationFails = true;
    deliver(failedReply, "/reboot !abcdef01");
    assert(rebootAtMsec == 20000 && meshService.sent.empty());
    reset();
    TestModule earlier;
    rebootAtMsec = 15000;
    deliver(earlier, "/reboot !abcdef01");
    assert(rebootAtMsec == 15000);
}

void addDirect(TestModule &module, uint32_t id, float snr, int8_t hops = 0, bool rf = true, bool rssi = true, bool mqtt = false)
{
    auto node = database.getOrCreateMeshNode(id);
    std::strcpy(node->short_name, "TEST");
    node->snr = snr;
    node->hops_away = hops < 0 ? 0 : hops;
    node->mqtt = mqtt;
    auto p = packet("");
    p.from = id;
    p.transport_mechanism = rf ? 1 : 0;
    p.has_rx_rssi = rssi;
    p.via_mqtt = mqtt;
    p.rx_snr = snr;
    module.observeLink(p, hops);
}

void test_zerohop_provenance_and_zero_snr()
{
    reset();
    TestModule module;
    addDirect(module, 0x11111111, 0);
    addDirect(module, 0x22222222, -3.25);
    addDirect(module, 0x33333333, 5, 1);
    addDirect(module, 0x44444444, 4, -1);
    addDirect(module, 0x55555555, 3, 0, false);
    addDirect(module, 0x66666666, 2, 0, true, false);
    addDirect(module, 0x77777777, 2, 0, true, true, true);
    addDirect(module, 0x88888888, 1);
    database.getMeshNode(0x88888888)->snrPresent = false;
    addDirect(module, 0x99999999, 1);
    database.getMeshNode(0x99999999)->slot = 2;
    addDirect(module, 0xaaaaaaaa, 1);
    addDirect(module, 0xaaaaaaaa, 2, 1);
    deliver(module, "/zerohop !abcdef01");
    assert(last().find("n:2 SNR") != std::string::npos && last().find("+0.00dB") != std::string::npos &&
           last().find("-3.25dB") != std::string::npos);
    assert(last().find("33333333") == std::string::npos && last().find("aaaaaaaa") == std::string::npos);
    next();
    ++radioGeneration;
    deliver(module, "/zerohop !abcdef01", 2);
    assert(last().find("No direct RF nodes this boot") != std::string::npos);
}

void test_snapshot_pages_owner_expiry_and_utf8()
{
    reset();
    TestModule module;
    for (unsigned i = 0; i < 20; ++i) {
        addDirect(module, 0x10000000 + i, i / 2.0f);
        std::strcpy(database.nodes.back().short_name, "🚀");
    }
    deliver(module, "/zerohop !abcdef01");
    const auto page1 = last();
    assert(page1.size() <= 199 && page1.find("Next:") != std::string::npos && page1.find("n:20") != std::string::npos);
    next();
    addDirect(module, 0x99999999, 50);
    deliver(module, "/zerohop !abcdef01", 2);
    assert(last() == page1);
    next();
    deliver(module, "/zerohop !abcdef01 2", 3, 0x87654321);
    assert(last().find("busy") != std::string::npos);
    next();
    deliver(module, "/zerohop !abcdef01 2", 4);
    const auto page2 = last();
    assert(page2 != page1 && page2.find("99999999") == std::string::npos);
    next();
    deliver(module, "/zerohop !abcdef01 2", 5);
    assert(last() == page2);
    Time::now += legion::CONTROL_SNAPSHOT_MS;
    deliver(module, "/zerohop !abcdef01 2", 6);
    assert(last().find("Snapshot expired") != std::string::npos);
    next();
    deliver(module, "/zerohop !abcdef01", 7);
    assert(last().find("n:21") != std::string::npos);
    next();
    channels.entries[2].settings.psk.bytes[0]++;
    deliver(module, "/zerohop !abcdef01 2", 8);
    assert(last().find("Snapshot expired") != std::string::npos);
}

void test_directory_capacity_and_all_pages()
{
    for (bool snr : {false, true}) {
        legion::ControlDirectory directory;
        directory.clear(snr, 65535);
        for (unsigned i = 0; i < 140; ++i)
            directory.add(0x10000000 + i, "🌍", -128 + i);
        directory.finish();
        std::set<std::string> ids;
        for (uint16_t page = 1; page < 129; ++page) {
            char output[200];
            if (!directory.format(output, sizeof(output), ownNode, page))
                break;
            const std::string body(output);
            assert(body.size() <= 199 && body.find("partial") != std::string::npos);
            assert(legion::validUtf8(reinterpret_cast<const uint8_t *>(output), body.size()));
            for (unsigned i = 0; i < 128; ++i) {
                char id[10];
                std::snprintf(id, sizeof(id), "!%08x", 0x10000000 + i);
                if (body.find(id) != std::string::npos)
                    assert(ids.insert(id).second);
            }
        }
        assert(ids.size() == 128);
    }
}

void test_ignore_union_persistence_and_idempotency()
{
    reset();
    assert(database.legionSetIgnored(0x11111111, true) == LegionIgnoreResult::Saved);
    assert(nodeInfoLiteIsIgnored(database.getMeshNode(0x11111111)) && database.saveCalls == 1 && database.erased == 1);
    database.nodes = database.savedNodes;
    assert(database.legionSetIgnored(0x11111111, true) == LegionIgnoreResult::Unchanged && database.saveCalls == 1);
    config.lora.ignore_incoming_count = 3;
    config.lora.ignore_incoming[0] = 0x11111111;
    config.lora.ignore_incoming[1] = 0x22222222;
    config.lora.ignore_incoming[2] = 0x11111111;
    assert(database.legionSetIgnored(0x11111111, false) == LegionIgnoreResult::Saved);
    assert(database.lastSavedSegments == (SEGMENT_CONFIG | SEGMENT_NODEDATABASE));
    assert(!nodeInfoLiteIsIgnored(database.getMeshNode(0x11111111)) && config.lora.ignore_incoming_count == 1 &&
           config.lora.ignore_incoming[0] == 0x22222222);
    assert(database.savedConfig.lora.ignore_incoming_count == 1);
    const auto saves = database.saveCalls;
    assert(database.legionSetIgnored(0x11111111, false) == LegionIgnoreResult::Unchanged && database.saveCalls == saves);
    for (auto id : {0u, 1u, 2u, 3u, UINT32_MAX, ownNode})
        assert(database.legionSetIgnored(id, true) == LegionIgnoreResult::Invalid);
}

void test_ignore_deferred_failure_capacity_and_individual_scope()
{
    reset();
    database.saveSucceeds = false;
    assert(database.legionSetIgnored(0x11111111, true) == LegionIgnoreResult::Pending && database.legionIgnoreSavePending());
    const auto saves = database.saveCalls;
    assert(!database.legionFlushIgnoreChanges() && database.saveCalls == saves);
    Time::now = 60000;
    database.saveSucceeds = true;
    assert(database.legionFlushIgnoreChanges() && !database.legionIgnoreSavePending());
    reset();
    xModem.busy = true;
    assert(database.legionSetIgnored(0x11111111, true) == LegionIgnoreResult::Pending && database.saveCalls == 0);
    xModem.busy = false;
    assert(database.legionFlushIgnoreChanges());
    reset();
    owner.public_key.size = 0;
    assert(database.legionSetIgnored(0x11111111, true) == LegionIgnoreResult::Pending && database.saveCalls == 0);
    reset();
    database.deferSave = true;
    assert(database.legionSetIgnored(0x11111111, true) == LegionIgnoreResult::Pending && database.legionIgnoreSavePending());
    reset();
    flashSafe = false;
    assert(database.legionSetIgnored(0x11111111, true) == LegionIgnoreResult::Unavailable && database.nodes.empty());
    reset();
    for (unsigned i = 0; i < 118; ++i) {
        auto node = database.getOrCreateMeshNode(i + 100);
        node->bitfield = 16;
    }
    assert(database.legionSetIgnored(0x11111111, true) == LegionIgnoreResult::Capacity && database.nodes.size() == 118);
    for (auto local : {0xabcdef01u, 0xabcdef02u, 0xabcdef03u}) {
        reset();
        ownNode = local;
        TestModule module;
        deliver(module, "/ignore !11111111");
        assert(meshService.sent.empty() && database.saveCalls == 0);
        deliver(module, "/ignore !abcdef01 !11111111", 20);
        if (local != 0xabcdef01) {
            assert(meshService.sent.empty() && database.saveCalls == 0);
            continue;
        }
        assert(last().find("Ignored !11111111") != std::string::npos);
        next();
        deliver(module, "/ignorelist !abcdef01", 2);
        assert(last().find("n:1") != std::string::npos && last().find("!11111111") != std::string::npos);
        next();
        deliver(module, "/unignore !abcdef01 !11111111", 3);
        assert(last().find("Unignored") != std::string::npos);
        next();
        deliver(module, "/ignorelist !abcdef01", 4);
        assert(last().find("No ignored nodes") != std::string::npos);
    }
    ownNode = 0xabcdef01;
}

void test_gate_rollover_and_bounded_fuzz()
{
    legion::ControlGate gate;
    const uint32_t now = UINT32_MAX - 200;
    assert(gate.reserve(1, 1, now, 250) && !gate.ready(now + 249) && gate.ready(now + 250));
    gate.finish(now + 250);
    assert(!gate.reserve(1, 1, now + 10000, 250));
    assert(gate.reserve(1, 2, now + 10000, 250));
    uint32_t random = 17;
    uint8_t bytes[234];
    for (size_t trial = 0; trial < 10000; ++trial) {
        const size_t size = trial % sizeof(bytes);
        for (size_t i = 0; i < size; ++i) {
            random = random * 1664525 + 1013904223;
            bytes[i] = random >> 24;
        }
        legion::parseControl(bytes, size, ownNode);
        legion::validUtf8(bytes, size);
    }
}

meshtastic_MeshPacket traceReply(size_t index = 0)
{
    const auto &request = meshService.sent.at(index).packet;
    meshtastic_MeshPacket reply;
    reply.from = request.to;
    reply.to = ownNode;
    reply.channel = request.channel;
    reply.decoded.portnum = meshtastic_PortNum_TRACEROUTE_APP;
    reply.decoded.request_id = request.id;
    return reply;
}

meshtastic_RouteDiscovery exampleRoute()
{
    meshtastic_RouteDiscovery route;
    route.route_count = 2;
    route.route[0] = 0x11111111;
    route.route[1] = 0x22222222;
    route.route_back_count = 2;
    route.route_back[0] = 0x33333333;
    route.route_back[1] = 0x44444444;
    return route;
}

void test_trace_parser_and_authorization()
{
    const auto parse = [](const std::string &s) {
        return legion::parseControl(reinterpret_cast<const uint8_t *>(s.data()), s.size(), ownNode);
    };
    for (const auto &s : {"/trace", "/trace !bad !12345678", "/trace !00000001 !12345678"})
        assert(parse(s).command == legion::ControlCommand::None);
    for (const auto &s : {"/trace !abcdef01", "/trace !abcdef01 !bad", "/trace !abcdef01 !abcdef01", "/trace !abcdef01 !00000000",
                          "/trace !abcdef01 !00000003", "/trace !abcdef01 !ffffffff", "/trace !abcdef01 !12345678 extra"})
        assert(parse(s).command == legion::ControlCommand::Trace && !parse(s).valid);
    const auto valid = parse(" /trace !ABCDEF01 !1234ABCD\n");
    assert(valid.valid && valid.node == ownNode && valid.target == 0x1234abcd);
    reset();
    TestModule module;
    auto wrongChannel = packet("/trace !abcdef01 !12345678");
    wrongChannel.channel = 0;
    module.handleReceived(wrongChannel);
    Time::now = 10000;
    module.runOnce();
    assert(meshService.sent.empty());
    deliver(module, "/trace !abcdef02 !12345678");
    assert(meshService.sent.empty());
    deliver(module, "/trace !abcdef01 !00000001");
    assert(meshService.sent.size() == 1 && last().find("Usage: /trace") != std::string::npos);
}

void test_trace_standard_request_and_asymmetric_routes()
{
    reset();
    channel(1, "Remote");
    database.getOrCreateMeshNode(0x12345678)->channel = 1;
    TestModule module;
    deliver(module, "/trace !abcdef01 !12345678");
    assert(meshService.sent.size() == 2);
    const auto request = meshService.sent[0];
    assert(request.packet.to == 0x12345678 && request.packet.channel == 1 && request.packet.from == ownNode);
    assert(request.packet.decoded.portnum == meshtastic_PortNum_TRACEROUTE_APP && request.packet.decoded.want_response);
    assert(request.packet.want_ack && request.packet.decoded.payload.size == 0 && request.source == RX_SRC_USER &&
           request.toPhone);
    assert(last().find("waiting up to 90s") != std::string::npos && meshService.sent[1].packet.channel == 2);
    next();
    deliver(module, "/zerohop !abcdef01", 2);
    assert(last().find("No eligible") != std::string::npos || last().find("n:0") != std::string::npos);
    const auto reply = traceReply();
    auto route = exampleRoute();
    legionControlObserveTraceRoute(reply, route);
    module.runOnce();
    assert(last().find("1/2 out: !abcdef01 > !11111111 > !22222222 > !12345678") != std::string::npos);
    assert(last().find("TR#98765432") != std::string::npos);
    const auto sent = meshService.sent.size();
    legionControlObserveTraceRoute(reply, {});
    module.runOnce();
    assert(meshService.sent.size() == sent);
    Time::now += legion::TRACE_REPLY_GAP_MS - 1;
    module.runOnce();
    assert(meshService.sent.size() == sent);
    ++Time::now;
    module.runOnce();
    assert(last().find("2/2 back: !12345678 > !33333333 > !44444444 > !abcdef01") != std::string::npos);
    assert(database.saveCalls == 0);
    for (size_t i = 1; i < meshService.sent.size(); ++i)
        assert(meshService.sent[i].packet.channel == 2 && text(i).size() <= 199);
}

void test_trace_correlation_and_deadline()
{
    for (int mismatch = 0; mismatch < 7; ++mismatch) {
        reset();
        TestModule module;
        deliver(module, "/trace !abcdef01 !12345678");
        auto reply = traceReply();
        if (mismatch == 0)
            ++reply.decoded.request_id;
        if (mismatch == 1)
            ++reply.from;
        if (mismatch == 2)
            reply.to = NODENUM_BROADCAST;
        if (mismatch == 3)
            reply.channel = 2;
        if (mismatch == 4)
            reply.decoded.portnum = meshtastic_PortNum_TEXT_MESSAGE_APP;
        if (mismatch == 5)
            reply.which_payload_variant = 0;
        auto route = exampleRoute();
        if (mismatch == 6)
            route.route_count = 9;
        legionControlObserveTraceRoute(reply, route);
        Time::now += legion::TRACE_WAIT_MS - 1;
        module.runOnce();
        assert(meshService.sent.size() == 2);
        ++Time::now;
        module.runOnce();
        assert(meshService.sent.size() == 3 && last().find("reachability unknown") != std::string::npos);
        assert(last().find("Unreachable") == std::string::npos && testRouter.cancelled.size() == 1);
        legionControlObserveTraceRoute(traceReply(), exampleRoute());
        Time::now += 10000;
        module.runOnce();
        assert(meshService.sent.size() == 3);
    }
    for (int before = 0; before < 2; ++before) {
        reset();
        TestModule module;
        Time::now = UINT32_MAX - 30000;
        deliver(module, "/trace !abcdef01 !12345678");
        Time::now += legion::TRACE_WAIT_MS - (before ? 1 : 0);
        legionControlObserveTraceRoute(traceReply(), exampleRoute());
        module.runOnce();
        assert(last().find(before ? "1/2 out" : "No traceroute response") != std::string::npos);
    }
}

void test_trace_routing_errors_and_local_failure()
{
    for (const auto error :
         {meshtastic_Routing_Error_NONE, meshtastic_Routing_Error_NO_ROUTE, meshtastic_Routing_Error_MAX_RETRANSMIT,
          meshtastic_Routing_Error_NO_RESPONSE, meshtastic_Routing_Error_TIMEOUT, meshtastic_Routing_Error_DUTY_CYCLE_LIMIT}) {
        reset();
        TestModule module;
        deliver(module, "/trace !abcdef01 !12345678");
        auto ack = traceReply();
        ack.from = 0x77777777; // A relay may return a correlated NAK.
        ack.decoded.portnum = meshtastic_PortNum_ROUTING_APP;
        ++ack.decoded.request_id;
        legionControlObserveTraceError(ack, error);
        Time::now += 6000;
        module.runOnce();
        assert(meshService.sent.size() == 2);
        --ack.decoded.request_id;
        legionControlObserveTraceError(ack, error);
        module.runOnce();
        if (error == meshtastic_Routing_Error_NONE) {
            assert(meshService.sent.size() == 2); // An ACK is not a traceroute response.
            legionControlObserveTraceRoute(traceReply(), exampleRoute());
            module.runOnce();
            assert(last().find("1/2 out") != std::string::npos);
        } else {
            assert(meshService.sent.size() == 3);
            assert((last().find("Unreachable") != std::string::npos) == (error == meshtastic_Routing_Error_NO_ROUTE));
            legionControlObserveTraceRoute(traceReply(), exampleRoute());
            Time::now += 6000;
            module.runOnce();
            assert(meshService.sent.size() == 3);
        }
    }
    reset();
    TestModule module;
    meshService.onSend = [](const meshtastic_MeshPacket &request) {
        if (request.decoded.portnum == meshtastic_PortNum_TRACEROUTE_APP) {
            auto error = traceReply();
            error.from = ownNode;
            error.decoded.portnum = meshtastic_PortNum_ROUTING_APP;
            legionControlObserveTraceError(error, meshtastic_Routing_Error_NO_INTERFACE);
        }
    };
    deliver(module, "/trace !abcdef01 !12345678");
    Time::now += 6000;
    module.runOnce();
    assert(last().find("Routing failed") != std::string::npos);
    reset();
    TestModule rejected;
    meshService.result = 1;
    deliver(rejected, "/trace !abcdef01 !12345678");
    assert(last().find("queue rejected") != std::string::npos);
    Time::now += 100000;
    rejected.runOnce();
    assert(meshService.sent.size() == 2);
    reset();
    TestModule noAllocation;
    allocationFails = true;
    deliver(noAllocation, "/trace !abcdef01 !12345678");
    allocationFails = false;
    Time::now += 100000;
    noAllocation.runOnce();
    assert(meshService.sent.empty());
}

void test_trace_config_changes_and_busy()
{
    for (int change = 0; change < 7; ++change) {
        reset();
        channel(1, "Remote");
        database.getOrCreateMeshNode(0x12345678)->channel = 1;
        TestModule module;
        deliver(module, "/trace !abcdef01 !12345678");
        legionControlObserveTraceRoute(traceReply(), exampleRoute());
        if (change == 0)
            channels.entries[2].settings.psk.bytes[0]++;
        if (change == 1)
            channels.entries[1].settings.psk.bytes[0]++;
        if (change == 2)
            channels.entries[0].settings.psk.bytes[0]++;
        if (change == 3)
            ++radioGeneration;
        if (change == 4)
            supplyReady = false;
        if (change == 5)
            channels.entries[1].role = meshtastic_Channel_Role_DISABLED;
        if (change == 6)
            owner.is_licensed = true;
        Time::now += 6000;
        module.runOnce();
        assert(testRouter.cancelled.size() == 1);
        for (size_t i = 1; i < meshService.sent.size(); ++i)
            assert(text(i).find("1/2 out") == std::string::npos);
        assert(meshService.sent.size() == (change == 0 || change == 4 || change == 6 ? 2 : 3));
    }
    reset();
    TestModule module;
    deliver(module, "/trace !abcdef01 !12345678");
    next();
    deliver(module, "/trace !abcdef01 !22222222", 2);
    assert(last().find("Trace busy") != std::string::npos);
    legionControlObserveTraceRoute(traceReply(), exampleRoute());
    module.runOnce();
    Time::now += 6000;
    module.runOnce();
    next();
    deliver(module, "/trace !abcdef01 !22222222", 3);
    assert(last().find("Trace cooldown") != std::string::npos);
    Time::now += 60000;
    deliver(module, "/trace !abcdef01 !22222222", 4);
    assert(last().find("Trace !22222222 queued") != std::string::npos);
}

void test_trace_pending_validation_and_bounded_output()
{
    for (int change = 0; change < 5; ++change) {
        reset();
        TestModule module;
        module.handleReceived(packet("/trace !abcdef01 !12345678"));
        if (change == 0)
            ++radioGeneration;
        if (change == 1)
            database.getOrCreateMeshNode(0x12345678)->channel = 1;
        if (change == 2)
            xModem.busy = true;
        if (change == 3)
            recoveryBlocked = true;
        if (change == 4)
            admin.editing = true;
        Time::now += 10000;
        module.runOnce();
        assert(meshService.sent.size() == 1 && meshService.sent[0].packet.decoded.portnum == meshtastic_PortNum_TEXT_MESSAGE_APP);
    }
    for (int variant = 0; variant < 3; ++variant) {
        reset();
        TestModule module;
        deliver(module, "/trace !abcdef01 !12345678");
        meshtastic_RouteDiscovery route;
        if (variant == 1) {
            route.snr_towards_count = route.snr_back_count = 1;
        } else if (variant == 2) {
            route.route_count = route.route_back_count = 8;
            for (size_t i = 0; i < 8; ++i)
                route.route[i] = route.route_back[i] = 0x11111111 + i;
            route.route[3] = NODENUM_BROADCAST;
        }
        legionControlObserveTraceRoute(traceReply(), route);
        Time::now += 6000;
        module.runOnce();
        assert(last().size() <= 199);
        assert(last().find(variant == 0   ? "route not reported"
                           : variant == 1 ? "0 reported relays"
                                          : "> ? >") != std::string::npos);
        Time::now += 6000;
        module.runOnce();
        assert(last().size() <= 199 && last().find("2/2 back") != std::string::npos);
    }
    reset();
    TestModule failedResult;
    deliver(failedResult, "/trace !abcdef01 !12345678");
    legionControlObserveTraceRoute(traceReply(), exampleRoute());
    meshService.result = 1;
    Time::now += 6000;
    failedResult.runOnce();
    Time::now += 6000;
    failedResult.runOnce();
    assert(meshService.sent.size() == 3); // Do not send part 2 when part 1 was rejected.
}

void test_boot_query_authorization_and_read_only_behavior()
{
    reset();
    TestModule module;
    deliver(module, "/boot !abcdef02");
    assert(bootReports == 0 && meshService.sent.empty());
    auto wrong = packet("/boot !abcdef01", 2);
    wrong.channel = 0;
    module.handleReceived(wrong);
    Time::now += 10000;
    module.runOnce();
    assert(bootReports == 0 && meshService.sent.empty());
    // Reading boot state must not require safe flash voltage or interrupt a transfer.
    flashSafe = false;
    xModem.busy = true;
    recoveryBlocked = true;
    deliver(module, "/boot !abcdef01", 3);
    assert(bootReports == 1 && meshService.sent.size() == 1 && last().find("BOOT reset:watchdog") != std::string::npos);
    assert(meshService.sent[0].packet.channel == 2 && database.saveCalls == 0);
    next();
    deliver(module, "/boot !abcdef01", 3);
    assert(bootReports == 1); // Duplicate packet ID is not executed again.
    next();
    deliver(module, "/boot !abcdef01 extra", 4);
    assert(last().find("Usage: /boot") != std::string::npos && bootReports == 1);
    next();
    module.handleReceived(packet("/boot !abcdef01", 5));
    ++channels.entries[2].settings.psk.bytes[0];
    Time::now += 10000;
    module.runOnce();
    assert(bootReports == 1);
}

void apcCommand(TestModule &module, const std::string &text, uint32_t id = 1, uint32_t from = 0x12345678)
{
    next();
    deliver(module, text, id, from);
}

void apcSamples(TestModule &module, uint32_t seconds, uint16_t battery = 3700)
{
    for (uint32_t i = 0; i < seconds; i += 5) {
        Time::now += 5000;
        legionApcSample(battery, 3300, false, radioGeneration);
        module.runOnce();
    }
}

void test_apc_authorization_modes_and_status_snapshots()
{
    reset();
    TestModule module;
    apcCommand(module, "/apc on !abcdef02");
    assert(legionApcControlSnapshot().mode == legion::ApcMode::Off && meshService.sent.empty());
    auto wrong = packet("/apc on !abcdef01", 2);
    wrong.channel = 0;
    module.handleReceived(wrong);
    Time::now += 10000;
    module.runOnce();
    assert(legionApcControlSnapshot().mode == legion::ApcMode::Off && meshService.sent.empty());
    apcCommand(module, "/apc shadow !abcdef01", 3);
    assert(legionApcControlSnapshot().mode == legion::ApcMode::Shadow && last().find("SHADOW selected") != std::string::npos);
    apcSamples(module, 1800);
    assert(legionApcControlSnapshot().state == legion::ApcState::Conserve);
    apcCommand(module, "/apc shadow !abcdef01", 4);
    assert(legionApcControlSnapshot().state == legion::ApcState::Conserve && last().find("unchanged") != std::string::npos);
    apcCommand(module, "/apc status !abcdef01", 5);
    assert(last().find("1/7") != std::string::npos && last().find("SHADOW CONSERVE") != std::string::npos);
    const auto first = last();
    apcSamples(module, 10, 3900);
    for (unsigned page = 2; page <= 7; ++page) {
        apcCommand(module, "/apc status !abcdef01 " + std::to_string(page), page + 10);
        assert(last().find(std::to_string(page) + "/7") != std::string::npos && last().size() <= 199);
        const auto headerLength = first.find("1/7");
        assert(last().substr(0, headerLength) == first.substr(0, headerLength));
    }
    apcCommand(module, "/apc status !abcdef01 2", 30, 0x12345679);
    assert(last().find("missing/expired") != std::string::npos);
    apcCommand(module, "/apc status !abcdef01 0", 31);
    assert(last().find("Usage: /apc") != std::string::npos);
    apcCommand(module, "/apc status !abcdef01 8", 32);
    assert(last().find("Usage: /apc") != std::string::npos);
    Time::now += 900001;
    apcCommand(module, "/apc status !abcdef01 2", 33);
    assert(last().find("missing/expired") != std::string::npos);
    apcCommand(module, "/apc off !abcdef01", 34);
    assert(legionApcControlSnapshot().mode == legion::ApcMode::Off && !legionApcSnapshot().enabled);
    const auto samples = legionApcSnapshot().samples;
    apcCommand(module, "/apc status !abcdef01", 35);
    assert(last().find("OFF NORMAL off") != std::string::npos && legionApcSnapshot().samples == samples);
    assert(database.saveCalls == 0);
}

void test_apc_packet_exemptions_and_shadow_active_behavior()
{
    reset();
    TestModule module;
    RadioLibInterface radio;
    auto relay = packet("ordinary", 99);
    relay.channel = 0;
    relay.transport_mechanism = meshtastic_MeshPacket_TransportMechanism_TRANSPORT_LORA;
    relay.decoded.portnum = meshtastic_PortNum_TELEMETRY_APP;
    relay.priority = meshtastic_MeshPacket_Priority_BACKGROUND;
    assert(module.allowApcRelay(relay, radio) && radio.measurements == 0);
    apcCommand(module, "/apc shadow !abcdef01", 1);
    apcSamples(module, 1800);
    for (unsigned i = 0; i < 20; ++i)
        assert(module.allowApcRelay(relay, radio));
    auto control = legionApcControlSnapshot();
    assert(control.wouldSkip > 0 && control.skipped == 0);
    apcCommand(module, "/apc on !abcdef01", 2);
    assert(legionApcControlSnapshot().state == legion::ApcState::Normal);
    const auto measured = radio.measurements;
    assert(module.allowApcRelay(relay, radio) && radio.measurements == measured);
    apcSamples(module, 1800);
    bool limited = false;
    for (unsigned i = 0; i < 20; ++i)
        limited |= !module.allowApcRelay(relay, radio);
    assert(limited && legionApcControlSnapshot().skipped > 0);
    for (unsigned condition = 0; condition < 16; ++condition) {
        auto protectedPacket = relay;
        switch (condition) {
        case 0:
            protectedPacket.to = 0x12345678;
            break;
        case 1:
            protectedPacket.which_payload_variant = 2;
            break;
        case 2:
            protectedPacket.from = ownNode;
            break;
        case 3:
            protectedPacket.from = 0;
            break;
        case 4:
            protectedPacket.want_ack = true;
            break;
        case 5:
            protectedPacket.decoded.want_response = true;
            break;
        case 6:
            protectedPacket.decoded.request_id = 3;
            break;
        case 7:
            protectedPacket.decoded.reply_id = 4;
            break;
        case 8:
            protectedPacket.channel = 2;
            break;
        case 9:
            protectedPacket.priority = meshtastic_MeshPacket_Priority_DEFAULT + 1;
            break;
        case 10:
            protectedPacket.hop_limit = 0;
            break;
        case 11:
            protectedPacket.via_mqtt = true;
            break;
        case 12:
            protectedPacket.transport_mechanism = 0;
            break;
        case 13:
            protectedPacket.decoded.portnum = meshtastic_PortNum_TEXT_MESSAGE_APP;
            break;
        case 14:
            protectedPacket.decoded.portnum = meshtastic_PortNum_TRACEROUTE_APP;
            break;
        default:
            protectedPacket.decoded.portnum = meshtastic_PortNum_ROUTING_APP;
            break;
        }
        const auto measurements = radio.measurements;
        assert(module.allowApcRelay(protectedPacket, radio) && radio.measurements == measurements);
    }
    relay.decoded.portnum = meshtastic_PortNum_POSITION_APP;
    radio.airtime = legion::APC_BURST_MS + 1;
    assert(module.allowApcRelay(relay, radio));
    apcCommand(module, "/apc off !abcdef01", 3);
    assert(module.allowApcRelay(relay, radio));
    assert(database.saveCalls == 0);
}

void test_apc_configuration_changes_and_busy_context_disarm()
{
    for (unsigned condition = 0; condition < 10; ++condition) {
        reset();
        TestModule module;
        apcCommand(module, "/apc on !abcdef01", 1);
        assert(legionApcControlSnapshot().mode == legion::ApcMode::On);
        switch (condition) {
        case 0:
            ++channels.entries[2].settings.psk.bytes[0];
            break;
        case 1:
            ++radioGeneration;
            break;
        case 2:
            config.device.role = 1;
            break;
        case 3:
            admin.editing = true;
            break;
        case 4:
            rebootAtMsec = 200000;
            break;
        case 5:
            shutdownAtMsec = 200000;
            break;
        case 6:
            xModem.busy = true;
            break;
        case 7:
            ++config.lora.bandwidth;
            break;
        case 8:
            ++config.lora.tx_power;
            break;
        default:
            ++channels.entries[0].settings.psk.bytes[0];
            break;
        }
        module.runOnce();
        assert(legionApcControlSnapshot().mode == legion::ApcMode::Off && !legionApcSnapshot().enabled);
    }
    reset();
    TestModule module;
    config.device.role = 1;
    apcCommand(module, "/apc on !abcdef01", 10);
    assert(last().find("requires CLIENT") != std::string::npos && legionApcControlSnapshot().mode == legion::ApcMode::Off);
    config.device.role = 0;
    next();
    module.handleReceived(packet("/apc on !abcdef01", 11));
    ++channels.entries[2].settings.psk.bytes[0];
    Time::now += 10000;
    module.runOnce();
    assert(legionApcControlSnapshot().mode == legion::ApcMode::Off);
    assert(database.saveCalls == 0);
}

void test_apc_expired_capture_cannot_revive_after_clock_wrap()
{
    reset();
    TestModule module;
    apcCommand(module, "/apc shadow !abcdef01", 1);
    apcSamples(module, 60);
    apcCommand(module, "/apc status !abcdef01", 2);
    const auto captured = Time::now;
    assert(last().find("1/7") != std::string::npos);
    apcSamples(module, 920);
    // The main loop has expired the capture before the 32-bit clock aliases it again.
    Time::now = captured + 10000;
    apcCommand(module, "/apc status !abcdef01 2", 3);
    assert(last().find("missing/expired") != std::string::npos);
}

void test_apc_commands_work_after_weeks_without_requests()
{
    reset();
    TestModule module;
    apcCommand(module, "/apc on !abcdef01", 1);
    apcSamples(module, 25u * 24 * 60 * 60);
    assert(legionApcControlSnapshot().hold == legion::ApcHold::None);
    apcCommand(module, "/apc status !abcdef01", 2);
    assert(last().find("ON CONSERVE") != std::string::npos);
    apcCommand(module, "/apc off !abcdef01", 3);
    assert(legionApcControlSnapshot().mode == legion::ApcMode::Off);
}

void test_trace_cooldown_does_not_revive_after_weeks()
{
    reset();
    TestModule module;
    deliver(module, "/trace !abcdef01 !12345678", 1);
    Time::now += 90001;
    module.runOnce();
    assert(last().find("reachability unknown") != std::string::npos);
    Time::now += 25u * 24 * 60 * 60 * 1000;
    module.runOnce();
    next();
    deliver(module, "/trace !abcdef01 !12345678", 2);
    assert(last().find("queued; waiting up to 90s") != std::string::npos);
}

void test_channel_parser_keys_names_and_secret_redaction()
{
    reset();
    auto parse = [](const std::string &s) {
        return legion::parseControl(reinterpret_cast<const uint8_t *>(s.data()), s.size(), ownNode);
    };
    const auto key = parse("/createch !abcdef01 \"My channel\" AQIDBAUGBwgJCgsMDQ4PEA==");
    assert(key.valid && key.keySize == 16 && !std::strcmp(key.channel, "My channel"));
    for (uint8_t i = 0; i < 16; ++i) assert(key.key[i] == i + 1);
    assert(parse("/createch !abcdef01 Test AQ==").keySize == 1);
    assert(parse("/createch !abcdef01 Test AA==").valid);
    assert(parse("/createch !abcdef01 Test AQIDBAUGBwgJCgsMDQ4PEBESExQVFhcYGRobHB0eHyA=").keySize == 32);
    for (const auto &s : {"/createch !abcdef01 Test password", "/createch !abcdef01 Test dGVzdA==",
                          "/createch !abcdef01 Test AR==", "/createch !abcdef01 Test AQ=", "/createch !abcdef01 Test AQ-_",
                          "/createch !abcdef01 Test AQ== extra", "/createch !abcdef01 123456789012 AQ==",
                          "/createch !abcdef01 \" \" AQ==", "/createch !abcdef01 \"A\nB\" AQ==",
                          "/deletech !abcdef01 Test AQ==", "/deletech !abcdef01"})
        assert(!parse(s).valid);
    assert(parse("/createch !abcdef02 Test AQ==").command == legion::ControlCommand::None);
    assert(parse("/deletech !abcdef01 \"My channel\"").valid);
    for (const auto &s : {"/createch !abcdef01 Test AQ==", " \t/createch !bad SECRET", "/createch"})
        assert(legion::secretControlText(reinterpret_cast<const uint8_t *>(s), std::strlen(s)));
    for (const auto &s : {"/createchannel key", "hello /createch key", "/deletech !abcdef01 Test"})
        assert(!legion::secretControlText(reinterpret_cast<const uint8_t *>(s), std::strlen(s)));
}

void test_channel_creation_deletion_and_apc_backup_boundaries()
{
    reset();
    TestModule module;
    apcCommand(module, "/apc on !abcdef01", 40);
    assert(legionApcControlSnapshot().mode == legion::ApcMode::On);
    channels.entries[1].settings.uplink_enabled = channels.entries[1].settings.downlink_enabled = true;
    channels.entries[1].settings.use_aead = true;
    next();
    deliver(module, "/createch !abcdef01 Test AQIDBAUGBwgJCgsMDQ4PEA==", 41);
    const auto &created = channels.entries[1];
    assert(channelSaveCalls == 1 && created.role == meshtastic_Channel_Role_SECONDARY && created.index == 1);
    assert(!std::strcmp(created.settings.name, "Test") && created.settings.psk.size == 16);
    assert(!created.settings.uplink_enabled && !created.settings.downlink_enabled && !created.settings.use_aead);
    assert(last().find("Created channel Test in slot 1; saved") != std::string::npos);
    assert(last().find("AQID") == std::string::npos && last().find("APC OFF") != std::string::npos);
    assert(legionApcControlSnapshot().mode == legion::ApcMode::Off && MeshBeaconModule::changes == 1);
    next();
    deliver(module, "/createch !abcdef01 test AQ==", 42);
    assert(channelSaveCalls == 1 && last().find("already exists") != std::string::npos);
    next();
    deliver(module, "/deletech !abcdef01 SFNarrow", 43);
    assert(channelSaveCalls == 1 && last().find("protected") != std::string::npos);
    next();
    deliver(module, "/deletech !abcdef01 LegionRF", 44);
    assert(channelSaveCalls == 1 && last().find("protected") != std::string::npos);
    next();
    deliver(module, "/deletech !abcdef01 TEST", 45);
    assert(channelSaveCalls == 2 && channels.entries[1].role == meshtastic_Channel_Role_DISABLED);
    assert(!channels.entries[1].settings.name[0] && !channels.entries[1].settings.psk.size);
    assert(channels.entries[2].role == meshtastic_Channel_Role_SECONDARY && !std::strcmp(channels.entries[0].settings.name,"SFNarrow"));
    next();
    deliver(module, "/createch !abcdef01 Otra AQ==", 46);
    assert(channels.entries[1].role == meshtastic_Channel_Role_SECONDARY && persistedChannel.index == 1);
    assert(database.saveCalls == 0 && backupStatusReads == 0);
}

void test_channel_revalidation_capacity_failures_and_beacon_guard()
{
    for (unsigned failure = 0; failure < 8; ++failure) {
        reset();
        TestModule module;
        module.handleReceived(packet("/createch !abcdef01 Test AQ=="));
        if (failure == 0) channel(1, "Concurrent");
        if (failure == 1) ++channels.entries[2].settings.psk.bytes[0];
        if (failure == 2) ++radioGeneration;
        if (failure == 3) MeshBeaconModule::channelEditAllowed = false;
        if (failure == 4) channelSaveResult = LegionChannelSave::Failed;
        if (failure == 5) channelSaveResult = LegionChannelSave::Uncertain;
        if (failure == 6) flashSafe = false;
        if (failure == 7) admin.editing = true;
        Time::now = 10000;
        module.runOnce();
        if (!meshService.sent.empty()) assert(last().find("Created") == std::string::npos);
        assert(std::strcmp(channels.entries[1].settings.name, "Test") && MeshBeaconModule::changes == 0);
        if (failure < 4 || failure > 5) assert(channelSaveCalls == 0);
    }
    reset();
    TestModule full;
    for (unsigned i = 1; i < 8; ++i) if (i != 2) channel(i, "Full");
    deliver(full, "/createch !abcdef01 Test AQ==");
    assert(!channelSaveCalls && last().find("No free") != std::string::npos);
    next();
    deliver(full, "/deletech !abcdef01 Full", 2);
    assert(!channelSaveCalls && last().find("Ambiguous") != std::string::npos);
    reset();
    TestModule changed;
    channel(1, "Test");
    changed.handleReceived(packet("/deletech !abcdef01 Test"));
    channel(1, "Other");
    Time::now = 10000;
    changed.runOnce();
    assert(!channelSaveCalls && channels.entries[1].role == meshtastic_Channel_Role_SECONDARY);
}

void test_components_are_targeted_read_only_and_preserve_apc_capture()
{
    reset();
    TestModule module;
    deliver(module, "/components !abcdef02");
    assert(!componentsReports && meshService.sent.empty());
    apcCommand(module, "/apc on !abcdef01", 20);
    apcCommand(module, "/apc status !abcdef01", 21);
    const auto snapshot = last().substr(0, last().find("1/7"));
    flashSafe = false;
    next();
    deliver(module, "/components !abcdef01", 22);
    assert(componentsReports == 1 && last().find("COMPONENTS") != std::string::npos && !database.saveCalls);
    assert(legionApcControlSnapshot().mode == legion::ApcMode::On);
    apcCommand(module, "/apc status !abcdef01 2", 23);
    assert(last().find(snapshot) == 0);
}

void test_daily_schedule_boot_anchor_window_and_wrap()
{
    using S = legion::DailySchedule;
    S schedule;
    assert(!schedule.due(S::DAY_MS - 1));
    assert(schedule.due(S::DAY_MS));
    assert(!schedule.due(S::DAY_MS + 59999));
    assert(schedule.due(S::DAY_MS + 60000));
    schedule.queued(S::DAY_MS + 60000);
    assert(!schedule.due(S::DAY_MS + 120000));
    assert(!schedule.due(2 * S::DAY_MS + S::WINDOW_MS + 1));
    assert(!schedule.due(2 * S::DAY_MS + S::WINDOW_MS + 60000));
    assert(schedule.due(3 * S::DAY_MS));
    schedule.queued(3 * S::DAY_MS);
    assert(schedule.due(50 * S::DAY_MS));
    schedule.queued(50 * S::DAY_MS);
    assert(!schedule.due(50 * S::DAY_MS + 1000));
    S rebooted;
    assert(!rebooted.due(10000));
}

void test_daily_private_off_status_retry_and_no_backlog()
{
    using S = legion::DailySchedule;
    reset();
    TestModule module;
    simulatedBackupStatus.state = LegionBackupState::UpToDate;
    Time::now = uint32_t(S::DAY_MS - 1);
    module.runOnce();
    assert(meshService.sent.empty());
    Time::now = uint32_t(S::DAY_MS);
    batteryStatus.percent = 77;
    batteryMv = 3950;
    meshService.result = 1;
    module.runOnce();
    assert(meshService.sent.size() == 1 && last().find("!abcdef01 DAILY\nAPC:OFF\nSPAM:OBSERVE simQ:0\nBACKUP:UP TO DATE") == 0);
    assert(last().find("BAT:77% (-5pp) 3.95V (-60mV)\nMeshHealth NA") != std::string::npos);
    const auto frozen = last();
    batteryStatus.percent = 65;
    batteryMv = 3810;
    assert(meshService.sent[0].packet.channel == 2 && !meshService.sent[0].packet.want_ack &&
           meshService.sent[0].packet.priority == meshtastic_MeshPacket_Priority_BACKGROUND);
    meshService.result = 0;
    Time::now += 59999;
    module.runOnce();
    assert(meshService.sent.size() == 1);
    ++Time::now;
    module.runOnce();
    assert(meshService.sent.size() == 2);
    assert(last() == frozen);
    Time::now += 60000;
    module.runOnce();
    assert(meshService.sent.size() == 2);
    simulatedBackupStatus.state = LegionBackupState::Outdated;
    Time::monotonic = 50 * S::DAY_MS;
    Time::now = uint32_t(Time::monotonic);
    module.runOnce();
    assert(meshService.sent.size() == 3 && last().find("BACKUP:OUTDATED") != std::string::npos);
    assert(!database.saveCalls && !channelSaveCalls);
    reset();
    TestModule missing;
    channels.entries[2].role = meshtastic_Channel_Role_DISABLED;
    Time::now = uint32_t(S::DAY_MS);
    missing.runOnce();
    assert(meshService.sent.empty() && !backupStatusReads);
    channel(2, "LegionRF");
    Time::now += 60000;
    missing.runOnce();
    assert(meshService.sent.size() == 1 && last().find("BACKUP:UNKNOWN") != std::string::npos);
}

void test_daily_manual_priority_capture_and_busy_window()
{
    using S = legion::DailySchedule;
    reset();
    TestModule module;
    Time::now = uint32_t(S::DAY_MS - 1000);
    module.handleReceived(packet("/apc status !abcdef01", 80));
    Time::now += 2000;
    module.runOnce();
    assert(meshService.sent.size() == 1 && last().find("1/7") != std::string::npos && !backupStatusReads);
    const auto prefix = last().substr(0, last().find("1/7"));
    module.runOnce();
    assert(meshService.sent.size() == 2 && backupStatusReads == 1 && last().find("DAILY") != std::string::npos);
    next();
    deliver(module, "/apc status !abcdef01 2", 81);
    assert(last().find(prefix) == 0 && backupStatusReads == 1);
    reset();
    TestModule busy;
    Time::now = uint32_t(S::DAY_MS);
    xModem.busy = true;
    busy.runOnce();
    assert(meshService.sent.empty());
    xModem.busy = false;
    Time::now += uint32_t(S::WINDOW_MS + 1);
    busy.runOnce();
    assert(meshService.sent.empty() && !backupStatusReads);
    Time::now = uint32_t(2 * S::DAY_MS);
    busy.runOnce();
    assert(meshService.sent.size() == 1);
}

void test_arm_and_disarm_use_the_private_control_gate()
{
    reset();
    TestModule module;
    apcCommand(module, "/arm !abcdef02", 1);
    auto wrongChannel = packet("/arm !abcdef01", 2);
    wrongChannel.channel = 0;
    module.handleReceived(wrongChannel);
    module.runOnce();
    assert(meshService.sent.empty());

    config.device.role = 1;
    apcCommand(module, "/arm !abcdef01", 3);
    assert(last().find("Arm requires CLIENT") != std::string::npos);
    config.device.role = meshtastic_Config_DeviceConfig_Role_CLIENT;
    legionTrafficSetGuard(legion::GuardMode::Observe);
    xModem.busy = true;
    apcCommand(module, "/arm !abcdef01", 4);
    assert(last().find("Arm requires CLIENT") != std::string::npos);
    assert(legionApcControlSnapshot().mode == legion::ApcMode::Off);
    assert(legionTrafficGuardStatus().mode == legion::GuardMode::Observe);

    xModem.busy = false;
    for (uint32_t id : {5, 6}) {
        apcCommand(module, "/arm !abcdef01", id);
        assert(last() == "!abcdef01: APC ON (S1+S2). SPAM ON.");
        assert(legionApcControlSnapshot().mode == legion::ApcMode::On);
        assert(legionTrafficGuardStatus().mode == legion::GuardMode::On);
    }
    xModem.busy = true;
    apcCommand(module, "/disarm !abcdef01", 7);
    assert(last() == "!abcdef01: APC OFF. SPAM OFF.");
    assert(legionApcControlSnapshot().mode == legion::ApcMode::Off);
    assert(legionTrafficGuardStatus().mode == legion::GuardMode::Off);
    assert(!database.saveCalls);
}

void test_mesh_health_scoring_and_ack_provenance()
{
    using S = legion::DailySchedule;
    reset();
    TestModule module;
    auto heard = packet("data", 1, 10);
    heard.has_rx_rssi = true;
    heard.transport_mechanism = meshtastic_MeshPacket_TransportMechanism_TRANSPORT_LORA;
    for (uint32_t node = 10; node < 14; ++node) {
        heard.from = node;
        legionControlObserveMeshRx(heard, 3);
        if (node < 12) {
            legionControlObserveMeshRx(heard, 0);
            legionControlObserveMeshTx(heard, false);
        }
    }
    heard.from = ownNode;
    legionControlObserveMeshRx(heard, 0);
    database.transientRadio = true;
    heard.from = 15;
    legionControlObserveMeshRx(heard, 0);
    legionControlObserveMeshTx(heard, false);
    database.transientRadio = false;
    heard.from = 14;
    heard.via_mqtt = true;
    legionControlObserveMeshRx(heard, 0);
    legionControlObserveMeshTx(heard, false);
    auto direct = packet("DM", 99, ownNode);
    direct.to = 10;
    legionControlObserveMeshTx(direct, true);
    direct.to = 11;
    ++direct.id;
    legionControlObserveMeshTx(direct, true);
    heard.from = 10;
    heard.to = ownNode;
    legionControlObserveMeshAck(heard, 99);
    heard.via_mqtt = false;
    legionControlObserveMeshAck(heard, 100);
    heard.from = 11;
    heard.to = 10;
    legionControlObserveMeshAck(heard, 100);
    heard.to = ownNode;
    legionControlObserveMeshAck(heard, 100);

    Time::now = uint32_t(S::DAY_MS);
    module.runOnce();
    assert(last().find("MeshHealth NA\nHeard:4 Direct:2 2+ hops:2\nRelayed:2 Sources:2\nDM targets:2 Confirmed:1") !=
           std::string::npos);
    heard.from = 10;
    legionControlObserveMeshRx(heard, 0);
    legionControlObserveMeshTx(heard, false);
    heard.from = 12;
    legionControlObserveMeshRx(heard, 2);
    Time::now = uint32_t(2 * S::DAY_MS);
    module.runOnce();
    assert(last().find("MeshHealth 50/100\nHeard:2 Direct:1 2+ hops:1") != std::string::npos);
    heard.from = 10;
    legionControlObserveMeshAck(heard, 99);
    ++database.radioSlot;
    Time::now = uint32_t(3 * S::DAY_MS);
    module.runOnce();
    assert(last().find("MeshHealth PARTIAL") != std::string::npos);
    assert(last().find("DM targets:0 Confirmed:0") != std::string::npos);
}

void test_mesh_health_estimates_match_rc2_and_keep_comparable_days()
{
    using S = legion::DailySchedule;
    for (const auto count : {768u, 769u, 1200u, 5000u}) {
        legion::MeshHealth health;
        health.advance(0, 1, 1, 0);
        for (unsigned day = 1; day <= 2; ++day) {
            for (unsigned node = 1000; node < 1000 + count; ++node)
                health.hear(node, node < 1013 ? 0 : 3);
            health.advance(day * S::DAY_MS, 1, 1, 0);
            const auto &result = health.last();
            // Counts come from Cortex-M4 emulation of the installed rc.2 OTA.
            const unsigned expected = count == 5000 ? 5607 : count == 1200 ? 1242 : 768;
            assert(result.heard == expected && result.direct == 13 && result.distant == expected - 13);
            assert(!result.partial && result.estimated == (count > 768));
            assert(result.score == (day == 1 ? -1 : 100));
        }
        health.advance(3 * S::DAY_MS, 2, 1, 0);
        assert(health.last().partial && health.last().score == -1);
    }
}

void test_fixed_position_notice_conditions_repetition_and_recovery()
{
    using N = legion::FixedPositionNotice;
    reset();
    Time::monotonic = 1;
    TestModule module;
    config.position.fixed_position = true;
    module.runOnce();
    Time::now = N::FIRST_MS - 1;
    module.runOnce();
    assert(meshService.sent.empty());
    Time::now = N::FIRST_MS;
    module.runOnce();
    const std::string notice = "!abcdef01: Fixed position is invalid. Set valid coordinates in Position settings.";
    assert(meshService.sent.size() == 1 && last() == notice);
    Time::now += N::REPEAT_MS - 1;
    module.runOnce();
    assert(meshService.sent.size() == 1);
    ++Time::now;
    module.runOnce();
    assert(meshService.sent.size() == 2 && last() == notice);
    database.validPosition = true;
    module.runOnce();
    Time::now += N::REPEAT_MS;
    module.runOnce();
    assert(meshService.sent.size() == 2);
    database.validPosition = false;
    module.runOnce();
    Time::now += N::FIRST_MS - 1;
    module.runOnce();
    assert(meshService.sent.size() == 2);
    ++Time::now;
    module.runOnce();
    assert(meshService.sent.size() == 3 && last() == notice);
}

void test_fixed_position_notice_deferred_send_is_cancelled_on_correction()
{
    using N = legion::FixedPositionNotice;
    reset();
    Time::monotonic = 1;
    TestModule module;
    config.position.fixed_position = true;
    module.runOnce();
    Time::now = N::FIRST_MS;
    supplyReady = false;
    module.runOnce();
    assert(meshService.sent.empty());
    supplyReady = true;
    meshService.result = 1;
    module.runOnce();
    assert(meshService.sent.size() == 1);
    ++Time::now;
    module.runOnce();
    assert(meshService.sent.size() == 1);
    database.validPosition = true;
    Time::now += N::RETRY_MS;
    module.runOnce();
    assert(meshService.sent.size() == 1);
    database.validPosition = false;
    config.position.fixed_position = false;
    module.runOnce();
    Time::now += N::REPEAT_MS;
    module.runOnce();
    assert(meshService.sent.size() == 1);
    legion::FixedPositionNotice schedule;
    const uint32_t start = UINT32_MAX - 100;
    schedule.observe(start, true);
    assert(!schedule.due(start + N::FIRST_MS - 1));
    assert(schedule.due(start + N::FIRST_MS));
    schedule.queued(start + N::FIRST_MS);
    assert(!schedule.due(start + N::FIRST_MS + N::REPEAT_MS - 1));
    assert(schedule.due(start + N::FIRST_MS + N::REPEAT_MS));
}

void test_daily_split_retries_only_the_pending_part()
{
    using S = legion::DailySchedule;
    reset();
    batteryStatus.percent = 0;
    batteryMv = 3300;
    TestModule module;
    apcCommand(module, "/apc observe !abcdef01", 1);
    simulatedBackupStatus.state = LegionBackupState::NotPresent;
    auto heard = packet("data");
    heard.has_rx_rssi = true;
    for (uint32_t i = 0; i < 769; ++i) {
        heard.from = 1000 + i;
        legionControlObserveMeshRx(heard, i < 500 ? 0 : 2);
        legionControlObserveMeshTx(heard, false);
    }
    heard.from = 1000;
    for (uint32_t i = 769; i < 12000; ++i)
        legionControlObserveMeshTx(heard, false);
    auto direct = packet("DM", 1, ownNode);
    for (uint32_t i = 0; i < 100; ++i) {
        direct.to = 1000 + i;
        legionControlObserveMeshTx(direct, true);
        module.observeMeshAck(direct.to, direct.id);
        ++direct.id;
    }
    meshService.sent.clear();
    Time::now = uint32_t(S::DAY_MS);
    batteryStatus.percent = 100;
    batteryMv = 4300;
    module.runOnce();
    assert(meshService.sent.size() == 1 && last().find("!abcdef01 DAILY 1/2\n") == 0 && last().size() <= 199);
    assert(last().find("BAT:100% (+100pp) 4.30V (+1000mV)") != std::string::npos);
    meshService.result = 1;
    Time::now += uint32_t(S::RETRY_MS);
    module.runOnce();
    assert(meshService.sent.size() == 2 && last().find("!abcdef01 DAILY 2/2\nMeshHealth NA\n") == 0);
    assert(last().find("Heard:~") != std::string::npos);
    assert(last().find("Relayed:12000 Sources:~") != std::string::npos);
    const auto dm = last().find("DM targets:~");
    assert(dm != std::string::npos);
    unsigned targets = 0, confirmed = 0;
    assert(std::sscanf(last().c_str() + dm, "DM targets:~%u Confirmed:~%u", &targets, &confirmed) == 2);
    assert(targets >= 100 && targets < 125 && confirmed >= 100 && confirmed <= targets);
    const auto second = last();
    meshService.result = 0;
    Time::now += uint32_t(S::RETRY_MS);
    module.runOnce();
    assert(meshService.sent.size() == 3 && last() == second && last().size() <= 199);
    Time::now += uint32_t(S::RETRY_MS);
    module.runOnce();
    assert(meshService.sent.size() == 3);
}

void test_hibernation_notices_stay_on_legionrf()
{
    reset();
    bootSnapshot.previous = LegionShutdown::CpuThermal;
    TestModule module;
    supplyReady = false;
    module.runOnce();
    legionControlLowSupplyNotice();
    assert(meshService.sent.empty());
    supplyReady = true;
    channels.entries[2].role = meshtastic_Channel_Role_DISABLED;
    module.runOnce();
    assert(meshService.sent.empty());
    channel(2, "LegionRF");
    module.runOnce();
    module.runOnce();
    assert(meshService.sent.size() == 1 && last() == "!abcdef01: Hibernation ended. CPU cooled down.");
    legionControlLowSupplyNotice();
    assert(meshService.sent.size() == 2 && last() == "!abcdef01: Low supply voltage. Hibernation possible.");
    for (const auto &sent : meshService.sent)
        assert(sent.packet.channel == 2 && !sent.packet.want_ack);
}

meshtastic_MeshPacket primarySpam(uint32_t id, uint32_t from=0x12345678)
{
    auto p=packet("same payload",id,from);
    p.channel=0;
    p.transport_mechanism=meshtastic_MeshPacket_TransportMechanism_TRANSPORT_LORA;
    return p;
}
void test_guard_control_scope_status_clear_and_daily()
{
    reset(); TestModule m;
    assert(legionTrafficGuardStatus().mode==legion::GuardMode::Observe);
    apcCommand(m,"/guard on !abcdef02",1);
    assert(meshService.sent.empty());
    auto wrong=packet("/guard on !abcdef01",2);wrong.channel=0;
    m.handleReceived(wrong);Time::now+=10000;m.runOnce();
    assert(legionTrafficGuardStatus().mode==legion::GuardMode::Observe && meshService.sent.empty());
    apcCommand(m,"/guard on !abcdef01",3);
    assert(last().find("SPAM:ON Q:0")!=std::string::npos);
    for(uint32_t id=100;id<106;++id) {
        auto p=primarySpam(id);
        assert(legionTrafficAllowReceived(p,RX_SRC_RADIO)==(id<105));
    }
    const auto before=legionTrafficGuardStatus();
    apcCommand(m,"/guard status !abcdef01",4);
    assert(last().find("SPAM:ON Q:1")!=std::string::npos);
    const auto after=legionTrafficGuardStatus();
    assert(before.fresh==after.fresh && before.dropped==after.dropped);
    apcCommand(m,"/guard on !abcdef01",5); // Idempotent ON keeps the quarantine.
    assert(legionTrafficGuardStatus().active==1);
    apcCommand(m,"/spamlist !abcdef01",6);
    assert(last().find("unsigned repeat")!=std::string::npos && last().size()<=199);
    auto *n=database.getOrCreateMeshNode(0x12345678);n->bitfield|=16;
    config.lora.ignore_incoming_count=1;config.lora.ignore_incoming[0]=n->num;
    const auto saves=database.saveCalls;
    apcCommand(m,"/guard clear !abcdef01 !12345678",7);
    assert(last().find("manual ignore:ON (unchanged)")!=std::string::npos);
    assert(nodeInfoLiteIsIgnored(database.getMeshNode(0x12345678)) && config.lora.ignore_incoming_count==1);
    assert(legionTrafficGuardStatus().active==0 && database.saveCalls==saves);
    apcCommand(m,"/guard observe !abcdef01",8);
    for(uint32_t id=200;id<206;++id) assert(legionTrafficAllowReceived(primarySpam(id),RX_SRC_RADIO));
    Time::now=uint32_t(legion::DailySchedule::DAY_MS);
    // The prior simulated quarantine has expired; create fresh evidence for the daily report.
    for(uint32_t id=300;id<306;++id) assert(legionTrafficAllowReceived(primarySpam(id),RX_SRC_RADIO));
    m.runOnce();
    assert(last().find("DAILY\nAPC:OFF\nSPAM:OBSERVE simQ:1")!=std::string::npos);
    apcCommand(m,"/guard on !abcdef01",9);
    for(uint32_t id=400;id<406;++id) legionTrafficAllowReceived(primarySpam(id),RX_SRC_RADIO);
    Time::monotonic=2*legion::DailySchedule::DAY_MS;
    m.runOnce();
    assert(last().find("SPAM:ON Q:1")!=std::string::npos);
    apcCommand(m,"/guard off !abcdef01",10);
    assert(legionTrafficGuardStatus().mode==legion::GuardMode::Off && !legionTrafficGuardStatus().active);
    for(auto bad:{"/guard !abcdef01", "/guard clear !abcdef01", "/guard clear !abcdef01 !abcdef01", "/guard on !abcdef01 extra", "/spamlist !abcdef01 0"}) {
        const auto r=legion::parseControl((const uint8_t*)bad,std::strlen(bad),ownNode);
        assert(!r.valid);
    }
}
void test_guard_router_bridge_queue_identity_and_context()
{
    reset();
    legionTrafficSetGuard(legion::GuardMode::On);
    auto queued=primarySpam(100);
    assert(legionTrafficAllowReceived(queued,RX_SRC_RADIO));
    legionTrafficTagOutgoing(&queued);
    queued.which_payload_variant=meshtastic_MeshPacket_encrypted_tag; // Metadata must survive encryption.
    for(uint32_t id=101;id<106;++id) legionTrafficAllowReceived(primarySpam(id),RX_SRC_RADIO);
    assert(!legionTrafficAllowQueued(&queued));
    assert(!legionTrafficAllowRelay(primarySpam(100))); // Duplicate fast path reuses the verdict.
    auto local=primarySpam(1);local.from=ownNode;
    assert(legionTrafficAllowReceived(local,RX_SRC_RADIO));
    auto secondary=primarySpam(1);secondary.channel=1;
    assert(legionTrafficAllowReceived(secondary,RX_SRC_RADIO));
    auto unicast=primarySpam(1);unicast.to=0x98765432;
    assert(legionTrafficAllowReceived(unicast,RX_SRC_RADIO));
    assert(legionTrafficAllowReceived(primarySpam(900),RX_SRC_USER));
    auto signedPacket=primarySpam(901);signedPacket.xeddsa_signed=true;
    auto *n=database.getOrCreateMeshNode(signedPacket.from);n->public_key.size=32;n->public_key.bytes[0]=55;
    assert(legionTrafficAllowReceived(signedPacket,RX_SRC_RADIO));
    assert(legionTrafficAllowRelay(signedPacket));
    legionTrafficForget(&queued);
    assert(legionTrafficAllowQueued(&queued));
    queued=primarySpam(200,0x98765432);
    {LegionTrafficPacketLease lease(&queued);}
    assert(legionTrafficAllowQueued(&queued));
    ++radioGeneration;
    assert(legionTrafficGuardStatus().mode==legion::GuardMode::Off && !legionTrafficGuardStatus().active);
    legionTrafficSetGuard(legion::GuardMode::On);
    ++channels.entries[0].settings.psk.bytes[0];
    assert(legionTrafficGuardStatus().mode==legion::GuardMode::Off);
    legionTrafficSetGuard(legion::GuardMode::On);
    config.device.role=1;
    assert(legionTrafficGuardStatus().mode==legion::GuardMode::Off);
}
void test_rf_bridge_protected_nodeinfo_retry_fault_and_plan_change()
{
    reset(); TestModule m;
    apcCommand(m,"/apc on !abcdef01",1);
    apcSamples(m,1800,3700);
    assert(legionApcControlSnapshot().state==legion::ApcState::Conserve);
    auto p=primarySpam(500);p.decoded.portnum=meshtastic_PortNum_POSITION_APP;
    legionTrafficTagOutgoing(&p);
    assert(legionTrafficTxPower(&p,27)==24 && legionTrafficTxPlanCurrent(&p,27));
    // OFF between CAD and TX must force a fresh nominal-power scan.
    legionApcDisarm();assert(!legionTrafficTxPlanCurrent(&p,27));
    assert(legionTrafficTxPower(&p,27)==27);
    legionTrafficForget(&p);
    apcCommand(m,"/apc on !abcdef01",2);apcSamples(m,1800,3700);
    p=primarySpam(501);p.decoded.portnum=meshtastic_PortNum_NODEINFO_APP;
    legionTrafficTagOutgoing(&p);assert(legionTrafficTxPower(&p,27)==27);
    legionTrafficTxStarted(&p);legionTrafficTxEnded(&p,false);legionTrafficForget(&p);
    ++p.id;legionTrafficTagOutgoing(&p);assert(legionTrafficTxPower(&p,27)==27);
    legionTrafficTxStarted(&p);legionTrafficTxEnded(&p,true);legionTrafficForget(&p);
    ++p.id;legionTrafficTagOutgoing(&p);assert(legionTrafficTxPower(&p,27)==24);
    legionTrafficTxStarted(&p);legionTrafficTxEnded(&p,true);legionTrafficForget(&p);
    legionTrafficTagOutgoing(&p);assert(legionTrafficTxPower(&p,27)==27); // Locally sent packet repeated.
    legionTrafficForget(&p);
    ++p.id;p.decoded.payload.bytes[0]^=1;
    legionTrafficTagOutgoing(&p);assert(legionTrafficTxPower(&p,27)==27);legionTrafficForget(&p);
    p=primarySpam(510);p.channel=2;
    legionTrafficTagOutgoing(&p);assert(legionTrafficTxPower(&p,27)==27);legionTrafficForget(&p);
    p=primarySpam(511);p.from=ownNode;
    legionTrafficTagOutgoing(&p);assert(legionTrafficTxPower(&p,27)==27);legionTrafficForget(&p);
    p=primarySpam(512);p.which_payload_variant=meshtastic_MeshPacket_encrypted_tag;p.to=0x98765432;
    legionTrafficTagOutgoing(&p);assert(legionTrafficTxPower(&p,27)==24);
    legionTrafficPowerProgrammed(12,false);legionTrafficPowerProgrammed(15,true);
    legionTrafficPowerFallback(&p,27);
    assert(legionTrafficTxPlanCurrent(&p,27) && legionTrafficTxPower(&p,27)==27);
    assert(legionTrafficRfStatus().fault);legionTrafficForget(&p);
    apcCommand(m,"/apc off !abcdef01",3);assert(!legionTrafficRfStatus().fault);
}

void test_persistent_name_ignore_and_rotating_ids()
{
    reset();
    TestModule module;
    char list[176];
    deliver(module, "/ignore name !12345678 \"Example node\"");
    assert(meshService.sent.empty());
    deliver(module, "/ignore name !abcdef01 \"Example node\"", 2);
    assert(last().find("Ignored") != std::string::npos && !nameRuleFile.empty());
    const auto saved = nameRuleFile;

    auto announce = [](const std::string &name, uint32_t node) {
        std::string payload{static_cast<char>(0x12), static_cast<char>(name.size())};
        auto p = packet(payload + name, 3, node);
        p.decoded.portnum = meshtastic_PortNum_NODEINFO_APP;
        return p;
    };
    auto first = announce("Example node", 0x12345678);
    auto second = announce("Example node", 0x87654321);
    assert(!legionNameIgnoreDropsReceived(announce("example node", 0x12345678)));
    assert(legionNameIgnoreDropsReceived(first));
    assert(legionNameIgnoreDropsReceived(second));
    auto queued = packet("text", 4, second.from);
    assert(legionNameIgnoreDropsReceived(queued) && !legionTrafficAllowQueued(&queued));
    next();
    deliver(module, "/ignorelist names !abcdef01", 4);
    assert(last().find("Example node !87654321") != std::string::npos);

    database.knownSigner = second.from;
    assert(!legionNameIgnoreDropsReceived(queued));
    assert(legionNameIgnoreDropsReceived(second));
    assert(!legionNameIgnoreDropsReceived(queued));
    second.xeddsa_signed = true;
    assert(legionNameIgnoreDropsReceived(second) && !legionTrafficAllowQueued(&queued));
    database.knownSigner = 0; // The early filter may have seen the signature before NodeDB did.
    assert(legionNameIgnoreDropsReceived(announce("Forged rename", second.from)));
    assert(!legionTrafficAllowQueued(&queued));

    nameRuleSaveFails = true;
    next();
    deliver(module, "/unignorename !abcdef01 \"Example node\"", 5);
    assert(last().find("no change") != std::string::npos && nameRuleFile == saved);
    nameRuleSaveFails = false;
    next();
    deliver(module, "/unignore name !abcdef01 \"Example node\"", 6);
    assert(last().find("Unignored") != std::string::npos && legionTrafficAllowQueued(&queued));

    nameRuleFile = saved;
    legionLoadNameIgnores();
    legionFormatNameIgnores(1, list, sizeof(list));
    assert(std::strstr(list, "Example node"));
    assert(legionTrafficAllowQueued(&queued) && legionNameIgnoreDropsReceived(second));
    Time::now += 60 * 60 * 1000;
    assert(legionTrafficAllowQueued(&queued));
    assert(legionSetNameIgnored("Example node", false) == LegionIgnoreResult::Saved);
}

void test_scramble_is_immediate_targeted_and_does_not_extend()
{
    reset();
    TestModule module;
    auto p = packet("/scramble !abcdef01");
    p.channel = 0;
    assert(!legionControlTryScramble(p));
    assert(!legionControlTryScramble(packet("/scramble !12345678")));
    assert(!legionControlTryScramble(packet("/scramble !abcdef01 10")));
    p.channel = 2;
    p.to = ownNode;
    assert(!legionControlTryScramble(p));
    p.to = NODENUM_BROADCAST;
    assert(!legionScrambleDeadline());
    const auto wakeups = concurrency::mainDelay.interruptions;

    Time::now = UINT32_MAX - 1000;
    const auto expected = Time::now + 3600000u;
    assert(legionControlTryScramble(p));
    assert(legionScrambleDeadline() == expected);
    assert(meshService.sent.empty() && !legionTrafficAllowQueued(&p));
    Time::now += 500;
    assert(legionControlTryScramble(p) && legionScrambleDeadline() == expected);
    assert(concurrency::mainDelay.interruptions == wakeups + 1);
    legionStartHibernationNotice(101, false);
    assert(legionHibernationNoticeWaiting() && legionHibernationAllowsTx(101, true));
    assert(!legionHibernationAllowsTx(101, false) && !legionHibernationAllowsTx(102, true));
    legionFinishHibernationNotice(102);
    assert(legionHibernationNoticeWaiting());
    legionFinishHibernationNotice(101);
    assert(!legionHibernationNoticeWaiting() && !legionHibernationAllowsTx(101, true));
}

void test_073_parser_observation_and_watch_snapshots()
{
    reset();
    std::strcpy(owner.short_name, "AZTH");
    const auto parse = [](const std::string &text) {
        return legion::parseControl(reinterpret_cast<const uint8_t *>(text.data()), text.size(), ownNode, "AZTH");
    };
    for (const auto &s : {"/sys azth", "/hopstats AZTH", "/relays !abcdef01 8", "/zerohop AZTH recent",
                          "/zerohop AZTH 2 snr", "/zerohop AZTH 2 recent", "/watch add AZTH BIRD",
                          "/watch stats AZTH !12345678 4", "/watch list AZTH"})
        assert(parse(s).valid);
    for (const auto &s : {"/sys AZTH x", "/relays AZTH 9", "/zerohop AZTH 0 recent", "/zerohop AZTH recent 2",
                          "/watch add AZTH !abcdef01", "/watch list AZTH BIRD", "/watch stats AZTH BIRD 5",
                          "/watch add AZTH BIRD 1", "/watch reset AZTH", "/watch stats AZTH BIRD 65536"})
        assert(parse(s).command != legion::ControlCommand::None && !parse(s).valid);
    assert(parse("/watch list PSVR").command == legion::ControlCommand::None);
    TestModule module;
    std::strcpy(database.getOrCreateMeshNode(0x12345678)->short_name, "BIRD");
    next();
    deliver(module, "/watch add azth bird");
    assert(last().find("added (RAM only)") != std::string::npos);
    auto rf = packet("0123456789", 100, 0x12345678);
    rf.transport_mechanism = 1;
    rf.has_rx_rssi = true;
    rf.rx_rssi = -80;
    rf.rx_snr = 0;
    rf.decoded.portnum = meshtastic_PortNum_TELEMETRY_APP;
    module.observeMeshRx(rf, 0);
    module.observeLink(rf, 0);
    module.observeMeshRx(rf, 0); // Same packet ID is another physical frame.
    rf.from = ownNode;
    module.observeMeshRx(rf, 2); // RF copies of our origin also count.
    rf.from = 0x12345678;
    rf.via_mqtt = true;
    rf.relay_node = 0x55;
    module.observeMeshRx(rf, 2); // Gateway-marked frames received over RF count.
    module.observeLink(rf, 2);
    rf.transport_mechanism = 0;
    module.observeMeshRx(rf, 0); // Local API injection is excluded.
    rf.transport_mechanism = 1;
    database.transientRadio = true;
    module.observeMeshRx(rf, 0);
    module.observeLink(rf, 0);
    database.transientRadio = false;
    next();
    deliver(module, "/hopstats AZTH", 2);
    assert(last().find("RX:4") != std::string::npos && last().find("0:2 1:0 2:2") != std::string::npos);
    next();
    deliver(module, "/watch stats AZTH BIRD", 3);
    assert(last().find("RF:3 bytes:30") != std::string::npos && last().find("sigN:1 dec:2") != std::string::npos);
    module.observeMeshRx(rf, 2);
    module.observeLink(rf, 2);
    next();
    deliver(module, "/watch stats AZTH BIRD 2", 4);
    assert(last().find("Direct n:1") != std::string::npos && last().find("R:-80.0") != std::string::npos);
    const auto signal = last();
    next();
    deliver(module, "/watch stats AZTH BIRD 2", 5);
    assert(last() == signal);
    next();
    deliver(module, "/watch stats AZTH BIRD 3", 6, 0x87654321);
    assert(last().find("busy") != std::string::npos);
    next();
    deliver(module, "/watch reset AZTH BIRD", 7);
    assert(last().find("reset") != std::string::npos);
    next();
    deliver(module, "/watch stats AZTH BIRD 2", 8);
    assert(last().find("Snapshot expired") != std::string::npos);
    next();
    deliver(module, "/watch stats AZTH BIRD", 9);
    assert(last().find("RF:0 bytes:0") != std::string::npos);
    next();
    deliver(module, "/sys azth", 10);
    assert(last().find("SYS test") != std::string::npos && database.saveCalls == 0);
    ++radioGeneration;
    next();
    deliver(module, "/hopstats AZTH", 11);
    assert(last().find("RX:0") != std::string::npos);
    next();
    deliver(module, "/watch list AZTH", 12);
    assert(last().find("!12345678 BIRD") != std::string::npos);
    TestModule restarted;
    next();
    deliver(restarted, "/watch list AZTH", 13);
    assert(last().find("!12345678") == std::string::npos);
}

void test_073_relays_collisions_unknowns_and_context()
{
    reset();
    TestModule module;
    std::strcpy(database.getOrCreateMeshNode(0x11111155)->short_name, "ONE");
    std::strcpy(database.getOrCreateMeshNode(0x22222255)->short_name, "TWO");
    std::strcpy(database.getOrCreateMeshNode(0x33333300)->short_name, "ZERO");
    std::strcpy(database.getOrCreateMeshNode(0x444444ff)->short_name, "FF");
    auto rf = packet("x");
    rf.transport_mechanism = 1;
    rf.has_rx_rssi = true;
    for (uint8_t byte : {0x55, 0x55, 0xff, 0x22, 0x33, 0x44, 0x00}) {
        rf.relay_node = byte;
        module.observeMeshRx(rf, 2);
    }
    module.observeMeshRx(rf, -1);
    module.observeMeshRx(rf, 0);
    next();
    deliver(module, "/relays !abcdef01");
    assert(last().find("D:1 H?:1 R?:1") != std::string::npos && last().find("0x55 ambiguous 2") != std::string::npos);
    next();
    deliver(module, "/relays !abcdef01 2", 2, 0x87654321);
    assert(last().find("busy") != std::string::npos);
    next();
    deliver(module, "/relays !abcdef01 2", 3);
    assert(last().find("RL#") != std::string::npos);
    ++database.radioSlot; // A permanent slot change also resets observations.
    next();
    deliver(module, "/relays !abcdef01 2", 4);
    assert(last().find("Snapshot expired") != std::string::npos);
    next();
    deliver(module, "/relays !abcdef01", 5);
    assert(last().find("RX:0") != std::string::npos);
    assert(database.saveCalls == 0);
}

void test_073_zerohop_last_direct_sample_and_recent_order()
{
    reset();
    TestModule module;
    Time::now = 1000;
    addDirect(module, 0x11111111, 5);
    Time::now = 5000;
    addDirect(module, 0x22222222, -2);
    database.getMeshNode(0x11111111)->snr = 100; // A later DB value must not replace the witnessed signal.
    deliver(module, "/zerohop !abcdef01 recent");
    assert(last().find("RECENT") != std::string::npos && last().find("age:10s") != std::string::npos);
    assert(last().find("!22222222") < last().find("!11111111") && last().find("+5.00dB") != std::string::npos);
    next();
    deliver(module, "/zerohop !abcdef01 snr", 2);
    assert(last().find("!11111111") < last().find("!22222222"));
}

int main()
{
#define RUN(test)                                                                                                                \
    test();                                                                                                                      \
    std::cout << #test << " passed\n"
    RUN(test_parser_targets_and_utf8);
    RUN(test_073_parser_observation_and_watch_snapshots);
    RUN(test_073_relays_collisions_unknowns_and_context);
    RUN(test_073_zerohop_last_direct_sample_and_recent_order);
    RUN(test_message_queue_channel_and_duplicates);
    RUN(test_drakarys_command_and_rf_isolation);
    RUN(test_072_aliases_queries_and_peer_revalidation);
    RUN(test_072_permanent_arm_restart_and_save_failures);
    RUN(test_074_preferences_across_filesystem_repair);
    RUN(test_changed_keys_and_pending_destination);
    RUN(test_control_authorization_and_power);
    RUN(test_reboot_deadline_rollover_and_failure);
    RUN(test_zerohop_provenance_and_zero_snr);
    RUN(test_snapshot_pages_owner_expiry_and_utf8);
    RUN(test_directory_capacity_and_all_pages);
    RUN(test_ignore_union_persistence_and_idempotency);
    RUN(test_ignore_deferred_failure_capacity_and_individual_scope);
    RUN(test_gate_rollover_and_bounded_fuzz);
    RUN(test_trace_parser_and_authorization);
    RUN(test_trace_standard_request_and_asymmetric_routes);
    RUN(test_trace_correlation_and_deadline);
    RUN(test_trace_routing_errors_and_local_failure);
    RUN(test_trace_config_changes_and_busy);
    RUN(test_trace_pending_validation_and_bounded_output);
    RUN(test_boot_query_authorization_and_read_only_behavior);
    RUN(test_apc_authorization_modes_and_status_snapshots);
    RUN(test_apc_packet_exemptions_and_shadow_active_behavior);
    RUN(test_apc_configuration_changes_and_busy_context_disarm);
    RUN(test_apc_expired_capture_cannot_revive_after_clock_wrap);
    RUN(test_apc_commands_work_after_weeks_without_requests);
    RUN(test_trace_cooldown_does_not_revive_after_weeks);
    RUN(test_channel_parser_keys_names_and_secret_redaction);
    RUN(test_channel_creation_deletion_and_apc_backup_boundaries);
    RUN(test_channel_revalidation_capacity_failures_and_beacon_guard);
    RUN(test_components_are_targeted_read_only_and_preserve_apc_capture);
    RUN(test_daily_schedule_boot_anchor_window_and_wrap);
    RUN(test_daily_private_off_status_retry_and_no_backlog);
    RUN(test_daily_manual_priority_capture_and_busy_window);
    RUN(test_arm_and_disarm_use_the_private_control_gate);
    RUN(test_mesh_health_scoring_and_ack_provenance);
    RUN(test_mesh_health_estimates_match_rc2_and_keep_comparable_days);
    RUN(test_fixed_position_notice_conditions_repetition_and_recovery);
    RUN(test_fixed_position_notice_deferred_send_is_cancelled_on_correction);
    RUN(test_daily_split_retries_only_the_pending_part);
    RUN(test_hibernation_notices_stay_on_legionrf);
    RUN(test_guard_control_scope_status_clear_and_daily);
    RUN(test_guard_router_bridge_queue_identity_and_context);
    RUN(test_rf_bridge_protected_nodeinfo_retry_fault_and_plan_change);
    RUN(test_persistent_name_ignore_and_rotating_ids);
    RUN(test_scramble_is_immediate_targeted_and_does_not_extend);
}
