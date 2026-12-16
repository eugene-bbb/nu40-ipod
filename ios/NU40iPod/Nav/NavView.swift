import SwiftUI

/// Map setup: keys, location permission, favorite destinations. The route itself is chosen and followed on the device.
struct NavView: View {
    @Environment(NavStore.self) private var nav
    @State private var query = ""
    @State private var odsay = ""
    @State private var nid = ""
    @State private var nsecret = ""
    @State private var bkey = ""
    @State private var skey = ""
    @State private var renaming: NavPlace?
    @State private var renameText = ""

    var body: some View {
        List {
            Section {
                row("ODsay 키 (대중교통 경로)", ok: !nav.odsayKey.isEmpty)
                row("위치 권한", ok: nav.authorized, detail: nav.always ? "항상 허용" : (nav.authorized ? "앱 사용 중에만" : (nav.denied ? "꺼져 있음" : "아직 안 물어봤어요")))
                if !nav.authorized || !nav.always {
                    Button(nav.denied ? "설정에서 위치 허용하기" : "위치 권한 요청") {
                        if nav.denied, let u = URL(string: UIApplication.openSettingsURLString) { UIApplication.shared.open(u) }
                        else { nav.requestLocationAccess() }
                    }
                }
            } header: { Text("준비 상태") } footer: {
                Text("폰을 만지지 않고 길 안내를 따라가려면 위치를 \"항상 허용\"으로 두는 게 좋아요. 안내 중에만 위치를 쓰고, 안내가 끝나면 멈춰요. 현재 위치는 경로 검색을 위해 ODsay(출발 좌표)로 전송돼요.")
            }

            Section {
                SecureField("ODsay API 키", text: $odsay)
                    .textInputAutocapitalization(.never).autocorrectionDisabled()
                Button("ODsay 키 저장") { nav.odsayKey = odsay.trimmingCharacters(in: .whitespacesAndNewlines) }
                    .disabled(odsay.trimmingCharacters(in: .whitespaces) == nav.odsayKey)
                DisclosureGroup("네이버 API HUB 키 (선택)") {
                    TextField("Client ID (API HUB)", text: $nid).textInputAutocapitalization(.never).autocorrectionDisabled()
                    SecureField("Client Secret", text: $nsecret).textInputAutocapitalization(.never).autocorrectionDisabled()
                    Button("네이버 키 저장") {
                        nav.naverID = nid.trimmingCharacters(in: .whitespacesAndNewlines)
                        nav.naverSecret = nsecret.trimmingCharacters(in: .whitespacesAndNewlines)
                    }
                }
                DisclosureGroup("실시간 도착 키 (선택, 서울)") {
                    SecureField("공공데이터포털 서비스키 (버스)", text: $bkey).textInputAutocapitalization(.never).autocorrectionDisabled()
                    SecureField("서울 열린데이터광장 인증키 (지하철)", text: $skey).textInputAutocapitalization(.never).autocorrectionDisabled()
                    Button("실시간 키 저장") {
                        nav.busKey = bkey.trimmingCharacters(in: .whitespacesAndNewlines)
                        nav.subwayKey = skey.trimmingCharacters(in: .whitespacesAndNewlines)
                    }
                }
            } header: { Text("키") } footer: {
                Text("키는 이 iPhone의 보안 저장소에만 저장돼요. ODsay 키가 없으면 길찾기를 못 해요. 네이버 키는 NAVER API HUB(네이버 클라우드)에서 발급한 것만 돼요. 없으면 장소 검색은 Apple 지도로 해요(한국 가게 검색은 네이버가 더 정확해요).")
            }

            Section {
                HStack {
                    TextField("장소 검색 (예: 강남역, 우리집)", text: $query)
                        .submitLabel(.search)
                        .onSubmit { Task { await nav.search(query) } }
                    if nav.searching { ProgressView() }
                    else { Button { Task { await nav.search(query) } } label: { Image(systemName: "magnifyingglass") }.disabled(query.trimmingCharacters(in: .whitespaces).isEmpty) }
                }
                if let n = nav.note { Text(n).font(.footnote).foregroundStyle(.orange) }
                ForEach(nav.results) { p in
                    HStack {
                        VStack(alignment: .leading) {
                            Text(p.name)
                            Text(p.address).font(.caption).foregroundStyle(.secondary)
                        }
                        Spacer()
                        Button { nav.addFavorite(p) } label: {
                            Image(systemName: nav.favorites.contains { abs($0.lat - p.lat) < 0.0002 && abs($0.lon - p.lon) < 0.0002 } ? "star.fill" : "star")
                                .foregroundStyle(.yellow)
                        }.buttonStyle(.borderless)
                    }
                }
            } header: { Text("장소 찾아서 즐겨찾기에 넣기") }

            Section {
                if nav.favorites.isEmpty {
                    Text("아직 없어요. 위에서 검색해서 별을 눌러 추가해 주세요 (최대 12개).").font(.footnote).foregroundStyle(.secondary)
                }
                ForEach(nav.favorites) { p in
                    VStack(alignment: .leading) {
                        Text(p.name)
                        Text(p.address).font(.caption).foregroundStyle(.secondary)
                    }
                    .swipeActions(edge: .leading) {
                        Button("이름") { renaming = p; renameText = p.name }.tint(.blue)
                    }
                }
                .onDelete { nav.removeFavorite(at: $0) }
                .onMove { nav.moveFavorite(from: $0, to: $1) }
            } header: { Text("즐겨찾기 (기기에 맨 위로 나와요)") } footer: {
                Text("기기 > 지도에서 목적지를 고르면 지금 위치에서 가는 대중교통 경로를 찾아 단계별로 안내해요.")
            }

            if !nav.recents.isEmpty {
                Section("최근 목적지") {
                    ForEach(nav.recents) { p in
                        HStack {
                            VStack(alignment: .leading) { Text(p.name); Text(p.address).font(.caption).foregroundStyle(.secondary) }
                            Spacer()
                            Button { nav.addFavorite(p) } label: { Image(systemName: "star") }.buttonStyle(.borderless)
                        }
                    }
                    Button("최근 목적지 지우기", role: .destructive) { nav.clearRecents() }
                }
            }

            if !nav.arrivalNote.isEmpty {
                Section("마지막 실시간 조회 결과") { Text(nav.arrivalNote).font(.footnote).foregroundStyle(.orange) }
            }

            Section {
                Text("서울 버스: data.go.kr에서 \"서울특별시_정류소정보조회 서비스\"를 활용신청(무료)하고, 받은 서비스키를 넣어요.")
                Text("서울 지하철: data.seoul.go.kr에서 인증키를 신청(무료)하고, \"지하철 실시간 도착정보\"를 쓸 수 있는 키를 넣어요.")
                Text("키를 넣으면 경로 카드와 단계 화면에 \"3분 후\"처럼 버스·지하철이 몇 분 뒤 오는지 나와요. 서울 버스와 서울 지하철만 지원해요. 이 두 서비스는 암호화되지 않는(http) 주소라서 요청이 그대로 오가요.")
            } header: { Text("실시간 도착 정보") } footer: {
                Text("서울 밖 지역이나 키가 없으면 도착 시간만 빠지고 나머지는 똑같이 동작해요. 이 부분은 제가 문서를 전부 확인하지 못해서, 안 나오면 알려 주세요.")
            }

            Section {
                Text("1. odsay 개발자센터(lab.odsay.com)에 가입하고 \"애플리케이션 등록\"에서 앱을 만들어요.")
                Text("2. 서비스 플랫폼에서 iOS를 고르고 번들 ID에 com.nucode.nu40ipod 를 넣어요. (서버/URI 방식으로 받은 키가 안 되면 알려 주세요.)")
                Text("3. 발급된 키를 위에 붙여 넣고 저장해요.")
                Text("4. 기기에서 지도 > 목적지를 고르면 끝이에요.")
            } header: { Text("ODsay 키 받는 방법") } footer: {
                Text("ODsay 무료 한도와 iOS 키의 검사 방식은 제가 확인하지 못했어요. 오류가 나면 기기 화면에 코드가 그대로 떠요.")
            }
        }
        .navigationTitle("길찾기")
        .toolbar { EditButton() }
        .onAppear { odsay = nav.odsayKey; nid = nav.naverID; nsecret = nav.naverSecret; bkey = nav.busKey; skey = nav.subwayKey; nav.refreshAuth() }
        .alert("이름 바꾸기", isPresented: Binding(get: { renaming != nil }, set: { if !$0 { renaming = nil } })) {
            TextField("이름", text: $renameText)
            Button("저장") { if let p = renaming { nav.rename(p, to: renameText) }; renaming = nil }
            Button("취소", role: .cancel) { renaming = nil }
        }
    }

    private func row(_ title: String, ok: Bool, detail: String? = nil) -> some View {
        HStack {
            Image(systemName: ok ? "checkmark.circle.fill" : "exclamationmark.circle").foregroundStyle(ok ? .green : .orange)
            Text(title)
            Spacer()
            Text(detail ?? (ok ? "준비됨" : "필요해요")).font(.footnote).foregroundStyle(.secondary)
        }
    }
}
