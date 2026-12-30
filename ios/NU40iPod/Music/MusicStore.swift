import Foundation
import Observation
import UIKit
import AVFoundation

/// Bridges the device's music screen to the Spotify Web API (library lists, playing something, controls, now playing).
/// The phone never has to be touched: the device asks, this answers.
@Observable
final class MusicStore {
    enum Status: Equatable { case noClientID, loggedOut, ready }
    private(set) var status: Status = .noClientID
    private(set) var lastMessage: String?
    let auth = SpotifyAuth()
    @ObservationIgnored private let apple = AppleMusicStore()

    private struct Item { var title: String; var sub: String; var uri: String; var id: String }
    @ObservationIgnored private weak var link: DeviceLink?
    @ObservationIgnored private var lists: [Int: [Item]] = [:]
    @ObservationIgnored private var nowPlaying = (playing: false, volume: 50, shuffle: false)
    @ObservationIgnored let sep = "\u{1F}"

    // kinds: 0 playlists, 1 liked songs, 2 recently played, 3 podcasts (shows), 4 albums, 5 episodes of show #arg, 6 saved episodes
    func attach(to link: DeviceLink) {
        self.link = link
        auth.onChange = { [weak self] in self?.refreshStatus(); self?.sendStatus() }
        refreshStatus()
        link.onRequest("SH") { [weak self] _ in self?.sendStatus() }
        link.onRequest("SL") { [weak self] a in self?.handleList(a) }
        link.onRequest("SP") { [weak self] a in self?.handlePlay(a) }
        link.onRequest("SC") { [weak self] a in self?.handleControl(a) }
        link.onRequest("SG") { [weak self] a in self?.handleGet(a) }
        link.onRequest("SA") { [weak self] a in self?.coverAck(a) }
        link.onDeviceReady { [weak self] in self?.sendStatus() }
        apple.attach(to: link, music: self)
        link.onRequest("RG") { [weak self] _ in self?.touchSession(); self?.sendVolume() }    // the remote screen: volume only
    }

    // The iPhone's real output volume (the device's volume knob sends media keys; this tells it the result).
    @ObservationIgnored private var volumeObserver: NSKeyValueObservation?
    @ObservationIgnored private var sessionOn = false
    @ObservationIgnored private var sessionOffTask: Task<Void, Never>?

    /// Reading the real output volume needs an active audio session. Keep it active only while the device's music screen is
    /// asking (it polls every 2 s) and let go shortly after, so the phone does not hold the audio route (AirPods) the rest of the time.
    private func touchSession() {
        if !sessionOn {
            let session = AVAudioSession.sharedInstance()
            try? session.setCategory(.ambient, options: [.mixWithOthers])
            try? session.setActive(true)
            sessionOn = true
            volumeObserver = session.observe(\.outputVolume, options: [.new]) { [weak self] _, _ in self?.sendVolume() }
        }
        sessionOffTask?.cancel()
        sessionOffTask = Task { [weak self] in
            try? await Task.sleep(nanoseconds: 8_000_000_000)
            guard !Task.isCancelled, let self else { return }
            self.volumeObserver = nil
            try? AVAudioSession.sharedInstance().setActive(false)
            self.sessionOn = false
        }
    }

    private func sendVolume() {
        let v = Int((AVAudioSession.sharedInstance().outputVolume * 100).rounded())
        link?.send("SV \(v)")
    }

    func refreshStatus() {
        let s: Status = auth.clientID.isEmpty ? .noClientID : (auth.loggedIn ? .ready : .loggedOut)
        DispatchQueue.main.async { self.status = s }
    }

    private func sendStatus() {
        let code: Int
        switch auth.clientID.isEmpty ? Status.noClientID : (auth.loggedIn ? .ready : .loggedOut) {
        case .noClientID: code = 0
        case .loggedOut: code = 1
        case .ready: code = 2
        }
        link?.send("SPS \(code)")
        touchSession()
        sendVolume()
    }

    func say(_ text: String) {
        DispatchQueue.main.async { self.lastMessage = text }
        link?.send("SE \(text.utf8Truncated(60))")
    }

