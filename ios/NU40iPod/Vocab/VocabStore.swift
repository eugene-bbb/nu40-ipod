import Foundation
import Observation

/// The word library on the phone and its link to the device.
/// The whole library (enabled decks) is sent to the device ("VB/VD/VW/VE"); the device schedules the reviews
/// itself (new words per day, due reviews, Anki-style intervals) and reports the progress back ("VR/VS/VC").
@Observable
final class VocabStore {

    enum Sync: Equatable {
        case idle
        case sending(Double)
        case done(Int)
        case failed(String)
    }

    static let deviceLimit = 1000

    private(set) var words: [VocabWord] = []
    private(set) var disabledCollections: Set<String> = []

    // study plan (also editable on the device)
    var newPerDay: Int = 10 { didSet { if newPerDay != oldValue { configChanged() } } }
    var reviewCap: Int = 100 { didSet { if reviewCap != oldValue { configChanged() } } }
    var direction: Int = 0 { didSet { if direction != oldValue { configChanged() } } }      // 0 word->meaning, 1 meaning->word, 2 mixed

    private(set) var streak = 0
    private(set) var studiedToday = 0
    private(set) var correctToday = 0
    private(set) var newToday = 0
    private(set) var reviewToday = 0
    private(set) var deviceCount: Int? = nil
    private(set) var sync: Sync = .idle

    // MARK: internals
    @ObservationIgnored private var nextID: UInt32 = 1
    @ObservationIgnored private var libraryDirty = true
    @ObservationIgnored private weak var link: DeviceLink?
    @ObservationIgnored private var lines: [String] = []
    @ObservationIgnored private var sentLines = 0
    @ObservationIgnored private var ackedLines = 0
    @ObservationIgnored private var sendActive = false
    @ObservationIgnored private var endSent = false
    @ObservationIgnored private var lastActivity = Date()
    @ObservationIgnored private var pullPending = false
    @ObservationIgnored private var applyingDevice = false
    @ObservationIgnored private var pushWork: DispatchWorkItem?
    @ObservationIgnored private var saveWork: DispatchWorkItem?

    private struct Saved: Codable {
        var words: [VocabWord]
        var nextID: UInt32
        var disabled: Set<String>
        var newPerDay: Int?
        var reviewCap: Int?
        var direction: Int?
        var dirty: Bool?
        var streak: Int?
    }

    private var file: URL {
        let dir = FileManager.default.urls(for: .applicationSupportDirectory, in: .userDomainMask)[0]
        try? FileManager.default.createDirectory(at: dir, withIntermediateDirectories: true)
        return dir.appendingPathComponent("vocab.json")
    }

    init() {
        if let data = try? Data(contentsOf: file), let s = try? JSONDecoder().decode(Saved.self, from: data) {
            words = s.words
            nextID = max(s.nextID, (s.words.map(\.id).max() ?? 0) + 1)
            disabledCollections = s.disabled
            applyingDevice = true
            newPerDay = s.newPerDay ?? 10
            reviewCap = s.reviewCap ?? 100
            direction = s.direction ?? 0
            applyingDevice = false
            libraryDirty = s.dirty ?? true
            streak = s.streak ?? 0
        }
    }

    private func save() {
        saveWork?.cancel()
        let s = Saved(words: words, nextID: nextID, disabled: disabledCollections, newPerDay: newPerDay, reviewCap: reviewCap,
                      direction: direction, dirty: libraryDirty, streak: streak)
        if let data = try? JSONEncoder().encode(s) { try? data.write(to: file, options: .atomic) }
    }

    private func saveSoon() {
        saveWork?.cancel()
        let w = DispatchWorkItem { [weak self] in self?.save() }
        saveWork = w
        DispatchQueue.main.asyncAfter(deadline: .now() + 1, execute: w)
    }

    private func libraryChanged() {
        libraryDirty = true
        save()
        schedulePush()
    }

    private func configChanged() {
        if applyingDevice { return }
        saveSoon()
        if let link, link.isReady { link.send("VC \(newPerDay) \(reviewCap) \(direction)") }
    }

    /// Days since 1970 in local time (the same numbering the device uses).
    static func dayNumber(_ date: Date = Date()) -> Int {
        Int(floor((date.timeIntervalSince1970 + Double(TimeZone.current.secondsFromGMT(for: date))) / 86400.0))
    }

