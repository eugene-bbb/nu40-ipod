import Foundation

/// Port of the PC `book_server.py` text pipeline:
/// decode (UTF-8 / CP949) -> normalise -> wrap into 38-unit display lines.
/// One unit = 8 px: ASCII is 1 unit, Hangul and other wide characters are 2.
enum TextWrapper {
    static let lineUnits = 38
    /// Bump when the wrapping rules change so cached line files are rebuilt.
    static let version = 1

    // MARK: Decoding

    /// Some TXT viewers prepend a binary header (magic + NUL padding).
    /// The text starts where 64 consecutive printable bytes begin.
    static func stripBinaryHeader(_ raw: Data) -> Data {
        guard raw.prefix(512).contains(0) else { return raw }
        func texty(_ c: UInt8) -> Bool { c == 9 || c == 10 || c == 13 || (c >= 0x20 && c < 0x7F) || c >= 0x80 }
        var run = 0
        for (i, c) in raw.prefix(20000).enumerated() {
            run = texty(c) ? run + 1 : 0
            if run >= 64 { return raw.dropFirst(i - 63) }
        }
        return raw
    }

    static func decode(_ raw: Data) -> String {
        var data = stripBinaryHeader(raw)
        if data.starts(with: [0xEF, 0xBB, 0xBF]) { data = data.dropFirst(3) }
        if let s = String(data: data, encoding: .utf8) { return s }
        let cp949 = String.Encoding(rawValue: CFStringConvertEncodingToNSStringEncoding(
            CFStringEncoding(CFStringEncodings.dosKorean.rawValue)))
        if let s = String(data: data, encoding: cp949) { return s }
        return String(decoding: data, as: UTF8.self)       // lossy last resort
    }

    // MARK: Wrapping

    static func charUnits(_ ch: Unicode.Scalar) -> Int {
        if ch == "\t" { return 2 }
        return ch.value < 0x80 ? 1 : 2                       // wide / ambiguous -> 2 to stay safe
    }

    private static func wrapParagraph(_ par: [Unicode.Scalar]) -> [String] {
        func str(_ s: ArraySlice<Unicode.Scalar>) -> String {
            var out = String.UnicodeScalarView()
            out.append(contentsOf: s)
            return String(out)
        }
        var lines: [String] = []
        var cur: [Unicode.Scalar] = []
        var units = 0
        var lastSpace = -1                                   // index in cur of the last space

        for ch in par {
            let u = charUnits(ch)
            if units + u > lineUnits {
                if ch == " " {
                    lines.append(str(cur[...]))
                    cur = []; units = 0; lastSpace = -1
                    continue
                }
                if lastSpace >= cur.count - 8 && lastSpace > 0 {   // break at a space near the end
                    lines.append(str(cur[0..<lastSpace]))
                    cur = Array(cur[(lastSpace + 1)...])
                    units = cur.reduce(0) { $0 + charUnits($1) }
                } else {
                    lines.append(str(cur[...]))
                    cur = []; units = 0
                }
                lastSpace = -1
            }
            if ch == " " {
                if cur.isEmpty { continue }                  // no leading space on a wrapped line
                lastSpace = cur.count
            }
            cur.append(ch)
            units += u
        }
        if !cur.isEmpty { lines.append(str(cur[...])) }
        return lines
    }

    static func buildLines(from rawText: String) -> [String] {
        var text = rawText
            .replacingOccurrences(of: "\r\n", with: "\n")
            .replacingOccurrences(of: "\r", with: "\n")
            .replacingOccurrences(of: "\u{3000}", with: " ")
        // The 0x03 byte ends a reply on the device link: never let one into the text.
        text.unicodeScalars.removeAll { $0.value < 0x20 && $0 != "\n" && $0 != "\t" }
        text = text.replacingOccurrences(of: "[ \\t]+\\n", with: "\n", options: .regularExpression)
        text = text.replacingOccurrences(of: "\\n{3,}", with: "\n\n", options: .regularExpression)

        var lines: [String] = []
        for rawPar in text.split(separator: "\n", omittingEmptySubsequences: false) {
            let par = rawPar.trimmingCharacters(in: .whitespacesAndNewlines)
            if par.isEmpty {
                if let last = lines.last, !last.isEmpty { lines.append("") }
            } else {
                lines.append(contentsOf: wrapParagraph(Array(par.unicodeScalars)))
            }
        }
        return lines
    }

    // MARK: Titles

    /// "[작가]_제목-abc123.txt" -> "제목 - 작가", cut to fit one menu line.
    static func displayTitle(fromFileName name: String) -> String {
        var stem = (name as NSString).deletingPathExtension.precomposedStringWithCanonicalMapping
        var author = ""
        if let m = stem.range(of: "^\\[(.+?)\\][\\s_+]*(.*)$", options: .regularExpression) {
            let whole = String(stem[m])
            if let close = whole.firstIndex(of: "]") {
                author = String(whole[whole.index(after: whole.startIndex)..<close])
                stem = String(whole[whole.index(after: close)...])
                    .trimmingCharacters(in: CharacterSet(charactersIn: " _+\t"))
            }
        }
        var title = stem.replacingOccurrences(of: "[-+\\s]*\\(?[A-Za-z]+\\d{3,}\\)?$", with: "", options: .regularExpression)
        title = title.replacingOccurrences(of: "[_+]+", with: " ", options: .regularExpression)
            .trimmingCharacters(in: .whitespaces)
        let full = author.isEmpty ? title : "\(title) - \(author)"
        return truncate(full.isEmpty ? name : full, units: lineUnits - 2)
    }

    static func truncate(_ text: String, units limit: Int) -> String {
        var out = String.UnicodeScalarView()
        var units = 0
        for ch in text.unicodeScalars {
            let u = charUnits(ch)
            if units + u > limit {
                return String(out) + ".."
            }
            out.append(ch)
            units += u
        }
        return String(out)
    }
}
