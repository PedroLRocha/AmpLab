import Foundation

/// Built-in starting points. Values are 0..1 knob positions (see Catalog.swift for meaning).
enum FactoryPresets {
    private static func mod(_ type: Int, _ overrides: [Int: Float] = [:], bypass: Bool = false) -> PresetModule {
        var v = Catalog.spec(type).params.map { $0.def }
        for (k, x) in overrides where k < v.count { v[k] = x }
        return PresetModule(type: type, bypass: bypass, values: v, irFile: nil)
    }

    // Choice helpers
    private static let american: Float = 0, british: Float = 0.5, modern: Float = 1
    private static func power(_ i: Int) -> Float { Float(i) / 4 }
    private static func cab(_ i: Int) -> Float { Float(i) / 3 }

    static let all: [Preset] = [
        Preset(name: "Rig inicial", modules: [
            mod(ModuleKind.gate),
            mod(ModuleKind.distortion, bypass: true),
            mod(ModuleKind.amp, [0: 0.45, 5: british]),
            mod(ModuleKind.power, [0: power(2)]),
            mod(ModuleKind.cab, [0: cab(2)]),
            mod(ModuleKind.delay, bypass: true),
            mod(ModuleKind.reverb, [2: 0.2]),
        ], inputGainDB: 0, outputGainDB: 0),

        Preset(name: "Limpo brilhante", modules: [
            mod(ModuleKind.comp, [0: 0.4, 2: 0.35]),
            mod(ModuleKind.amp, [0: 0.15, 1: 0.55, 2: 0.45, 3: 0.65, 5: american, 6: 1]),
            mod(ModuleKind.power, [0: power(1), 1: 0.35, 3: 0.5]),
            mod(ModuleKind.cab, [0: cab(1), 1: 0.3]),
            mod(ModuleKind.chorus, [0: 0.25, 1: 0.4, 2: 0.4]),
            mod(ModuleKind.reverb, [0: 0.6, 2: 0.3]),
        ], inputGainDB: 0, outputGainDB: 0),

        Preset(name: "Crunch britânico", modules: [
            mod(ModuleKind.gate, [0: 0.3]),
            mod(ModuleKind.amp, [0: 0.6, 1: 0.5, 2: 0.65, 3: 0.6, 5: british]),
            mod(ModuleKind.power, [0: power(2), 1: 0.6, 2: 0.35, 3: 0.55]),
            mod(ModuleKind.cab, [0: cab(2), 1: 0.45]),
            mod(ModuleKind.reverb, [2: 0.15]),
        ], inputGainDB: 0, outputGainDB: 0),

        Preset(name: "High gain moderno", modules: [
            mod(ModuleKind.gate, [0: 0.5, 1: 0.2]),
            mod(ModuleKind.overdrive, [0: 0.1, 1: 0.6, 2: 0.7]),
            mod(ModuleKind.amp, [0: 0.7, 1: 0.55, 2: 0.4, 3: 0.6, 5: modern]),
            mod(ModuleKind.power, [0: power(1), 1: 0.55, 2: 0.2, 3: 0.6, 4: 0.6]),
            mod(ModuleKind.cab, [0: cab(2), 1: 0.5, 2: 0.35]),
            mod(ModuleKind.eq, [1: 0.45, 2: 0.4, 4: 0.55]),
        ], inputGainDB: 0, outputGainDB: 0),

        Preset(name: "Distorção laranja", modules: [
            mod(ModuleKind.gate, [0: 0.35]),
            mod(ModuleKind.distortion, [0: 0.55, 1: 0.5, 2: 0.6, 3: 0.55]),
            mod(ModuleKind.amp, [0: 0.25, 5: american]),
            mod(ModuleKind.power, [0: power(1), 1: 0.4]),
            mod(ModuleKind.cab, [0: cab(2)]),
            mod(ModuleKind.delay, [0: 0.5, 1: 0.25, 2: 0.2]),
        ], inputGainDB: 0, outputGainDB: 0),

        Preset(name: "Fuzz vintage", modules: [
            mod(ModuleKind.fuzz, [0: 0.6, 1: 0.45, 2: 0.5]),
            mod(ModuleKind.amp, [0: 0.3, 5: american]),
            mod(ModuleKind.power, [0: power(0), 1: 0.55, 2: 0.6]),
            mod(ModuleKind.cab, [0: cab(0)]),
            mod(ModuleKind.reverb, [0: 0.4, 2: 0.2]),
        ], inputGainDB: 0, outputGainDB: 0),

        Preset(name: "Ambiente", modules: [
            mod(ModuleKind.comp, [0: 0.45]),
            mod(ModuleKind.amp, [0: 0.2, 3: 0.55, 5: american]),
            mod(ModuleKind.power, [0: power(3), 1: 0.4]),
            mod(ModuleKind.cab, [0: cab(1)]),
            mod(ModuleKind.tremolo, [0: 0.3, 1: 0.3], bypass: true),
            mod(ModuleKind.delay, [0: 0.7, 1: 0.5, 2: 0.35, 3: 0.4]),
            mod(ModuleKind.reverb, [0: 0.85, 1: 0.4, 2: 0.45, 3: 0.3]),
        ], inputGainDB: 0, outputGainDB: 0),
    ]
}
