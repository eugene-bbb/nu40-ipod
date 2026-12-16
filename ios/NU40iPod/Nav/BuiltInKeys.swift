import Foundation

/// Optional keys baked into the build so they do not have to be typed in on the phone.
/// They come from `ios/Config/Keys.local.xcconfig` (git-ignored) via Info.plist, so no key lives in the source.
/// A key typed into the app (길찾기 > 키) takes precedence over these. Empty means "not set".
enum BuiltInKeys {
    /// 공공데이터포털(data.go.kr) service key: Seoul bus arrivals.
    static var bus: String { plist("BusServiceKey") }
    /// 서울 열린데이터광장(data.seoul.go.kr) key: Seoul subway arrivals.
    static var subway: String { plist("SubwayServiceKey") }

    private static func plist(_ name: String) -> String {
        let v = (Bundle.main.object(forInfoDictionaryKey: name) as? String) ?? ""
        return v.hasPrefix("$(") ? "" : v.trimmingCharacters(in: .whitespacesAndNewlines)
    }
}
