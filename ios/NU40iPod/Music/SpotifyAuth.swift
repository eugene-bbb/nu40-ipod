import Foundation
import AuthenticationServices
import CryptoKit
import Security
import UIKit
import Observation

enum SpotifyError: LocalizedError {
    case notLoggedIn, noClientID, http(Int, String)
    var errorDescription: String? {
        switch self {
        case .notLoggedIn: return "Spotify에 로그인해 주세요"
        case .noClientID: return "Client ID를 입력해 주세요"
        case .http(let c, let m): return "Spotify 오류 \(c) \(m)"
        }
    }
}

/// Small Keychain wrapper (the refresh token must survive restarts and be readable in the background).
enum KeychainStore {
    private static let service = "com.nucode.nu40ipod.spotify"
    static func set(_ value: String, key: String) {
        let base: [String: Any] = [kSecClass as String: kSecClassGenericPassword, kSecAttrService as String: service, kSecAttrAccount as String: key]
        SecItemDelete(base as CFDictionary)
        var add = base
        add[kSecValueData as String] = Data(value.utf8)
        add[kSecAttrAccessible as String] = kSecAttrAccessibleAfterFirstUnlock
        SecItemAdd(add as CFDictionary, nil)
    }
    static func get(_ key: String) -> String? {
        let q: [String: Any] = [kSecClass as String: kSecClassGenericPassword, kSecAttrService as String: service, kSecAttrAccount as String: key,
                                kSecReturnData as String: true, kSecMatchLimit as String: kSecMatchLimitOne]
        var out: AnyObject?
        guard SecItemCopyMatching(q as CFDictionary, &out) == errSecSuccess, let d = out as? Data else { return nil }
        return String(data: d, encoding: .utf8)
    }
    static func delete(_ key: String) {
        let q: [String: Any] = [kSecClass as String: kSecClassGenericPassword, kSecAttrService as String: service, kSecAttrAccount as String: key]
        SecItemDelete(q as CFDictionary)
    }
}

/// Spotify login (Authorization Code + PKCE, no client secret). The user types in their own Client ID
/// (from developer.spotify.com) and logs in on Spotify's page; only the tokens come back here.
@Observable
final class SpotifyAuth: NSObject, ASWebAuthenticationPresentationContextProviding {
    static let redirectURI = "nu40ipod://spotify-callback"
    private static let scopes = ["user-read-playback-state", "user-modify-playback-state", "user-read-currently-playing",
                                 "user-read-recently-played", "user-library-read", "playlist-read-private",
                                 "playlist-read-collaborative", "user-read-playback-position"]

    private(set) var clientID: String
    private(set) var loggedIn: Bool
    var busy = false
    var message: String?

    @ObservationIgnored private var accessToken: String?
    @ObservationIgnored private var expiry = Date.distantPast
    @ObservationIgnored private var session: ASWebAuthenticationSession?
    @ObservationIgnored private var refreshTask: Task<String, Error>?
    @ObservationIgnored var onChange: (() -> Void)?

    override init() {
        clientID = UserDefaults.standard.string(forKey: "spotify.clientID") ?? ""
        loggedIn = KeychainStore.get("refresh") != nil
        super.init()
    }

    func setClientID(_ id: String) {
        let t = id.trimmingCharacters(in: .whitespacesAndNewlines)
        guard t != clientID else { return }
        clientID = t
        UserDefaults.standard.set(t, forKey: "spotify.clientID")
        logout()
    }

    func logout() {
        KeychainStore.delete("refresh")
        accessToken = nil
        expiry = .distantPast
        loggedIn = false
        onChange?()
    }

