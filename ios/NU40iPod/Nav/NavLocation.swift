import Foundation
import CoreLocation

/// Current position for route search (one shot) and for following the route (continuous, only while navigating).
final class NavLocation: NSObject, CLLocationManagerDelegate {
    private let manager = CLLocationManager()
    private var oneShot: [CheckedContinuation<CLLocation?, Never>] = []
    var onUpdate: ((CLLocation) -> Void)?
    var onAuthChange: (() -> Void)?

    override init() {
        super.init()
        manager.delegate = self
        manager.desiredAccuracy = kCLLocationAccuracyNearestTenMeters
        manager.pausesLocationUpdatesAutomatically = false
    }

    var authorized: Bool { manager.authorizationStatus == .authorizedWhenInUse || manager.authorizationStatus == .authorizedAlways }
    var always: Bool { manager.authorizationStatus == .authorizedAlways }
    var denied: Bool { manager.authorizationStatus == .denied || manager.authorizationStatus == .restricted }
    var last: CLLocation? { manager.location }

    func requestAccess() {
        switch manager.authorizationStatus {
        case .notDetermined: manager.requestWhenInUseAuthorization()
        case .authorizedWhenInUse: manager.requestAlwaysAuthorization()      // lets the route follow along with the phone in the pocket
        default: break
        }
    }

    /// One fix (a recent cached one counts); nil after 12 s or without permission.
    func currentLocation() async -> CLLocation? {
        guard authorized else { return nil }
        if let l = manager.location, abs(l.timestamp.timeIntervalSinceNow) < 20, l.horizontalAccuracy < 100 { return l }
        return await withCheckedContinuation { cont in
            oneShot.append(cont)
            manager.requestLocation()
            DispatchQueue.main.asyncAfter(deadline: .now() + 12) { [weak self] in self?.flush(nil) }
        }
    }

    private func flush(_ loc: CLLocation?) {
        let waiting = oneShot
        oneShot = []
        for c in waiting { c.resume(returning: loc) }
    }

    func startFollowing() {
        guard authorized else { return }
        manager.allowsBackgroundLocationUpdates = true
        manager.showsBackgroundLocationIndicator = true
        manager.distanceFilter = 15
        manager.startUpdatingLocation()
    }

    func stopFollowing() {
        manager.stopUpdatingLocation()
        manager.allowsBackgroundLocationUpdates = false
    }

    func locationManager(_ manager: CLLocationManager, didUpdateLocations locations: [CLLocation]) {
        guard let l = locations.last else { return }
        flush(l)
        onUpdate?(l)
    }

    func locationManager(_ manager: CLLocationManager, didFailWithError error: Error) { flush(nil) }
    func locationManagerDidChangeAuthorization(_ manager: CLLocationManager) { onAuthChange?() }
}
