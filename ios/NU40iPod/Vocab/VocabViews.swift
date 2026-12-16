import SwiftUI
import UniformTypeIdentifiers

// MARK: - Main screen
struct VocabHomeView: View {
    @Environment(VocabStore.self) private var store
    @Environment(DeviceLink.self) private var link
    @State private var showStarter = false
    @State private var showImport = false
    @State private var showPhoto = false
    @State private var newWord = false
    @State private var renameTarget: String?
    @State private var renameText = ""

    var body: some View {
        @Bindable var store = store
        List {
            Section {
                HStack {
                    VStack(alignment: .leading, spacing: 2) {
                        Text(store.streak > 0 ? "연속 \(store.streak)일째" : "오늘 시작해 볼까요?").font(.headline)
                        Text(store.studiedToday > 0 ? "오늘 \(store.studiedToday)문제 · 정답 \(store.correctToday)" : "기기에서 공부하면 여기에 기록돼요")
                            .font(.subheadline).foregroundStyle(.secondary)
                    }
                    Spacer()
                    Image(systemName: "flame.fill").foregroundStyle(store.streak > 0 ? .orange : .gray.opacity(0.4)).font(.title2)
                }
                HStack {
                    Label("기기에 담긴 단어", systemImage: "externaldrive.connected.to.line.under")
                    Spacer()
                    Text(store.deviceCount.map { "\($0)개" } ?? "—").foregroundStyle(.secondary)
                }
                HStack {
                    syncStatus
                    Spacer()
                    Button("지금 보내기") { store.pushLibrary() }
                        .buttonStyle(.bordered)
                        .disabled(!link.isReady || store.enabledWords.isEmpty)
                }
            } footer: {
                Text(store.overLimit ? "기기에는 최대 \(VocabStore.deviceLimit)개까지 담겨요. 일부 단어장을 꺼 주세요." : "단어를 추가하거나 고치면 자동으로 기기에 전송돼요.")
            }

            Section {
                Stepper("하루 새 단어  \(store.newPerDay)개", value: $store.newPerDay, in: 1...100, step: 5)
                Stepper("하루 복습 최대  \(store.reviewCap)개", value: $store.reviewCap, in: 10...500, step: 10)
                Picker("카드 방향", selection: $store.direction) {
                    Text("단어 → 뜻").tag(0)
                    Text("뜻 → 단어").tag(1)
                    Text("섞어서").tag(2)
                }
            } header: {
                Text("공부 계획")
            } footer: {
                Text("기기가 매일 복습할 때가 된 단어와 새 단어를 알아서 골라요. 카드를 보고 '몰라요 · 알아요 · 쉬워요'로 답하면 다음 복습 간격이 정해져요 (Anki 방식). 기기 설정에서도 바꿀 수 있어요.")
            }

            Section {
                if store.collections.isEmpty {
                    Text("아직 단어장이 없어요. 아래에서 추가해 보세요.").foregroundStyle(.secondary)
                }
                ForEach(store.collections, id: \.self) { name in
                    HStack {
                        NavigationLink {
                            CollectionView(name: name)
                        } label: {
                            VStack(alignment: .leading, spacing: 2) {
                                Text(name)
                                Text(summary(name)).font(.caption).foregroundStyle(.secondary)
                            }
                        }
                        Toggle("", isOn: Binding(get: { store.isEnabled(name) }, set: { store.setEnabled($0, collection: name) }))
                            .labelsHidden()
                    }
                    .swipeActions(edge: .leading) {
                        Button { renameText = name; renameTarget = name } label: { Label("이름", systemImage: "pencil") }.tint(.blue)
                    }
                    .contextMenu {
                        Button { renameText = name; renameTarget = name } label: { Label("이름 바꾸기", systemImage: "pencil") }
                    }
                }
            } header: {
                Text("단어장")
            } footer: {
                Text("단어장을 오른쪽으로 밀거나 길게 누르면 이름(제목)을 바꿀 수 있어요. 스위치를 끄면 그 단어장은 기기에서 빠져요 (공부 기록은 유지돼요). 기기에는 최대 30개 단어장이 담겨요. 기기의 \"공부 범위\"에서 단어장을 여러 개 골라 한꺼번에 공부할 수 있어요.")
            }

            Section("모아보기") {
                NavigationLink { FilteredListView(title: "즐겨찾기", filter: { $0.star }) } label: {
                    Label("즐겨찾기  \(store.words.filter(\.star).count)", systemImage: "star.fill")
                }
                NavigationLink { FilteredListView(title: "오답노트", filter: { $0.weak }, noteMode: true) } label: {
                    Label("오답노트  \(store.words.filter(\.weak).count)", systemImage: "exclamationmark.circle.fill")
                }
                NavigationLink { FilteredListView(title: "외운 단어", filter: { $0.isMastered }) } label: {
                    Label("외운 단어  \(store.words.filter(\.isMastered).count)", systemImage: "checkmark.seal.fill")
                }
            }

            let langs = VocabLang.allCases.filter { l in store.words.contains { $0.lang == l } }
            if !langs.isEmpty {
                Section("언어별 보기") {
                    ForEach(langs) { l in
                        NavigationLink { FilteredListView(title: l.name, filter: { $0.lang == l }) } label: {
                            Label("\(l.name)  \(store.words.filter { $0.lang == l }.count)", systemImage: "character.bubble")
                        }
                    }
                }
            }

            Section("단어 추가") {
                Button { showPhoto = true } label: { Label("사진으로 추가 (교과서·문서)", systemImage: "camera.viewfinder") }
                Button { showImport = true } label: { Label("붙여넣기 · 파일로 추가", systemImage: "doc.on.clipboard") }
                Button { newWord = true } label: { Label("직접 한 개 추가", systemImage: "plus.circle") }
                Button { showStarter = true } label: { Label("기본 단어장 받기", systemImage: "books.vertical") }
            }
        }
        .navigationTitle("단어장")
        .alert("단어장 이름", isPresented: Binding(get: { renameTarget != nil }, set: { if !$0 { renameTarget = nil } })) {
            TextField("이름", text: $renameText)
            Button("취소", role: .cancel) {}
            Button("바꾸기") { if let t = renameTarget { store.renameCollection(t, to: renameText) } }
        }
        .sheet(isPresented: $showStarter) { NavigationStack { StarterPacksView() } }
        .sheet(isPresented: $showImport) { NavigationStack { ImportTextView() } }
        .sheet(isPresented: $showPhoto) { NavigationStack { PhotoImportView() } }
        .sheet(isPresented: $newWord) {
            NavigationStack { WordEditView(word: nil, collection: store.collections.first ?? "내 단어") }
        }
    }

