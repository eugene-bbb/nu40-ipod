import SwiftUI

@main
struct NU40iPodApp: App {
    @State private var link: DeviceLink
    @State private var books: BookStore
    @State private var notifications: NotificationStore
    @State private var home: HomeStore
    @State private var vocab: VocabStore
    @State private var pet: PetStore
    @State private var music: MusicStore
    @State private var nav: NavStore

    init() {
        // Created here (not in a view) so a background relaunch by iOS can already answer the device.
        let link = DeviceLink()
        let books = BookStore()
        books.attach(to: link)
        let notifications = NotificationStore()
        notifications.attach(to: link)
        let home = HomeStore()
        home.attach(to: link)
        let vocab = VocabStore()
        vocab.attach(to: link)
        let pet = PetStore()
        pet.attach(to: link)
        let music = MusicStore()
        music.attach(to: link)
        let nav = NavStore()
        nav.attach(to: link)
        _nav = State(initialValue: nav)
        _music = State(initialValue: music)
        _pet = State(initialValue: pet)
        _link = State(initialValue: link)
        _books = State(initialValue: books)
        _notifications = State(initialValue: notifications)
        _home = State(initialValue: home)
        _vocab = State(initialValue: vocab)
    }

    var body: some Scene {
        WindowGroup {
            ContentView()
                .environment(link)
                .environment(books)
                .environment(notifications)
                .environment(home)
                .environment(vocab)
                .environment(pet)
                .environment(music)
                .environment(nav)
        }
    }
}
