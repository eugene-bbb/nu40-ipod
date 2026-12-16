import Foundation
import Observation
import CoreLocation
import MapKit

struct NavPlace: Codable, Identifiable, Equatable {
    var id = UUID()
    var name: String
    var address: String
    var lat: Double
    var lon: Double
}

/// Bridges the device's map screen: destinations (favorites + recent), route search (ODsay), step-by-step following.
@Observable
final class NavStore {
    private(set) var favorites: [NavPlace] = []
    private(set) var recents: [NavPlace] = []
    private(set) var results: [NavPlace] = []
    private(set) var searching = false
    private(set) var note: String?
    private(set) var tracking = false
    private(set) var arrivalNote = ""          // why the last real-time lookup gave nothing (shown on the phone and the device)
    var odsayKey = "" { didSet { KeychainStore.set(odsayKey, key: "odsay"); sendStatus() } }
    var naverID = "" { didSet { KeychainStore.set(naverID, key: "naverId") } }
    var naverSecret = "" { didSet { KeychainStore.set(naverSecret, key: "naverSecret") } }
    var busKey = "" { didSet { KeychainStore.set(busKey, key: "busKey") } }          // data.go.kr service key (Seoul bus arrivals)
    var subwayKey = "" { didSet { KeychainStore.set(subwayKey, key: "subwayKey") } } // Seoul open data key (subway arrivals)
    private(set) var authorized = false
    private(set) var always = false
    private(set) var denied = false

    @ObservationIgnored private weak var link: DeviceLink?
    @ObservationIgnored private let loc = NavLocation()
    @ObservationIgnored private let sep = "\u{1F}"
    @ObservationIgnored private var shown: [NavPlace] = []          // what the device's list means right now
    @ObservationIgnored private var routes: [Route] = []
    @ObservationIgnored private var active: Route?
    @ObservationIgnored private var activeDest: NavPlace?
    @ObservationIgnored private var stepIdx = 0
    @ObservationIgnored private var lastInfo = ""
    @ObservationIgnored private var lastSentAt = Date.distantPast

    struct Step {
        var type: Int                      // 0 walk, 1 subway, 2 bus, 3 arrive
        var main: String
        var sub: String
        var minutes: Int
        var end: CLLocationCoordinate2D?   // where this step is over
        var stations: [CLLocationCoordinate2D] = []
        var endName = ""
        var color = "8E8E93"               // RRGGBB of the line (subway) or bus type
        var label = ""                     // short badge text: "2호선", "146", "도보"
        var start: CLLocationCoordinate2D?
        var arsID = ""                     // bus stop id (Seoul real-time)
        var provider = 0                   // ODsay busProviderCode (4 = Seoul)
        var busNo = ""
        var lineName = ""                  // subway line name
        var startName = ""
        var way = ""                       // subway direction
        var nextStop = ""                  // station after the boarding one: the real-time feed says "...행 - {next}방면"
        var arrShort = ""                  // "3분", "곧": real-time arrival shown under this part of the route bar
    }
    struct Route {
        var minutes: Int
        var fare: Int
        var transfers: Int
        var summary: String
        var steps: [Step]
        var segments: String = ""          // "type,min,RRGGBB,label;..." for the colored route bar on the device
        var arrival = ""                   // real-time text of the first vehicle, e.g. "3분 후"
    }

    /// A stored key, or nil when it is missing or empty (an empty one would hide the built-in key).
    private static func stored(_ name: String) -> String? {
        guard let v = KeychainStore.get(name), !v.trimmingCharacters(in: .whitespaces).isEmpty else { return nil }
        return v
    }

    func attach(to link: DeviceLink) {
        self.link = link
        odsayKey = KeychainStore.get("odsay") ?? ""
        naverID = KeychainStore.get("naverId") ?? ""
        naverSecret = KeychainStore.get("naverSecret") ?? ""
        busKey = Self.stored("busKey") ?? BuiltInKeys.bus
        subwayKey = Self.stored("subwayKey") ?? BuiltInKeys.subway
        load()
        refreshAuth()
        loc.onAuthChange = { [weak self] in self?.refreshAuth(); self?.sendStatus() }
        loc.onUpdate = { [weak self] l in self?.follow(l) }
        link.onRequest("NH") { [weak self] _ in self?.sendStatus(); self?.sendDestinations() }
        link.onRequest("NG") { [weak self] a in self?.handleGo(a) }
        link.onRequest("NR") { [weak self] a in self?.handleRoute(a) }
        link.onRequest("NX") { [weak self] _ in self?.stopTracking() }
        link.onDeviceReady { [weak self] in self?.sendStatus(); self?.sendDestinations() }
    }

