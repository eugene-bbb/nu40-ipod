import MediaPlayer
import SwiftUI

/// Apple Music needs only the permission to read the music library.
struct AppleMusicView: View {
    @State private var status = MPMediaLibrary.authorizationStatus()

    var body: some View {
        List {
            Section {
                switch status {
                case .authorized:
                    Label("준비됐어요. 기기의 \"애플 뮤직\"에서 고르면 돼요.", systemImage: "checkmark.circle.fill")
                case .notDetermined:
                    Button("음악 보관함 접근 허용") { ask() }
                default:
                    Button("설정에서 \"미디어 및 Apple Music\" 켜기") {
                        if let url = URL(string: UIApplication.openSettingsURLString) { UIApplication.shared.open(url) }
                    }
                }
            } footer: {
                Text("보관함의 재생목록, 앨범, 최근 곡을 기기에 보여 주고 음악 앱으로 재생해요. 보관함에 추가하지 않은 곡은 목록에 나오지 않아요.")
            }
        }
        .navigationTitle("애플 뮤직")
        .task { if status == .notDetermined { ask() } }
        .onReceive(NotificationCenter.default.publisher(for: UIApplication.didBecomeActiveNotification)) { _ in
            status = MPMediaLibrary.authorizationStatus()
        }
    }

    private func ask() {
        MPMediaLibrary.requestAuthorization { new in DispatchQueue.main.async { status = new } }
    }
}
