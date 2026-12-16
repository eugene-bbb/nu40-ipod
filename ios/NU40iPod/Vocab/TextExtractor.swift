import UIKit
import Vision
import NaturalLanguage

/// Photo of a page -> text (Vision OCR) -> candidate words (NaturalLanguage) -> reading (pinyin / kana).
enum TextExtractor {

    struct Candidate: Identifiable {
        let id = UUID()
        var text: String
        var count: Int
        var example: String
        var meaning = ""
        var selected = true
    }

    // MARK: OCR
    static func recognize(images: [UIImage], lang: VocabLang) async throws -> String {
        try await Task.detached(priority: .userInitiated) {
            var pages: [String] = []
            for image in images {
                guard let cg = image.cgImage else { continue }
                let request = VNRecognizeTextRequest()
                request.recognitionLevel = .accurate
                request.usesLanguageCorrection = true
                request.recognitionLanguages = lang.ocrLanguages
                let handler = VNImageRequestHandler(cgImage: cg, orientation: Self.cgOrientation(image.imageOrientation), options: [:])
                try handler.perform([request])
                let obs = (request.results ?? []).sorted {
                    // top to bottom, then left to right (Vision's origin is bottom-left)
                    abs($0.boundingBox.midY - $1.boundingBox.midY) > 0.012 ? $0.boundingBox.midY > $1.boundingBox.midY
                                                                           : $0.boundingBox.minX < $1.boundingBox.minX
                }
                pages.append(obs.compactMap { $0.topCandidates(1).first?.string }.joined(separator: "\n"))
            }
            return pages.joined(separator: "\n")
        }.value
    }

    private static func cgOrientation(_ o: UIImage.Orientation) -> CGImagePropertyOrientation {
        switch o {
        case .up: return .up
        case .down: return .down
        case .left: return .left
        case .right: return .right
        case .upMirrored: return .upMirrored
        case .downMirrored: return .downMirrored
        case .leftMirrored: return .leftMirrored
        case .rightMirrored: return .rightMirrored
        @unknown default: return .up
        }
    }

    // MARK: Words
    private static let englishStopwords: Set<String> = [
        "the", "and", "for", "are", "but", "not", "you", "all", "any", "can", "had", "her", "was", "one", "our", "out", "has",
        "his", "how", "its", "may", "new", "now", "old", "see", "two", "way", "who", "did", "get", "let", "put", "say", "she",
        "too", "use", "that", "with", "have", "this", "will", "your", "from", "they", "been", "were", "what", "when", "which",
        "their", "there", "would", "about", "could", "should", "these", "those", "than", "then", "them", "into", "also", "such",
        "some", "more", "most", "other", "only", "just", "over", "very", "much", "many", "each", "does", "done", "being", "because",
    ]
    private static let chineseStop: Set<String> = ["的", "了", "是", "在", "和", "不", "有", "这", "那", "我", "你", "他", "她", "吗", "呢", "吧"]

    static func candidates(from text: String, lang: VocabLang) -> [Candidate] {
        guard !text.isEmpty else { return [] }
        let range = text.startIndex..<text.endIndex

        // sentences, to use as examples
        var sentences: [String] = []
        let st = NLTokenizer(unit: .sentence)
        st.string = text
        if let l = lang.nlLanguage { st.setLanguage(l) }
        st.enumerateTokens(in: range) { r, _ in
            let s = text[r].replacingOccurrences(of: "\n", with: lang.isCJK ? "" : " ").trimmingCharacters(in: .whitespaces)
            if !s.isEmpty { sentences.append(s) }
            return true
        }

        let tagger = NLTagger(tagSchemes: [.lexicalClass, .lemma])
        tagger.string = text
        if let l = lang.nlLanguage { tagger.setLanguage(l, range: range) }
        let wanted: Set<NLTag> = [.noun, .verb, .adjective, .adverb]

        var counts: [String: Int] = [:]
        var surfaceOf: [String: String] = [:]
        var order: [String] = []

        tagger.enumerateTags(in: range, unit: .word, scheme: .lexicalClass, options: [.omitWhitespace, .omitPunctuation, .omitOther]) { tag, r in
            let surface = String(text[r])
            // when the language has no lexical classes, accept every token
            if let tag, !wanted.contains(tag), tag != .otherWord { return true }
            var base = surface
            if let lemma = tagger.tag(at: r.lowerBound, unit: .word, scheme: .lemma).0?.rawValue, !lemma.isEmpty { base = lemma }
            if lang != .ja && lang != .zh && lang != .ko { base = base.lowercased() }
            guard accept(base, lang: lang) else { return true }
            if counts[base] == nil { order.append(base); surfaceOf[base] = surface }
            counts[base, default: 0] += 1
            return true
        }

        return order
            .map { base -> Candidate in
                let surface = surfaceOf[base] ?? base
                let sentence = sentences.first { $0.localizedCaseInsensitiveContains(surface) || $0.localizedCaseInsensitiveContains(base) } ?? ""
                return Candidate(text: base, count: counts[base] ?? 1, example: cut(sentence, to: 70))
            }
            .sorted { $0.count != $1.count ? $0.count > $1.count : $0.text < $1.text }
    }

    private static func accept(_ w: String, lang: VocabLang) -> Bool {
        switch lang {
        case .en, .es, .fr, .de, .other:
            let letters = w.unicodeScalars.filter { CharacterSet.letters.contains($0) }.count
            guard letters >= 3, letters == w.unicodeScalars.filter({ $0 != "'" && $0 != "-" }).count else { return false }
            return !(lang == .en && englishStopwords.contains(w))
        case .ja:
            let scalars = Array(w.unicodeScalars)
            if scalars.count == 1, (0x3040...0x309F).contains(Int(scalars[0].value)) { return false }     // a lone hiragana: particle
            return scalars.contains { CharacterSet.letters.contains($0) }
        case .zh:
            return !chineseStop.contains(w) && w.unicodeScalars.contains { (0x4E00...0x9FFF).contains(Int($0.value)) }
        case .ko:
            return w.count >= 2
        }
    }

    private static func cut(_ s: String, to bytes: Int) -> String {
        if s.utf8.count <= bytes { return s }
        return s.utf8Truncated(bytes - 3) + "..."
    }

    // MARK: Reading
    static func reading(for word: String, lang: VocabLang) -> String {
        switch lang {
        case .zh:
            let r = word.applyingTransform(.mandarinToLatin, reverse: false) ?? ""
            return r == word ? "" : r
        case .ja:
            guard word.unicodeScalars.contains(where: { (0x4E00...0x9FFF).contains(Int($0.value)) }) else { return "" }    // kana only: no reading needed
            let ns = word as NSString
            guard let tok = CFStringTokenizerCreate(nil, word as CFString, CFRangeMake(0, ns.length),
                                                    kCFStringTokenizerUnitWordBoundary, Locale(identifier: "ja") as CFLocale) else { return "" }
            var romaji = ""
            while CFStringTokenizerAdvanceToNextToken(tok) != [] {
                if let l = CFStringTokenizerCopyCurrentTokenAttribute(tok, kCFStringTokenizerAttributeLatinTranscription) as? String {
                    romaji += l
                }
            }
            return romaji.applyingTransform(.latinToHiragana, reverse: false) ?? ""
        default:
            return ""
        }
    }
}
