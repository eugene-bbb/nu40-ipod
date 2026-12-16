import SwiftUI

// MARK: - Main screen
struct NotificationsView: View {
    @Environment(NotificationStore.self) private var store
    @Environment(DeviceLink.self) private var link
    @State private var query = ""

    var body: some View {
        @Bindable var store = store
        List {
            Section {
                Picker("목록에 없는 앱", selection: Binding(
                    get: { store.other },
                    set: { store.setOther($0) })) {
                    Text("끔").tag(RuleMode.off)
                    Text("모두 받기").tag(RuleMode.all)
                }
            } header: {
                Text("기본 동작")
            } footer: {
                Text("iOS는 앱에게 설치된 앱 목록이나 알림 설정을 알려 주지 않아요. 그래서 아래 목록에 없는 앱은 \"모두 받기\"로 두면 알림이 올 때마다 자동으로 목록에 추가되고, 그 뒤에 앱별로 끄거나 사람만 고를 수 있어요.")
            }

            let on = filtered.filter { $0.mode != .off }
            let off = filtered.filter { $0.mode == .off }
            if !on.isEmpty {
                Section("켜 둔 앱") {
                    ForEach(on) { row($0) }
                }
            }
            Section {
                ForEach(off) { row($0) }
            } header: {
                Text(on.isEmpty ? "앱" : "꺼 둔 앱")
            } footer: {
                Text("이 iPhone에 설치된 앱만 보여 줘요. 목록에 없는 앱은 알림이 한 번 오면 자동으로 나타나요.")
            }

            Section {
                Toggle("방해 금지 시간", isOn: $store.dnd.enabled)
                if store.dnd.enabled {
                    DatePicker("시작", selection: minutesBinding(\.startMinutes), displayedComponents: .hourAndMinute)
                    DatePicker("끝", selection: minutesBinding(\.endMinutes), displayedComponents: .hourAndMinute)
                }
            } footer: {
                Text("이 시간에는 알림이 와도 기기에 팝업이 뜨지 않고 알림 목록에만 쌓여요.")
            }

            Section {
                NavigationLink {
                    SeenHistoryView()
                } label: {
                    Label("받은 알림 기록", systemImage: "list.bullet.rectangle")
                }
            } footer: {
                Text("기기가 받은 알림의 앱, 제목, 부제목, 본문이에요. 여기서 사람이나 채팅방 이름을 골라 필터에 넣을 수 있어요. 이 기록은 이 iPhone에만 저장돼요.")
            }

            Section {
                Label {
                    Text(link.isReady ? "연결됨" : "기기가 연결되면 설정이 기기로 전송돼요")
                } icon: {
                    Image(systemName: link.isReady ? "checkmark.circle.fill" : "antenna.radiowaves.left.and.right.slash")
                        .foregroundStyle(link.isReady ? .green : .secondary)
                }
            } header: {
                Text("처음 한 번 확인")
            } footer: {
                Text("알림이 기기에 오지 않으면: iPhone 설정 > Bluetooth > NU40 iPod의 (i) > \"시스템 알림 공유\"를 켜 주세요. 카카오톡은 설정 > 알림 > 카카오톡 > 미리보기를 \"항상\"으로 해야 사람·채팅방 이름으로 고를 수 있어요.")
            }
        }
        .navigationTitle("알림 필터")
        .searchable(text: $query, prompt: "앱 검색")
    }

    private var filtered: [AppRule] {
        let q = query.trimmingCharacters(in: .whitespaces)
        let list = q.isEmpty ? store.visibleRules : store.visibleRules.filter {
            $0.name.localizedCaseInsensitiveContains(q) || $0.id.localizedCaseInsensitiveContains(q)
        }
        return list.sorted { $0.name.localizedStandardCompare($1.name) == .orderedAscending }
    }

    private func row(_ rule: AppRule) -> some View {
        NavigationLink {
            AppRuleView(appId: rule.id)
        } label: {
            HStack {
                Text(rule.name)
                Spacer()
                Text(summary(rule)).font(.subheadline).foregroundStyle(rule.mode == .off ? Color.secondary : Color.blue)
            }
        }
    }

    private func summary(_ rule: AppRule) -> String {
        switch rule.mode {
        case .off: return "끔"
        case .all: return "모두"
        case .selected: return "선택 \(store.senders(for: rule.id).count)"
        }
    }

    private func minutesBinding(_ key: WritableKeyPath<DoNotDisturb, Int>) -> Binding<Date> {
        Binding {
            let m = store.dnd[keyPath: key]
            return Calendar.current.date(bySettingHour: m / 60, minute: m % 60, second: 0, of: Date()) ?? Date()
        } set: { date in
            let c = Calendar.current.dateComponents([.hour, .minute], from: date)
            store.dnd[keyPath: key] = (c.hour ?? 0) * 60 + (c.minute ?? 0)
        }
    }
}