    // MARK: - Library

    var collections: [String] {
        var seen: [String] = []
        for w in words where !seen.contains(w.collection) { seen.append(w.collection) }
        return seen
    }

    func words(in collection: String) -> [VocabWord] { words.filter { $0.collection == collection } }
    func isEnabled(_ collection: String) -> Bool { !disabledCollections.contains(collection) }

    /// What the device gets: the words of the enabled decks.
    var enabledWords: [VocabWord] { words.filter { !disabledCollections.contains($0.collection) } }
    var overLimit: Bool { enabledWords.count > Self.deviceLimit }

    func setEnabled(_ on: Bool, collection: String) {
        if on { disabledCollections.remove(collection) } else { disabledCollections.insert(collection) }
        libraryChanged()
    }

    func add(_ new: [VocabWord]) {
        for var w in new {
            w.id = nextID
            nextID += 1
            words.append(w)
        }
        libraryChanged()
    }

    func update(_ w: VocabWord) {
        guard let i = words.firstIndex(where: { $0.id == w.id }) else { return }
        words[i] = w
        libraryChanged()
    }

    func delete(ids: Set<UInt32>) {
        words.removeAll { ids.contains($0.id) }
        libraryChanged()
    }

    /// Take a word out of (or put it into) the wrong-answer notebook, here and on the device.
    func setNote(_ on: Bool, ids: [UInt32]) {
        for id in ids {
            guard let i = words.firstIndex(where: { $0.id == id }) else { continue }
            words[i].weak = on
            link?.send("VN \(id) \(on ? 1 : 0)")
        }
        saveSoon()
    }

    func renameCollection(_ old: String, to new: String) {
        let n = new.trimmingCharacters(in: .whitespaces)
        guard !n.isEmpty, n != old, !collections.contains(n) else { return }
        for i in words.indices where words[i].collection == old { words[i].collection = n }
        if disabledCollections.remove(old) != nil { disabledCollections.insert(n) }
        libraryChanged()
    }

    func deleteCollection(_ name: String) {
        words.removeAll { $0.collection == name }
        disabledCollections.remove(name)
        libraryChanged()
    }

    func addStarter(_ pack: StarterPack) {
        add(pack.entries.map {
            VocabWord(id: 0, lang: pack.lang, word: $0.0, reading: $0.1, meaning: $0.2, example: $0.3, collection: pack.id)
        })
    }

    // MARK: - Device link

    func attach(to link: DeviceLink) {
        self.link = link
        link.onRequest("V") { [weak self] args in self?.handleV(args) }
        link.onRequest("VL") { [weak self] args in self?.deviceCount = Int(args.trimmingCharacters(in: .whitespaces)) }
        link.onRequest("VR") { [weak self] args in self?.mergeProgress(args) }
        link.onRequest("VS") { [weak self] args in self?.mergeStats(args) }
        link.onRequest("VC") { [weak self] args in self?.mergeConfig(args) }
        link.onDeviceReady { [weak self] in
            guard let self else { return }
            self.pullPending = true
            link.send("V PULL")                           // the device's progress first, then decide what to send
        }
    }

    private func handleV(_ args: String) {
        lastActivity = Date()
        if args.hasPrefix("READY") {
            pumpSend()
        } else if args.hasPrefix("ACK ") {
            ackedLines = Int(args.dropFirst(4).trimmingCharacters(in: .whitespaces)) ?? ackedLines
            if sendActive { sync = .sending(Double(ackedLines) / Double(max(lines.count, 1))) }
            pumpSend()
        } else if args.hasPrefix("DONE") {
            sendActive = false
            deviceCount = Int(args.dropFirst(4).trimmingCharacters(in: .whitespaces)) ?? lines.count
            sync = .done(deviceCount ?? 0)
            libraryDirty = false
            save()
            link?.send("V PULL")                          // the device matched old progress by id: fetch it
        } else if args.hasPrefix("PULLED") {
            guard pullPending else { return }
            pullPending = false
            if libraryDirty || deviceCount != min(enabledWords.count, Self.deviceLimit) { pushLibrary() }
        } else if args.hasPrefix("ERR") {
            sendActive = false
            sync = .failed(args.contains("full") ? "기기 저장 공간이 가득 찼어요" : "기기가 받다가 멈췄어요. 다시 시도해 주세요")
        }
    }

