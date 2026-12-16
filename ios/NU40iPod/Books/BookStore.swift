import Foundation
import Observation

struct Book: Identifiable, Codable, Equatable {
    var id: UUID
    var title: String
    var fileName: String          // stored copy: <id>.txt
    var lineCount: Int
    var addedAt: Date
}

/// The phone-side "book server": keeps the library, wraps text into display
/// lines, and answers the device's LIST / OPEN / GET / MARK requests.
@Observable
final class BookStore {

    private(set) var books: [Book] = []
    private(set) var importing = false
    private(set) var lastError: String?
    /// Title of the book the device is reading right now (nil when none).
    private(set) var openTitle: String?

    @ObservationIgnored private var current: Int = 0
    @ObservationIgnored private var currentLines: [String] = []
    @ObservationIgnored private var currentID: UUID?
    @ObservationIgnored private weak var link: DeviceLink?

    private let fm = FileManager.default
    private let bookmarksKey = "nu40.bookmarks"

    // MARK: Paths
    private var supportDir: URL {
        let base = fm.urls(for: .applicationSupportDirectory, in: .userDomainMask)[0].appendingPathComponent("Books", isDirectory: true)
        try? fm.createDirectory(at: base, withIntermediateDirectories: true)
        return base
    }
    private var cacheDir: URL {
        let base = fm.urls(for: .cachesDirectory, in: .userDomainMask)[0].appendingPathComponent("BookLines", isDirectory: true)
        try? fm.createDirectory(at: base, withIntermediateDirectories: true)
        return base
    }
    private var libraryFile: URL { supportDir.appendingPathComponent("library.json") }
    private func textFile(_ b: Book) -> URL { supportDir.appendingPathComponent(b.fileName) }
    private func linesFile(_ b: Book) -> URL { cacheDir.appendingPathComponent("\(b.id.uuidString).v\(TextWrapper.version).lines") }

    // MARK: Setup

    init() { load() }

    /// Start answering the device's requests.
    func attach(to link: DeviceLink) {
        self.link = link
        link.onRequest("LIST") { [weak self] _ in self?.replyList() }
        link.onRequest("OPEN") { [weak self] args in self?.replyOpen(args) }
        link.onRequest("GET")  { [weak self] args in self?.replyGet(args) }
        link.onRequest("MARK") { [weak self] args in self?.saveMark(args) }
    }

    // MARK: Library

    private func load() {
        if let data = try? Data(contentsOf: libraryFile),
           let list = try? JSONDecoder().decode([Book].self, from: data) {
            books = list
        }
    }

    private func persist() {
        if let data = try? JSONEncoder().encode(books) { try? data.write(to: libraryFile, options: .atomic) }
    }

    /// Import TXT files picked in the Files app.
    func importFiles(_ urls: [URL]) async {
        importing = true
        lastError = nil
        defer { importing = false }

        for url in urls {
            let scoped = url.startAccessingSecurityScopedResource()
            defer { if scoped { url.stopAccessingSecurityScopedResource() } }

            let supportDir = self.supportDir
            let result: Result<(Book, [String]), Error> = await Task.detached(priority: .userInitiated) {
                do {
                    let raw = try Data(contentsOf: url)
                    let text = TextWrapper.decode(raw)
                    let lines = TextWrapper.buildLines(from: text)
                    guard !lines.isEmpty else { throw ImportError.empty }
                    let id = UUID()
                    let fileName = "\(id.uuidString).txt"
                    try raw.write(to: supportDir.appendingPathComponent(fileName), options: .atomic)
                    let book = Book(id: id,
                                    title: TextWrapper.displayTitle(fromFileName: url.lastPathComponent),
                                    fileName: fileName, lineCount: lines.count, addedAt: Date())
                    return .success((book, lines))
                } catch {
                    return .failure(error)
                }
            }.value

            switch result {
            case .success(let (book, lines)):
                try? lines.joined(separator: "\n").write(to: linesFile(book), atomically: true, encoding: .utf8)
                books.append(book)
                persist()
            case .failure(let error):
                lastError = "\(url.lastPathComponent): \(error.localizedDescription)"
            }
        }
    }