    func refreshAuth() {
        DispatchQueue.main.async {
            self.authorized = self.loc.authorized
            self.always = self.loc.always
            self.denied = self.loc.denied
        }
    }

    func requestLocationAccess() { loc.requestAccess() }

    // MARK: - storage
    private func load() {
        let d = UserDefaults.standard
        if let data = d.data(forKey: "nav.fav"), let v = try? JSONDecoder().decode([NavPlace].self, from: data) { favorites = v }
        if let data = d.data(forKey: "nav.recent"), let v = try? JSONDecoder().decode([NavPlace].self, from: data) { recents = v }
    }
    private func save() {
        let d = UserDefaults.standard
        d.set(try? JSONEncoder().encode(favorites), forKey: "nav.fav")
        d.set(try? JSONEncoder().encode(recents), forKey: "nav.recent")
    }

    func addFavorite(_ p: NavPlace) {
        guard !favorites.contains(where: { abs($0.lat - p.lat) < 0.0002 && abs($0.lon - p.lon) < 0.0002 }), favorites.count < 12 else { return }
        favorites.append(p)
        save(); sendDestinations()
    }
    func removeFavorite(at offsets: IndexSet) { favorites.remove(atOffsets: offsets); save(); sendDestinations() }
    func moveFavorite(from: IndexSet, to: Int) { favorites.move(fromOffsets: from, toOffset: to); save(); sendDestinations() }
    func rename(_ p: NavPlace, to name: String) {
        guard let i = favorites.firstIndex(of: p) else { return }
        favorites[i].name = name
        save(); sendDestinations()
    }
    func clearRecents() { recents = []; save(); sendDestinations() }

    // MARK: - place search (phone side)
    func search(_ query: String) async {
        let q = query.trimmingCharacters(in: .whitespacesAndNewlines)
        guard !q.isEmpty else { return }
        await MainActor.run { searching = true; note = nil; results = [] }
        var found: [NavPlace] = []
        var why: String?
        if !naverID.isEmpty, !naverSecret.isEmpty {
            do { found = try await naverSearch(q) } catch { why = "네이버 검색 실패: \(error.localizedDescription)" }
        }
        if found.isEmpty { found = await appleSearch(q) }
        let out = found
        let msg = out.isEmpty ? (why ?? "검색 결과가 없어요") : why
        await MainActor.run { results = out; note = msg; searching = false }
    }

    private func naverSearch(_ q: String) async throws -> [NavPlace] {
        var c = URLComponents(string: "https://naverapihub.apigw.ntruss.com/search/v1/local")!
        c.queryItems = [URLQueryItem(name: "query", value: q), URLQueryItem(name: "display", value: "5"), URLQueryItem(name: "sort", value: "random"), URLQueryItem(name: "format", value: "json")]
        var req = URLRequest(url: c.url!)
        req.setValue(naverID, forHTTPHeaderField: "X-NCP-APIGW-API-KEY-ID")
        req.setValue(naverSecret, forHTTPHeaderField: "X-NCP-APIGW-API-KEY")
        let (data, resp) = try await URLSession.shared.data(for: req)
        let code = (resp as? HTTPURLResponse)?.statusCode ?? 0
        guard code == 200, let j = try JSONSerialization.jsonObject(with: data) as? [String: Any] else {
            let body = String(data: data.prefix(120), encoding: .utf8) ?? ""
            throw NSError(domain: "naver", code: code, userInfo: [NSLocalizedDescriptionKey: "HTTP \(code) \(body)"])
        }
        var out: [NavPlace] = []
        for it in (j["items"] as? [[String: Any]]) ?? [] {
            let title = (it["title"] as? String ?? "").replacingOccurrences(of: "<[^>]+>", with: "", options: .regularExpression)
            let addr = (it["roadAddress"] as? String).flatMap { $0.isEmpty ? nil : $0 } ?? (it["address"] as? String ?? "")
            guard let sx = it["mapx"] as? String, let sy = it["mapy"] as? String, let x = Double(sx), let y = Double(sy) else { continue }
            // the docs only say "WGS84": accept plain degrees as well as degrees x 10^7
            let lon = abs(x) > 1000 ? x / 1e7 : x, lat = abs(y) > 1000 ? y / 1e7 : y
            guard (-180...180).contains(lon), (-90...90).contains(lat), lon != 0 || lat != 0 else { continue }
            out.append(NavPlace(name: title, address: addr, lat: lat, lon: lon))
        }
        return out
    }