    // MARK: - HTTP
    private func call(_ method: String, _ path: String, query: [String: String] = [:], body: [String: Any]? = nil) async throws -> (Int, [String: Any]) {
        for attempt in 0..<2 {
            let token = try await auth.validToken()
            var c = URLComponents(string: "https://api.spotify.com/v1" + path)!
            if !query.isEmpty { c.queryItems = query.map { URLQueryItem(name: $0.key, value: $0.value) } }
            var req = URLRequest(url: c.url!)
            req.httpMethod = method
            req.timeoutInterval = 12
            req.setValue("Bearer \(token)", forHTTPHeaderField: "Authorization")
            if let body {
                req.httpBody = try JSONSerialization.data(withJSONObject: body)
                req.setValue("application/json", forHTTPHeaderField: "Content-Type")
            } else if method != "GET" {
                req.setValue("0", forHTTPHeaderField: "Content-Length")
            }
            let (data, resp) = try await URLSession.shared.data(for: req)
            let code = (resp as? HTTPURLResponse)?.statusCode ?? 0
            if code == 401, attempt == 0 { auth.invalidateAccessToken(); continue }
            let json = (try? JSONSerialization.jsonObject(with: data)) as? [String: Any] ?? [:]
            return (code, json)
        }
        throw SpotifyError.notLoggedIn
    }

    private func reason(_ json: [String: Any]) -> String {
        ((json["error"] as? [String: Any])?["reason"] as? String) ?? ((json["error"] as? [String: Any])?["message"] as? String) ?? ""
    }

    private func fail(_ error: Error) {
        if case SpotifyError.notLoggedIn = error { say("폰 앱에서 Spotify에 로그인해 주세요"); sendStatus() }
        else if (error as? URLError) != nil { say("인터넷에 연결되지 않았어요") }
        else if case SpotifyError.http(let c, let m) = error { say("Spotify 오류 \(c) \(m)") }
        else { say("Spotify 오류가 났어요") }
    }

    // MARK: - lists
    private func handleList(_ args: String) {
        let p = args.split(separator: " ").compactMap { Int($0) }
        guard let kind = p.first else { return }
        let arg = p.count > 1 ? p[1] : 0
        Task {
            do {
                let items = try await fetch(kind: kind, arg: arg)
                lists[kind] = items
                var out = ["SLB \(kind) \(items.count)"]
                for (i, it) in items.enumerated() {
                    out.append("SLI \(i)\(sep)\(clean(it.title, 56))\(sep)\(clean(it.sub, 32))")
                }
                out.append("SLE \(kind)")
                out.forEach { link?.send($0) }
            } catch { fail(error) ; link?.send("SLB \(kind) 0"); link?.send("SLE \(kind)") }
        }
    }

    func clean(_ s: String, _ n: Int) -> String {
        s.replacingOccurrences(of: "\n", with: " ").replacingOccurrences(of: sep, with: " ").utf8Truncated(n)
    }

