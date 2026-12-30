import SwiftUI

struct ContentView: View {
    @Environment(DeviceLink.self) private var link

    var body: some View {
        NavigationStack {
            List {
                Section { DeviceCard() }

                if let battery = link.battery {
                    Section("배터리") { BatteryCard(info: battery) }
                }

                Section("기기 기능") {
                    ForEach(FeatureRow.all) { FeatureRowView(row: $0) }
                }

                Section {
                    Button {
                        link.syncTime()
                    } label: {
                        Label("지금 시계 맞추기", systemImage: "clock.arrow.2.circlepath")
                    }
                    .disabled(!link.isReady)

                    if let t = link.lastTimeSync {
                        LabeledContent("마지막 동기화", value: t.formatted(date: .omitted, time: .standard))
                    }

                    Button(role: .destructive) {
                        link.forgetDevice()
                    } label: {
                        Label("기기 잊고 새로 찾기", systemImage: "trash")
                    }
                } header: {
                    Text("도구")
                } footer: {
                    Text("완전히 지우려면 iPhone 설정 > Bluetooth에서 NU40 iPod의 \"이 기기 지우기\"도 해 주세요. 기기에서는 전원을 켤 때 왼쪽 버튼을 누르고 있으면 저장된 페어링 정보가 지워져요.")
                }

                Section {
                    DisclosureGroup("연결 로그") {
                        ForEach(Array(link.logLines.reversed().enumerated()), id: \.offset) { _, line in
                            Text(line).font(.caption.monospaced())
                        }
                    }
                }
            }
            .navigationTitle("NU40 iPod")
        }
    }
}

// MARK: - Device card
private struct DeviceCard: View {
    @Environment(DeviceLink.self) private var link

    var body: some View {
        HStack(spacing: 14) {
            Image(systemName: icon)
                .font(.title2)
                .foregroundStyle(tint)
                .frame(width: 44, height: 44)
                .background(tint.opacity(0.15), in: RoundedRectangle(cornerRadius: 12))
            VStack(alignment: .leading, spacing: 2) {
                Text(link.deviceName ?? "NU40 iPod").font(.headline)
                Text(statusText).font(.subheadline).foregroundStyle(.secondary)
                if let fw = link.firmware {
                    Text("펌웨어 \(fw)").font(.caption).foregroundStyle(.tertiary)
                }
            }
            Spacer()
            if link.status == .scanning || link.status == .connecting || link.status == .pairing {
                ProgressView()
            } else if !link.isReady {
                Button("연결") { link.connectOrScan() }
                    .buttonStyle(.borderedProminent)
                    .disabled(link.status == .bluetoothOff || link.status == .unauthorized || link.status == .unsupported)
            }
        }
        .padding(.vertical, 4)
    }

    private var icon: String {
        switch link.status {
        case .ready: return "antenna.radiowaves.left.and.right"
        case .bluetoothOff, .unauthorized, .unsupported: return "exclamationmark.triangle"
        default: return "dot.radiowaves.left.and.right"
        }
    }

    private var tint: Color {
        switch link.status {
        case .ready: return .blue
        case .bluetoothOff, .unauthorized, .unsupported: return .orange
        default: return .gray
        }
    }

    private var statusText: String {
        switch link.status {
        case .ready: return "연결됨"
        case .pairing: return "페어링 중… 팝업이 뜨면 허용해 주세요"
        case .connecting: return "연결 중…"
        case .scanning: return "기기를 찾는 중… 기기 전원을 확인하세요"
        case .idle: return "대기 중"
        case .bluetoothOff: return "블루투스가 꺼져 있어요"
        case .unauthorized: return "설정에서 블루투스 권한을 허용해 주세요"
        case .unsupported: return "이 기기는 블루투스를 지원하지 않아요"
        }
    }
}

// MARK: - Battery card
private struct BatteryCard: View {
    let info: BatteryInfo

    private var stateText: String {
        if info.full { return "충전 완료" }
        if info.charging { return "충전 중" }
        return "배터리 사용 중"
    }

