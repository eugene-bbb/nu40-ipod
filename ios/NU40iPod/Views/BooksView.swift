import SwiftUI
import UniformTypeIdentifiers

struct BooksView: View {
    @Environment(BookStore.self) private var store
    @Environment(DeviceLink.self) private var link

    @State private var showImporter = false
    @State private var renaming: Book?
    @State private var newTitle = ""

    private var textTypes: [UTType] {
        [.plainText, .text, UTType(filenameExtension: "txt")].compactMap { $0 }
    }

    var body: some View {
        List {
            if let title = store.openTitle, link.isReady {
                Section {
                    Label("기기에서 읽는 중: \(title)", systemImage: "book.fill")
                        .font(.subheadline)
                        .foregroundStyle(.blue)
                }
            }

            if store.books.isEmpty && !store.importing {
                Section {
                    ContentUnavailableView {
                        Label("책이 없어요", systemImage: "books.vertical")
                    } description: {
                        Text("오른쪽 위 + 버튼으로 TXT 파일을 추가하세요.\n인코딩(UTF-8, EUC-KR/CP949)은 자동으로 맞춰요.")
                    }
                }
            }

            Section {
                ForEach(store.books) { book in
                    VStack(alignment: .leading, spacing: 3) {
                        Text(book.title).font(.body)
                        HStack(spacing: 8) {
                            Text("약 \(book.lineCount / 11)쪽")
                            Text("\(store.progress(of: book))% 읽음")
                        }
                        .font(.caption)
                        .foregroundStyle(.secondary)
                    }
                    .contextMenu {
                        Button("이름 바꾸기", systemImage: "pencil") {
                            newTitle = book.title
                            renaming = book
                        }
                    }
                }
                .onDelete { store.delete(at: $0) }
            } footer: {
                if !store.books.isEmpty {
                    Text("기기에서 메뉴 > 책을 열면 이 목록이 나와요. 왼쪽으로 밀어 삭제할 수 있어요.\n읽는 동안에는 iPhone이 블루투스 범위에 있고 앱이 꺼져 있지 않아야 해요.")
                }
            }

            if let error = store.lastError {
                Section { Text(error).font(.footnote).foregroundStyle(.red) }
            }
        }
        .navigationTitle("책")
        .toolbar {
            ToolbarItem(placement: .primaryAction) {
                if store.importing {
                    ProgressView()
                } else {
                    Button { showImporter = true } label: { Image(systemName: "plus") }
                }
            }
        }
        .fileImporter(isPresented: $showImporter, allowedContentTypes: textTypes, allowsMultipleSelection: true) { result in
            if case .success(let urls) = result {
                Task { await store.importFiles(urls) }
            }
        }
        .alert("이름 바꾸기", isPresented: Binding(get: { renaming != nil }, set: { if !$0 { renaming = nil } })) {
            TextField("제목", text: $newTitle)
            Button("저장") { if let b = renaming { store.rename(b, to: newTitle) }; renaming = nil }
            Button("취소", role: .cancel) { renaming = nil }
        } message: {
            Text("기기 화면에는 한 줄에 들어가는 만큼만 보여요.")
        }
    }
}