    private func fetch(kind: Int, arg: Int) async throws -> [Item] {
        func arr(_ j: [String: Any]) -> [[String: Any]] { (j["items"] as? [[String: Any]]) ?? [] }
        func artist(_ d: [String: Any]) -> String { ((d["artists"] as? [[String: Any]])?.first?["name"] as? String) ?? "" }
        func track(_ t: [String: Any]) -> Item? {
            guard let name = t["name"] as? String, let uri = t["uri"] as? String else { return nil }
            return Item(title: name, sub: artist(t), uri: uri, id: (t["id"] as? String) ?? "")
        }
        var items: [Item] = []
        switch kind {
        case 0:
            let (c, j) = try await call("GET", "/me/playlists", query: ["limit": "40"])
            guard c == 200 else { throw SpotifyError.http(c, reason(j)) }
            for d in arr(j) {
                guard let name = d["name"] as? String, let uri = d["uri"] as? String else { continue }
                items.append(Item(title: name, sub: ((d["owner"] as? [String: Any])?["display_name"] as? String) ?? "", uri: uri, id: (d["id"] as? String) ?? ""))
            }
        case 1:
            let (c, j) = try await call("GET", "/me/tracks", query: ["limit": "40"])
            guard c == 200 else { throw SpotifyError.http(c, reason(j)) }
            items = arr(j).compactMap { ($0["track"] as? [String: Any]).flatMap(track) }
        case 2:
            let (c, j) = try await call("GET", "/me/player/recently-played", query: ["limit": "40"])
            guard c == 200 else { throw SpotifyError.http(c, reason(j)) }
            var seen = Set<String>()
            items = arr(j).compactMap { ($0["track"] as? [String: Any]).flatMap(track) }.filter { seen.insert($0.uri).inserted }
        case 3:
            let (c, j) = try await call("GET", "/me/shows", query: ["limit": "40"])
            guard c == 200 else { throw SpotifyError.http(c, reason(j)) }
            for d in arr(j) {
                guard let s = d["show"] as? [String: Any], let name = s["name"] as? String, let uri = s["uri"] as? String else { continue }
                items.append(Item(title: name, sub: (s["publisher"] as? String) ?? "", uri: uri, id: (s["id"] as? String) ?? ""))
            }
        case 4:
            let (c, j) = try await call("GET", "/me/albums", query: ["limit": "40"])
            guard c == 200 else { throw SpotifyError.http(c, reason(j)) }
            for d in arr(j) {
                guard let a = d["album"] as? [String: Any], let name = a["name"] as? String, let uri = a["uri"] as? String else { continue }
                items.append(Item(title: name, sub: artist(a), uri: uri, id: (a["id"] as? String) ?? ""))
            }
        case 6:
            let (c, j) = try await call("GET", "/me/episodes", query: ["limit": "40"])
            guard c == 200 else { throw SpotifyError.http(c, reason(j)) }
            for d in arr(j) {
                guard let e = d["episode"] as? [String: Any], let name = e["name"] as? String, let uri = e["uri"] as? String else { continue }
                items.append(Item(title: name, sub: ((e["show"] as? [String: Any])?["name"] as? String) ?? "", uri: uri, id: (e["id"] as? String) ?? ""))
            }
        case 5:
            guard let shows = lists[3], arg >= 0, arg < shows.count else { throw SpotifyError.http(0, "팟캐스트 목록을 다시 열어 주세요") }
            let id = shows[arg].id
            let market = Locale.current.region?.identifier ?? "US"
            func parse(_ list: [[String: Any]]) -> [Item] {
                list.compactMap { d in
                    guard let name = d["name"] as? String, let uri = d["uri"] as? String else { return nil }
                    return Item(title: name, sub: (d["release_date"] as? String) ?? "", uri: uri, id: (d["id"] as? String) ?? "")
                }
            }
            var lastCode = 0, lastReason = ""
            let (c, j) = try await call("GET", "/shows/\(id)/episodes", query: ["limit": "40", "market": market])
            if c == 200 { items = parse(arr(j)) } else { lastCode = c; lastReason = reason(j) }
            if items.isEmpty {                                         // fallback: the show object carries its first episodes
                let (c2, j2) = try await call("GET", "/shows/\(id)", query: ["market": market])
                if c2 == 200 { items = parse(((j2["episodes"] as? [String: Any])?["items"] as? [[String: Any]]) ?? []) }
                else if lastCode == 0 { lastCode = c2; lastReason = reason(j2) }
            }
            if items.isEmpty {
                if lastCode != 0 { throw SpotifyError.http(lastCode, lastReason) }
                say("이 팟캐스트의 에피소드를 Spotify가 알려 주지 않아요 (\(market))")
            }
        default: break
        }
        return items
    }

    // MARK: - playing
    private func handlePlay(_ args: String) {
        let p = args.split(separator: " ").compactMap { Int($0) }
        guard p.count >= 2, let items = lists[p[0]], p[1] >= 0, p[1] < items.count else { say("목록을 다시 불러 주세요"); return }
        let kind = p[0], idx = p[1]
        var body: [String: Any]
        switch kind {
        case 0, 3, 4: body = ["context_uri": items[idx].uri]
        default: body = ["uris": Array(items[idx...].prefix(40)).map(\.uri)]     // this one and the ones after it
        }
        Task { await play(body) }
    }

    private struct Device { let id: String; let name: String; let type: String; let active: Bool; let restricted: Bool }

    private func listDevices() async throws -> [Device] {
        let (c, j) = try await call("GET", "/me/player/devices")
        guard c == 200 else { throw SpotifyError.http(c, reason(j)) }
        return ((j["devices"] as? [[String: Any]]) ?? []).compactMap { d in
            guard let id = d["id"] as? String else { return nil }
            return Device(id: id, name: (d["name"] as? String) ?? "", type: (d["type"] as? String) ?? "",
                          active: (d["is_active"] as? Bool) ?? false, restricted: (d["is_restricted"] as? Bool) ?? false)
        }
    }

    /// Is something really playing (the progress moves)? Spotify answers 204 even when the target device is asleep.
    private func reallyPlaying() async -> Bool {
        func snapshot() async -> (Bool, Int)? {
            guard let (c, j) = try? await call("GET", "/me/player", query: ["additional_types": "episode"]), c == 200 else { return nil }
            return (((j["is_playing"] as? Bool) ?? false), (j["progress_ms"] as? Int) ?? 0)
        }
        try? await Task.sleep(nanoseconds: 1_500_000_000)
        guard let a = await snapshot(), a.0 else { return false }
        try? await Task.sleep(nanoseconds: 1_500_000_000)
        guard let b = await snapshot() else { return false }
        return b.0 && b.1 - a.1 >= 500
    }

