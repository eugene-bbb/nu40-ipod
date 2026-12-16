import Foundation
import Observation
import UIKit

enum RuleMode: Int, Codable, CaseIterable, Identifiable {
    case off = 0, all = 1, selected = 2
    var id: Int { rawValue }
    var title: String {
        switch self {
        case .off: return "끔"
        case .all: return "모두"
        case .selected: return "선택한 사람만"
        }
    }
}

struct AppRule: Codable, Identifiable, Equatable {
    var id: String            // bundle id, e.g. com.kakao.talk
    var name: String
    var mode: RuleMode = .off
    var seenOnce: Bool?        // a notification of this app has reached the device
}

struct SenderRule: Codable, Identifiable, Equatable {
    var id = UUID()
    var appId: String
    var name: String          // matched against the notification's title or subtitle
}

struct SeenNotification: Codable, Identifiable {
    var id = UUID()
    var date: Date
    var allowed: Bool
    var appId: String
    var appName: String
    var title: String
    var subtitle: String
    var message: String
}

struct DoNotDisturb: Codable, Equatable {
    var enabled = false
    var startMinutes = 23 * 60
    var endMinutes = 7 * 60
}

/// Notification filter. The device applies it (so it works without the app);
/// this store is where the rules are edited and kept, and it re-sends them to
/// the device whenever they change or the device reconnects.
@Observable
final class NotificationStore {

    private(set) var rules: [AppRule]
    private(set) var senders: [SenderRule] = []
    private(set) var seen: [SeenNotification] = []
    var dnd = DoNotDisturb() { didSet { if dnd != oldValue { changed() } } }
    /// What happens with apps that have no rule of their own (off or all).
    private(set) var other: RuleMode = .off

    @ObservationIgnored private weak var link: DeviceLink?
    @ObservationIgnored private var pushWork: DispatchWorkItem?

    /// iOS does not let an app list the other apps installed on the phone or
    /// read their notification settings, so this is a catalog of common apps.
    /// Any app that is not in it is added automatically when its first
    /// notification reaches the device.
    static let presets: [AppRule] = [
        ("com.kakao.talk", "카카오톡"), ("com.apple.MobileSMS", "메시지"), ("com.apple.mobilephone", "전화"),
        ("com.apple.facetime", "FaceTime"), ("com.burbn.instagram", "Instagram"), ("com.apple.mobilemail", "메일"),
        ("com.google.Gmail", "Gmail"), ("com.microsoft.Office.Outlook", "Outlook"),
        ("com.apple.mobilecal", "캘린더"), ("com.apple.reminders", "미리알림"), ("com.google.calendar", "Google 캘린더"),
        ("jp.naver.line", "LINE"), ("ph.telegra.Telegraph", "Telegram"), ("net.whatsapp.WhatsApp", "WhatsApp"),
        ("com.facebook.Messenger", "Messenger"), ("com.facebook.Facebook", "Facebook"),
        ("com.atebits.Tweetie2", "X"), ("com.toyopagroup.picaboo", "Snapchat"), ("com.zhiliaoapp.musically", "TikTok"),
        ("com.hammerandchisel.discord", "Discord"), ("com.tinyspeck.chatlyio", "Slack"),
        ("com.microsoft.skype.teams", "Teams"), ("us.zoom.videomeetings", "Zoom"),
        ("com.google.ios.youtube", "YouTube"), ("com.spotify.client", "Spotify"), ("com.netflix.Netflix", "Netflix"),
        ("com.nhncorp.NaverSearch", "네이버"), ("com.coupang.Coupang", "쿠팡"), ("viva.republica.toss", "토스"),
        ("com.towneers.www", "당근"), ("com.kakaobank.channel", "카카오뱅크"),
        ("com.apple.Passbook", "지갑"), ("com.apple.findmy", "나의 찾기"), ("com.linkedin.LinkedIn", "LinkedIn"),
        ("com.reddit.Reddit", "Reddit"),
    ].map { AppRule(id: $0.0, name: $0.1) }

