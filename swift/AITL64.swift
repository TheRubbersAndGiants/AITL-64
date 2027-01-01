
import Foundation
import AppKit
import Darwin

public struct DecodedThought: Sendable {
    public let domainID: UInt16
    public let conceptID: UInt16
    public let nuanceID: UInt32
    public let parentRef: UInt16
    public let execState: UInt8

    @inlinable
    public init(domainID: UInt16, conceptID: UInt16, nuanceID: UInt32, parentRef: UInt16, execState: UInt8) {
        self.domainID = domainID
        self.conceptID = conceptID
        self.nuanceID = nuanceID
        self.parentRef = parentRef
        self.execState = execState
    }
}

public final class AITL64Bus {
    public static let stateLearnConcept: UInt8 = 0xD
    public static let stateChainNext: UInt8    = 0xE
    public static let stateCommitFinal: UInt8  = 0xF

    private let handle: UnsafeMutableRawPointer

    private typealias FnInit = @convention(c) () -> Bool
    private typealias FnPublish = @convention(c) (UInt64) -> Void
    private typealias FnPublishBurst = @convention(c) (UInt64, UInt64) -> Void
    private typealias FnSubscribe = @convention(c) () -> UInt64
    private typealias FnPollBatch = @convention(c) (UnsafeMutablePointer<UInt64>, UnsafeMutablePointer<UInt64>, Int) -> Int
    private typealias FnMintConcept = @convention(c) (UnsafePointer<CChar>, UnsafePointer<Float>?) -> UInt16
    private typealias FnLookupConcept = @convention(c) (UInt16, UnsafeMutablePointer<CChar>) -> Bool
    private typealias FnPackBytes8 = @convention(c) (UnsafePointer<CChar>) -> UInt64

    private let cInit: FnInit
    private let cPublish: FnPublish
    private let cPublishBurst: FnPublishBurst
    private let cSubscribe: FnSubscribe
    private let cPollBatch: FnPollBatch
    private let cMintConcept: FnMintConcept
    private let cLookupConcept: FnLookupConcept
    private let cPackBytes8: FnPackBytes8

    private var cursor: UInt64 = 0

    public init(dylibPath: String? = nil) throws {
        let candidates = [
            dylibPath,
            "./libaitl64.dylib",
            "./build/libaitl64.dylib",
            "../libaitl64.dylib",
            "../build/libaitl64.dylib"
        ].compactMap { $0 }

        guard let found = candidates.first(where: { FileManager.default.fileExists(atPath: $0) }),
              let ptr = dlopen(found, RTLD_NOW | RTLD_LOCAL) else {
            throw NSError(domain: "AITL64", code: 1, userInfo: [NSLocalizedDescriptionKey: "Could not locate or load libaitl64.dylib"])
        }
        self.handle = ptr

        func bind<T>(_ name: String, as type: T.Type) -> T {
            unsafeBitCast(dlsym(ptr, name)!, to: type)
        }

        self.cInit          = bind("aitl_shm_init", as: FnInit.self)
        self.cPublish       = bind("aitl_shm_publish", as: FnPublish.self)
        self.cPublishBurst  = bind("aitl_shm_publish_burst", as: FnPublishBurst.self)
        self.cSubscribe     = bind("aitl_shm_subscribe", as: FnSubscribe.self)
        self.cPollBatch     = bind("aitl_shm_poll_batch", as: FnPollBatch.self)
        self.cMintConcept   = bind("aitl_shm_mint_shared_concept", as: FnMintConcept.self)
        self.cLookupConcept = bind("aitl_shm_lookup_shared_concept", as: FnLookupConcept.self)
        self.cPackBytes8    = bind("aitl_pack_bytes8", as: FnPackBytes8.self)

        guard self.cInit() else {
            throw NSError(domain: "AITL64", code: 2, userInfo: [NSLocalizedDescriptionKey: "Failed to initialize POSIX shared memory bus"])
        }
        self.cursor = self.cSubscribe()
    }

    deinit {
        dlclose(handle)
    }

    @inlinable
    public static func encode(domainID: UInt16, conceptID: UInt16, nuanceID: UInt32, parentRef: UInt16 = 0, execState: UInt8 = 0xF) -> UInt64 {
        return (UInt64(domainID  & 0xFFF)   << 0)  |
               (UInt64(conceptID & 0xFFFF)  << 12) |
               (UInt64(nuanceID  & 0xFFFFF) << 28) |
               (UInt64(parentRef & 0xFFF)   << 48) |
               (UInt64(execState & 0xF)     << 60)
    }

    @inlinable
    public static func decode(_ pkt: UInt64) -> DecodedThought {
        return DecodedThought(
            domainID:  UInt16((pkt >> 0)  & 0xFFF),
            conceptID: UInt16((pkt >> 12) & 0xFFFF),
            nuanceID:  UInt32((pkt >> 28) & 0xFFFFF),
            parentRef: UInt16((pkt >> 48) & 0xFFF),
            execState: UInt8((pkt >> 60)  & 0xF)
        )
    }

    public func publish(domainID: UInt16, conceptID: UInt16, nuanceID: UInt32, parentRef: UInt16 = 0, execState: UInt8 = 0xF) {
        let pkt = Self.encode(domainID: domainID, conceptID: conceptID, nuanceID: nuanceID, parentRef: parentRef, execState: execState)
        cPublish(pkt)
    }

    public func publishBurst(domainID: UInt16, conceptID: UInt16, nuanceID: UInt32, parentRef: UInt16 = 0, inlineText: String) {
        let hdr = Self.encode(domainID: domainID, conceptID: conceptID, nuanceID: nuanceID, parentRef: parentRef, execState: Self.stateChainNext)
        let pay = inlineText.withCString { cPackBytes8($0) }
        cPublishBurst(hdr, pay)
    }

    public func pollBatch(maxCount: Int = 128) -> [UInt64] {
        var out = [UInt64](repeating: 0, count: maxCount)
        let count = out.withUnsafeMutableBufferPointer { ptr in
            cPollBatch(&cursor, ptr.baseAddress!, maxCount)
        }
        return Array(out.prefix(count))
    }

    public func mintConcept(_ label: String) -> UInt16 {
        return label.withCString { cMintConcept($0, nil) }
    }

    public func lookupConcept(_ id: UInt16) -> String? {
        var buf = [CChar](repeating: 0, count: 54)
        let found = buf.withUnsafeMutableBufferPointer { ptr in
            cLookupConcept(id, ptr.baseAddress!)
        }
        return found ? String(cString: buf) : nil
    }
}
    public static func triggerHaptic(execState: UInt8) {
        let pattern: NSHapticFeedbackManager.FeedbackPattern = (execState == 0xF) ? .levelChange : .generic
        NSHapticFeedbackManager.defaultPerformer.perform(pattern, performanceTime: .now)
    }
}