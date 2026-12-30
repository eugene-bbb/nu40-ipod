import AVFoundation
import MediaPlayer
import UIKit

/// The device's Apple Music screens: the same replies as Spotify, answered from the iPhone's music library and played
/// by the Music app (MediaPlayer framework, so no login and no developer account). The phone can stay locked.
final class AppleMusicStore {
    private weak var link: DeviceLink?
    private weak var music: MusicStore?
    private var lists: [Int: [[MPMediaItem]]] = [:]        // per list kind: what each row plays
    private var observing = false

    private var player: MPMusicPlayerController { MPMusicPlayerController.systemMusicPlayer }
    private var authorized: Bool { MPMediaLibrary.authorizationStatus() == .authorized }

    // The device's requests are Spotify's with an A: AL = list, AP = play, AC = control, AG = now playing.
    func attach(to link: DeviceLink, music: MusicStore) {
        self.link = link
        self.music = music
        link.onRequest("AL") { [weak self] a in Task { @MainActor in self?.handleList(a) } }
        link.onRequest("AP") { [weak self] a in Task { @MainActor in await self?.handlePlay(a) } }
        link.onRequest("AC") { [weak self] a in Task { @MainActor in await self?.handleControl(a) } }
        link.onRequest("AG") { [weak self] a in Task { @MainActor in self?.handleGet(a) } }
    }

    /// Without the permission nothing of MediaPlayer is touched. iOS can only ask while the app is on screen.
    @MainActor
    private func ready() -> Bool {
        if authorized { return true }
        if MPMediaLibrary.authorizationStatus() == .notDetermined, UIApplication.shared.applicationState == .active {
            MPMediaLibrary.requestAuthorization { _ in }
        }
        music?.say("폰 앱에서 음악 접근 허용해요")
        return false
    }

    // MARK: - lists: 0 playlists, 1 recently added, 2 recently played, 4 albums
    private struct Row { let title: String; let sub: String; let songs: [MPMediaItem] }

    @MainActor
    private func handleList(_ args: String) {
        guard let kind = args.split(separator: " ").first.flatMap({ Int($0) }), let music else { return }
        let rows = ready() ? Array(fetch(kind: kind).prefix(40)) : []
        lists[kind] = rows.map(\.songs)
        link?.send("SLB \(kind) \(rows.count)")
        for (i, r) in rows.enumerated() {
            link?.send("SLI \(i)\(music.sep)\(music.clean(r.title, 56))\(music.sep)\(music.clean(r.sub, 32))")
        }
        link?.send("SLE \(kind)")
    }

    @MainActor
    private func fetch(kind: Int) -> [Row] {
        func song(_ item: MPMediaItem) -> Row { Row(title: item.title ?? "", sub: item.artist ?? "", songs: [item]) }
        let songs = MPMediaQuery.songs().items ?? []
        switch kind {
        case 0:
            let playlists = (MPMediaQuery.playlists().collections as? [MPMediaPlaylist]) ?? []
            return playlists.filter { $0.count > 0 }.map { Row(title: $0.name ?? "", sub: "\($0.count)곡", songs: $0.items) }
        case 1:
            return songs.sorted { $0.dateAdded > $1.dateAdded }.prefix(40).map(song)
        case 2:
            return songs.filter { $0.lastPlayedDate != nil }.sorted { $0.lastPlayedDate! > $1.lastPlayedDate! }.prefix(40).map(song)
        case 4:
            let albums = MPMediaQuery.albums().collections ?? []
            let added = { (a: MPMediaItemCollection) in a.items.map(\.dateAdded).max() ?? .distantPast }
            return albums.sorted { added($0) > added($1) }.prefix(40).map {
                let first = $0.representativeItem
                return Row(title: first?.albumTitle ?? "", sub: first?.albumArtist ?? first?.artist ?? "", songs: $0.items)
            }
        default:
            return []
        }
    }

    // MARK: - playing
    @MainActor
    private func handlePlay(_ args: String) async {
        let p = args.split(separator: " ").compactMap { Int($0) }
        guard ready(), p.count >= 2, let rows = lists[p[0]], p[1] >= 0, p[1] < rows.count else { music?.say("목록을 다시 불러 주세요"); return }
        // a song list goes on with the songs after the chosen one; a playlist or album plays as it is
        let queue = (p[0] == 1 || p[0] == 2) ? rows[p[1]...].flatMap { $0 } : rows[p[1]]
        guard !queue.isEmpty else { return }
        let background = UIApplication.shared.beginBackgroundTask()
        defer { UIApplication.shared.endBackgroundTask(background) }
        player.setQueue(with: MPMediaItemCollection(items: queue))
        player.nowPlayingItem = queue[0]
        player.play()
        await makeSureItPlays()
    }

    /// The Music app may not be running yet. If nothing is audible, the device presses its Bluetooth play key.
    @MainActor
    private func makeSureItPlays() async {
        func audible() -> Bool { player.playbackState == .playing || AVAudioSession.sharedInstance().isOtherAudioPlaying }
        try? await Task.sleep(nanoseconds: 2_500_000_000)
        if !audible() {
            link?.send("SWK")
            try? await Task.sleep(nanoseconds: 2_000_000_000)
            if !audible() { music?.say("폰 음악 앱을 한 번 열어 주세요") }
        }
        sendNow()
    }

    @MainActor
    private func handleControl(_ cmd: String) async {
        guard ready() else { return }
        let background = UIApplication.shared.beginBackgroundTask()
        defer { UIApplication.shared.endBackgroundTask(background) }
        switch cmd.trimmingCharacters(in: .whitespaces) {
        case "toggle":
            if player.playbackState == .playing { player.pause() }
            else { player.play(); await makeSureItPlays(); return }
        case "next": player.skipToNextItem()
        case "prev": if player.currentPlaybackTime > 3 { player.skipToBeginning() } else { player.skipToPreviousItem() }
        case "shuffle": player.shuffleMode = player.shuffleMode == .off ? .songs : .off
        default: return
        }
        try? await Task.sleep(nanoseconds: 400_000_000)
        sendNow()
    }

    // MARK: - now playing
    @MainActor
    private func handleGet(_ args: String) {
        music?.screenPoll(deviceHasCover: args.trimmingCharacters(in: .whitespaces) == "1")
        guard authorized else { link?.send("SN -"); return }
        if !observing { player.beginGeneratingPlaybackNotifications(); observing = true }
        sendNow()
    }

    @MainActor
    private func sendNow() {
        guard let music, let item = player.nowPlayingItem else { link?.send("SN -"); return }
        let title = item.title ?? "", artist = item.artist ?? ""
        let artwork = item.artwork?.image(at: CGSize(width: 208, height: 208))
        music.showCover(artwork == nil ? nil : "apple:\(item.persistentID):\(title)\(artist)") { artwork }
        let time = player.currentPlaybackTime
        let progress = time.isFinite ? Int(max(0, time) * 1000) : 0
        let volume = Int((AVAudioSession.sharedInstance().outputVolume * 100).rounded())
        let playing = player.playbackState == .playing ? 1 : 0
        let shuffle = player.shuffleMode == .off ? 0 : 1
        link?.send("SN \(playing) \(progress) \(Int(item.playbackDuration * 1000)) \(volume) \(shuffle)"
            + "\(music.sep)\(music.clean(title, 90))\(music.sep)\(music.clean(artist, 60))\(music.sep)\(music.clean(item.albumTitle ?? "", 60))")
    }
}