    // MARK: login
    func login() async {
        guard !clientID.isEmpty else { message = SpotifyError.noClientID.localizedDescription; return }
        busy = true
        message = nil
        defer { busy = false }
        do {
            let verifier = Self.randomString(64)
            let challenge = Data(SHA256.hash(data: Data(verifier.utf8))).base64EncodedString()
                .replacingOccurrences(of: "+", with: "-").replacingOccurrences(of: "/", with: "_").replacingOccurrences(of: "=", with: "")
            var c = URLComponents(string: "https://accounts.spotify.com/authorize")!
            c.queryItems = [
                .init(name: "client_id", value: clientID), .init(name: "response_type", value: "code"),
                .init(name: "redirect_uri", value: Self.redirectURI), .init(name: "scope", value: Self.scopes.joined(separator: " ")),
                .init(name: "code_challenge_method", value: "S256"), .init(name: "code_challenge", value: challenge),
            ]
            let url = c.url!
            let callback: URL = try await withCheckedThrowingContinuation { cont in
                DispatchQueue.main.async {
                    let s = ASWebAuthenticationSession(url: url, callbackURLScheme: "nu40ipod") { u, e in
                        if let u { cont.resume(returning: u) } else { cont.resume(throwing: e ?? URLError(.cancelled)) }
                    }
                    s.presentationContextProvider = self
                    self.session = s
                    s.start()
                }
            }
            let items = URLComponents(url: callback, resolvingAgainstBaseURL: false)?.queryItems ?? []
            if let err = items.first(where: { $0.name == "error" })?.value { throw SpotifyError.http(0, err) }
            guard let code = items.first(where: { $0.name == "code" })?.value else { throw URLError(.badServerResponse) }
            try await exchange(["grant_type": "authorization_code", "code": code, "redirect_uri": Self.redirectURI,
                                "client_id": clientID, "code_verifier": verifier])
            loggedIn = true
            message = nil
            onChange?()
        } catch {
            if (error as? ASWebAuthenticationSessionError)?.code == .canceledLogin { message = "로그인을 취소했어요" }
            else { message = "로그인하지 못했어요: \(error.localizedDescription)" }
        }
    }

    func presentationAnchor(for session: ASWebAuthenticationSession) -> ASPresentationAnchor {
        UIApplication.shared.connectedScenes.compactMap { ($0 as? UIWindowScene)?.keyWindow }.first ?? ASPresentationAnchor()
    }

    // MARK: tokens
    func validToken() async throws -> String {
        if let t = accessToken, expiry > Date().addingTimeInterval(30) { return t }
        if let task = refreshTask { return try await task.value }
        guard let refresh = KeychainStore.get("refresh") else { throw SpotifyError.notLoggedIn }
        let id = clientID
        let task = Task<String, Error> {
            try await self.exchange(["grant_type": "refresh_token", "refresh_token": refresh, "client_id": id])
            guard let t = self.accessToken else { throw SpotifyError.notLoggedIn }
            return t
        }
        refreshTask = task
        defer { refreshTask = nil }
        return try await task.value
    }

    func invalidateAccessToken() { accessToken = nil; expiry = .distantPast }

    private func exchange(_ form: [String: String]) async throws {
        var req = URLRequest(url: URL(string: "https://accounts.spotify.com/api/token")!)
        req.httpMethod = "POST"
        req.setValue("application/x-www-form-urlencoded", forHTTPHeaderField: "Content-Type")
        req.httpBody = form.map { "\($0.key)=\(Self.enc($0.value))" }.joined(separator: "&").data(using: .utf8)
        let (data, resp) = try await URLSession.shared.data(for: req)
        let code = (resp as? HTTPURLResponse)?.statusCode ?? 0
        let json = (try? JSONSerialization.jsonObject(with: data)) as? [String: Any] ?? [:]
        guard code == 200, let token = json["access_token"] as? String else {
            if code == 400 || code == 401 { DispatchQueue.main.async { self.logout() } }     // refresh token revoked
            throw SpotifyError.http(code, (json["error_description"] as? String) ?? (json["error"] as? String) ?? "")
        }
        accessToken = token
        expiry = Date().addingTimeInterval(TimeInterval((json["expires_in"] as? Int) ?? 3600))
        if let r = json["refresh_token"] as? String { KeychainStore.set(r, key: "refresh") }
    }

    private static func enc(_ s: String) -> String {
        s.addingPercentEncoding(withAllowedCharacters: CharacterSet(charactersIn: "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789-._~")) ?? s
    }
    private static func randomString(_ n: Int) -> String {
        let chars = Array("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789-._~")
        return String((0..<n).map { _ in chars.randomElement()! })
    }
}