    /// URL schemes used to find out which catalog apps are installed
    /// (UIApplication.canOpenURL; the schemes must also be listed under
    /// LSApplicationQueriesSchemes in Info.plist). System apps are always there.
    static let schemes: [String: String] = [
        "com.kakao.talk": "kakaotalk", "com.burbn.instagram": "instagram", "com.google.Gmail": "googlegmail",
        "com.microsoft.Office.Outlook": "ms-outlook", "com.google.calendar": "googlecalendar",
        "jp.naver.line": "line", "ph.telegra.Telegraph": "tg", "net.whatsapp.WhatsApp": "whatsapp",
        "com.facebook.Messenger": "fb-messenger", "com.facebook.Facebook": "fb", "com.atebits.Tweetie2": "twitter",
        "com.toyopagroup.picaboo": "snapchat", "com.zhiliaoapp.musically": "tiktok",
        "com.hammerandchisel.discord": "discord", "com.tinyspeck.chatlyio": "slack", "com.microsoft.skype.teams": "msteams",
        "us.zoom.videomeetings": "zoomus", "com.google.ios.youtube": "youtube", "com.spotify.client": "spotify",
        "com.netflix.Netflix": "nflx", "com.nhncorp.NaverSearch": "naversearchapp", "com.coupang.Coupang": "coupang",
        "viva.republica.toss": "supertoss", "com.towneers.www": "daangn", "com.kakaobank.channel": "kakaobank",
        "com.linkedin.LinkedIn": "linkedin", "com.reddit.Reddit": "reddit",
    ]
    static let systemApps: Set<String> = [
        "com.apple.MobileSMS", "com.apple.mobilephone", "com.apple.facetime", "com.apple.mobilemail",
        "com.apple.mobilecal", "com.apple.reminders", "com.apple.Passbook", "com.apple.findmy",
    ]

    private(set) var installed: Set<String> = []

    /// Look at which catalog apps are on this phone.
    func refreshInstalled() {
        var found = Self.systemApps
        for (id, scheme) in Self.schemes {
            if let url = URL(string: "\(scheme)://"), UIApplication.shared.canOpenURL(url) { found.insert(id) }
        }
        if found != installed { installed = found }
    }

    /// Only apps that are on this phone, were switched on, or sent a notification are listed.
    var visibleRules: [AppRule] {
        rules.filter { r in
            r.mode != .off || installed.contains(r.id) || r.seenOnce == true
                || !Self.presets.contains(where: { $0.id == r.id })
        }
    }

    private struct Saved: Codable {
        var rules: [AppRule]
        var senders: [SenderRule]
        var seen: [SeenNotification]
        var dnd: DoNotDisturb
        var other: Int?
    }

    private var file: URL {
        let dir = FileManager.default.urls(for: .applicationSupportDirectory, in: .userDomainMask)[0]
        try? FileManager.default.createDirectory(at: dir, withIntermediateDirectories: true)
        return dir.appendingPathComponent("notifications.json")
    }

    init() {
        rules = Self.presets
        if let data = try? Data(contentsOf: file), let s = try? JSONDecoder().decode(Saved.self, from: data) {
            rules = s.rules
            senders = s.senders
            seen = s.seen
            dnd = s.dnd
            other = RuleMode(rawValue: s.other ?? 0) ?? .off
            for p in Self.presets where !rules.contains(where: { $0.id == p.id }) { rules.append(p) }
        }
        refreshInstalled()
        NotificationCenter.default.addObserver(forName: UIApplication.didBecomeActiveNotification, object: nil, queue: .main) { [weak self] _ in
            self?.refreshInstalled()
        }
    }

    /// Receive "NF SEEN ..." reports and push the rules whenever the device is ready.
    func attach(to link: DeviceLink) {
        self.link = link
        link.onRequest("NF") { [weak self] args in self?.handleDeviceMessage(args) }
        link.onDeviceReady { [weak self] in self?.pushNow() }
    }

