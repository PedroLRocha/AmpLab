import SwiftUI

/// Module type ids (must match Engine.h)
enum ModuleKind {
    static let gate = 0, comp = 1, overdrive = 2, distortion = 3, fuzz = 4, boost = 5
    static let amp = 6, power = 7, cab = 8, eq = 9, chorus = 10, delay = 11, reverb = 12, tremolo = 13
}

enum ParamKind {
    case knob
    case choice([String])
    case toggle
}

struct ParamSpec {
    let name: String
    let def: Float
    let kind: ParamKind
    let format: (Float) -> String

    var isKnob: Bool { if case .knob = kind { return true } else { return false } }
}

struct ModuleSpec {
    let type: Int
    let name: String
    let short: String
    let subtitle: String
    let category: String
    let color: Color
    let params: [ParamSpec]
}

// MARK: - value formatting (mirrors the mappings in Modules.hpp)

private func pct(_ v: Float) -> String { "\(Int((v * 100).rounded()))%" }
private func db(_ lo: Float, _ hi: Float) -> (Float) -> String {
    { v in String(format: "%+.1f dB", lo + (hi - lo) * v) }
}
private func expo(_ v: Float, _ lo: Float, _ hi: Float) -> Float { lo * pow(hi / lo, v) }
private func hz(_ lo: Float, _ hi: Float) -> (Float) -> String {
    { v in
        let f = expo(v, lo, hi)
        return f >= 1000 ? String(format: "%.1f kHz", f / 1000) : String(format: f < 10 ? "%.1f Hz" : "%.0f Hz", f)
    }
}
private func ms(_ lo: Float, _ hi: Float) -> (Float) -> String {
    { v in String(format: "%.0f ms", expo(v, lo, hi)) }
}
private func choice(_ opts: [String]) -> (Float) -> String {
    { v in
        let i = Int((v * Float(opts.count - 1)).rounded())
        return opts[max(0, min(opts.count - 1, i))]
    }
}
private func knob(_ name: String, _ def: Float, _ f: @escaping (Float) -> String = pct) -> ParamSpec {
    ParamSpec(name: name, def: def, kind: .knob, format: f)
}
private func pick(_ name: String, _ def: Float, _ opts: [String]) -> ParamSpec {
    ParamSpec(name: name, def: def, kind: .choice(opts), format: choice(opts))
}
private func toggle(_ name: String, _ def: Float) -> ParamSpec {
    ParamSpec(name: name, def: def, kind: .toggle, format: { $0 > 0.5 ? "Ligado" : "Desligado" })
}

enum Catalog {
    static let voices = ["Americano", "Britânico", "Moderno"]
    static let powerTypes = ["Single-ended", "Push-pull 6L6", "Push-pull EL34", "Push-pull EL84", "Transistor"]
    static let cabTypes = ["1x12 aberta", "2x12 combo", "4x12 fechada", "IR carregado"]