    private func summary(_ name: String) -> String {
        let w = store.words(in: name)
        let fresh = w.filter { $0.state == 0 }.count
        let learning = w.filter { $0.state == 1 }.count
        let done = w.filter(\.isMastered).count
        return "\(w.count)개 · 신규 \(fresh) · 학습 \(learning) · 외움 \(done)"
    }

    @ViewBuilder private var syncStatus: some View {
        switch store.sync {
        case .idle: Text(link.isReady ? "연결됨" : "기기 연결 필요").font(.footnote).foregroundStyle(.secondary)
        case .sending(let p): HStack { ProgressView(value: p).frame(width: 90); Text("전송 중").font(.footnote).foregroundStyle(.secondary) }
        case .done(let n): Label("\(n)개 전송됨", systemImage: "checkmark.circle.fill").font(.footnote).foregroundStyle(.green)
        case .failed(let m): Text(m).font(.caption).foregroundStyle(.red)
        }
    }
}

/// Words matching a condition (favourites, wrong-answer notebook, mastered)
struct FilteredListView: View {
    let title: String
    let filter: (VocabWord) -> Bool
    var noteMode = false                       // wrong-answer notebook: grouped by date, swipe to remove
    @Environment(VocabStore.self) private var store
    @State private var byDate = true

    private func dayText(_ day: Int) -> String {
        if day == 0 { return "날짜 모름" }
        let today = VocabStore.dayNumber()
        if day == today { return "오늘" }
        if day == today - 1 { return "어제" }
        let d = Date(timeIntervalSince1970: Double(day) * 86400)
        let f = DateFormatter()
        f.dateFormat = "M월 d일"
        f.timeZone = TimeZone(secondsFromGMT: 0)
        return f.string(from: d)
    }

