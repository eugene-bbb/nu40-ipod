import SwiftUI
import PhotosUI
import VisionKit
import Translation

/// Camera scan of a page (VisionKit) wrapped for SwiftUI.
struct DocumentScanner: UIViewControllerRepresentable {
    let onFinish: ([UIImage]) -> Void

    func makeCoordinator() -> Coordinator { Coordinator(onFinish: onFinish) }

    func makeUIViewController(context: Context) -> VNDocumentCameraViewController {
        let vc = VNDocumentCameraViewController()
        vc.delegate = context.coordinator
        return vc
    }

    func updateUIViewController(_ vc: VNDocumentCameraViewController, context: Context) {}

    final class Coordinator: NSObject, VNDocumentCameraViewControllerDelegate {
        let onFinish: ([UIImage]) -> Void
        init(onFinish: @escaping ([UIImage]) -> Void) { self.onFinish = onFinish }

        func documentCameraViewController(_ controller: VNDocumentCameraViewController, didFinishWith scan: VNDocumentCameraScan) {
            let images = (0..<scan.pageCount).map { scan.imageOfPage(at: $0) }
            controller.dismiss(animated: true) { self.onFinish(images) }
        }
        func documentCameraViewControllerDidCancel(_ controller: VNDocumentCameraViewController) {
            controller.dismiss(animated: true) { self.onFinish([]) }
        }
        func documentCameraViewController(_ controller: VNDocumentCameraViewController, didFailWithError error: Error) {
            controller.dismiss(animated: true) { self.onFinish([]) }
        }
    }
}

/// Take a photo of a textbook page or document: the words in it become vocabulary.
struct PhotoImportView: View {
    @Environment(VocabStore.self) private var store
    @Environment(\.dismiss) private var dismiss

    @State private var lang: VocabLang = .en
    @State private var collection = ""
    @State private var photoItems: [PhotosPickerItem] = []
    @State private var showCamera = false
    @State private var busy = false
    @State private var message = ""
    @State private var candidates: [TextExtractor.Candidate] = []
    @State private var recognized = ""
    @State private var translationConfig: TranslationSession.Configuration?
    @State private var translating = false

    var body: some View {
        List {
            Section {
                Picker("사진 속 언어", selection: $lang) {
                    ForEach(VocabLang.allCases.filter { $0 != .other }) { Text($0.name).tag($0) }
                }
                HStack {
                    TextField("제목 (예: 3과 본문, 토익 RC)", text: $collection)
                        .submitLabel(.done)
                    if !collection.isEmpty {
                        Button { collection = "" } label: { Image(systemName: "xmark.circle.fill").foregroundStyle(.secondary) }
                            .buttonStyle(.plain)
                    }
                }
                if !store.collections.isEmpty {
                    Menu {
                        ForEach(store.collections, id: \.self) { name in
                            Button(name) { collection = name }
                        }
                    } label: { Label("기존 단어장에 추가", systemImage: "books.vertical") }
                }
            } footer: {
                Text("제목이 곧 단어장 이름이에요. 비워 두면 \"\(defaultTitle)\"로 저장돼요. 나중에 단어장 목록에서 밀어서 이름을 바꿀 수 있고, 기기의 \"공부 범위\"에서 여러 제목을 함께 고를 수 있어요. 글자 읽기와 번역은 모두 이 iPhone 안에서 이루어지고 사진은 저장하지 않아요.")
            }

            Section {
                Button { showCamera = true } label: { Label("카메라로 문서 스캔", systemImage: "doc.viewfinder") }
                PhotosPicker(selection: $photoItems, maxSelectionCount: 6, matching: .images) {
                    Label("사진 앨범에서 고르기", systemImage: "photo.on.rectangle")
                }
                if busy { HStack { ProgressView(); Text("글자를 읽는 중...").foregroundStyle(.secondary) } }
                if !message.isEmpty { Text(message).font(.footnote).foregroundStyle(.secondary) }
            }

            if !candidates.isEmpty {
                Section {
                    HStack {
                        Button("전체 선택") { for i in candidates.indices { candidates[i].selected = true } }
                        Spacer()
                        Button("전체 해제") { for i in candidates.indices { candidates[i].selected = false } }
                    }.font(.subheadline)
                    if lang.translationCode != nil {
                        Button {
                            startTranslation()
                        } label: {
                            HStack {
                                Label("뜻 자동 번역 (한국어)", systemImage: "character.bubble")
                                Spacer()
                                if translating { ProgressView() }
                            }
                        }
                        .disabled(translating)
                    }
                } footer: {
                    Text("번역은 iPhone 안에서 이루어져요. 처음에는 번역 언어 다운로드를 묻을 수 있어요. 뜻은 아래에서 직접 고칠 수도 있어요.")
                }

                Section("뽑힌 단어 \(candidates.count)개  ·  선택 \(candidates.filter(\.selected).count)개") {
                    ForEach($candidates) { $c in
                        HStack(alignment: .top) {
                            Button { c.selected.toggle() } label: {
                                Image(systemName: c.selected ? "checkmark.circle.fill" : "circle")
                                    .foregroundStyle(c.selected ? Color.accentColor : .secondary)
                            }
                            .buttonStyle(.plain)
                            VStack(alignment: .leading, spacing: 2) {
                                HStack {
                                    Text(c.text).font(.body.weight(.medium))
                                    if c.count > 1 { Text("×\(c.count)").font(.caption).foregroundStyle(.secondary) }
                                }
                                TextField("뜻", text: $c.meaning)
                                    .font(.subheadline)
                                if !c.example.isEmpty { Text(c.example).font(.caption).foregroundStyle(.secondary).lineLimit(2) }
                            }
                        }
                    }
                }
            }
        }
        .navigationTitle("사진으로 단어 추가")
        .navigationBarTitleDisplayMode(.inline)
        .toolbar {
            ToolbarItem(placement: .cancellationAction) { Button("닫기") { dismiss() } }
            ToolbarItem(placement: .confirmationAction) {
                Button("추가") { addSelected() }.disabled(candidates.filter { $0.selected && !$0.meaning.isEmpty }.isEmpty)
            }
        }
        .fullScreenCover(isPresented: $showCamera) {
            DocumentScanner { images in
                showCamera = false
                if !images.isEmpty { process(images) }
            }
            .ignoresSafeArea()
        }
        .onChange(of: photoItems) { _, items in
            guard !items.isEmpty else { return }
            Task {
                var images: [UIImage] = []
                for item in items {
                    if let data = try? await item.loadTransferable(type: Data.self), let img = UIImage(data: data) { images.append(img) }
                }
                await MainActor.run { photoItems = []; process(images) }
            }
        }
        .translationTask(translationConfig) { session in
            await translate(with: session)
        }
    }