    private func appleSearch(_ q: String) async -> [NavPlace] {
        let req = MKLocalSearch.Request()
        req.naturalLanguageQuery = q
        if let l = loc.last { req.region = MKCoordinateRegion(center: l.coordinate, latitudinalMeters: 30000, longitudinalMeters: 30000) }
        guard let r = try? await MKLocalSearch(request: req).start() else { return [] }
        return r.mapItems.prefix(8).map {
            let a = $0.placemark
            let addr = [a.administrativeArea, a.locality, a.thoroughfare, a.subThoroughfare].compactMap { $0 }.joined(separator: " ")
            return NavPlace(name: $0.name ?? q, address: addr, lat: a.coordinate.latitude, lon: a.coordinate.longitude)
        }
    }

    // MARK: - device protocol
    private func sendStatus() {
        let code = odsayKey.isEmpty ? 0 : (loc.authorized ? 2 : 1)
        link?.send("NPS \(code)")
    }

    private func clip(_ s: String, _ bytes: Int) -> String {
        var t = s.replacingOccurrences(of: sep, with: " ").replacingOccurrences(of: "\n", with: " ")
        while t.utf8.count > bytes { t.removeLast() }
        return t
    }

    private func sendDestinations() {
        shown = Array((favorites + recents.filter { r in !favorites.contains { abs($0.lat - r.lat) < 0.0002 && abs($0.lon - r.lon) < 0.0002 } }).prefix(20))
        link?.send("NFB \(shown.count)")
        for (i, p) in shown.enumerated() {
            let fav = favorites.contains(p)
            link?.send("NFI \(i)\(sep)\(clip(p.name, 38))\(sep)\(fav ? "★ " : "")\(clip(p.address, 30))")
        }
        link?.send("NFE")
    }

    private func fail(_ text: String) { link?.send("NE \(clip(text, 80))") }

    private func handleGo(_ args: String) {
        guard let i = Int(args.trimmingCharacters(in: .whitespaces)), i >= 0, i < shown.count else { return }
        let dest = shown[i]
        stopTracking()
        guard !odsayKey.isEmpty else { fail("폰 앱 > 길찾기에서 ODsay 키를 넣어 주세요"); link?.send("NRE"); return }
        guard loc.authorized else { loc.requestAccess(); fail("폰의 위치 권한을 허용해 주세요"); link?.send("NRE"); return }
        Task {
            guard let here = await loc.currentLocation() else { fail("현재 위치를 못 찾았어요"); link?.send("NRE"); return }
            do {
                var found = try await odsayRoutes(from: here.coordinate, to: dest)
                await withTaskGroup(of: (Int, Int, String).self) { group in       // real-time arrival of every vehicle of every route
                    for (k, r) in found.enumerated() {
                        for (j, st) in r.steps.enumerated() where st.type == 1 || st.type == 2 {
                            group.addTask { (k, j, await self.arrival(for: st) ?? "") }
                        }
                    }
                    for await (k, j, text) in group {
                        found[k].steps[j].arrShort = Self.shortArrival(text)
                        if found[k].arrival.isEmpty, j == found[k].steps.firstIndex(where: { $0.type == 1 || $0.type == 2 }) { found[k].arrival = text }
                    }
                }
                for k in found.indices { found[k].segments = Self.segmentString(found[k].steps) }
                routes = found
                activeDest = dest
                remember(dest)
                link?.send("NRB \(found.count)")
                for (k, r) in found.enumerated() {
                    link?.send("NRI \(k)\(sep)\(r.minutes)\(sep)\(r.fare)\(sep)\(r.transfers)\(sep)\(sep)\(r.segments)\(sep)")
                }
                link?.send("NRE")
                if found.contains(where: { $0.steps.contains { $0.type == 1 || $0.type == 2 } }), found.allSatisfy({ $0.arrival.isEmpty }), !arrivalNote.isEmpty {
                    link?.send("NN \(clip(arrivalNote, 80))")
                }
            } catch {
                fail(error.localizedDescription)
                link?.send("NRE")
            }
        }
    }

    private func remember(_ p: NavPlace) {
        if favorites.contains(where: { abs($0.lat - p.lat) < 0.0002 && abs($0.lon - p.lon) < 0.0002 }) { return }
        recents.removeAll { abs($0.lat - p.lat) < 0.0002 && abs($0.lon - p.lon) < 0.0002 }
        recents.insert(p, at: 0)
        recents = Array(recents.prefix(8))
        save()
    }

