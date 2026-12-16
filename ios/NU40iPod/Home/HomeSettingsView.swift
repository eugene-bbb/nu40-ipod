import SwiftUI
import PhotosUI

struct HomeSettingsView: View {
    @Environment(HomeStore.self) private var home
    @Environment(DeviceLink.self) private var link
    @State private var pickerItem: PhotosPickerItem?

    var body: some View {
        @Bindable var home = home
        List {
            Section {
                preview
                PhotosPicker(selection: $pickerItem, matching: .images) {
                    Label("사진에서 고르기", systemImage: "photo.on.rectangle")
                }
                ScrollView(.horizontal, showsIndicators: false) {
                    HStack(spacing: 10) {
                        ForEach(WallpaperRenderer.presets) { p in
                            Button { home.choose(preset: p) } label: {
                                VStack(spacing: 4) {
                                    RoundedRectangle(cornerRadius: 8)
                                        .fill(LinearGradient(colors: [Color(p.top), Color(p.bottom)], startPoint: .top, endPoint: .bottom))
                                        .frame(width: 64, height: 48)
                                    Text(p.id).font(.caption2).foregroundStyle(.primary)
                                }
                            }
                            .buttonStyle(.plain)
                        }
                    }
                    .padding(.vertical, 4)
                }
                VStack(alignment: .leading) {
                    Text("밝기 \(Int(home.brightness * 100))%").font(.subheadline)
                    Slider(value: $home.brightness, in: 0.3...1.0)
                }
            } header: {
                Text("배경화면")
            } footer: {
                Text("시계 글씨가 잘 보이도록 어둡게 보내는 걸 추천해요. 위 미리보기가 기기에 보이는 그대로예요.")
            }

            Section {
                Button {
                    home.sendWallpaper()
                } label: {
                    HStack {
                        Label("기기로 보내기", systemImage: "arrow.up.circle.fill")
                        Spacer()
                        statusView
                    }
                }
                .disabled(home.preview == nil || !link.isReady || isSending)
                Button(role: .destructive) { home.clearWallpaper() } label: {
                    Label("기본 배경으로 되돌리기", systemImage: "arrow.uturn.backward")
                }
                .disabled(!link.isReady)
            } footer: {
                Text("사진은 홈 화면에만 보여요. 한 번 보내면 기기에 저장돼서 iPhone 없이도 유지돼요. 전송에는 10~20초 걸리고, 그동안 기기를 켜 둔 채 앱을 닫지 마세요.")
            }

            Section {
                ScrollView(.horizontal, showsIndicators: false) {
                    HStack(spacing: 10) {
                        ForEach(HomeStore.themes) { t in
                            Button { home.setTheme(t.id) } label: {
                                VStack(spacing: 4) {
                                    RoundedRectangle(cornerRadius: 8)
                                        .fill(LinearGradient(colors: [Color(t.top), Color(t.bottom)], startPoint: .top, endPoint: .bottom))
                                        .frame(width: 64, height: 48)
                                        .overlay(RoundedRectangle(cornerRadius: 8).stroke(home.themeIndex == t.id ? Color.accentColor : Color.gray.opacity(0.4), lineWidth: home.themeIndex == t.id ? 3 : 1))
                                    Text(t.name).font(.caption2).foregroundStyle(.primary)
                                }
                            }
                            .buttonStyle(.plain)
                        }
                    }
                    .padding(.vertical, 4)
                }
            } header: {
                Text("메뉴 · 설정 화면 테마")
            } footer: {
                Text("배경화면 사진은 홈 화면에만 나와요. 메뉴, 알림, 설정 같은 화면은 이 테마의 단색 그라데이션을 써서 글씨가 항상 잘 보여요. 기기의 설정 > 테마에서도 바꿀 수 있어요.")
            }

            Section {
                Toggle(isOn: $home.weatherOn) { Label("날씨", systemImage: "cloud.sun.fill") }
                if home.weatherOn, !home.weatherNote.isEmpty || !home.weatherPlace.isEmpty {
                    Text([home.weatherPlace, home.weatherNote].filter { !$0.isEmpty }.joined(separator: " · "))
                        .font(.footnote).foregroundStyle(.secondary)
                }
                Toggle(isOn: $home.calendarOn) { Label("다음 일정", systemImage: "calendar") }
                if home.calendarOn, !home.calendarNote.isEmpty {
                    Text(home.calendarNote).font(.footnote).foregroundStyle(.secondary)
                }
                Toggle(isOn: $home.phoneBatteryOn) { Label("iPhone 배터리", systemImage: "iphone") }
            } header: {
                Text("홈 위젯")
            } footer: {
                Text("켠 위젯만 기기 홈 화면에 나타나고, 기기의 설정 > 홈 위젯에서도 켜고 끌 수 있어요. iOS는 홈 화면의 위젯 내용을 다른 기기에 넘겨주지 않아요. 그래서 날씨(Open-Meteo, 위치 사용), 캘린더 일정, iPhone 배터리를 앱이 직접 읽어서 기기로 보내요. 날씨를 가져올 때 대략적인 위치가 날씨 서비스로 전송돼요.")
            }
        }
        .navigationTitle("홈 화면")
        .onChange(of: pickerItem) { _, item in
            guard let item else { return }
            Task {
                if let data = try? await item.loadTransferable(type: Data.self), let img = UIImage(data: data) {
                    await MainActor.run { home.choose(image: img) }
                }
            }
        }
    }

    private var isSending: Bool {
        if case .sending = home.transfer { return true }
        return false
    }

    @ViewBuilder private var preview: some View {
        ZStack {
            if let img = home.preview {
                Image(uiImage: img).resizable().aspectRatio(4.0 / 3.0, contentMode: .fit)
            } else {
                RoundedRectangle(cornerRadius: 10)
                    .fill(LinearGradient(colors: [Color(red: 16/255, green: 22/255, blue: 50/255), Color(red: 74/255, green: 44/255, blue: 108/255)],
                                         startPoint: .top, endPoint: .bottom))
                    .aspectRatio(4.0 / 3.0, contentMode: .fit)
                Text("기본 배경").font(.footnote).foregroundStyle(.white.opacity(0.7))
            }
        }
        .clipShape(RoundedRectangle(cornerRadius: 10))
        .listRowInsets(EdgeInsets(top: 8, leading: 16, bottom: 8, trailing: 16))
    }

    @ViewBuilder private var statusView: some View {
        switch home.transfer {
        case .idle: EmptyView()
        case .sending(let p): ProgressView(value: p).frame(width: 80)
        case .done: Label("완료", systemImage: "checkmark.circle.fill").font(.footnote).foregroundStyle(.green)
        case .failed(let m): Text(m).font(.caption).foregroundStyle(.red).multilineTextAlignment(.trailing)
        }
    }
}