    var body: some View {
        HStack(alignment: .center, spacing: 16) {
            BatteryGlyph(percent: info.percent, charging: info.charging || info.full, height: 34)
            VStack(alignment: .leading, spacing: 2) {
                Text("\(info.percent)%").font(.title.bold().monospacedDigit())
                Text(stateText)
                    .font(.subheadline)
                    .foregroundStyle(info.charging || info.full ? Color.green : Color.secondary)
            }
            Spacer()
            VStack(alignment: .trailing, spacing: 2) {
                Text(String(format: "%.3f V", info.volts)).font(.footnote.monospacedDigit())
                if info.usbConnected { Label("USB", systemImage: "cable.connector").font(.caption) }
            }
            .foregroundStyle(.secondary)
        }
        .padding(.vertical, 4)
    }
}

// MARK: - Feature roadmap
struct FeatureRow: Identifiable {
    let id = UUID()
    let title: String
    let detail: String
    let symbol: String
    let color: Color
    let available: Bool
    var destination: Destination? = nil
    var icon: String? = nil      // a picture in the bundle instead of the symbol tile

    enum Destination { case books, notifications, home, vocab, pet, music, appleMusic, nav }

    static let all: [FeatureRow] = [
        .init(title: "홈 화면 · 배경화면", detail: "시계, 날씨, 일정 위젯", symbol: "house.fill", color: .indigo, available: true, destination: .home),
        .init(title: "알림 필터", detail: "카톡·문자·전화·인스타·메일 중 고른 것만", symbol: "bell.badge.fill", color: .red, available: true, destination: .notifications),
        .init(title: "음악 · 팟캐스트 (Spotify)", detail: "기기에서 고르고 바로 재생", symbol: "music.note", color: .pink, available: true, destination: .music, icon: "icon-spotify"),
        .init(title: "애플 뮤직", detail: "기기에서 고르고 바로 재생", symbol: "music.note.list", color: .red, available: true, destination: .appleMusic, icon: "icon-applemusic"),
        .init(title: "길찾기", detail: "즐겨찾기 목적지까지 대중교통 단계별 안내", symbol: "map.fill", color: .green, available: true, destination: .nav),
        .init(title: "단어장", detail: "오늘의 단어, 퀴즈, 내 단어", symbol: "character.book.closed.fill", color: .orange, available: true, destination: .vocab),
        .init(title: "다마고치", detail: "키우기, 놀이, 진화 · 공부하면 간식", symbol: "pawprint.fill", color: .yellow, available: true, destination: .pet),
        .init(title: "책", detail: "TXT 파일을 기기로 보내 읽기", symbol: "book.fill", color: .blue, available: true, destination: .books),
    ]
}

private struct FeatureRowView: View {
    let row: FeatureRow

    var body: some View {
        switch row.destination {
        case .books:
            NavigationLink { BooksView() } label: { content }
        case .notifications:
            NavigationLink { NotificationsView() } label: { content }
        case .home:
            NavigationLink { HomeSettingsView() } label: { content }
        case .vocab:
            NavigationLink { VocabHomeView() } label: { content }
        case .pet:
            NavigationLink { PetView() } label: { content }
        case .music:
            NavigationLink { MusicInfoView() } label: { content }
        case .appleMusic:
            NavigationLink { AppleMusicView() } label: { content }
        case .nav:
            NavigationLink { NavView() } label: { content }
        case nil:
            content
        }
    }

    private var content: some View {
        HStack(spacing: 12) {
            if let icon = row.icon, let art = UIImage(named: icon) {
                Image(uiImage: art)
                    .resizable()
                    .frame(width: 30, height: 30)
                    .clipShape(RoundedRectangle(cornerRadius: 7))
            } else {
                Image(systemName: row.symbol)
                    .foregroundStyle(.white)
                    .frame(width: 30, height: 30)
                    .background(row.color.gradient, in: RoundedRectangle(cornerRadius: 7))
            }
            VStack(alignment: .leading, spacing: 1) {
                Text(row.title)
                Text(row.detail).font(.caption).foregroundStyle(.secondary)
            }
            Spacer()
            if !row.available {
                Text("준비 중").font(.caption2).foregroundStyle(.secondary)
                    .padding(.horizontal, 8).padding(.vertical, 3)
                    .background(Color.secondary.opacity(0.15), in: Capsule())
            }
        }
    }
}

#Preview {
    ContentView().environment(DeviceLink()).environment(BookStore())
        .environment(NotificationStore())
        .environment(HomeStore())
        .environment(VocabStore())
        .environment(PetStore())
        .environment(MusicStore())
        .environment(NavStore())
}