    private func handleRoute(_ args: String) {
        guard let k = Int(args.trimmingCharacters(in: .whitespaces)), k >= 0, k < routes.count, let dest = activeDest else { return }
        let r = routes[k]
        active = r
        stepIdx = 0
        lastInfo = ""
        link?.send("NTB \(r.steps.count)\(sep)\(clip(dest.name, 30))\(sep)\(r.minutes)")
        for (i, s) in r.steps.enumerated() {
            link?.send("NTI \(i)\(sep)\(s.type)\(sep)\(clip(s.main, 42))\(sep)\(clip(s.sub, 46))\(sep)\(s.minutes)\(sep)\(s.color)\(sep)\(clip(s.label, 10))")
        }
        link?.send("NTE")
        tracking = true
        loc.startFollowing()
        if let l = loc.last { follow(l) }
        startArrivalLoop()
    }

    // MARK: - real-time arrivals for the next vehicle on the way
    @ObservationIgnored private var arrivalTask: Task<Void, Never>?
    @ObservationIgnored private var lastHere: CLLocation?

    private func startArrivalLoop() {
        arrivalTask?.cancel()
        arrivalTask = Task { [weak self] in
            while !Task.isCancelled {
                await self?.sendArrival()
                try? await Task.sleep(nanoseconds: 20_000_000_000)
            }
        }
    }

    private func sendArrival() async {
        guard let r = active else { return }
        let here = lastHere ?? loc.last
        var any = false
        await withTaskGroup(of: (Int, String?).self) { group in
            for j in r.steps.indices where r.steps[j].type == 1 || r.steps[j].type == 2 {
                if j < stepIdx { continue }                                   // already behind us
                // on the vehicle already (far from where this ride starts): its own arrival no longer matters
                if j == stepIdx, let h = here, let st = r.steps[j].start, meters(h, st) > 250 { continue }
                group.addTask { (j, await self.arrival(for: r.steps[j])) }
            }
            for await (j, text) in group {
                if let t = text, !t.isEmpty { any = true; link?.send("NA \(j)\(sep)\(clip(t, 22))") }
                else { link?.send("NA \(j)\(sep)") }
            }
        }
    }

    /// "3분40초후[1번째 전]" -> 220, "5분후[2번째 전]" -> 300, "곧 도착" -> 30
    static func busMessageSeconds(_ msg: String) -> Int? {
        if msg.contains("곧 도착") || msg.contains("잠시 후") { return 30 }
        let head = msg.split(separator: "[").first.map(String.init) ?? msg
        var minutes = 0, seconds = 0, num = "", found = false
        for ch in head {
            if ch.isNumber { num.append(ch); continue }
            if ch == "분", let v = Int(num) { minutes = v; found = true }
            else if ch == "초", let v = Int(num) { seconds = v; found = true }
            num = ""
        }
        return found ? max(minutes * 60 + seconds, 1) : nil
    }

    static func shortArrival(_ text: String) -> String {
        if text.isEmpty { return "" }
        if text.contains("곧") { return "곧" }
        if text.contains("종료") { return "종료" }
        let digits = text.prefix { $0.isNumber }
        return digits.isEmpty ? "" : "\(digits)분"
    }

    private static func minutesText(_ seconds: [Int]) -> String {
        func m(_ s: Int) -> String { s < 60 ? "곧" : "\((s + 30) / 60)분" }
        guard let first = seconds.first else { return "" }
        if first < 60 { return "곧 도착" }
        return seconds.count > 1 ? "\(m(first))·\(m(seconds[1]))" : "\(m(first)) 후"
    }

    func arrival(for step: Step) async -> String? {
        let (text, note) = await arrivalDetail(for: step)
        if text == nil, let n = note {
            DispatchQueue.main.async { self.arrivalNote = n }
        } else if text != nil {
            DispatchQueue.main.async { self.arrivalNote = "" }
        }
        return text
    }

    private func arrivalDetail(for step: Step) async -> (String?, String?) {
        if step.type == 2 {
            if busKey.isEmpty { return (nil, "버스 실시간: 서비스키를 안 넣었어요") }
            if step.provider != 4 && step.provider != 0 { return (nil, "버스 실시간: 서울 버스만 지원해요 (지역코드 \(step.provider))") }
            if step.arsID.filter(\.isNumber).count < 5 { return (nil, "버스 실시간: 정류장 번호가 없어요 (\(step.startName))") }
            return await seoulBus(ars: step.arsID, no: step.busNo)
        }
        if step.type == 1 {
            if subwayKey.isEmpty { return (nil, "지하철 실시간: 인증키를 안 넣었어요") }
            return await seoulSubway(step)
        }
        return (nil, nil)
    }

    private func fetch(_ urlString: String) async -> Data? {
        guard let u = URL(string: urlString) else { return nil }
        var req = URLRequest(url: u)
        req.timeoutInterval = 5
        return try? await URLSession.shared.data(for: req).0
    }