    private func mergeProgress(_ args: String) {
        let p = args.split(separator: " ").compactMap { Int($0) }
        guard p.count >= 10, let i = words.firstIndex(where: { Int($0.id) == p[0] }) else { return }
        words[i].state = p[1]
        words[i].due = p[2]
        words[i].ivl = p[3]
        words[i].ease = p[4]
        words[i].seen = p[5]
        words[i].lapses = p[6]
        words[i].star = (p[7] & 1) != 0
        words[i].weak = (p[7] & 2) != 0
        words[i].wrongDay = p[8]
        words[i].wrongCnt = p[9]
        saveSoon()
    }

    private func mergeStats(_ args: String) {
        let p = args.split(separator: " ").compactMap { Int($0) }
        guard p.count >= 5 else { return }
        streak = p[0]
        studiedToday = p[1]
        correctToday = p[2]
        newToday = p[3]
        reviewToday = p[4]
        saveSoon()
    }

    private func mergeConfig(_ args: String) {
        let p = args.split(separator: " ").compactMap { Int($0) }
        guard p.count >= 3 else { return }
        applyingDevice = true
        newPerDay = p[0]
        reviewCap = p[1]
        direction = p[2]
        applyingDevice = false
        saveSoon()
    }

    // MARK: - Sending the library

    private func schedulePush() {
        pushWork?.cancel()
        guard let link, link.isReady else { return }
        let w = DispatchWorkItem { [weak self] in self?.pushLibrary() }
        pushWork = w
        DispatchQueue.main.asyncAfter(deadline: .now() + 1.5, execute: w)
    }

    /// Send the library now (also used by the "send now" button).
    func pushLibrary() {
        guard let link, link.isReady else { sync = .failed("기기가 연결되어 있어야 해요"); return }
        if sendActive, Date().timeIntervalSince(lastActivity) < 20 { schedulePush(); return }
        let sep = "\u{1F}"
        func clean(_ s: String, _ n: Int) -> String {
            s.replacingOccurrences(of: "\n", with: " ").replacingOccurrences(of: sep, with: " ").utf8Truncated(n)
        }
        let decks = Array(collections.filter { isEnabled($0) }.enumerated())
        let deckIndex = Dictionary(uniqueKeysWithValues: decks.map { ($0.element, min($0.offset, 29)) })
        let list = Array(enabledWords.prefix(Self.deviceLimit))
        var out: [String] = []
        for (i, name) in decks.prefix(30) { out.append("VD \(i)\(sep)\(clean(name, 23))") }
        for w in list {
            out.append("VW \(w.id)\(sep)\(w.lang.rawValue)\(sep)\(deckIndex[w.collection] ?? 0)\(sep)\(clean(w.word, 30))\(sep)\(clean(w.reading, 30))\(sep)\(clean(w.meaning, 60))\(sep)\(clean(w.example, 70))")
        }
        lines = out
        sentLines = 0
        ackedLines = 0
        endSent = false
        sendActive = true
        lastActivity = Date()
        sync = .sending(0)
        link.send("VB \(list.count)")
        watchdog()
    }

    private func pumpSend() {
        guard sendActive, let link else { return }
        // device acks every 20 words; deck lines are not counted
        let deckLines = lines.prefix { $0.hasPrefix("VD ") }.count
        while sentLines < lines.count, sentLines - deckLines - ackedLines < 40 {
            link.send(lines[sentLines])
            sentLines += 1
        }
        if sentLines >= lines.count, !endSent {
            endSent = true
            link.send("VE")
        }
    }

    private func watchdog() {
        DispatchQueue.main.asyncAfter(deadline: .now() + 5) { [weak self] in
            guard let self, self.sendActive else { return }
            if Date().timeIntervalSince(self.lastActivity) > 20 {
                self.sendActive = false
                self.sync = .failed("기기에서 응답이 없어요. 연결을 확인하고 다시 시도해 주세요")
            } else {
                self.watchdog()
            }
        }
    }
}
