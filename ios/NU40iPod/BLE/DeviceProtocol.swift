import CoreBluetooth
import Foundation

/// GATT identifiers and message parsing. Keep in sync with docs/PROTOCOL.md.
enum DeviceProtocol {
    static let protoVersion = 1
    static let appVersion = "0.1.0"

    static let service = CBUUID(string: "5C1A0001-4E55-4034-8F0D-6970306F6430")
    static let rx      = CBUUID(string: "5C1A0002-4E55-4034-8F0D-6970306F6430")   // app -> device
    static let tx      = CBUUID(string: "5C1A0003-4E55-4034-8F0D-6970306F6430")   // device -> app

    static func parse(_ line: String) -> DeviceMessage {
        let parts = line.split(separator: " ", maxSplits: 3, omittingEmptySubsequences: true).map(String.init)
        guard let tag = parts.first else { return .unknown(line) }
        switch tag {
        case "HI":
            guard parts.count >= 3, let proto = Int(parts[2]) else { return .unknown(line) }
            return .hi(firmware: parts[1], proto: proto)
        case "BAT":
            guard parts.count >= 4,
                  let mv = Int(parts[1]), let pct = Int(parts[2]), let flags = Int(parts[3]) else { return .unknown(line) }
            return .battery(BatteryInfo(millivolts: mv, percent: min(max(pct, 0), 100), flags: flags))
        case "ACK":
            return .ack(parts.dropFirst().joined(separator: " "))
        case "ERR":
            return .error(parts.dropFirst().joined(separator: " "))
        default:
            return .unknown(line)
        }
    }
}

enum DeviceMessage {
    case hi(firmware: String, proto: Int)
    case battery(BatteryInfo)
    case ack(String)
    case error(String)
    case unknown(String)
}

struct BatteryInfo: Equatable {
    var millivolts: Int
    var percent: Int
    var flags: Int

    var usbConnected: Bool { flags & 1 != 0 }
    var charging: Bool { flags & 2 != 0 }
    var full: Bool { flags & 4 != 0 }
    var volts: Double { Double(millivolts) / 1000 }
}

/// Collects notification bytes and hands out complete `\n`-terminated UTF-8 lines.
struct LineBuffer {
    private var data = Data()

    mutating func append(_ chunk: Data) -> [String] {
        data.append(chunk)
        var lines: [String] = []
        while let idx = data.firstIndex(of: 0x0A) {
            let lineData = data[data.startIndex..<idx]
            data.removeSubrange(data.startIndex...idx)
            if let s = String(data: lineData, encoding: .utf8)?.trimmingCharacters(in: .whitespacesAndNewlines), !s.isEmpty {
                lines.append(s)
            }
        }
        if data.count > 4096 { data.removeAll() }      // garbage guard
        return lines
    }

    mutating func reset() { data.removeAll() }
}