    private func seoulBus(ars: String, no: String) async -> (String?, String?) {
        let digits = ars.filter(\.isNumber)
        let key = busKey.contains("%") ? busKey : (busKey.addingPercentEncoding(withAllowedCharacters: .alphanumerics) ?? busKey)
        guard let data = await fetch("http://ws.bus.go.kr/api/rest/stationinfo/getStationByUid?serviceKey=\(key)&arsId=\(digits)") else {
            return (nil, "버스 실시간: 서버에 연결하지 못했어요")
        }
        let parser = ItemListParser()
        let items = parser.parse(data)
        if items.isEmpty {
            let msg = parser.header["headerMsg"] ?? String(data: data.prefix(80), encoding: .utf8) ?? ""
            return (nil, "버스 실시간: \(msg.isEmpty ? "응답 없음" : msg)")
        }
        guard let it = items.first(where: { $0["rtNm"] == no }) else {
            let names = items.compactMap { $0["rtNm"] }.prefix(5).joined(separator: ",")
            return (nil, "버스 실시간: \(no)번이 이 정류장 목록에 없어요 (\(names))")
        }
        var secs = ["arrmsgSec1", "arrmsgSec2"].compactMap { Int(it[$0] ?? "") }.filter { $0 > 0 }
        if secs.isEmpty { secs = ["arrmsg1", "arrmsg2"].compactMap { Self.busMessageSeconds(it[$0] ?? "") } }
        if secs.isEmpty {
            let m = it["arrmsg1"] ?? ""
            if m.contains("운행종료") || m.contains("운행 종료") { return ("운행 종료", nil) }
            return (m.contains("대기") ? "출발 대기" : nil, "버스 실시간: \(m)")
        }
        return (Self.minutesText(secs), nil)
    }

    private func seoulSubway(_ step: Step) async -> (String?, String?) {
        let ids: [(String, String)] = [("1호선", "1001"), ("2호선", "1002"), ("3호선", "1003"), ("4호선", "1004"), ("5호선", "1005"), ("6호선", "1006"),
                                       ("7호선", "1007"), ("8호선", "1008"), ("9호선", "1009"), ("경의중앙", "1063"), ("공항", "1065"), ("경춘", "1067"),
                                       ("수인분당", "1075"), ("분당", "1075"), ("신분당", "1077"), ("우이신설", "1092")]
        guard let id = ids.first(where: { step.lineName.contains($0.0) })?.1 else { return (nil, "지하철 실시간: \(step.lineName)은 지원하지 않아요") }
        let station = step.startName.hasSuffix("역") ? String(step.startName.dropLast()) : step.startName
        guard let name = station.addingPercentEncoding(withAllowedCharacters: .urlPathAllowed),
              let key = subwayKey.addingPercentEncoding(withAllowedCharacters: .urlPathAllowed) else { return (nil, nil) }
        guard let data = await fetch("http://swopenAPI.seoul.go.kr/api/subway/\(key)/json/realtimeStationArrival/0/30/\(name)") else {
            return (nil, "지하철 실시간: 서버에 연결하지 못했어요")
        }
        guard let j = try? JSONSerialization.jsonObject(with: data) as? [String: Any] else {
            return (nil, "지하철 실시간: 응답을 읽지 못했어요")
        }
        guard let list = j["realtimeArrivalList"] as? [[String: Any]] else {
            let e = (j["errorMessage"] as? [String: Any]) ?? j
            return (nil, "지하철 실시간: \(e["message"] ?? "응답에 도착 정보가 없어요") \(e["code"] ?? "")")
        }
        let mine = list.filter { "\($0["subwayId"] ?? "")" == id }
        let way = step.way
        func text(_ i: [String: Any]) -> String { "\(i["trainLineNm"] ?? "")" + "\(i["bstatnNm"] ?? "")" }
        var dir = step.nextStop.isEmpty ? [] : mine.filter { text($0).contains("\(step.nextStop)방면") }       // same direction = same next station
        if dir.isEmpty, !way.isEmpty { dir = mine.filter { text($0).contains(way) } }
        if dir.isEmpty, way.isEmpty, step.nextStop.isEmpty { dir = mine }
        // barvlDt is 0 when the train is only described by a message ("전역 출발", "[3]번째 전역 (역명)")
        let secs: [Int] = dir.compactMap { item -> Int? in
            if let t = Int("\(item["barvlDt"] ?? "")"), t > 0 { return t }
            let msg = "\(item["arvlMsg2"] ?? "")"
            if msg.contains("도착") || msg.contains("진입") || msg.contains("출발") { return 30 }
            if let o = msg.firstIndex(of: "["), let c = msg.firstIndex(of: "]"), let n = Int(msg[msg.index(after: o)..<c]) { return n * 120 }
            return nil
        }.sorted()
        if secs.isEmpty {
            return (nil, "지하철 실시간: \(station)역 \(list.count)건 중 이 노선 \(mine.count)건, 방향(\(step.nextStop.isEmpty ? way : step.nextStop)) 일치 \(dir.count)건")
        }
        return (Self.minutesText(Array(secs.prefix(2))), nil)
    }

