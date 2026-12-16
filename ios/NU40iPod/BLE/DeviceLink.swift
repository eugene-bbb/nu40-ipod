import CoreBluetooth
import Observation
import UIKit

/// Owns the BLE connection to the NU40 iPod.
///
/// - Scans for the device once, remembers its identifier, and from then on
///   asks iOS to (re)connect in the background (state restoration is on).
/// - Pairing is triggered by iOS when we subscribe to the encrypted TX
///   characteristic; the user just taps "Pair" in the system dialog.
/// - All CoreBluetooth callbacks arrive on the main queue.
@Observable
final class DeviceLink: NSObject {

    enum Status: Equatable {
        case bluetoothOff, unauthorized, unsupported
        case idle              // Bluetooth on, nothing going on yet
        case scanning
        case connecting
        case pairing           // connected, waiting for encryption / notifications
        case ready             // talking to the device
    }

    // MARK: Observable state (UI)
    private(set) var status: Status = .idle
    private(set) var battery: BatteryInfo?
    private(set) var firmware: String?
    private(set) var deviceName: String?
    private(set) var lastTimeSync: Date?
    private(set) var logLines: [String] = []

    var isReady: Bool { status == .ready }

    // MARK: CoreBluetooth
    @ObservationIgnored private var central: CBCentralManager!
    @ObservationIgnored private var peripheral: CBPeripheral?
    @ObservationIgnored private var rxChar: CBCharacteristic?
    @ObservationIgnored private var txChar: CBCharacteristic?
    @ObservationIgnored private var lines = LineBuffer()
    @ObservationIgnored private var outbox: [Data] = []
    @ObservationIgnored private var resyncTimer: Timer?
    @ObservationIgnored private var requestHandlers: [String: (String) -> Void] = [:]
    @ObservationIgnored private var gotHi = false
    @ObservationIgnored private var readyHandlers: [() -> Void] = []
    @ObservationIgnored private var batteryHandlers: [() -> Void] = []
    @ObservationIgnored private var helloAttempts = 0

    private let savedIDKey = "nu40.peripheralID"
    private let restoreID = "com.nucode.nu40ipod.central"

    override init() {
        super.init()
        central = CBCentralManager(
            delegate: self, queue: .main,
            options: [CBCentralManagerOptionRestoreIdentifierKey: restoreID])

        let nc = NotificationCenter.default
        nc.addObserver(forName: .NSSystemTimeZoneDidChange, object: nil, queue: .main) { [weak self] _ in self?.syncTime() }
        nc.addObserver(forName: UIApplication.significantTimeChangeNotification, object: nil, queue: .main) { [weak self] _ in self?.syncTime() }
        nc.addObserver(forName: UIApplication.didBecomeActiveNotification, object: nil, queue: .main) { [weak self] _ in
            guard let self else { return }
            if self.status == .ready { self.syncTime() } else { self.connectOrScan() }
        }
    }

    // MARK: Public actions

    /// Start (or restart) looking for the device.
    func connectOrScan() {
        guard central.state == .poweredOn else { return }
        if let p = peripheral {
            if p.state == .disconnected {
                status = .connecting
                central.connect(p)
            }
            return
        }
        if let idString = UserDefaults.standard.string(forKey: savedIDKey),
           let id = UUID(uuidString: idString),
           let p = central.retrievePeripherals(withIdentifiers: [id]).first {
            adopt(p)
            status = .connecting
            central.connect(p)
            log("저장된 기기에 연결 요청")
        } else {
            startScan()
        }
    }

    /// Forget the saved device and look for a new one.
    /// (The iOS pairing entry must be removed in Settings > Bluetooth by hand.)
    func forgetDevice() {
        if let p = peripheral { central.cancelPeripheralConnection(p) }
        UserDefaults.standard.removeObject(forKey: savedIDKey)
        resetConnection()
        battery = nil
        firmware = nil
        deviceName = nil
        log("기기 정보를 지웠어요")
        startScan()
    }

    func syncTime() {
        guard status == .ready else { return }
        let now = Date()
        let offsetMin = TimeZone.current.secondsFromGMT(for: now) / 60
        send("TIME \(Int(now.timeIntervalSince1970)) \(offsetMin)")
        lastTimeSync = now
    }

    /// Queue one protocol line for the device.
    func send(_ line: String) {
        sendData(Data((line + "\n").utf8))
    }

