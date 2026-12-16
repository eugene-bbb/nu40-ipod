import SwiftUI

/// iPhone-style battery: outlined body, nub, fill that follows the level.
/// Green + bolt while charging, red at <= 20 %.
struct BatteryGlyph: View {
    let percent: Int
    let charging: Bool
    var height: CGFloat = 14

    private var fillColor: Color {
        if charging { return .green }
        return percent <= 20 ? .red : .primary
    }

    var body: some View {
        let width = height * 2.1
        let inset = height * 0.14
        HStack(spacing: height * 0.08) {
            ZStack(alignment: .leading) {
                RoundedRectangle(cornerRadius: height * 0.3)
                    .fill(Color.secondary.opacity(0.25))
                RoundedRectangle(cornerRadius: height * 0.3)
                    .strokeBorder(Color.secondary.opacity(0.55), lineWidth: max(1, height * 0.07))
                RoundedRectangle(cornerRadius: height * 0.2)
                    .fill(fillColor)
                    .frame(width: max(height * 0.25, (width - inset * 2) * CGFloat(percent) / 100),
                           height: height - inset * 2)
                    .padding(.leading, inset)
                if charging {
                    Image(systemName: "bolt.fill")
                        .font(.system(size: height * 0.62, weight: .bold))
                        .foregroundStyle(percent > 50 ? Color.black : Color.white)
                        .frame(width: width)
                }
            }
            .frame(width: width, height: height)

            Capsule()
                .fill(Color.secondary.opacity(0.55))
                .frame(width: height * 0.12, height: height * 0.4)
        }
        .accessibilityLabel("배터리 \(percent)퍼센트\(charging ? ", 충전 중" : "")")
    }
}

#Preview {
    VStack(spacing: 20) {
        BatteryGlyph(percent: 82, charging: false, height: 40)
        BatteryGlyph(percent: 45, charging: true, height: 40)
        BatteryGlyph(percent: 12, charging: false, height: 40)
    }
    .padding()
}