    func stopTracking() {
        arrivalTask?.cancel()
        arrivalTask = nil
        guard tracking || active != nil else { return }
        loc.stopFollowing()
        tracking = false
        active = nil
    }

    // MARK: - following
    private func meters(_ a: CLLocation, _ c: CLLocationCoordinate2D) -> Double {
        a.distance(from: CLLocation(latitude: c.latitude, longitude: c.longitude))
    }

    private func follow(_ here: CLLocation) {
        lastHere = here
        guard let r = active, let dest = activeDest else { return }
        var i = min(stepIdx, r.steps.count - 1)
        // step over when its end is reached (walk 60 m, ride 250 m)
        while i < r.steps.count - 1, let e = r.steps[i].end, meters(here, e) < (r.steps[i].type == 0 ? 60 : 250) { i += 1 }
        stepIdx = i
        let s = r.steps[i]
        var info = ""
        let destDist = meters(here, CLLocationCoordinate2D(latitude: dest.lat, longitude: dest.lon))
        if i == r.steps.count - 1 || destDist < 60 {
            if destDist < 60 { link?.send("NC \(r.steps.count - 1)\(sep)도착했어요!"); stopTracking(); return }
            info = "목적지까지 \(Int(destDist))m"
        } else if s.type == 0, let e = s.end {
            info = "\(Int(meters(here, e)))m 남았어요"
        } else if let e = s.end {
            if !s.stations.isEmpty,
               let k = s.stations.indices.min(by: { meters(here, s.stations[$0]) < meters(here, s.stations[$1]) }), meters(here, s.stations[k]) < 500 {
                info = "\(s.endName)까지 \(max(0, s.stations.count - 1 - k))정거장"
            } else {
                info = "\(s.endName)까지 \(Int(meters(here, e)))m"
            }
        }
        let payload = "\(i)\(sep)\(clip(info, 40))"
        if payload != lastInfo, Date().timeIntervalSince(lastSentAt) > 2.5 {
            lastInfo = payload
            lastSentAt = Date()
            link?.send("NC \(payload)")
        }
    }

