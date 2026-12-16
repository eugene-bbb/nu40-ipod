import Foundation
import Observation
import UIKit
import CoreLocation
import EventKit

/// Everything about the device's home screen: the wallpaper (picked here, rendered to 320x240 and
/// sent over BLE into the device's flash) and the widgets (weather, next event, iPhone battery).
@Observable
final class HomeStore: NSObject, CLLocationManagerDelegate {

    // MARK: Wallpaper
    enum Transfer: Equatable {
        case idle
        case sending(Double)
        case done
        case failed(String)
    }

    private(set) var preview: UIImage?                 // what the device will show
    private(set) var transfer: Transfer = .idle
    var brightness: Double = 0.65 { didSet { if brightness != oldValue { rerender(); defaults.set(brightness, forKey: "wp.brightness") } } }
    private(set) var hasWallpaper = false

    // MARK: Theme (background of every screen except the home wallpaper) - same list as the firmware
    struct Theme: Identifiable {
        let id: Int
        let name: String
        let top: UIColor
        let bottom: UIColor
    }
    static let themes: [Theme] = [
        Theme(id: 0, name: "밤하늘", top: UIColor(red: 16/255, green: 22/255, blue: 50/255, alpha: 1), bottom: UIColor(red: 74/255, green: 44/255, blue: 108/255, alpha: 1)),
        Theme(id: 1, name: "바다", top: UIColor(red: 14/255, green: 44/255, blue: 78/255, alpha: 1), bottom: UIColor(red: 6/255, green: 14/255, blue: 34/255, alpha: 1)),
        Theme(id: 2, name: "숲", top: UIColor(red: 16/255, green: 56/255, blue: 46/255, alpha: 1), bottom: UIColor(red: 6/255, green: 20/255, blue: 18/255, alpha: 1)),
        Theme(id: 3, name: "노을", top: UIColor(red: 96/255, green: 48/255, blue: 64/255, alpha: 1), bottom: UIColor(red: 40/255, green: 22/255, blue: 64/255, alpha: 1)),
        Theme(id: 4, name: "벚꽃", top: UIColor(red: 100/255, green: 60/255, blue: 84/255, alpha: 1), bottom: UIColor(red: 52/255, green: 30/255, blue: 56/255, alpha: 1)),
        Theme(id: 5, name: "그라파이트", top: UIColor(red: 44/255, green: 46/255, blue: 54/255, alpha: 1), bottom: UIColor(red: 10/255, green: 10/255, blue: 14/255, alpha: 1)),
        Theme(id: 6, name: "블랙", top: .black, bottom: .black),
    ]
    private(set) var themeIndex: Int = UserDefaults.standard.integer(forKey: "theme.index")
    func setTheme(_ i: Int) {
        guard i != themeIndex else { return }
        themeIndex = i
        defaults.set(i, forKey: "theme.index")
        if let link, link.isReady { link.send("TH \(i)") } else { defaults.set(true, forKey: "theme.dirty") }
    }

    // MARK: Widgets
    var weatherOn: Bool { didSet { defaults.set(weatherOn, forKey: "wx.on"); widgetChanged(); if weatherOn { startWeather() } } }
    var calendarOn: Bool { didSet { defaults.set(calendarOn, forKey: "ev.on"); widgetChanged(); if calendarOn { startCalendar() } } }
    var phoneBatteryOn: Bool { didSet { defaults.set(phoneBatteryOn, forKey: "pb.on"); widgetChanged(); if phoneBatteryOn { sendPhoneBattery(force: true) } } }
    private(set) var weatherPlace: String
    private(set) var weatherNote = ""
    private(set) var calendarNote = ""

    // MARK: internals
    @ObservationIgnored private let defaults = UserDefaults.standard
    @ObservationIgnored private weak var link: DeviceLink?
    @ObservationIgnored private var source: UIImage?
    @ObservationIgnored private var rgb565: Data?

    @ObservationIgnored private var wpSent = 0
    @ObservationIgnored private var wpAcked = 0
    @ObservationIgnored private var wpEndSent = false
    @ObservationIgnored private var wpActive = false
    @ObservationIgnored private var wpLastActivity = Date()