    /// The player we last saw. Kept across launches: the phone drops out of the device list seconds after Spotify is paused.
    @ObservationIgnored private var lastDeviceID: String? = UserDefaults.standard.string(forKey: "spotify.deviceID") {
        didSet { if let lastDeviceID { UserDefaults.standard.set(lastDeviceID, forKey: "spotify.deviceID") } }
    }

    private func pickDevice() async throws -> Device? {
        let devices = try await listDevices()
        let usable = devices.filter { !$0.restricted }
        // the phone first (it is the one that plays through the earphones), then whatever is active
        return usable.first { $0.type == "Smartphone" && $0.active } ?? usable.first { $0.active }
            ?? usable.first { $0.type == "Smartphone" } ?? usable.first
    }

    @ObservationIgnored private var waking = false

    private func startPlayback(_ body: [String: Any], on id: String) async throws -> (Int, [String: Any]) {
        try await call("PUT", "/me/player/play", query: ["device_id": id], body: body)
    }

    /// Spotify paused in the background drops out of the Web API (no device, or 404). The device presses its Bluetooth
    /// play key, so iOS resumes the music app without leaving the current screen, and then playback is started again.
    private func wakeAndStart(_ body: [String: Any]) async throws -> (String, (Int, [String: Any]))? {
        // another app is audible: the key would pause that one instead of waking Spotify
        guard !AVAudioSession.sharedInstance().isOtherAudioPlaying else { return nil }
        waking = true
        defer { waking = false }
        link?.send("SWK")
        for _ in 0..<8 {
            try await Task.sleep(nanoseconds: 1_000_000_000)
            guard let id = try await pickDevice()?.id ?? lastDeviceID else { continue }
            let res = try await startPlayback(body, on: id)
            if res.0 != 404 { return (id, res) }
        }
        // the key may have started some other app: stop it again
        if AVAudioSession.sharedInstance().isOtherAudioPlaying { link?.send("SWK") }
        return nil
    }

    /// Starts playback right away (the device screen updates after about a second) and checks afterwards that the music really runs.
    private func play(_ body: [String: Any]) async {
        guard !waking else { return }                                  // a second press must not send the key twice
        let background = await UIApplication.shared.beginBackgroundTask()
        defer { Task { @MainActor in UIApplication.shared.endBackgroundTask(background) } }
        do {
            var deviceID = lastDeviceID
            if deviceID == nil { deviceID = try await pickDevice()?.id }
            var res: (Int, [String: Any]) = (404, [:])
            if let id = deviceID { res = try await startPlayback(body, on: id) }
            if res.0 == 404, let id = try await pickDevice()?.id {       // the remembered player is gone: look again
                deviceID = id
                res = try await startPlayback(body, on: id)
            }
            if res.0 == 404 {
                guard let woken = try await wakeAndStart(body) else { say("폰 Spotify 앱을 열어 주세요"); return }
                (deviceID, res) = (woken.0, woken.1)
            }
            let (c, j) = res
            switch c {
            case 200...204:
                lastDeviceID = deviceID
                nowPlaying.playing = true
                try? await Task.sleep(nanoseconds: 600_000_000)
                sendNow()
                let id = deviceID!
                Task { await verifyPlaying(body, deviceID: id) }       // in the background: do not keep the device waiting
            case 403: say(reason(j).contains("PREMIUM") ? "Spotify 프리미엄이 필요해요" : "재생이 허용되지 않아요")
            case 404: say("폰 Spotify 앱을 열어 주세요")
            default: say("재생하지 못했어요 (\(c))")
            }
        } catch { fail(error) }
    }

    private func verifyPlaying(_ body: [String: Any], deviceID: String) async {
        if await reallyPlaying() { return }
        // asleep: wake it by transferring, then start once more
        _ = try? await call("PUT", "/me/player", body: ["device_ids": [deviceID], "play": false])
        try? await Task.sleep(nanoseconds: 800_000_000)
        _ = try? await call("PUT", "/me/player/play", query: ["device_id": deviceID], body: body)
        if await reallyPlaying() { sendNow(); return }
        lastDeviceID = nil
        say("재생이 안 돼요. 폰 Spotify 앱을 열어 주세요")
        sendNow()
    }