    /// Queue raw bytes (replies that end with 0x03 instead of a newline).
    func sendData(_ data: Data) {
        guard status == .ready else { return }
        outbox.append(data)
        pump()
    }

    /// The device asks, the app answers: register a handler for a request tag
    /// (e.g. "LIST", "GET"). The handler gets the rest of the line.
    func onRequest(_ tag: String, _ handler: @escaping (String) -> Void) {
        requestHandlers[tag] = handler
    }

    /// Called once per connection as soon as the device has answered HELLO
    /// (use it to push settings to the device).
    /// Called each time the device reports its battery (about every 10 s while connected,
    /// which also wakes the app in the background).
    func onBatteryReport(_ handler: @escaping () -> Void) {
        batteryHandlers.append(handler)
    }

    func onDeviceReady(_ handler: @escaping () -> Void) {
        readyHandlers.append(handler)
    }

    // MARK: Internals

    private func startScan() {
        guard central.state == .poweredOn else { return }
        status = .scanning
        // In the foreground scan everything and recognise the device by its service or name
        // (the service UUID may sit in the scan response); the background needs the filter.
        let background = UIApplication.shared.applicationState == .background
        central.scanForPeripherals(withServices: background ? [DeviceProtocol.service] : nil,
                                   options: [CBCentralManagerScanOptionAllowDuplicatesKey: false])
        log("기기 검색 중...")
    }

    private func adopt(_ p: CBPeripheral) {
        peripheral = p
        p.delegate = self
        deviceName = p.name ?? deviceName ?? "NU40 iPod"
    }

    private func resetConnection() {
        peripheral = nil
        rxChar = nil
        txChar = nil
        outbox.removeAll()
        lines.reset()
        resyncTimer?.invalidate()
        resyncTimer = nil
    }

    private func pump() {
        guard let p = peripheral, let rx = rxChar else { return }
        while let first = outbox.first, p.canSendWriteWithoutResponse {
            let size = max(20, p.maximumWriteValueLength(for: .withoutResponse))
            let chunk = first.prefix(size)
            p.writeValue(Data(chunk), for: rx, type: .withoutResponse)
            if first.count > size { outbox[0] = Data(first.dropFirst(size)) } else { outbox.removeFirst() }
        }
    }

    private func becomeReady() {
        guard status != .ready else { return }
        status = .ready
        log("연결 완료")
        gotHi = false
        helloAttempts = 0
        sendHello()
        resyncTimer?.invalidate()
        resyncTimer = Timer.scheduledTimer(withTimeInterval: 3600, repeats: true) { [weak self] _ in self?.syncTime() }
    }

    /// HELLO + TIME. The device answers HELLO with HI; if that does not come
    /// (device still booting, packet lost) try again a few times.
    private func sendHello() {
        guard status == .ready, !gotHi, helloAttempts < 5 else { return }
        helloAttempts += 1
        send("HELLO \(DeviceProtocol.protoVersion) \(DeviceProtocol.appVersion)")
        syncTime()
        DispatchQueue.main.asyncAfter(deadline: .now() + 2) { [weak self] in self?.sendHello() }
    }

    private func handle(_ message: DeviceMessage) {
        switch message {
        case .hi(let fw, let proto):
            let first = !gotHi
            gotHi = true
            firmware = fw
            if first { readyHandlers.forEach { $0() } }
            log("기기 FW \(fw) / 프로토콜 \(proto)")
        case .battery(let info):
            battery = info
            batteryHandlers.forEach { $0() }
        case .ack(let tag):
            log("ACK \(tag)")
        case .error(let tag):
            log("ERR \(tag)")
        case .unknown(let raw):
            let parts = raw.split(separator: " ", maxSplits: 1, omittingEmptySubsequences: true)
            if let tag = parts.first.map(String.init), let handler = requestHandlers[tag] {
                handler(parts.count > 1 ? String(parts[1]) : "")
            } else {
                log("? \(raw)")
            }
        }
    }

    private func log(_ text: String) {
        let f = DateFormatter()
        f.dateFormat = "HH:mm:ss"
        logLines.append("\(f.string(from: Date()))  \(text)")
        if logLines.count > 200 { logLines.removeFirst(logLines.count - 200) }
    }
}

// MARK: - CBCentralManagerDelegate
extension DeviceLink: CBCentralManagerDelegate {