    @ObservationIgnored private let locationManager = CLLocationManager()
    @ObservationIgnored private let eventStore = EKEventStore()
    @ObservationIgnored private var lastWeather = Date.distantPast
    @ObservationIgnored private var lastEvent = Date.distantPast
    @ObservationIgnored private var lastPhone: (Int, Bool) = (-1, false)
    @ObservationIgnored private var applyingRemote = false

    private static let chunk = 144                       // bytes per BLE line; keep in sync with the firmware
    private static let window = chunk * 32               // bytes allowed in flight

    private var sourceFile: URL {
        let dir = FileManager.default.urls(for: .applicationSupportDirectory, in: .userDomainMask)[0]
        try? FileManager.default.createDirectory(at: dir, withIntermediateDirectories: true)
        return dir.appendingPathComponent("wallpaper_source.jpg")
    }

    override init() {
        let d = UserDefaults.standard
        weatherOn = d.bool(forKey: "wx.on")
        calendarOn = d.bool(forKey: "ev.on")
        phoneBatteryOn = d.object(forKey: "pb.on") as? Bool ?? true
        weatherPlace = d.string(forKey: "wx.place") ?? ""
        super.init()
        if d.object(forKey: "wp.brightness") != nil { brightness = d.double(forKey: "wp.brightness") }
        locationManager.delegate = self
        locationManager.desiredAccuracy = kCLLocationAccuracyKilometer
        UIDevice.current.isBatteryMonitoringEnabled = true
        if let data = try? Data(contentsOf: sourceFile), let img = UIImage(data: data) {
            source = img
            rerender()
        }
        NotificationCenter.default.addObserver(forName: UIDevice.batteryLevelDidChangeNotification, object: nil, queue: .main) { [weak self] _ in
            self?.sendPhoneBattery()
        }
        NotificationCenter.default.addObserver(forName: UIApplication.didBecomeActiveNotification, object: nil, queue: .main) { [weak self] _ in
            guard let self else { return }
            if self.weatherOn { self.startWeather() }        // fresh location (and the permission prompt) while in front
            if self.calendarOn { self.startCalendar() }
            self.tick()
        }
    }

    func attach(to link: DeviceLink) {
        self.link = link
        link.onRequest("WP") { [weak self] args in self?.handleWallpaperMessage(args) }
        link.onRequest("HW") { [weak self] args in self?.handleWidgetMessage(args) }
        link.onRequest("TH") { [weak self] args in self?.handleThemeMessage(args) }
        link.onRequest("WX") { [weak self] _ in self?.deviceAsksWeather() }      // "WX ?": the device has no weather yet
        link.onRequest("EV") { [weak self] _ in self?.deviceAsksEvent() }
        link.onDeviceReady { [weak self] in
            guard let self else { return }
            self.lastWeather = .distantPast
            self.lastEvent = .distantPast
            self.lastPhone = (-1, false)
            // Widgets can be switched here or on the device. If something was changed here while the
            // device was away, push it; otherwise take over what the device has.
            if self.defaults.bool(forKey: "hw.dirty") { self.pushWidgetMask() }
            else { link.send("HW ?") }
            if self.defaults.bool(forKey: "theme.dirty") { link.send("TH \(self.themeIndex)"); self.defaults.set(false, forKey: "theme.dirty") }
            else { link.send("TH ?") }
            self.tick()
        }
        link.onBatteryReport { [weak self] in self?.tick() }      // also runs in the background
    }

    // MARK: - Wallpaper

    func choose(image: UIImage) {
        source = image
        if let jpg = image.jpegData(compressionQuality: 0.9) { try? jpg.write(to: sourceFile, options: .atomic) }
        rerender()
        transfer = .idle
    }

    func choose(preset: WallpaperRenderer.Preset) {
        choose(image: WallpaperRenderer.gradient(preset))
    }

    private func rerender() {
        guard let source else { preview = nil; rgb565 = nil; return }
        if let r = WallpaperRenderer.render(source, brightness: brightness) {
            preview = r.preview
            rgb565 = r.data
        }
    }

    func sendWallpaper() {
        guard let link, link.isReady, let data = rgb565, data.count == 320 * 240 * 2 else {
            transfer = .failed("기기가 연결되어 있어야 해요")
            return
        }
        wpSent = 0
        wpAcked = 0
        wpEndSent = false
        wpActive = true
        wpLastActivity = Date()
        transfer = .sending(0)
        link.send("WP BEGIN")
        watchdog()
    }