    func delete(at offsets: IndexSet) {
        for i in offsets {
            let b = books[i]
            try? fm.removeItem(at: textFile(b))
            try? fm.removeItem(at: linesFile(b))
            var marks = bookmarks
            marks[b.id.uuidString] = nil
            bookmarks = marks
        }
        books.remove(atOffsets: offsets)
        persist()
        currentID = nil
    }

    func rename(_ book: Book, to title: String) {
        guard let i = books.firstIndex(of: book) else { return }
        books[i].title = TextWrapper.truncate(title.trimmingCharacters(in: .whitespaces), units: TextWrapper.lineUnits - 2)
        persist()
    }

    // MARK: Reading position

    private var bookmarks: [String: Int] {
        get { UserDefaults.standard.dictionary(forKey: bookmarksKey) as? [String: Int] ?? [:] }
        set { UserDefaults.standard.set(newValue, forKey: bookmarksKey) }
    }

    /// Percentage read (0...100) for the library list.
    func progress(of book: Book) -> Int {
        guard book.lineCount > 0 else { return 0 }
        let line = bookmarks[book.id.uuidString] ?? 0
        return min(100, (line + 11) * 100 / book.lineCount)
    }

    // MARK: Device requests

    private func lines(for book: Book) -> [String] {
        if let s = try? String(contentsOf: linesFile(book), encoding: .utf8) {
            return s.split(separator: "\n", omittingEmptySubsequences: false).map(String.init)
        }
        // Cache missing (cleared by iOS or rules changed): rebuild from the stored text.
        guard let raw = try? Data(contentsOf: textFile(book)) else { return [] }
        let lines = TextWrapper.buildLines(from: TextWrapper.decode(raw))
        try? lines.joined(separator: "\n").write(to: linesFile(book), atomically: true, encoding: .utf8)
        return lines
    }

    private func reply(_ text: String) {
        var data = Data(text.utf8)
        data.append(0x03)
        link?.sendData(data)
    }

    private func replyList() {
        let titles = books.map { $0.title.replacingOccurrences(of: "\n", with: " ") }.joined(separator: "\n")
        reply("BOOKS \(books.count)\n\(titles)")
    }

    private func replyOpen(_ args: String) {
        guard let i = Int(args.trimmingCharacters(in: .whitespaces)), books.indices.contains(i) else {
            reply("ERR")
            return
        }
        current = i
        let book = books[i]
        if currentID != book.id {
            currentLines = lines(for: book)
            currentID = book.id
        }
        openTitle = book.title
        reply("OK")
    }

    private func replyGet(_ args: String) {
        let parts = args.split(separator: " ").compactMap { Int($0) }
        guard parts.count == 2, books.indices.contains(current) else { reply("ERR"); return }
        if currentLines.isEmpty { currentLines = lines(for: books[current]); currentID = books[current].id }

        let total = currentLines.count
        var start = parts[0]
        let count = max(0, parts[1])
        if start < 0 { start = bookmarks[books[current].id.uuidString] ?? 0 }
        start = max(0, min(total - 1, start))
        let chunk = Array(currentLines[start..<min(total, start + count)])
        reply("LINES \(start) \(chunk.count) \(total)\n" + chunk.joined(separator: "\n"))
    }

    private func saveMark(_ args: String) {
        guard let line = Int(args.trimmingCharacters(in: .whitespaces)), books.indices.contains(current) else { return }
        var marks = bookmarks
        marks[books[current].id.uuidString] = line
        bookmarks = marks
    }

    enum ImportError: LocalizedError {
        case empty
        var errorDescription: String? { "내용이 비어 있어요" }
    }
}