    // MARK: - ODsay
    private func odsayRoutes(from a: CLLocationCoordinate2D, to dest: NavPlace) async throws -> [Route] {
        let straight = CLLocation(latitude: a.latitude, longitude: a.longitude).distance(from: CLLocation(latitude: dest.lat, longitude: dest.lon))
        let enc = odsayKey.addingPercentEncoding(withAllowedCharacters: .alphanumerics) ?? odsayKey
        let urlStr = "https://api.odsay.com/v1/api/searchPubTransPathT?SX=\(a.longitude)&SY=\(a.latitude)&EX=\(dest.lon)&EY=\(dest.lat)&OPT=0&SearchType=0&apiKey=\(enc)"
        guard let url = URL(string: urlStr) else { throw NavError.msg("주소를 만들지 못했어요") }
        let (data, _) = try await URLSession.shared.data(from: url)
        guard let j = try JSONSerialization.jsonObject(with: data) as? [String: Any] else { throw NavError.msg("ODsay 응답을 읽지 못했어요") }
        if let e = j["error"] {
            let first = (e as? [String: Any]) ?? ((e as? [[String: Any]])?.first ?? [:])
            let code = "\(first["code"] ?? first["errorCode"] ?? "")"
            let msg = (first["msg"] as? String) ?? (first["message"] as? String) ?? ""
            if code == "-98" || straight < 700 { return [walkOnly(distance: straight, dest: dest)] }
            switch code {
            case "-99": throw NavError.msg("검색 결과가 없어요")
            case "6": throw NavError.msg("서비스 지역이 아니에요")
            case "3", "4", "5": throw NavError.msg("근처에 승차·하차할 정류장이 없어요")
            default: throw NavError.msg("ODsay \(code) \(msg)")
            }
        }
        guard let paths = (j["result"] as? [String: Any])?["path"] as? [[String: Any]], !paths.isEmpty else { throw NavError.msg("경로가 없어요") }
        var out: [Route] = []
        for p in paths.prefix(5) {
            guard let info = p["info"] as? [String: Any], let subs = p["subPath"] as? [[String: Any]] else { continue }
            let total = (info["totalTime"] as? Int) ?? 0
            let fare = (info["payment"] as? Int) ?? 0
            var steps: [Step] = []
            var names: [String] = []
            for (n, sp) in subs.enumerated() {
                let type = (sp["trafficType"] as? Int) ?? 3
                let dist = (sp["distance"] as? Int) ?? 0
                let mins = (sp["sectionTime"] as? Int) ?? 0
                let nextStart = subs.indices.contains(n + 1) ? coord(subs[n + 1], "startX", "startY") : nil
                let dc = CLLocationCoordinate2D(latitude: dest.lat, longitude: dest.lon)
                if type == 3 {
                    if dist == 0 && mins == 0 { continue }
                    steps.append(Step(type: 0, main: "도보 \(dist)m", sub: "약 \(max(mins, 1))분", minutes: mins, end: nextStart ?? dc, label: "도보"))
                    continue
                }
                let lane = ((sp["lane"] as? [[String: Any]])?.first) ?? (sp["lane"] as? [String: Any]) ?? [:]
                let start = (sp["startName"] as? String) ?? ""
                let end = (sp["endName"] as? String) ?? ""
                let count = (sp["stationCount"] as? Int) ?? 0
                let stations = ((sp["passStopList"] as? [String: Any])?["stations"] as? [[String: Any]] ?? []).compactMap { s -> CLLocationCoordinate2D? in
                    guard let x = Double("\(s["x"] ?? "")"), let y = Double("\(s["y"] ?? "")") else { return nil }
                    return CLLocationCoordinate2D(latitude: y, longitude: x)
                }
                let stopNames = ((sp["passStopList"] as? [String: Any])?["stations"] as? [[String: Any]] ?? []).map { "\($0["stationName"] ?? "")" }
                let nextStopName = stopNames.count > 1 ? stopNames[1] : ""
                if type == 1 {
                    let line = (lane["name"] as? String ?? "지하철").replacingOccurrences(of: "수도권 ", with: "")
                    names.append(line)
                    steps.append(Step(type: 1, main: "\(start)역 승차", sub: "→ \(end)역 · \(count)정거장 · \(mins)분", minutes: mins,
                                      end: coord(sp, "endX", "endY") ?? nextStart ?? dc, stations: stations, endName: "\(end)역",
                                      color: Self.subwayColor(line), label: Self.shortLine(line),
                                      start: coord(sp, "startX", "startY"), lineName: line, startName: start, way: (sp["way"] as? String) ?? "",
                                      nextStop: nextStopName))
                } else {
                    let no = (lane["busNo"] as? String) ?? "\(lane["busNo"] ?? "버스")"
                    names.append("\(no)번")
                    steps.append(Step(type: 2, main: "\(start) 승차", sub: "→ \(end) · \(count)정거장 · \(mins)분", minutes: mins,
                                      end: coord(sp, "endX", "endY") ?? nextStart ?? dc, stations: stations, endName: end,
                                      color: Self.busColor((lane["type"] as? Int) ?? Int("\(lane["type"] ?? "")") ?? 0), label: String(no.prefix(8)),
                                      start: coord(sp, "startX", "startY"), arsID: "\(sp["startArsID"] ?? "")",
                                      provider: Int("\(lane["busProviderCode"] ?? "")") ?? 0, busNo: no))
                }
            }
            steps.append(Step(type: 3, main: "\(dest.name) 도착", sub: "총 \(total)분", minutes: 0, end: nil, color: "30D158", label: "도착"))
            let transit = ((info["busTransitCount"] as? Int) ?? 0) + ((info["subwayTransitCount"] as? Int) ?? 0)
            var route = Route(minutes: total, fare: fare, transfers: max(0, transit - 1), summary: names.isEmpty ? "걸어서" : names.joined(separator: " → "), steps: steps)
            route.segments = Self.segmentString(steps)
            out.append(route)
        }
        if out.isEmpty { throw NavError.msg("경로를 읽지 못했어요") }
        return out
    }

