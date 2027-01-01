
import Foundation

@main
struct SwiftDemo {
    static func main() throws {
        let bus = try AITL64Bus()
        let cid = bus.mintConcept("SWIFT_NATIVE_M1")
        bus.publishBurst(domainID: 12, conceptID: cid, nuanceID: 512, parentRef: 0, inlineText: "SWIFT_OK")

        let packets = bus.pollBatch()
        assert(packets.count == 2, "Expected 2 packets in atomic burst")

        let decoded = AITL64Bus.decode(packets[0])
        let label = bus.lookupConcept(decoded.conceptID) ?? "UNKNOWN"

        var rawPayload = packets[1].littleEndian
        let text = withUnsafeBytes(of: &rawPayload) { ptr in
            String(decoding: ptr.prefix { $0 != 0 }, as: UTF8.self)
        }

        print("=========================================================================")
        print("  AITL-64 NATIVE SWIFT BINDING VERIFIED ON APPLE SILICON")
        print("=========================================================================")
        print(String(format: "  Header Register : 0x%016llX -> Domain=%u | Concept=#%u (%@) | State=0x%X",
                     packets[0], decoded.domainID, decoded.conceptID, label, decoded.execState))
        print(String(format: "  Burst Payload   : 0x%016llX -> \"%@\"", packets[1], text))
    }
}