    func clearWallpaper() {
        guard let link, link.isReady else { transfer = .failed("기기가 연결되어 있어야 해요"); return }
        wpActive = false
        link.send("WP CLEAR")
        transfer = .done
        source = nil
        preview = nil
        rgb565 = nil
        try? FileManager.default.removeItem(at: sourceFile)
    }

    private func handleWallpaperMessage(_ args: String) {
        wpLastActivity = Date()
        if args.hasPrefix("READY") {
            pumpWallpaper()
        } else if args.hasPrefix("ACK ") {
            wpAcked = Int(args.dropFirst(4)) ?? wpAcked
            transfer = .sending(Double(wpAcked) / Double(320 * 240 * 2))
            pumpWallpaper()
        } else if args.hasPrefix("DONE") {
            wpActive = false
            transfer = .done
            hasWallpaper = true
        } else if args.hasPrefix("ERR") {
            wpActive = false
            transfer = .failed("기기가 받다가 멈췄어요. 다시 시도해 주세요")
        }
    }

    private func pumpWallpaper() {
        guard wpActive, let link, let data = rgb565 else { return }
        while wpSent < data.count, wpSent - wpAcked < Self.window {
            let n = min(Self.chunk, data.count - wpSent)
            let b64 = data.subdata(in: wpSent..<(wpSent + n)).base64EncodedString()
            link.send("WP D \(wpSent) \(b64)")
            wpSent += n
        }
        if wpSent >= data.count, !wpEndSent {
            wpEndSent = true
            link.send("WP END")
        }
    }

    private func watchdog() {
        DispatchQueue.main.asyncAfter(deadline: .now() + 5) { [weak self] in
            guard let self, self.wpActive else { return }
            if Date().timeIntervalSince(self.wpLastActivity) > 20 {
                self.wpActive = false
                self.transfer = .failed("기기에서 응답이 없어요. 연결을 확인하고 다시 시도해 주세요")
            } else {
                self.watchdog()
            }
        }
    }

    // MARK: - Widgets

    /// bit 0 weather, bit 1 next event, bit 2 iPhone battery (same as the firmware)
    private var widgetMask: Int { (weatherOn ? 1 : 0) | (calendarOn ? 2 : 0) | (phoneBatteryOn ? 4 : 0) }

    private func widgetChanged() {
        guard !applyingRemote else { return }
        if let link, link.isReady {
            defaults.set(false, forKey: "hw.dirty")
            pushWidgetMask()
        } else {
            defaults.set(true, forKey: "hw.dirty")          // pushed when the device is back
        }
    }

    private func pushWidgetMask() {
        guard let link, link.isReady else { return }
        link.send("HW \(widgetMask)")
        defaults.set(false, forKey: "hw.dirty")
    }

    /// The device changed its widget switches (or answered "HW ?").
    private func handleWidgetMessage(_ args: String) {
        let a = args.trimmingCharacters(in: .whitespaces)
        if a == "U" { pushWidgetMask(); return }                      // device never configured: our choice wins
        guard let m = Int(a) else { return }
        applyingRemote = true
        let w = m & 1 != 0, e = m & 2 != 0, p = m & 4 != 0
        if w != weatherOn { weatherOn = w }
        if e != calendarOn { calendarOn = e }
        if p != phoneBatteryOn { phoneBatteryOn = p }
        applyingRemote = false
        defaults.set(false, forKey: "hw.dirty")
        tick()
    }

    /// Called when the device connects, on each battery report and when the app comes to the front.
    func tick() {
        guard let link, link.isReady else { return }
        if phoneBatteryOn { sendPhoneBattery() }
        if weatherOn, Date().timeIntervalSince(lastWeather) > 30 * 60 { fetchWeather() }
        if calendarOn, Date().timeIntervalSince(lastEvent) > 5 * 60 { sendNextEvent() }
    }

    private func handleThemeMessage(_ args: String) {
        let a = args.trimmingCharacters(in: .whitespaces)
        if a == "U" { link?.send("TH \(themeIndex)"); return }
        if let i = Int(a), i >= 0, i < Self.themes.count, i != themeIndex {
            themeIndex = i
            defaults.set(i, forKey: "theme.index")
        }
    }

    private func deviceAsksWeather() {
        guard weatherOn else { return }
        if defaults.object(forKey: "wx.lat") == nil || !locationAllowed {
            sendWidgetError("WE", "앱을 열어 위치를 허용해 주세요")
            if UIApplication.shared.applicationState == .active { startWeather() }
            return
        }
        lastWeather = .distantPast
        fetchWeather()
    }