    // MARK: - colors for the device (line colors are the well-known ones; unknown lines get a neutral blue)
    static func subwayColor(_ name: String) -> String {
        let table: [(String, String)] = [
            ("1호선", "0052A4"), ("2호선", "00A84D"), ("3호선", "EF7C1C"), ("4호선", "00A5DE"), ("5호선", "996CAC"),
            ("6호선", "CD7C2F"), ("7호선", "747F00"), ("8호선", "E6186C"), ("9호선", "BDB092"), ("신분당", "D4003B"),
            ("경의중앙", "77C4A3"), ("공항", "0090D2"), ("수인분당", "FABE00"), ("분당", "FABE00"), ("수인", "F5A200"),
            ("경춘", "0C8E72"), ("우이신설", "B0CE18"), ("경강", "0054A6"), ("신림", "6789CA"), ("인천2", "ED8B00"),
            ("인천1", "7CA8D5"), ("의정부", "FDA600"), ("에버라인", "56AD2D"), ("김포", "A17800"), ("서해", "81A914")]
        return table.first { name.contains($0.0) }?.1 ?? "5B7FE8"
    }
    static func shortLine(_ name: String) -> String {
        name.replacingOccurrences(of: "선", with: "", options: [], range: name.range(of: "호선").map { $0.upperBound..<name.endIndex }).trimmingCharacters(in: .whitespaces)
    }
    static func busColor(_ type: Int) -> String {
        switch type {
        case 11, 5, 6: return "3D5BAB"          // trunk / express (blue)
        case 12, 3: return "5BB025"             // branch / village (green)
        case 14, 4, 2, 15: return "E60012"      // wide-area / seat (red)
        case 13: return "F2B70A"                // circular (yellow)
        default: return "5BB025"
        }
    }
    static func segmentString(_ steps: [Step]) -> String {
        var segs: [(Int, Int, String, String, String)] = steps.filter { $0.type != 3 }.map { ($0.type, max($0.minutes, 1), $0.type == 0 ? "8E8E93" : $0.color, $0.type == 0 ? "" : $0.label, $0.type == 0 ? "" : $0.arrShort) }
        func text(_ a: [(Int, Int, String, String, String)]) -> String { a.map { "\($0.0),\($0.1),\($0.2),\($0.3),\($0.4)" }.joined(separator: ";") }
        while segs.count > 1, text(segs).utf8.count > 190 || segs.count > 8 {
            // drop the shortest walk first, else the shortest piece
            let i = segs.indices.filter { segs[$0].0 == 0 }.min { segs[$0].1 < segs[$1].1 } ?? segs.indices.min { segs[$0].1 < segs[$1].1 }!
            segs.remove(at: i)
        }
        return text(segs)
    }

    private func coord(_ d: [String: Any], _ kx: String, _ ky: String) -> CLLocationCoordinate2D? {
        guard let x = Double("\(d[kx] ?? "")"), let y = Double("\(d[ky] ?? "")") else { return nil }
        return CLLocationCoordinate2D(latitude: y, longitude: x)
    }

    private func walkOnly(distance: Double, dest: NavPlace) -> Route {
        let m = Int(distance * 1.3)                                    // streets are longer than the straight line
        let min = max(1, Int((Double(m) / 75).rounded()))              // ~4.5 km/h
        let dc = CLLocationCoordinate2D(latitude: dest.lat, longitude: dest.lon)
        return Route(minutes: min, fare: 0, transfers: 0, summary: "걸어서 (가까워요)", steps: [
            Step(type: 0, main: "도보 약 \(m)m", sub: "직선거리 기준 어림값 · \(min)분", minutes: min, end: dc, label: "도보"),
            Step(type: 3, main: "\(dest.name) 도착", sub: "총 \(min)분", minutes: 0, end: nil, color: "30D158", label: "도착")],
            segments: "0,\(min),8E8E93,도보")
    }
}

enum NavError: LocalizedError {
    case msg(String)
    var errorDescription: String? { if case .msg(let s) = self { return s }; return nil }
}


/// Reads the <itemList> elements of the Seoul bus arrival XML into dictionaries.
final class ItemListParser: NSObject, XMLParserDelegate {
    private var items: [[String: String]] = []
    private(set) var header: [String: String] = [:]
    private var current: [String: String]?
    private var text = ""

    func parse(_ data: Data) -> [[String: String]] {
        let p = XMLParser(data: data)
        p.delegate = self
        p.parse()
        return items
    }
    func parser(_ parser: XMLParser, didStartElement name: String, namespaceURI: String?, qualifiedName: String?, attributes: [String: String] = [:]) {
        if name == "itemList" { current = [:] }
        text = ""
    }
    func parser(_ parser: XMLParser, foundCharacters string: String) { text += string }
    func parser(_ parser: XMLParser, didEndElement name: String, namespaceURI: String?, qualifiedName: String?) {
        if name == "itemList", let c = current { items.append(c); current = nil }
        else if current != nil { current?[name] = text.trimmingCharacters(in: .whitespacesAndNewlines) }
        else if name == "headerMsg" || name == "headerCd" { header[name] = text.trimmingCharacters(in: .whitespacesAndNewlines) }
    }
}