    private func handleControl(_ cmd: String) {
        let c = cmd.trimmingCharacters(in: .whitespaces)
        Task {
            do {
                var res: (Int, [String: Any])
                switch c {
                case "toggle":
                    res = try await call("PUT", nowPlaying.playing ? "/me/player/pause" : "/me/player/play")
                    if (200...204).contains(res.0) { nowPlaying.playing.toggle() }
                case "next": res = try await call("POST", "/me/player/next")
                case "prev": res = try await call("POST", "/me/player/previous")
                case "shuffle":
                    res = try await call("PUT", "/me/player/shuffle", query: ["state": nowPlaying.shuffle ? "false" : "true"])
                    if (200...204).contains(res.0) { nowPlaying.shuffle.toggle() }
                default: return
                }
                // a paused Spotify drops out too: the play key resumes it, then next / previous / shuffle are repeated
                if res.0 == 404, !(c == "toggle" && nowPlaying.playing), !waking,
                   !AVAudioSession.sharedInstance().isOtherAudioPlaying {
                    waking = true
                    defer { waking = false }
                    link?.send("SWK")
                    try await Task.sleep(nanoseconds: 1_500_000_000)
                    switch c {
                    case "next": res = try await call("POST", "/me/player/next")
                    case "prev": res = try await call("POST", "/me/player/previous")
                    case "shuffle":
                        res = try await call("PUT", "/me/player/shuffle", query: ["state": nowPlaying.shuffle ? "false" : "true"])
                        if (200...204).contains(res.0) { nowPlaying.shuffle.toggle() }
                    default: res = (204, [:]); nowPlaying.playing = true      // the key itself resumed playback
                    }
                }
                if res.0 == 404 { say("재생 중인 기기가 없어요") }
                else if res.0 == 403 { say(reason(res.1).contains("PREMIUM") ? "Spotify 프리미엄이 필요해요" : "허용되지 않는 동작이에요") }
                try? await Task.sleep(nanoseconds: 400_000_000)
                sendNow()
            } catch { fail(error) }
        }
    }

    private var polling = false
    private func sendNow() {
        guard !polling else { return }
        polling = true
        Task {
            defer { polling = false }
            do {
                let (c, j) = try await call("GET", "/me/player", query: ["additional_types": "episode"])
                guard c == 200, let item = j["item"] as? [String: Any] else { link?.send("SN -"); return }
                if let d = j["device"] as? [String: Any], (d["type"] as? String) == "Smartphone", let id = d["id"] as? String { lastDeviceID = id }
                let playing = (j["is_playing"] as? Bool) ?? false
                let shuffle = (j["shuffle_state"] as? Bool) ?? false
                let progress = (j["progress_ms"] as? Int) ?? 0
                let duration = (item["duration_ms"] as? Int) ?? 0
                let vol = ((j["device"] as? [String: Any])?["volume_percent"] as? Int) ?? nowPlaying.volume
                let isEpisode = (item["type"] as? String) == "episode"
                let title = (item["name"] as? String) ?? ""
                var artist = "", album = ""
                if isEpisode {
                    let show = item["show"] as? [String: Any]
                    artist = (show?["name"] as? String) ?? ""
                    album = (show?["publisher"] as? String) ?? ""
                } else {
                    artist = ((item["artists"] as? [[String: Any]])?.first?["name"] as? String) ?? ""
                    album = ((item["album"] as? [String: Any])?["name"] as? String) ?? ""
                }
                var coverURL: String?
                let images = (isEpisode ? (item["images"] as? [[String: Any]]) : ((item["album"] as? [String: Any])?["images"] as? [[String: Any]])) ?? []
                let sorted = images.sorted { ($0["width"] as? Int ?? 0) < ($1["width"] as? Int ?? 0) }
                coverURL = (sorted.first { ($0["width"] as? Int ?? 0) >= 150 } ?? sorted.last)?["url"] as? String
                nowPlaying = (playing, vol, shuffle)
                let address = coverURL
                showCover(address) { await Self.download(address) }
                link?.send("SN \(playing ? 1 : 0) \(progress) \(duration) \(vol) \(shuffle ? 1 : 0)\(sep)\(clean(title, 90))\(sep)\(clean(artist, 60))\(sep)\(clean(album, 60))")
            } catch { /* silent: the device keeps showing the last state */ }
        }
    }