    private func deviceAsksEvent() {
        guard calendarOn else { return }
        if EKEventStore.authorizationStatus(for: .event) != .fullAccess {
            sendWidgetError("EE", "앱에서 캘린더를 허용해 주세요")
            if UIApplication.shared.applicationState == .active { startCalendar() }
            return
        }
        sendNextEvent()
    }

    /// Tell the device why a widget has no data, so it does not just say "loading" forever.
    private func sendWidgetError(_ tag: String, _ text: String) {
        link?.send("\(tag) \(text)")
    }

    private var locationAllowed: Bool {
        let st = locationManager.authorizationStatus
        return st == .authorizedWhenInUse || st == .authorizedAlways
    }

    // ---- iPhone battery
    func sendPhoneBattery(force: Bool = false) {
        guard phoneBatteryOn, let link, link.isReady else { return }
        let level = UIDevice.current.batteryLevel
        guard level >= 0 else { return }
        let pct = Int((level * 100).rounded())
        let charging = UIDevice.current.batteryState == .charging || UIDevice.current.batteryState == .full
        if !force, lastPhone == (pct, charging) { return }
        lastPhone = (pct, charging)
        link.send("PB \(pct) \(charging ? 1 : 0)")
    }

    // ---- Weather (Open-Meteo, no account needed)
    private func startWeather() {
        switch locationManager.authorizationStatus {
        case .notDetermined:
            locationManager.requestWhenInUseAuthorization()
        case .authorizedWhenInUse, .authorizedAlways:
            locationManager.requestLocation()
            if defaults.object(forKey: "wx.lat") != nil { fetchWeather() }
        default:
            weatherNote = "설정 > 개인정보 보호 > 위치 서비스에서 이 앱을 허용해 주세요"
            sendWidgetError("WE", "위치 권한이 꺼져 있어요")
        }
    }

    func locationManagerDidChangeAuthorization(_ manager: CLLocationManager) {
        if weatherOn, manager.authorizationStatus == .authorizedWhenInUse || manager.authorizationStatus == .authorizedAlways {
            manager.requestLocation()
        }
    }

    func locationManager(_ manager: CLLocationManager, didUpdateLocations locations: [CLLocation]) {
        guard let loc = locations.last else { return }
        defaults.set(loc.coordinate.latitude, forKey: "wx.lat")
        defaults.set(loc.coordinate.longitude, forKey: "wx.lon")
        CLGeocoder().reverseGeocodeLocation(loc, preferredLocale: Locale(identifier: "ko_KR")) { [weak self] marks, _ in
            DispatchQueue.main.async {
                guard let self else { return }
                let m = marks?.first
                let name = m?.subLocality ?? m?.locality ?? m?.administrativeArea ?? ""
                if !name.isEmpty {
                    self.weatherPlace = name
                    self.defaults.set(name, forKey: "wx.place")
                }
                self.fetchWeather()
            }
        }
    }

    func locationManager(_ manager: CLLocationManager, didFailWithError error: Error) {
        if defaults.object(forKey: "wx.lat") != nil { fetchWeather() }
        else {
            weatherNote = "위치를 가져오지 못했어요"
            sendWidgetError("WE", "위치를 가져오지 못했어요")
        }
    }

    func fetchWeather() {
        guard weatherOn, defaults.object(forKey: "wx.lat") != nil else { return }
        let lat = defaults.double(forKey: "wx.lat"), lon = defaults.double(forKey: "wx.lon")
        var comps = URLComponents(string: "https://api.open-meteo.com/v1/forecast")!
        comps.queryItems = [
            URLQueryItem(name: "latitude", value: String(format: "%.3f", lat)),
            URLQueryItem(name: "longitude", value: String(format: "%.3f", lon)),
            URLQueryItem(name: "current", value: "temperature_2m,weather_code,is_day"),
            URLQueryItem(name: "daily", value: "temperature_2m_max,temperature_2m_min"),
            URLQueryItem(name: "timezone", value: "auto"),
            URLQueryItem(name: "forecast_days", value: "1"),
        ]
        guard let url = comps.url else { return }
        lastWeather = Date()
        Task { [weak self] in
            do {
                let (data, _) = try await URLSession.shared.data(from: url)
                let w = try JSONDecoder().decode(OpenMeteo.self, from: data)
                await MainActor.run { self?.pushWeather(w) }
            } catch {
                await MainActor.run {
                    self?.lastWeather = Date().addingTimeInterval(-25 * 60)      // retry in ~5 minutes
                    self?.weatherNote = "날씨를 가져오지 못했어요"
                    self?.sendWidgetError("WE", "날씨를 가져오지 못했어요")
                }
            }
        }
    }