    static let all: [ModuleSpec] = [
        ModuleSpec(type: ModuleKind.gate, name: "Noise Gate", short: "GATE", subtitle: "Corta o chiado quando você não está tocando.",
                   category: "Dinâmica", color: Color(hex: 0x8E9AA6),
                   params: [knob("Limiar", 0.35, db(-80, -30)), knob("Release", 0.3, ms(20, 500))]),
        ModuleSpec(type: ModuleKind.comp, name: "Compressor", short: "COMP", subtitle: "Iguala o volume e aumenta a sustentação.",
                   category: "Dinâmica", color: Color(hex: 0x3D7DD8),
                   params: [knob("Sustain", 0.5), knob("Ataque", 0.3, ms(1, 50)), knob("Nível", 0.4, db(-6, 18))]),
        ModuleSpec(type: ModuleKind.overdrive, name: "Overdrive", short: "OD", subtitle: "Saturação suave com médios na frente.",
                   category: "Drive", color: Color(hex: 0x2FA35A),
                   params: [knob("Drive", 0.5), knob("Tone", 0.5, hz(700, 6000)), knob("Nível", 0.5, db(-30, 6))]),
        ModuleSpec(type: ModuleKind.distortion, name: "Distortion", short: "DIST", subtitle: "Distorção com clipping de diodo e EQ de graves e agudos.",
                   category: "Drive", color: Color(hex: 0xE8812C),
                   params: [knob("Bass", 0.5, db(-12, 12)), knob("Treble", 0.5, db(-12, 12)), knob("Dist", 0.5), knob("Nível", 0.5, db(-30, 6))]),
        ModuleSpec(type: ModuleKind.fuzz, name: "Fuzz", short: "FUZZ", subtitle: "Fuzz grosso e assimétrico.",
                   category: "Drive", color: Color(hex: 0x8B4FC7),
                   params: [knob("Fuzz", 0.5), knob("Tone", 0.5), knob("Nível", 0.5, db(-30, 6))]),
        ModuleSpec(type: ModuleKind.boost, name: "Clean Boost", short: "BOOST", subtitle: "Ganho limpo para empurrar o amp.",
                   category: "Drive", color: Color(hex: 0xE3C23A),
                   params: [knob("Ganho", 0.4, db(0, 20)), knob("Tilt", 0.5, db(-6, 6))]),
        ModuleSpec(type: ModuleKind.amp, name: "Amp (pré)", short: "AMP", subtitle: "Pré-amplificador valvulado com tone stack passivo.",
                   category: "Amp", color: Color(hex: 0xB8873B),
                   params: [knob("Gain", 0.5), knob("Bass", 0.5), knob("Middle", 0.5), knob("Treble", 0.5),
                            knob("Volume", 0.5, db(-24, 6)), pick("Voz", 0.5, voices), toggle("Bright", 0)]),
        ModuleSpec(type: ModuleKind.power, name: "Power Amp", short: "POWER", subtitle: "Estágio de potência: topologia, saturação e resposta.",
                   category: "Amp", color: Color(hex: 0xC8423A),
                   params: [pick("Tipo", 0.25, powerTypes), knob("Drive", 0.5), knob("Sag", 0.3),
                            knob("Presence", 0.4, db(-3, 9)), knob("Depth", 0.4, db(0, 10)), knob("Nível", 0.5, db(-24, 12))]),
        ModuleSpec(type: ModuleKind.cab, name: "Caixa", short: "CAB", subtitle: "Simulação de caixa interna ou arquivo de IR (.wav).",
                   category: "Amp", color: Color(hex: 0x9C7A55),
                   params: [pick("Caixa", 2.0 / 3.0, cabTypes), knob("Mic", 0.4, { v in v < 0.35 ? "Centro" : (v > 0.65 ? "Borda" : "Meio") }),
                            knob("Low cut", 0.2, hz(20, 200)), knob("High cut", 0.7, hz(3000, 12000)), knob("Nível", 0.5, db(-12, 12))]),
        ModuleSpec(type: ModuleKind.eq, name: "EQ Gráfico", short: "EQ", subtitle: "Equalizador de 6 bandas.",
                   category: "EQ", color: Color(hex: 0xB9C2CC),
                   params: [knob("100", 0.5, db(-12, 12)), knob("200", 0.5, db(-12, 12)), knob("400", 0.5, db(-12, 12)),
                            knob("800", 0.5, db(-12, 12)), knob("1.6k", 0.5, db(-12, 12)), knob("3.2k", 0.5, db(-12, 12)),
                            knob("Nível", 0.5, db(-12, 12))]),
        ModuleSpec(type: ModuleKind.chorus, name: "Chorus", short: "CHO", subtitle: "Dobra o som com leve variação de afinação.",
                   category: "Modulação", color: Color(hex: 0x33B8C9),
                   params: [knob("Rate", 0.3, hz(0.1, 5)), knob("Depth", 0.5), knob("Mix", 0.5)]),
        ModuleSpec(type: ModuleKind.tremolo, name: "Tremolo", short: "TREM", subtitle: "Variação rítmica de volume.",
                   category: "Modulação", color: Color(hex: 0xD9579A),
                   params: [knob("Rate", 0.4, hz(1, 12)), knob("Depth", 0.5), knob("Forma", 0)]),
        ModuleSpec(type: ModuleKind.delay, name: "Delay", short: "DLY", subtitle: "Repetições com tom ajustável.",
                   category: "Tempo", color: Color(hex: 0x1F9E8F),
                   params: [knob("Tempo", 0.55, ms(40, 1200)), knob("Feedback", 0.35), knob("Mix", 0.3), knob("Tone", 0.6, hz(1000, 12000))]),
        ModuleSpec(type: ModuleKind.reverb, name: "Reverb", short: "REV", subtitle: "Ambiência de sala.",
                   category: "Tempo", color: Color(hex: 0x5A5FD6),
                   params: [knob("Tamanho", 0.5), knob("Tone", 0.5), knob("Mix", 0.25), knob("Pré-delay", 0.2, { v in String(format: "%.0f ms", v * 100) })]),
    ]

    static let categories = ["Dinâmica", "Drive", "Amp", "EQ", "Modulação", "Tempo"]

    static func spec(_ type: Int) -> ModuleSpec {
        all.first { $0.type == type } ?? all[0]
    }
    static func exists(_ type: Int) -> Bool { all.contains { $0.type == type } }
}

extension Color {
    init(hex: UInt32, alpha: Double = 1) {
        self.init(.sRGB,
                  red: Double((hex >> 16) & 0xFF) / 255,
                  green: Double((hex >> 8) & 0xFF) / 255,
                  blue: Double(hex & 0xFF) / 255,
                  opacity: alpha)
    }
}

enum Theme {
    static let bg = Color(hex: 0x15161A)
    static let panel = Color(hex: 0x1F2127)
    static let panel2 = Color(hex: 0x2A2D35)
    static let accent = Color(hex: 0xF0A33A)
}