    @ViewBuilder private func row(_ w: VocabWord) -> some View {
        VStack(alignment: .leading, spacing: 2) {
            HStack {
                Text(w.word)
                if !w.reading.isEmpty { Text(w.reading).font(.caption).foregroundStyle(.secondary) }
                Spacer()
                if noteMode { Text("\(w.wrongCnt)회").font(.caption).foregroundStyle(.orange) }
            }
            Text(w.meaning).font(.subheadline).foregroundStyle(.secondary)
        }
        .swipeActions {
            if noteMode {
                Button(role: .destructive) { store.setNote(false, ids: [w.id]) } label: { Label("노트에서 삭제", systemImage: "trash") }
            }
        }
    }

    var body: some View {
        let list = store.words.filter(filter)
        List {
            if noteMode {
                Picker("보기", selection: $byDate) {
                    Text("날짜별").tag(true)
                    Text("단어별").tag(false)
                }
                .pickerStyle(.segmented)
            }
            if list.isEmpty { Text("아직 없어요").foregroundStyle(.secondary) }
            if noteMode && byDate {
                let days = Array(Set(list.map(\.wrongDay))).sorted(by: >)
                ForEach(days, id: \.self) { d in
                    Section(dayText(d)) {
                        ForEach(list.filter { $0.wrongDay == d }) { row($0) }
                    }
                }
            } else {
                ForEach(noteMode ? list.sorted { $0.word.localizedCompare($1.word) == .orderedAscending } : list) { row($0) }
            }
        }
        .navigationTitle(title)
        .toolbar {
            if noteMode && !list.isEmpty {
                ToolbarItem(placement: .primaryAction) {
                    Button("모두 비우기", role: .destructive) { store.setNote(false, ids: list.map(\.id)) }
                }
            }
        }
    }
}

// MARK: - One word list
struct CollectionView: View {
    let name: String
    @Environment(VocabStore.self) private var store
    @Environment(\.dismiss) private var dismiss
    @State private var query = ""
    @State private var editing: VocabWord?
    @State private var adding = false
    @State private var confirmDelete = false
    @State private var renaming = false
    @State private var renameText = ""

    private var list: [VocabWord] {
        let all = store.words(in: name)
        guard !query.isEmpty else { return all }
        return all.filter { $0.word.localizedCaseInsensitiveContains(query) || $0.meaning.localizedCaseInsensitiveContains(query) || $0.reading.localizedCaseInsensitiveContains(query) }
    }

    var body: some View {
        List {
            ForEach(list) { w in
                Button { editing = w } label: {
                    HStack(alignment: .firstTextBaseline) {
                        VStack(alignment: .leading, spacing: 2) {
                            HStack {
                                Text(w.word).foregroundStyle(.primary)
                                if !w.reading.isEmpty { Text(w.reading).font(.caption).foregroundStyle(.secondary) }
                            }
                            Text(w.meaning).font(.subheadline).foregroundStyle(.secondary)
                        }
                        Spacer()
                        if w.star { Image(systemName: "star.fill").foregroundStyle(.yellow).font(.caption) }
                        Circle().fill(stateColor(w)).frame(width: 10, height: 10)
                    }
                }
            }
            .onDelete { offsets in
                let l = list
                store.delete(ids: Set(offsets.map { l[$0].id }))
            }
        }
        .navigationTitle(name)
        .searchable(text: $query, prompt: "단어 검색")
        .toolbar {
            ToolbarItem(placement: .primaryAction) {
                Menu {
                    Button { adding = true } label: { Label("단어 추가", systemImage: "plus") }
                    Button { renameText = name; renaming = true } label: { Label("이름 바꾸기", systemImage: "pencil") }
                    Button(role: .destructive) { confirmDelete = true } label: { Label("단어장 삭제", systemImage: "trash") }
                } label: { Image(systemName: "ellipsis.circle") }
            }
        }
        .alert("단어장 이름", isPresented: $renaming) {
            TextField("이름", text: $renameText)
            Button("취소", role: .cancel) {}
            Button("바꾸기") { store.renameCollection(name, to: renameText); dismiss() }
        }
        .sheet(item: $editing) { w in NavigationStack { WordEditView(word: w, collection: name) } }
        .sheet(isPresented: $adding) { NavigationStack { WordEditView(word: nil, collection: name) } }
        .confirmationDialog("이 단어장의 단어 \(store.words(in: name).count)개를 모두 지울까요?", isPresented: $confirmDelete, titleVisibility: .visible) {
            Button("삭제", role: .destructive) { store.deleteCollection(name); dismiss() }
        }
    }