    func centralManagerDidUpdateState(_ central: CBCentralManager) {
        switch central.state {
        case .poweredOn:
            if status == .bluetoothOff || status == .unauthorized || status == .idle { connectOrScan() }
        case .poweredOff:    status = .bluetoothOff
        case .unauthorized:  status = .unauthorized
        case .unsupported:   status = .unsupported
        default:             status = .idle
        }
    }

    func centralManager(_ central: CBCentralManager, willRestoreState dict: [String: Any]) {
        if let restored = dict[CBCentralManagerRestoredStatePeripheralsKey] as? [CBPeripheral], let p = restored.first {
            adopt(p)
            log("백그라운드에서 복원됨")
        }
    }

    func centralManager(_ central: CBCentralManager, didDiscover peripheral: CBPeripheral,
                        advertisementData: [String: Any], rssi RSSI: NSNumber) {
        let uuids = advertisementData[CBAdvertisementDataServiceUUIDsKey] as? [CBUUID] ?? []
        let name = (advertisementData[CBAdvertisementDataLocalNameKey] as? String) ?? peripheral.name ?? ""
        guard uuids.contains(DeviceProtocol.service) || name == "NU40 iPod" else { return }
        central.stopScan()
        adopt(peripheral)
        UserDefaults.standard.set(peripheral.identifier.uuidString, forKey: savedIDKey)
        status = .connecting
        central.connect(peripheral)
        log("기기 발견: \(peripheral.name ?? "NU40 iPod")")
    }

    func centralManager(_ central: CBCentralManager, didConnect peripheral: CBPeripheral) {
        gotHi = false
        status = .pairing
        lines.reset()
        peripheral.discoverServices([DeviceProtocol.service])
    }

    func centralManager(_ central: CBCentralManager, didFailToConnect peripheral: CBPeripheral, error: Error?) {
        log("연결 실패: \(error?.localizedDescription ?? "-")")
        status = .connecting
        central.connect(peripheral)
    }

    func centralManager(_ central: CBCentralManager, didDisconnectPeripheral peripheral: CBPeripheral, error: Error?) {
        log("연결 끊김")
        rxChar = nil
        txChar = nil
        outbox.removeAll()
        resyncTimer?.invalidate()
        status = .connecting
        // iOS keeps this request pending (also in the background) until the device is back.
        central.connect(peripheral)
    }
}

// MARK: - CBPeripheralDelegate
extension DeviceLink: CBPeripheralDelegate {

    func peripheral(_ peripheral: CBPeripheral, didDiscoverServices error: Error?) {
        guard let svc = peripheral.services?.first(where: { $0.uuid == DeviceProtocol.service }) else {
            log("서비스를 찾지 못했어요")
            return
        }
        peripheral.discoverCharacteristics([DeviceProtocol.rx, DeviceProtocol.tx], for: svc)
    }

    func peripheral(_ peripheral: CBPeripheral, didDiscoverCharacteristicsFor service: CBService, error: Error?) {
        for c in service.characteristics ?? [] {
            if c.uuid == DeviceProtocol.rx { rxChar = c }
            if c.uuid == DeviceProtocol.tx { txChar = c }
        }
        guard rxChar != nil, let tx = txChar else {
            log("특성을 찾지 못했어요")
            return
        }
        // The TX characteristic requires encryption: subscribing makes iOS show the pairing dialog.
        peripheral.setNotifyValue(true, for: tx)
    }

    func peripheral(_ peripheral: CBPeripheral, didUpdateNotificationStateFor characteristic: CBCharacteristic, error: Error?) {
        if let error {
            log("알림 구독 실패(페어링 필요?): \(error.localizedDescription)")
            return
        }
        if characteristic.uuid == DeviceProtocol.tx && characteristic.isNotifying { becomeReady() }
    }

    func peripheral(_ peripheral: CBPeripheral, didUpdateValueFor characteristic: CBCharacteristic, error: Error?) {
        guard characteristic.uuid == DeviceProtocol.tx, let data = characteristic.value else { return }
        for line in lines.append(data) { handle(DeviceProtocol.parse(line)) }
    }

    func peripheral(_ peripheral: CBPeripheral, didWriteValueFor characteristic: CBCharacteristic, error: Error?) {
        if let error { log("쓰기 실패: \(error.localizedDescription)") }
    }

    func peripheralIsReady(toSendWriteWithoutResponse peripheral: CBPeripheral) { pump() }

    func peripheralDidUpdateName(_ peripheral: CBPeripheral) { deviceName = peripheral.name }
}