    private struct OpenMeteo: Decodable {
        struct Current: Decodable { let temperature_2m: Double; let weather_code: Int; let is_day: Int }
        struct Daily: Decodable { let temperature_2m_max: [Double]; let temperature_2m_min: [Double] }
        let current: Current
        let daily: Daily
    }

    private func pushWeather(_ w: OpenMeteo) {
        let (icon, desc) = Self.describe(code: w.current.weather_code, day: w.current.is_day == 1)
        let t = Int(w.current.temperature_2m.rounded())
        let hi = Int((w.daily.temperature_2m_max.first ?? w.current.temperature_2m).rounded())
        let lo = Int((w.daily.temperature_2m_min.first ?? w.current.temperature_2m).rounded())
        weatherNote = "\(desc) \(t)°"
        guard let link, link.isReady else { return }
        let sep = "\u{1F}"
        link.send("WX \(t) \(hi) \(lo) \(icon)\(sep)\(desc)\(sep)\(weatherPlace)")
    }

    /// WMO weather code -> (device icon index, Korean description)
    /// Icons on the device: 0 sun, 1 moon, 2 partly cloudy, 3 cloud, 4 fog, 5 rain, 6 snow, 7 storm.
    static func describe(code: Int, day: Bool) -> (Int, String) {
        switch code {
        case 0: return (day ? 0 : 1, "맑음")
        case 1, 2: return (2, "구름 조금")
        case 3: return (3, "흐림")
        case 45, 48: return (4, "안개")
        case 51...57: return (5, "이슬비")
        case 61...67: return (5, "비")
        case 71...77, 85, 86: return (6, "눈")
        case 80...82: return (5, "소나기")
        case 95...99: return (7, "뇌우")
        default: return (3, "흐림")
        }
    }

    // ---- Next calendar event
    private func startCalendar() {
        let status = EKEventStore.authorizationStatus(for: .event)
        if status == .fullAccess {
            sendNextEvent()
        } else if status == .notDetermined {
            eventStore.requestFullAccessToEvents { [weak self] granted, _ in
                DispatchQueue.main.async {
                    if granted { self?.sendNextEvent() }
                    else {
                        self?.calendarNote = "설정 > 개인정보 보호 > 캘린더에서 이 앱을 허용해 주세요"
                        self?.sendWidgetError("EE", "캘린더 권한이 꺼져 있어요")
                    }
                }
            }
        } else {
            calendarNote = "설정 > 개인정보 보호 > 캘린더에서 이 앱을 허용해 주세요"
            sendWidgetError("EE", "캘린더 권한이 꺼져 있어요")
        }
    }

    func sendNextEvent() {
        guard calendarOn, EKEventStore.authorizationStatus(for: .event) == .fullAccess else { return }
        lastEvent = Date()
        let now = Date()
        let pred = eventStore.predicateForEvents(withStart: now, end: now.addingTimeInterval(36 * 3600), calendars: nil)
        let next = eventStore.events(matching: pred)
            .filter { !$0.isAllDay && $0.endDate > now }
            .sorted { $0.startDate < $1.startDate }
            .first
        guard let link, link.isReady else { return }
        guard let e = next else {
            calendarNote = "다음 일정 없음"
            link.send("EV none")
            return
        }
        let cal = Calendar.current
        let f = DateFormatter()
        f.dateFormat = "H:mm"
        var when = f.string(from: e.startDate)
        if e.startDate <= now { when = "진행 중" }
        else if cal.isDateInTomorrow(e.startDate) { when = "내일 " + when }
        else if !cal.isDateInToday(e.startDate) { f.dateFormat = "M/d H:mm"; when = f.string(from: e.startDate) }
        let title = (e.title ?? "일정").replacingOccurrences(of: "\n", with: " ")
        calendarNote = "\(when) \(title)"
        link.send("EV \(when)\u{1F}\(title)")
    }
}
