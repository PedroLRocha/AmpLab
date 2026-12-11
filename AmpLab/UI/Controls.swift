import SwiftUI

/// Rotary knob: drag up/right to increase, double-tap to reset.
struct Knob: View {
    let label: String
    let value: Float
    let defaultValue: Float
    let display: String
    let color: Color
    let onChange: (Float) -> Void
    @State private var startValue: Float?

    var body: some View {
        VStack(spacing: 4) {
            ZStack {
                Circle()
                    .trim(from: 0, to: 0.75)
                    .stroke(Color.white.opacity(0.12), style: StrokeStyle(lineWidth: 4, lineCap: .round))
                    .rotationEffect(.degrees(135))
                Circle()
                    .trim(from: 0, to: CGFloat(value) * 0.75)
                    .stroke(color, style: StrokeStyle(lineWidth: 4, lineCap: .round))
                    .rotationEffect(.degrees(135))
                Circle()
                    .fill(LinearGradient(colors: [Color(white: 0.30), Color(white: 0.08)], startPoint: .top, endPoint: .bottom))
                    .padding(7)
                    .shadow(color: .black.opacity(0.6), radius: 3, y: 2)
                Capsule()
                    .fill(Color.white)
                    .frame(width: 3, height: 12)
                    .offset(y: -15)
                    .rotationEffect(.degrees(Double(-135 + 270 * value)))
            }
            .frame(width: 58, height: 58)
            .contentShape(Rectangle())
            .highPriorityGesture(
                DragGesture(minimumDistance: 1)
                    .onChanged { g in
                        if startValue == nil { startValue = value }
                        let delta = Float(g.translation.width - g.translation.height) / 200
                        onChange(min(max((startValue ?? value) + delta, 0), 1))
                    }
                    .onEnded { _ in startValue = nil }
            )
            .onTapGesture(count: 2) { onChange(defaultValue) }

            Text(label)
                .font(.caption.weight(.semibold))
                .foregroundColor(.white.opacity(0.9))
                .lineLimit(1)
                .minimumScaleFactor(0.7)
            Text(display)
                .font(.system(size: 10, weight: .medium, design: .monospaced))
                .foregroundColor(color)
                .lineLimit(1)
                .minimumScaleFactor(0.7)
        }
        .frame(maxWidth: .infinity)
    }
}

/// Row of selectable capsules for multi-position switches.
struct ChoiceRow: View {
    let label: String
    let options: [String]
    let value: Float
    let color: Color
    let onChange: (Float) -> Void

    private var selected: Int { max(0, min(options.count - 1, Int((value * Float(options.count - 1)).rounded()))) }

    var body: some View {
        VStack(alignment: .leading, spacing: 6) {
            Text(label.uppercased()).font(.caption2.weight(.bold)).foregroundColor(.secondary)
            ScrollView(.horizontal, showsIndicators: false) {
                HStack(spacing: 6) {
                    ForEach(options.indices, id: \.self) { i in
                        Button {
                            onChange(options.count > 1 ? Float(i) / Float(options.count - 1) : 0)
                        } label: {
                            Text(options[i])
                                .font(.footnote.weight(.semibold))
                                .padding(.horizontal, 12)
                                .padding(.vertical, 7)
                                .background(Capsule().fill(i == selected ? color : Theme.panel2))
                                .foregroundColor(i == selected ? .black : .white)
                        }
                        .buttonStyle(.plain)
                    }
                }
            }
        }
    }
}

/// Vertical LED-style level meter.
struct LevelMeter: View {
    let level: Float
    let label: String

    var body: some View {
        VStack(spacing: 2) {
            GeometryReader { geo in
                ZStack(alignment: .bottom) {
                    RoundedRectangle(cornerRadius: 2).fill(Color.black.opacity(0.5))
                    RoundedRectangle(cornerRadius: 2)
                        .fill(level > 0.95 ? Color.red : (level > 0.7 ? Color.yellow : Color.green))
                        .frame(height: geo.size.height * CGFloat(min(1, sqrt(max(level, 0)))))
                }
            }
            .frame(width: 6)
            Text(label).font(.system(size: 8, weight: .bold)).foregroundColor(.secondary)
        }
    }
}
