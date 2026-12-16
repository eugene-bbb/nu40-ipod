import Foundation
import NaturalLanguage

enum VocabLang: Int, Codable, CaseIterable, Identifiable {
    case en = 0, ja, zh, es, fr, de, ko, other

    var id: Int { rawValue }

    var name: String {
        switch self {
        case .en: return "영어"
        case .ja: return "일본어"
        case .zh: return "중국어"
        case .es: return "스페인어"
        case .fr: return "프랑스어"
        case .de: return "독일어"
        case .ko: return "한국어"
        case .other: return "기타"
        }
    }

    /// Vision text recognition languages
    var ocrLanguages: [String] {
        switch self {
        case .en: return ["en-US"]
        case .ja: return ["ja-JP"]
        case .zh: return ["zh-Hans", "zh-Hant"]
        case .es: return ["es-ES"]
        case .fr: return ["fr-FR"]
        case .de: return ["de-DE"]
        case .ko: return ["ko-KR"]
        case .other: return ["en-US"]
        }
    }

    var nlLanguage: NLLanguage? {
        switch self {
        case .en: return .english
        case .ja: return .japanese
        case .zh: return .simplifiedChinese
        case .es: return .spanish
        case .fr: return .french
        case .de: return .german
        case .ko: return .korean
        case .other: return nil
        }
    }

    /// Language code for Apple's on-device translation (nil = not translatable)
    var translationCode: String? {
        switch self {
        case .en: return "en"
        case .ja: return "ja"
        case .zh: return "zh-Hans"
        case .es: return "es"
        case .fr: return "fr"
        case .de: return "de"
        case .ko, .other: return nil
        }
    }

    var isCJK: Bool { self == .ja || self == .zh }
}

struct VocabWord: Codable, Identifiable, Equatable {
    var id: UInt32
    var lang: VocabLang
    var word: String
    var reading: String = ""
    var meaning: String
    var example: String = ""
    var collection: String
    // study progress: the device is the source of truth, this is its last report
    var state: Int = 0        // 0 new, 1 learning, 2 review
    var due: Int = 0
    var ivl: Int = 0
    var ease: Int = 2500
    var seen: Int = 0
    var lapses: Int = 0
    var star: Bool = false
    var weak: Bool = false    // in the wrong-answer notebook (stays until deleted)
    var wrongDay: Int = 0     // day number (days since 1970) of the last wrong answer
    var wrongCnt: Int = 0

    enum CodingKeys: String, CodingKey {
        case id, lang, word, reading, meaning, example, collection, state, due, ivl, ease, seen, lapses, star, weak, wrongDay, wrongCnt
    }

    var isMastered: Bool { state == 2 && ivl >= 21 }
}

extension VocabWord {
    init(from decoder: Decoder) throws {
        let c = try decoder.container(keyedBy: CodingKeys.self)
        id = try c.decode(UInt32.self, forKey: .id)
        lang = try c.decodeIfPresent(VocabLang.self, forKey: .lang) ?? .en
        word = try c.decode(String.self, forKey: .word)
        reading = try c.decodeIfPresent(String.self, forKey: .reading) ?? ""
        meaning = try c.decodeIfPresent(String.self, forKey: .meaning) ?? ""
        example = try c.decodeIfPresent(String.self, forKey: .example) ?? ""
        collection = try c.decodeIfPresent(String.self, forKey: .collection) ?? "내 단어"
        state = try c.decodeIfPresent(Int.self, forKey: .state) ?? 0
        due = try c.decodeIfPresent(Int.self, forKey: .due) ?? 0
        ivl = try c.decodeIfPresent(Int.self, forKey: .ivl) ?? 0
        ease = try c.decodeIfPresent(Int.self, forKey: .ease) ?? 2500
        seen = try c.decodeIfPresent(Int.self, forKey: .seen) ?? 0
        lapses = try c.decodeIfPresent(Int.self, forKey: .lapses) ?? 0
        star = try c.decodeIfPresent(Bool.self, forKey: .star) ?? false
        weak = try c.decodeIfPresent(Bool.self, forKey: .weak) ?? false
        wrongDay = try c.decodeIfPresent(Int.self, forKey: .wrongDay) ?? 0
        wrongCnt = try c.decodeIfPresent(Int.self, forKey: .wrongCnt) ?? 0
    }
}

extension String {
    /// Cut to at most `maxBytes` UTF-8 bytes without splitting a character.
    func utf8Truncated(_ maxBytes: Int) -> String {
        if utf8.count <= maxBytes { return self }
        var out = ""
        var n = 0
        for ch in self {
            let c = String(ch).utf8.count
            if n + c > maxBytes { break }
            out.append(ch)
            n += c
        }
        return out
    }
}
