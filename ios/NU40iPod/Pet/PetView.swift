import SwiftUI

struct PetView: View {
    @Environment(PetStore.self) private var pet
    @Environment(DeviceLink.self) private var link
    @FocusState private var naming: Bool

    var body: some View {
        @Bindable var pet = pet
        List {
            Section {
                VStack(spacing: 6) {
                    Text(pet.state.emoji).font(.system(size: 84))
                        .padding(.top, 6)
                    Text(pet.state.name.isEmpty ? "이름 없는 알" : pet.state.name).font(.title2.bold())
                    Text([pet.state.stageName, pet.state.formName].filter { !$0.isEmpty }.joined(separator: " · "))
                        .font(.subheadline).foregroundStyle(.secondary)
                    Text(pet.state.mood).font(.footnote).foregroundStyle(.secondary).multilineTextAlignment(.center)
                    if pet.state.stage >= 1 && pet.state.stage < 4 {
                        ProgressView(value: Double(pet.state.growth), total: 100) { Text("성장 \(pet.state.growth)%").font(.caption) }
                            .padding(.top, 4)
                    }
                }
                .frame(maxWidth: .infinity)
            }

            if pet.hasPet {
                Section("상태") {
                    GaugeRow(title: "배부름", value: pet.state.hunger, color: .orange)
                    GaugeRow(title: "기분", value: pet.state.happy, color: .pink)
                    GaugeRow(title: "기력", value: pet.state.energy, color: .blue)
                    GaugeRow(title: "청결", value: pet.state.cleanliness, color: .teal)
                    GaugeRow(title: "건강", value: pet.state.health, color: .green)
                    LabeledContent("간식", value: "\(pet.state.candy)개")
                }
            }

            Section {
                HStack {
                    TextField("이름 (최대 한글 5자)", text: $pet.draftName)
                        .focused($naming)
                        .submitLabel(.done)
                        .onSubmit { pet.rename(pet.draftName) }
                    Button("바꾸기") { pet.rename(pet.draftName); naming = false }
                        .disabled(!link.isReady || pet.draftName.trimmingCharacters(in: .whitespaces).isEmpty || pet.draftName == pet.state.name)
                }
            } header: {
                Text("이름 짓기")
            } footer: {
                Text(link.isReady ? "새로 깨어난 아이에게 이름을 지어 주세요. 기기에 바로 반영돼요." : "기기에 연결되면 이름을 바꿀 수 있어요.")
            }

            Section("키우는 방법") {
                Label("기기의 다마고치 메뉴에서 밥·간식·놀이·청소·재우기·약으로 돌봐 주세요.", systemImage: "hand.tap")
                Label("단어장에서 단어를 5개 맞힐 때마다 간식 1개를 받고, 맞힌 만큼 성장해요.", systemImage: "character.book.closed")
                Label("놀이(방향 맞히기)에서 3번 이상 맞히면 간식을 줘요.", systemImage: "gamecontroller")
                Label("기기가 꺼져 있던 시간은 최대 8시간까지만 반영돼요 (절반 속도).", systemImage: "moon.zzz")
                Label("돌보는 정도에 따라 어른이 되었을 때 모습이 달라져요.", systemImage: "sparkles")
            }

            if let d = pet.lastUpdate {
                Section { LabeledContent("마지막 갱신", value: d.formatted(date: .abbreviated, time: .shortened)) }
            }
        }
        .navigationTitle("다마고치")
        .toolbar { ToolbarItem(placement: .primaryAction) { Button { pet.refresh() } label: { Image(systemName: "arrow.clockwise") }.disabled(!link.isReady) } }
        .onAppear { pet.refresh() }
    }
}

private struct GaugeRow: View {
    let title: String
    let value: Int
    let color: Color
    var body: some View {
        HStack {
            Text(title).frame(width: 54, alignment: .leading)
            ProgressView(value: Double(max(0, min(100, value))), total: 100).tint(value < 25 ? .red : color)
            Text("\(value)").font(.caption.monospacedDigit()).foregroundStyle(.secondary).frame(width: 30, alignment: .trailing)
        }
    }
}