    // MARK: - album cover (104 x 104, RGB565) for the device
    @ObservationIgnored private var coverURL: String?          // the one the device has (or is receiving)
    @ObservationIgnored private var coverLines: [String] = []
    @ObservationIgnored private var coverSent = 0
    @ObservationIgnored private var coverAcked = 0
    @ObservationIgnored private var coverGen = 0
    @ObservationIgnored private var coverBusy = false

    private func handleGet(_ args: String) {
        screenPoll(deviceHasCover: args.trimmingCharacters(in: .whitespaces) == "1")
        sendNow()
    }

    /// What every "now playing" request of a music screen needs, whichever service answers it.
    func screenPoll(deviceHasCover: Bool) {
        touchSession()
        sendVolume()
        if !deviceHasCover, !coverBusy { coverURL = nil }        // the device lost it (reboot, new connection): send again
    }

    /// `key` names the picture (nil: there is none); it is loaded and sent only when the device does not have it yet.
    func showCover(_ key: String?, load: @escaping () async -> UIImage?) {
        if key == coverURL { return }
        if key == nil { coverURL = nil; link?.send("SAC"); return }
        coverURL = key
        coverGen += 1
        let gen = coverGen
        coverBusy = true
        Task {
            var lines: [String]?
            if let img = await load() { lines = Self.makeCoverLines(img) }
            guard gen == coverGen else { return }
            guard let lines else { coverBusy = false; coverURL = nil; return }
            coverLines = lines
            coverSent = 0
            coverAcked = 0
            link?.send("SAB 104 104")
            coverPump(gen)
        }
    }

    private func coverAck(_ args: String) {
        guard args.hasPrefix("ACK") else { return }
        coverAcked = Int(args.dropFirst(3).trimmingCharacters(in: .whitespaces)) ?? coverAcked
        coverPump(coverGen)
    }

    private func coverPump(_ gen: Int) {
        guard gen == coverGen, coverBusy else { return }
        while coverSent < coverLines.count, coverSent - coverAcked < 32 {
            link?.send(coverLines[coverSent])
            coverSent += 1
        }
        if coverSent >= coverLines.count { link?.send("SAE"); coverBusy = false }
    }

    private static func download(_ url: String?) async -> UIImage? {
        guard let url, let u = URL(string: url), let (data, _) = try? await URLSession.shared.data(from: u) else { return nil }
        return UIImage(data: data)
    }

    private static func makeCoverLines(_ img: UIImage) -> [String]? {
        let n = 104
        let fmt = UIGraphicsImageRendererFormat()
        fmt.scale = 1
        fmt.opaque = true
        let small = UIGraphicsImageRenderer(size: CGSize(width: n, height: n), format: fmt).image { _ in
            let s = img.size
            let side = min(s.width, s.height)
            let crop = CGRect(x: (s.width - side) / 2, y: (s.height - side) / 2, width: side, height: side)
            guard let cg = img.cgImage?.cropping(to: CGRect(x: crop.minX * img.scale, y: crop.minY * img.scale, width: crop.width * img.scale, height: crop.height * img.scale)) else {
                img.draw(in: CGRect(x: 0, y: 0, width: n, height: n)); return
            }
            UIImage(cgImage: cg).draw(in: CGRect(x: 0, y: 0, width: n, height: n))
        }
        guard let cg = small.cgImage else { return nil }
        var raw = [UInt8](repeating: 0, count: n * n * 4)
        guard let ctx = CGContext(data: &raw, width: n, height: n, bitsPerComponent: 8, bytesPerRow: n * 4,
                                  space: CGColorSpaceCreateDeviceRGB(), bitmapInfo: CGImageAlphaInfo.premultipliedLast.rawValue) else { return nil }
        ctx.draw(cg, in: CGRect(x: 0, y: 0, width: n, height: n))
        var bytes = [UInt8]()
        bytes.reserveCapacity(n * n * 2)
        for i in 0..<(n * n) {
            let r = UInt16(raw[i * 4]), g = UInt16(raw[i * 4 + 1]), b = UInt16(raw[i * 4 + 2])
            let v = ((r & 0xF8) << 8) | ((g & 0xFC) << 3) | (b >> 3)
            bytes.append(UInt8(v & 0xFF)); bytes.append(UInt8(v >> 8))
        }
        var lines: [String] = []
        var off = 0
        while off < bytes.count {
            let chunk = bytes[off..<min(off + 144, bytes.count)]
            lines.append("SAD \(off) \(Data(chunk).base64EncodedString())")
            off += 144
        }
        return lines
    }
}