    private var defaultTitle: String {
        let f = DateFormatter()
        f.locale = Locale(identifier: "ko_KR")
        f.dateFormat = "M월 d일 HH:mm"
        return "사진 \(f.string(from: Date()))"
    }

    // MARK: actions
    private func process(_ images: [UIImage]) {
        busy = true
        message = ""
        candidates = []
        Task {
            do {
                let text = try await TextExtractor.recognize(images: images, lang: lang)
                let found = TextExtractor.candidates(from: text, lang: lang)
                await MainActor.run {
                    recognized = text
                    candidates = Array(found.prefix(150))
                    busy = false
                    message = found.isEmpty ? "글자를 찾지 못했어요. 언어를 확인하거나 더 밝고 선명하게 찍어 보세요." : "\(found.count)개의 단어를 찾았어요. 필요 없는 건 체크를 풀어 주세요."
                }
            } catch {
                await MainActor.run { busy = false; message = "글자를 읽지 못했어요: \(error.localizedDescription)" }
            }
        }
    }

    private func startTranslation() {
        guard let code = lang.translationCode else { return }
        translating = true
        let config = TranslationSession.Configuration(source: Locale.Language(identifier: code), target: Locale.Language(identifier: "ko"))
        if translationConfig != nil, translationConfig == config { translationConfig?.invalidate() } else { translationConfig = config }
    }

    @MainActor
    private func translate(with session: TranslationSession) async {
        let requests = candidates.filter { $0.selected && $0.meaning.isEmpty }
            .map { TranslationSession.Request(sourceText: $0.text, clientIdentifier: $0.id.uuidString) }
        do {
            let responses = try await session.translations(from: requests)
            for r in responses {
                if let i = candidates.firstIndex(where: { $0.id.uuidString == r.clientIdentifier }) {
                    candidates[i].meaning = r.targetText
                }
            }
            message = "뜻을 채웠어요. 어색한 건 직접 고쳐 주세요."
        } catch {
            message = "번역하지 못했어요. 설정 > 앱 > 번역에서 언어를 내려받았는지 확인해 주세요."
        }
        translating = false
    }

    private func addSelected() {
        let typed = collection.trimmingCharacters(in: .whitespaces)
        let name = typed.isEmpty ? defaultTitle : typed
        let words = candidates.filter { $0.selected && !$0.meaning.isEmpty }.map { c in
            VocabWord(id: 0, lang: lang, word: c.text, reading: TextExtractor.reading(for: c.text, lang: lang),
                      meaning: c.meaning, example: c.example, collection: name)
        }
        store.add(words)
        dismiss()
    }
}