// MARK: - One app
struct AppRuleView: View {
    let appId: String
    @Environment(NotificationStore.self) private var store
    @State private var newName = ""

    private var rule: AppRule? { store.rule(for: appId) }

    var body: some View {
        List {
            Section {
                Picker("이 앱의 알림", selection: Binding(
                    get: { rule?.mode ?? .off },
                    set: { store.setMode($0, for: appId) })) {
                    ForEach(RuleMode.allCases) { Text($0.title).tag($0) }
                }
                .pickerStyle(.segmented)
            } footer: {
                Text(footerText)
            }

            if rule?.mode == .selected {
                Section("허용한 사람·채팅방") {
                    let list = store.senders(for: appId)
                    if list.isEmpty {
                        Text("아직 없어요. 아래에서 추가하세요.").foregroundStyle(.secondary)
                    }
                    ForEach(list) { s in
                        Text(s.name)
                    }
                    .onDelete { offsets in
                        let list = store.senders(for: appId)
                        offsets.map { list[$0] }.forEach(store.removeSender)
                    }
                }

                let candidates = store.candidates(for: appId).filter { c in
                    !store.senders(for: appId).contains { $0.name.caseInsensitiveCompare(c) == .orderedSame }
                }
                Section {
                    if candidates.isEmpty {
                        Text("이 앱의 알림이 한 번 오면 여기에 이름이 나타나요.").foregroundStyle(.secondary)
                    }
                    ForEach(candidates, id: \.self) { name in
                        Button {
                            store.addSender(name, appId: appId)
                        } label: {
                            HStack {
                                Text(name).foregroundStyle(.primary)
                                Spacer()
                                Image(systemName: "plus.circle.fill")
                            }
                        }
                    }
                } header: {
                    Text("최근 알림에서 고르기")
                } footer: {
                    Text("실제로 받은 알림의 제목과 부제목이에요. 그대로 고르면 이름이 정확히 맞아요.")
                }

                Section {
                    HStack {
                        TextField("이름 직접 입력", text: $newName)
                            .submitLabel(.done)
                            .onSubmit(add)
                        Button("추가", action: add).disabled(newName.trimmingCharacters(in: .whitespaces).isEmpty)
                    }
                } footer: {
                    Text("알림의 제목이나 부제목에 이 글자가 들어 있으면 허용돼요. 대소문자는 구분하지 않아요.")
                }
            }
        }
        .navigationTitle(rule?.name ?? appId)
        .navigationBarTitleDisplayMode(.inline)
    }

    private var footerText: String {
        switch rule?.mode ?? .off {
        case .off: return "이 앱의 알림은 기기에 표시하지 않아요."
        case .all: return "이 앱의 모든 알림을 기기에 표시해요."
        case .selected: return "아래에서 고른 사람이나 채팅방의 알림만 기기에 표시해요."
        }
    }

    private func add() {
        store.addSender(newName, appId: appId)
        newName = ""
    }
}

// MARK: - History
struct SeenHistoryView: View {
    @Environment(NotificationStore.self) private var store

    var body: some View {
        List {
            if store.seen.isEmpty {
                ContentUnavailableView("받은 알림이 없어요", systemImage: "bell.slash",
                                       description: Text("기기가 연결된 상태에서 알림이 오면 여기에 기록돼요."))
            }
            ForEach(store.seen) { n in
                VStack(alignment: .leading, spacing: 3) {
                    HStack {
                        Text(n.appName).font(.caption.bold())
                        Spacer()
                        Label(n.allowed ? "표시됨" : "걸러짐", systemImage: n.allowed ? "checkmark.circle.fill" : "xmark.circle")
                            .font(.caption)
                            .foregroundStyle(n.allowed ? .green : .secondary)
                        Text(n.date.formatted(date: .omitted, time: .shortened)).font(.caption).foregroundStyle(.secondary)
                    }
                    if !n.title.isEmpty { Text("제목: \(n.title)") }
                    if !n.subtitle.isEmpty { Text("부제목: \(n.subtitle)").foregroundStyle(.secondary) }
                    if !n.message.isEmpty { Text(n.message).font(.footnote).foregroundStyle(.secondary).lineLimit(2) }
                }
                .font(.subheadline)
            }
        }
        .navigationTitle("받은 알림 기록")
        .toolbar {
            if !store.seen.isEmpty {
                ToolbarItem(placement: .primaryAction) {
                    Button("지우기", role: .destructive) { store.clearHistory() }
                }
            }
        }
    }
}