    private func stateColor(_ w: VocabWord) -> Color {
        switch w.state {
        case 0: return .gray.opacity(0.4)
        case 1: return .orange
        default: return w.isMastered ? .green : .teal
        }
    }
}

// MARK: - Add / edit one word
struct WordEditView: View {
    let word: VocabWord?
    let collection: String
    @Environment(VocabStore.self) private var store
    @Environment(\.dismiss) private var dismiss

    @State private var lang: VocabLang = .en
    @State private var text = ""
    @State private var reading = ""
    @State private var meaning = ""
    @State private var example = ""
    @State private var coll = ""

    var body: some View {
        Form {
            Section {
                Picker("언어", selection: $lang) { ForEach(VocabLang.allCases) { Text($0.name).tag($0) } }
                TextField("단어", text: $text)
                TextField("읽기 · 발음 (선택)", text: $reading)
                TextField("뜻", text: $meaning)
                TextField("예문 (선택)", text: $example, axis: .vertical)
            } footer: {
                Text("기기 화면 크기 때문에 단어는 30바이트, 뜻은 60바이트, 예문은 70바이트까지만 보여요. (한글 한 글자 = 3바이트)")
            }
            Section("단어장") { TextField("단어장 이름", text: $coll) }
            if lang.isCJK, !text.isEmpty {
                Button("읽기 자동 입력") { reading = TextExtractor.reading(for: text, lang: lang) }
            }
        }
        .navigationTitle(word == nil ? "단어 추가" : "단어 수정")
        .navigationBarTitleDisplayMode(.inline)
        .toolbar {
            ToolbarItem(placement: .cancellationAction) { Button("취소") { dismiss() } }
            ToolbarItem(placement: .confirmationAction) {
                Button("저장") { save() }.disabled(text.trimmingCharacters(in: .whitespaces).isEmpty || meaning.trimmingCharacters(in: .whitespaces).isEmpty)
            }
        }
        .onAppear {
            if let w = word { lang = w.lang; text = w.word; reading = w.reading; meaning = w.meaning; example = w.example; coll = w.collection }
            else { coll = collection }
        }
    }

    private func save() {
        let c = coll.trimmingCharacters(in: .whitespaces).isEmpty ? "내 단어" : coll
        if var w = word {
            w.lang = lang; w.word = text; w.reading = reading; w.meaning = meaning; w.example = example; w.collection = c
            store.update(w)
        } else {
            store.add([VocabWord(id: 0, lang: lang, word: text, reading: reading, meaning: meaning, example: example, collection: c)])
        }
        dismiss()
    }
}

// MARK: - Starter packs
struct StarterPacksView: View {
    @Environment(VocabStore.self) private var store
    @Environment(\.dismiss) private var dismiss

