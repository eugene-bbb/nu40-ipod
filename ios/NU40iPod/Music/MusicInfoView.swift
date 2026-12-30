import SwiftUI

/// Spotify setup. Music is then chosen and played on the device itself.
struct MusicInfoView: View {
    @Environment(DeviceLink.self) private var link
    @Environment(MusicStore.self) private var music
    @State private var idText = ""
    @State private var copied = false

    var body: some View {
        let auth = music.auth
        List {
            Section {
                HStack(spacing: 14) {
                    Image(systemName: "music.note")
                        .font(.title2).foregroundStyle(.white)
                        .frame(width: 48, height: 48)
                        .background(Color.green.gradient, in: RoundedRectangle(cornerRadius: 12))
                    VStack(alignment: .leading, spacing: 2) {
                        Text("Spotify").font(.headline)
                        Text(statusText).font(.subheadline).foregroundStyle(statusColor)
                    }
                }
                if let m = auth.message { Text(m).font(.footnote).foregroundStyle(.red) }
                if let m = music.lastMessage { Text("최근 오류: \(m)").font(.footnote).foregroundStyle(.secondary) }
            }

            Section {
                TextField("Client ID (32자리 영문·숫자)", text: $idText)
                    .textInputAutocapitalization(.never).autocorrectionDisabled()
                    .font(.footnote.monospaced())
                    .onSubmit { auth.setClientID(idText) }
                Button("Client ID 저장") { auth.setClientID(idText) }
                    .disabled(idText.trimmingCharacters(in: .whitespaces) == auth.clientID)
                if auth.loggedIn {
                    Button(role: .destructive) { auth.logout() } label: { Label("Spotify 연결 끊기", systemImage: "rectangle.portrait.and.arrow.right") }
                } else {
                    Button {
                        auth.setClientID(idText)
                        Task { await auth.login() }
                    } label: {
                        HStack { Label("Spotify로 로그인", systemImage: "person.crop.circle.badge.checkmark"); Spacer(); if auth.busy { ProgressView() } }
                    }
                    .disabled(idText.trimmingCharacters(in: .whitespaces).isEmpty || auth.busy)
                }
            } header: { Text("연결") } footer: {
                Text("로그인은 Spotify 공식 페이지에서 해요. 이 앱은 비밀번호를 보지 못하고, 로그인 후 받은 열쇠(토큰)만 이 iPhone의 보안 저장소에 보관해요.")
            }

            Section {
                step(1, "developer.spotify.com/dashboard 에 Spotify 계정으로 들어가 \"Create app\"을 눌러요.")
                step(2, "App name과 Description은 아무거나 적고, \"Which API/SDKs\"에서 Web API를 체크해요.")
                VStack(alignment: .leading, spacing: 6) {
                    step(3, "Redirect URI에 아래 주소를 그대로 넣고 Add 한 뒤 저장해요.")
                    HStack {
                        Text(SpotifyAuth.redirectURI).font(.footnote.monospaced()).textSelection(.enabled)
                        Spacer()
                        Button(copied ? "복사됨" : "복사") { UIPasteboard.general.string = SpotifyAuth.redirectURI; copied = true }
                            .buttonStyle(.bordered).controlSize(.small)
                    }
                }
                step(4, "앱 설정(Settings) 화면의 Client ID를 복사해 위에 붙여넣고 로그인해요.")
            } header: { Text("처음 한 번만: Spotify 앱 등록") } footer: {
                Text("개인용 앱이라 심사는 필요 없어요. 단, 곡을 재생하려면 본인 Spotify 프리미엄 계정이어야 해요.")
            }

            Section("기기에서는") {
                Label("음악 메뉴에서 플레이리스트, 좋아요 한 곡, 최근 재생, 팟캐스트, 앨범을 골라 바로 재생해요.", systemImage: "list.bullet")
                Label("폰은 만지지 않아도 돼요. Spotify가 잠들어 있으면 기기가 깨워서 틀어요. 강제 종료했거나 폰을 다시 켰다면 한 번 열어 주세요.", systemImage: "iphone")
                Label("이 iPhone은 Spotify 볼륨을 앱으로 못 바꿔요. 볼륨은 폰 버튼으로 조절해 주세요.", systemImage: "speaker.wave.2")
            }

            Section {
                Text("유튜브 뮤직과 애플 팟캐스트는 다른 앱이 곡을 골라 재생하거나 조작하는 공식 방법이 없어요. 이 iPhone은 재생 정보 서비스(AMS)도 열어 주지 않는 것으로 확인돼서, 현재는 Spotify만 기기에서 고르고 조작할 수 있어요.")
                    .font(.footnote).foregroundStyle(.secondary)
            } header: { Text("참고") }
        }
        .navigationTitle("음악")
        .onAppear { idText = auth.clientID }
    }

    private func step(_ n: Int, _ text: String) -> some View {
        HStack(alignment: .top, spacing: 10) {
            Text("\(n)").font(.caption.bold()).foregroundStyle(.white)
                .frame(width: 20, height: 20).background(Color.accentColor, in: Circle())
            Text(text).font(.subheadline)
        }
    }

    private var statusText: String {
        switch music.status {
        case .noClientID: return "Client ID를 입력해 주세요"
        case .loggedOut: return "로그인이 필요해요"
        case .ready: return link.isReady ? "연결됨 · 기기에서 바로 재생할 수 있어요" : "로그인됨 · 기기를 연결해 주세요"
        }
    }
    private var statusColor: Color { music.status == .ready ? .green : .secondary }
}