    // MARK: Editing

    func rule(for appId: String) -> AppRule? { rules.first { $0.id == appId } }

    func setOther(_ mode: RuleMode) {
        other = mode == .all ? .all : .off
        changed()
    }

    func setMode(_ mode: RuleMode, for appId: String) {
        guard let i = rules.firstIndex(where: { $0.id == appId }) else { return }
        rules[i].mode = mode
        changed()
    }

    func senders(for appId: String) -> [SenderRule] { senders.filter { $0.appId == appId } }

    func addSender(_ name: String, appId: String) {
        let n = name.trimmingCharacters(in: .whitespacesAndNewlines)
        guard !n.isEmpty, !senders.contains(where: { $0.appId == appId && $0.name.caseInsensitiveCompare(n) == .orderedSame }) else { return }
        senders.append(SenderRule(appId: appId, name: n))
        changed()
    }

    func removeSender(_ s: SenderRule) {
        senders.removeAll { $0.id == s.id }
        changed()
    }

    func clearHistory() {
        seen.removeAll()
        save()
    }

    /// Names seen in recent notifications of an app (title and subtitle), newest first, without duplicates.
    func candidates(for appId: String) -> [String] {
        var out: [String] = []
        for n in seen where n.appId == appId {
            for v in [n.title, n.subtitle] where !v.isEmpty && !out.contains(v) { out.append(v) }
        }
        return out
    }

    // MARK: Device messages

    private func handleDeviceMessage(_ args: String) {
        guard args.hasPrefix("SEEN ") else { return }                    // ACK etc. are logged elsewhere
        let f = args.dropFirst(5).split(separator: "\u{1F}", omittingEmptySubsequences: false).map(String.init)
        guard f.count >= 6 else { return }
        let entry = SeenNotification(date: Date(), allowed: f[0] == "1", appId: f[1], appName: f[2],
                                     title: f[3], subtitle: f[4], message: f[5])
        seen.insert(entry, at: 0)
        if seen.count > 80 { seen.removeLast(seen.count - 80) }

        // An app we have not seen before shows up in the list so it can be switched on.
        if !entry.appId.isEmpty {
            if let i = rules.firstIndex(where: { $0.id == entry.appId }) {
                rules[i].seenOnce = true
                if rules[i].name != entry.appName, !entry.appName.isEmpty, !Self.presets.contains(where: { $0.id == entry.appId }) {
                    rules[i].name = entry.appName
                }
            } else {
                rules.append(AppRule(id: entry.appId, name: entry.appName.isEmpty ? entry.appId : entry.appName, seenOnce: true))
            }
        }
        save()
    }

    // MARK: Persistence + sending

    private func changed() {
        save()
        pushWork?.cancel()
        let work = DispatchWorkItem { [weak self] in self?.pushNow() }
        pushWork = work
        DispatchQueue.main.asyncAfter(deadline: .now() + 0.6, execute: work)   // batch quick edits
    }

    private func save() {
        let s = Saved(rules: rules, senders: senders, seen: seen, dnd: dnd, other: other.rawValue)
        if let data = try? JSONEncoder().encode(s) { try? data.write(to: file, options: .atomic) }
    }

    /// Send the complete rule set to the device (it swaps it in atomically at END).
    func pushNow() {
        guard let link, link.isReady else { return }
        link.send("NF BEGIN")
        let (s, e) = dnd.enabled ? (dnd.startMinutes, dnd.endMinutes) : (-1, -1)
        link.send("NF DND \(s) \(e)")
        if other == .all { link.send("NF APP * 1") }
        for r in rules.filter({ $0.mode != .off }).prefix(62) { link.send("NF APP \(r.id) \(r.mode.rawValue)") }
        for s in senders.prefix(64) where rules.first(where: { $0.id == s.appId })?.mode == .selected {
            link.send("NF WHO \(s.appId) \(s.name.replacingOccurrences(of: "\n", with: " "))")
        }
        link.send("NF END")
    }
}
