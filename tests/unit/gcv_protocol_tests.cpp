#include "titan/gcv_protocol.h"
#include <QCoreApplication>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <algorithm>
#include <cstdlib>
#include <iostream>

using apollo::titan::buildGcvReports;
using apollo::titan::GcvProbeAckDecoder;
using apollo::titan::parseActiveScriptMetadata;
namespace {
int checks{};
void check(bool okay, const char* message) {
    ++checks;
    if (!okay) { std::cerr << message << '\n'; std::exit(1); }
}
using Packet = std::array<std::uint8_t, 64>;
using AckPackets = std::array<Packet, 2>;

Packet usbPacket(const QJsonValue& value) {
    const auto bytes = QByteArray::fromHex(value.toString().toLatin1());
    check(bytes.size() == 64, "fixture has USB64 report length");
    Packet result{};
    std::copy(bytes.begin(), bytes.end(), result.begin());
    return result;
}

auto feed(GcvProbeAckDecoder& decoder, const AckPackets& packets, std::uint64_t start = 100'000'000) {
    check(!decoder.accept(packets[0], start), "first printf fragment never produces an acknowledgement");
    return decoder.accept(packets[1], start + 150'000);
}

void checkAckRejected(const AckPackets& packets, const char* message) {
    GcvProbeAckDecoder decoder;
    check(!feed(decoder, packets), message);
}
}

int main(int argc, char** argv) {
    QCoreApplication app(argc, argv);
    if (argc != 2) return 2;
    QFile file(QString::fromLocal8Bit(argv[1]));
    check(file.open(QIODevice::ReadOnly), "open sanitized hardware GCV fixtures");
    const auto document = QJsonDocument::fromJson(file.readAll());
    check(document.isObject(), "valid fixture JSON");
    const auto cases = document.object().value("cases").toArray();
    check(cases.size() == 42, "42 acknowledged real diagnostic payloads");
    AckPackets original{};
    for (const auto& item : cases) {
        const auto fixture = item.toObject();
        const auto payload = QByteArray::fromHex(fixture.value("payloadHex").toString().toLatin1());
        const auto bytes = std::span(reinterpret_cast<const std::uint8_t*>(payload.data()), payload.size());
        const auto reports = buildGcvReports(bytes);
        const auto expectedReports = fixture.value("outboundUsbReportsHex").toArray();
        check(reports.has_value(), "observed GCV payload is accepted");
        check(reports->size() == static_cast<std::size_t>(expectedReports.size()), "capture fragment count matches");
        for (int index = 0; index < expectedReports.size(); ++index) {
            const auto expected = usbPacket(expectedReports[index]);
            check((*reports)[index][0] == 0, "Windows report ID remains zero");
            check(std::equal(expected.begin(), expected.end(), (*reports)[index].begin() + 1),
                  "all outbound bytes match independently captured data with sanitized padding");
        }
        const auto ackReports = fixture.value("acknowledgementUsbReportsHex").toArray();
        check(ackReports.size() == 2, "captured APCV acknowledgement has two fragments");
        const AckPackets packets{usbPacket(ackReports[0]), usbPacket(ackReports[1])};
        original = packets;
        const auto expected = fixture.value("expectedAcknowledgement").toObject();
        GcvProbeAckDecoder decoder;
        const auto ack = feed(decoder, packets);
        check(ack.has_value(), "captured APCV acknowledgement decoded");
        check(ack->sequence == expected.value("sequence").toInt(), "acknowledged probe sequence");
        check(ack->length == expected.value("length").toInt(), "acknowledged byte length");
        check(ack->checksum == expected.value("checksum").toInt(), "acknowledged body checksum");
        check(ack->tail == expected.value("tail").toInt(), "acknowledged final byte crosses fragment boundaries");
        check(ack->okay && expected.value("okay").toInt() == 1, "GPC reported complete validated body");
        check(!decoder.accept(packets[1], 101'000'000), "consumed last fragment cannot emit duplicate acknowledgement");
    }

    check(!buildGcvReports({}), "empty GCV update rejected");
    std::array<std::uint8_t, 256> data{};
    check(!buildGcvReports(data), "GCV payload beyond documented 255-byte buffer rejected");
    for (unsigned index = 0; index < data.size(); ++index) data[index] = static_cast<std::uint8_t>(index * 37 + 11);
    const auto retained = data;
    for (unsigned length = 1; length <= 255; ++length) {
        const auto result = buildGcvReports(std::span(data).first(length));
        check(result && result->size() == (length + 59) / 60, "all valid lengths have bounded fragment count");
        for (unsigned index = 0; index < result->size(); ++index) {
            const auto& report = (*result)[index];
            check(report[0] == 0 && report[1] == 0x60 && report[2] == 0 && report[3] == length
                      && report[4] == index, "fixed Windows report header across every payload length");
            const auto useful = std::min(60u, length - index * 60);
            for (unsigned byte = 0; byte < useful; ++byte)
                check(report[5 + byte] == data[index * 60 + byte], "payload byte retained at correct fragment offset");
            check(std::all_of(report.begin() + 5 + useful, report.end(), [](auto byte) { return byte == 0; }),
                  "every byte beyond declared payload is zero");
        }
    }
    check(data == retained, "report builder does not alter the caller's payload");

    GcvProbeAckDecoder decoder;
    check(!decoder.accept(original[1], 1), "orphan printf tail rejected");
    decoder.accept(original[0], 10'000'000);
    check(!decoder.accept(original[1], 16'000'001), "stale printf fragments rejected");
    decoder.accept(original[0], 20'000'000);
    check(!decoder.accept(original[1], 19'000'000), "backwards monotonic time rejected");
    decoder.accept(original[0], 30'000'000);
    check(!decoder.accept(std::span(original[1]).first(63), 30'100'000), "short report resets printf assembly");
    check(!decoder.accept(original[1], 30'200'000), "short report leaves no partial acknowledgement");
    decoder.accept(original[0], 40'000'000);
    auto unrelated = original[0]; unrelated[0] = 0x13;
    check(!decoder.accept(unrelated, 40'100'000), "monitor report is not a printf acknowledgement");
    check(decoder.accept(original[1], 40'200'000).has_value(), "unrelated monitor reports may interleave");
    decoder.accept(original[0], 50'000'000); decoder.reset();
    check(!decoder.accept(original[1], 50'100'000), "explicit reset clears partial acknowledgement");

    auto bad = original; bad[0][2] = 60;
    checkAckRejected(bad, "different printf payload length rejected");
    bad = original; bad[1][1] = 1;
    checkAckRejected(bad, "nonzero big-endian high length byte rejected");
    bad = original; bad[1][3] = 2;
    checkAckRejected(bad, "unexpected fragment index rejected");
    bad = original; bad[0][4] = 4;
    checkAckRejected(bad, "different printf argument count rejected");
    bad = original; bad[0][25] = 'X';
    checkAckRejected(bad, "different or malformed format string rejected without evaluation");
    bad = original; bad[1][4] = 'x';
    checkAckRejected(bad, "missing terminal NUL rejected");
    bad = original; bad[0][8] = 2;
    checkAckRejected(bad, "nonboolean acknowledgement status rejected");
    bad = original; bad[0][11] = 1;
    checkAckRejected(bad, "tail outside byte range rejected");
    bad = original; bad[0][17] = 0xff;
    checkAckRejected(bad, "oversized acknowledgement length rejected");
    bad = original; bad[0][20] = 15;
    checkAckRejected(bad, "undersized APCV body length rejected");
    bad = original; bad[0][22] = 1;
    checkAckRejected(bad, "sequence outside APCV uint16 range rejected");
    bad = original; bad[0][13] = 1;
    checkAckRejected(bad, "impossible body checksum rejected");
    bad = original; bad[0][8] = 0;
    const auto negative = feed(decoder, bad);
    check(negative && !negative->okay, "well-formed negative acknowledgement is reported as a failure");
    bad = original; std::fill(bad[1].begin() + 5, bad[1].end(), 0xff);
    check(feed(decoder, bad).has_value(), "incoming padding is ignored beyond declared payload bytes");
    check(feed(decoder, original).has_value(), "decoder recovers after malformed messages");

    // Actual startup-wire-01.pcap frame57 from the user-confirmed active slot3.
    // Bytes beyond the declared payload are captured padding, never metadata.
    const auto metadataReport=usbPacket("110021000301006a9f2eb441706f6c6c6f204743562050726f626500010041706f6c6c6f004000008001124c8000c4d28000c4ea000002000000001a00003eca");
    const auto metadata=parseActiveScriptMetadata(metadataReport);
    check(metadata.has_value(), "actual active-script report has observed format");
    check(metadata->slot==3 && metadata->title=="Apollo GCV Probe" && metadata->majorVersion==1 &&
          metadata->minorVersion==0 && metadata->author=="Apollo", "runtime identity matches actual active receive-only probe");
    auto paddedMetadata=metadataReport;
    std::fill(paddedMetadata.begin()+37,paddedMetadata.end(),0xff);
    check(parseActiveScriptMetadata(paddedMetadata).has_value(), "metadata padding ignored outside declared payload");
    auto opaqueMetadata=metadataReport;
    std::fill(opaqueMetadata.begin()+7,opaqueMetadata.begin()+11,0xff);
    check(parseActiveScriptMetadata(opaqueMetadata).has_value(), "unknown four-byte field stays uninterpreted");
    check(!parseActiveScriptMetadata(std::span(metadataReport).first(63)), "short USB runtime report rejected");
    for(int scenario=0;scenario<17;++scenario) {
        auto invalid=metadataReport;
        switch(scenario) {
        case 0: invalid[0]=0x13; break;
        case 1: invalid[1]=1; break;
        case 2: invalid[2]=12; break;
        case 3: invalid[2]=61; break;
        case 4: invalid[3]=1; break;
        case 5: invalid[4]=0; break;
        case 6: invalid[4]=10; break;
        case 7: invalid[5]=2; break;
        case 8: invalid[6]=1; break;
        case 9: invalid[11]=0; break;
        case 10: invalid[11]=31; break;
        case 11: invalid[11]=128; break;
        case 12: std::fill(invalid.begin()+11,invalid.begin()+37,'A'); break;
        case 13: invalid[30]=0; break;
        case 14: invalid[36]='A'; break;
        case 15: invalid[2]=34; break;
        case 16: invalid[2]=25; break;
        }
        check(!parseActiveScriptMetadata(invalid), "malformed or unsupported runtime metadata rejected");
    }
    check(parseActiveScriptMetadata(metadataReport).has_value(), "stateless metadata parser recovers after invalid reports");
    std::cout << checks << " GCV protocol checks passed\n";
}