    var body: some View {
        List {
            ForEach(StarterPacks.all) { pack in
                HStack {
                    VStack(alignment: .leading, spacing: 2) {
                        Text(pack.id)
                        Text(pack.detail).font(.caption).foregroundStyle(.secondary)
                    }
                    Spacer()
                    if store.collections.contains(pack.id) {
                        Label("추가됨", systemImage: "checkmark").font(.footnote).foregroundStyle(.green)
                    } else {
                        Button("추가") { store.addStarter(pack) }.buttonStyle(.bordered)
                    }
                }
            }
        }
        .navigationTitle("기본 단어장")
        .toolbar { ToolbarItem(placement: .confirmationAction) { Button("완료") { dismiss() } } }
    }
}

// MARK: - Paste / file import
struct ImportTextView: View {
    @Environment(VocabStore.self) private var store
    @Environment(\.dismiss) private var dismiss
    @State private var lang: VocabLang = .en
    @State private var collection = "가져온 단어"
    @State private var text = ""
    @State private var showFile = false

    private var parsed: [VocabWord] {
        Self.parse(text, lang: lang, collection: collection.isEmpty ? "가져온 단어" : collection)
    }

    var body: some View {
        Form {
            Section {
                Picker("언어", selection: $lang) { ForEach(VocabLang.allCases) { Text($0.name).tag($0) } }
                TextField("단어장 이름", text: $collection)
            }
            Section {
                TextEditor(text: $text).frame(minHeight: 180).font(.body.monospaced())
                Button { showFile = true } label: { Label("파일에서 불러오기 (txt, csv)", systemImage: "folder") }
            } header: {
                Text("단어 목록")
            } footer: {
                Text("한 줄에 단어 하나. 탭이나 쉼표로 나눠요: 단어, 뜻, 읽기(선택), 예문(선택)\n예)  apple, 사과\n예)  食べる, 먹다, たべる")
            }
            Section {
                Text("\(parsed.count)개를 추가해요").foregroundStyle(parsed.isEmpty ? .secondary : .primary)
            }
        }
        .navigationTitle("붙여넣기로 추가")
        .navigationBarTitleDisplayMode(.inline)
        .toolbar {
            ToolbarItem(placement: .cancellationAction) { Button("취소") { dismiss() } }
            ToolbarItem(placement: .confirmationAction) {
                Button("추가") { store.add(parsed); dismiss() }.disabled(parsed.isEmpty)
            }
        }
        .fileImporter(isPresented: $showFile, allowedContentTypes: [.plainText, .commaSeparatedText, .tabSeparatedText, .text]) { result in
            guard case .success(let url) = result else { return }
            let ok = url.startAccessingSecurityScopedResource()
            defer { if ok { url.stopAccessingSecurityScopedResource() } }
            if let data = try? Data(contentsOf: url), let s = String(data: data, encoding: .utf8) ?? String(data: data, encoding: .utf16) {
                text = s
            }
        }
    }

    /// word, meaning, reading, example  (tab, comma or semicolon separated; "quoted, text" is kept together)
    static func parse(_ text: String, lang: VocabLang, collection: String) -> [VocabWord] {
        var out: [VocabWord] = []
        for raw in text.split(whereSeparator: \.isNewline) {
            let line = String(raw).trimmingCharacters(in: .whitespaces)
            if line.isEmpty || line.hasPrefix("#") { continue }
            let f = split(line)
            guard f.count >= 2, !f[0].isEmpty, !f[1].isEmpty else { continue }
            if f[0].lowercased() == "word" || f[0] == "단어" { continue }                    // header row
            out.append(VocabWord(id: 0, lang: lang, word: f[0], reading: f.count > 2 ? f[2] : "", meaning: f[1],
                                 example: f.count > 3 ? f[3] : "", collection: collection))
        }
        return out
    }

    private static func split(_ line: String) -> [String] {
        let sep: Character = line.contains("\t") ? "\t" : (line.contains(",") ? "," : (line.contains(";") ? ";" : "\t"))
        var fields: [String] = []
        var cur = ""
        var quoted = false
        for ch in line {
            if ch == "\"" { quoted.toggle(); continue }
            if ch == sep && !quoted { fields.append(cur.trimmingCharacters(in: .whitespaces)); cur = ""; continue }
            cur.append(ch)
        }
        fields.append(cur.trimmingCharacters(in: .whitespaces))
        return fields
    }
}
