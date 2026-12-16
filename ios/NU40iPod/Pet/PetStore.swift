import Foundation
import Observation

/// Last known state of the pet that lives on the device (the device is the master; the phone shows it and names it).
struct PetState: Codable, Equatable {
    var stage = 0          // 0 egg, 1 baby, 2 child, 3 teen, 4 adult, 5 gone
    var form = 0
    var hunger = 0
    var happy = 0
    var energy = 0
    var poop = 0
    var health = 0
    var sick = false
    var sleeping = false
    var candy = 0
    var exp = 0
    var growth = 0
    var name = ""

    var stageName: String { ["알", "아기", "어린이", "청소년", "어른", "별이 됨"][min(stage, 5)] }
    var formName: String { stage == 4 ? ["별빛형", "동글형", "쫑긋형"][min(form, 2)] : "" }
    var emoji: String {
        switch stage {
        case 0: return "🥚"
        case 1: return "🐣"
        case 2: return "🐥"
        case 3: return "🐱"
        case 4: return ["🦊", "🐻", "🐰"][min(form, 2)]
        default: return "⭐️"
        }
    }
    var cleanliness: Int { max(0, 100 - poop * 34) }
    var mood: String {
        if stage == 0 { return "곧 깨어날 거예요" }
        if stage >= 5 { return "별나라로 떠났어요. 기기에서 새 알을 받을 수 있어요" }
        if sick { return "몸이 안 좋아요. 기기에서 약을 먹여 주세요" }
        if sleeping { return "쿨쿨 자는 중이에요" }
        if hunger < 25 { return "배가 고파요" }
        if poop >= 2 { return "방이 더러워요. 치워 주세요" }
        if happy < 25 { return "심심하고 우울해요. 놀아 주세요" }
        if happy > 75 { return "기분이 아주 좋아요" }
        return "잘 지내고 있어요"
    }
}

@Observable
final class PetStore {
    private(set) var state: PetState
    private(set) var lastUpdate: Date?
    var draftName = ""

    @ObservationIgnored private weak var link: DeviceLink?
    @ObservationIgnored private let key = "pet.state.v1"
    @ObservationIgnored private let keyDate = "pet.state.date"

    init() {
        if let d = UserDefaults.standard.data(forKey: key), let s = try? JSONDecoder().decode(PetState.self, from: d) { state = s }
        else { state = PetState() }
        lastUpdate = UserDefaults.standard.object(forKey: keyDate) as? Date
        draftName = state.name
    }

    var hasPet: Bool { lastUpdate != nil }

    func attach(to link: DeviceLink) {
        self.link = link
        link.onRequest("PS") { [weak self] args in self?.merge(args) }
        link.onDeviceReady { link.send("PG") }
    }

    func refresh() { link?.send("PG") }

    func rename(_ name: String) {
        let n = name.trimmingCharacters(in: .whitespacesAndNewlines).replacingOccurrences(of: "\n", with: " ")
        guard !n.isEmpty else { return }
        link?.send("PN \(n.utf8Truncated(16))")
    }

    private func merge(_ args: String) {
        let parts = args.split(separator: "\u{1F}", maxSplits: 1, omittingEmptySubsequences: false)
        let nums = (parts.first ?? "").split(separator: " ").compactMap { Int($0) }
        guard nums.count >= 12 else { return }
        var s = PetState()
        s.stage = nums[0]; s.form = nums[1]; s.hunger = nums[2]; s.happy = nums[3]; s.energy = nums[4]
        s.poop = nums[5]; s.health = nums[6]; s.sick = nums[7] != 0; s.sleeping = nums[8] != 0
        s.candy = nums[9]; s.exp = nums[10]; s.growth = nums[11]
        s.name = parts.count > 1 ? String(parts[1]) : ""
        state = s
        lastUpdate = Date()
        if draftName.isEmpty || draftName == state.name { draftName = s.name }
        if let d = try? JSONEncoder().encode(s) { UserDefaults.standard.set(d, forKey: key) }
        UserDefaults.standard.set(lastUpdate, forKey: keyDate)
    }
}
