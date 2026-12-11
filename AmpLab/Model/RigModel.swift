import Foundation
import SwiftUI
import AVFoundation

func dbToLin(_ db: Float) -> Float { pow(10, db / 20) }

final class ModuleInstance: ObservableObject, Identifiable {
    let id = UUID()
    let type: Int
    let engineId: Int32
    @Published var values: [Float]
    @Published var bypass: Bool
    @Published var irName: String?

    init(type: Int, engineId: Int32, values: [Float], bypass: Bool) {
        self.type = type
        self.engineId = engineId
        self.values = values
        self.bypass = bypass
    }
    var spec: ModuleSpec { Catalog.spec(type) }
}

struct PresetModule: Codable {
    var type: Int
    var bypass: Bool
    var values: [Float]
    var irFile: String?
}

struct Preset: Codable {
    var name: String
    var modules: [PresetModule]
    var inputGainDB: Float?
    var outputGainDB: Float?
}

enum Storage {
    static var docs: URL { FileManager.default.urls(for: .documentDirectory, in: .userDomainMask)[0] }
    static var presetDir: URL { docs.appendingPathComponent("Presets", isDirectory: true) }
    static var irDir: URL { docs.appendingPathComponent("IRs", isDirectory: true) }
    static var lastSession: URL { docs.appendingPathComponent("ultima_sessao.json") }
    static func ensureDirs() {
        for d in [presetDir, irDir] { try? FileManager.default.createDirectory(at: d, withIntermediateDirectories: true) }
    }
}

/// Fast-changing values live here so only the meters/looper views redraw 20x per second.
final class Meters: ObservableObject {
    @Published var inLevel: Float = 0
    @Published var outLevel: Float = 0
    @Published var looperState: Int32 = 0
    @Published var looperPos: Float = 0
    @Published var looperLen: Float = 0
}

enum LooperState {
    static let empty: Int32 = 0, recording: Int32 = 1, playing: Int32 = 2, overdubbing: Int32 = 3, stopped: Int32 = 4
}

final class RigModel: ObservableObject {
    let engine: OpaquePointer
    let io: AudioIO
    let meters = Meters()

    @Published var modules: [ModuleInstance] = []
    @Published var selectedID: UUID?
    @Published var presetName = "Rig inicial"
    @Published var running = false
    @Published var errorMessage: String?
    @Published var cpu: Float = 0
    @Published var routeText = ""
    @Published var headset = true
    @Published var latencyMs: Double = 0
    @Published var sampleRate: Double = 48000
    @Published var bufferFrames: Int = 128
    @Published var looperLevel: Float = 1 { didSet { amp_looper_set_level(engine, looperLevel) } }
    @Published var inputGainDB: Float = 0 { didSet { amp_set_input_gain(engine, dbToLin(inputGainDB)); dirty = true } }
    @Published var outputGainDB: Float = 0 { didSet { amp_set_output_gain(engine, dbToLin(outputGainDB)); dirty = true } }
    @Published var monitorMuted = false { didSet { updateMute() } }
    var tunerMute = false { didSet { updateMute() } }

    private var timer: Timer?
    private var tick = 0
    private var dirty = false

    init() {
        guard let e = amp_create(48000, 4096) else { fatalError("engine") }
        engine = e
        io = AudioIO(engine: e)
        Storage.ensureDirs()
        if !loadLastSession() { apply(FactoryPresets.all[0]) }
        amp_set_input_gain(engine, dbToLin(inputGainDB))
        amp_set_output_gain(engine, dbToLin(outputGainDB))
        timer = Timer.scheduledTimer(withTimeInterval: 1.0 / 20.0, repeats: true) { [weak self] _ in self?.poll() }
    }

    var selectedModule: ModuleInstance? { modules.first { $0.id == selectedID } }
    private func index(of m: ModuleInstance) -> Int? { modules.firstIndex { $0.id == m.id } }

    // MARK: audio

    func startAudio() {
        AVAudioSession.sharedInstance().requestRecordPermission { granted in
            DispatchQueue.main.async {
                guard granted else {
                    self.errorMessage = "Permita o acesso ao microfone em Ajustes > Privacidade > Microfone > AmpLab."
                    return
                }
                do {
                    try self.io.start(withBufferFrames: Int32(self.bufferFrames))
                    self.running = true
                    self.refreshStatus()
                } catch {
                    self.running = false
                    self.errorMessage = error.localizedDescription
                }
            }
        }
    }

    func stopAudio() {
        io.stop()
        running = false
    }

    func setBufferFrames(_ f: Int) {
        bufferFrames = f
        if running { startAudio() }
    }

    private func updateMute() { amp_set_output_mute(engine, (monitorMuted || tunerMute) ? 1 : 0) }

    private func refreshStatus() {
        cpu = io.cpuLoad
        routeText = io.routeDescription
        headset = io.headsetConnected
        latencyMs = io.latencyMs
        sampleRate = io.sampleRate
        if running && !io.running { running = false }
    }

    private func poll() {
        let i = amp_take_input_peak(engine), o = amp_take_output_peak(engine)
        meters.inLevel = max(i, meters.inLevel * 0.8)
        meters.outLevel = max(o, meters.outLevel * 0.8)
        let ls = amp_looper_state(engine)
        if ls != meters.looperState { meters.looperState = ls }
        meters.looperPos = amp_looper_position(engine)
        meters.looperLen = amp_looper_length(engine)
        tick += 1
        if tick % 20 == 0 {
            refreshStatus()
            if dirty { saveSession(); dirty = false }
        }
    }

    // MARK: chain editing

    func add(type: Int) {
        let spec = Catalog.spec(type)
        let id = amp_add_module(engine, Int32(type))
        guard id > 0 else { errorMessage = "Limite de módulos atingido."; return }
        let m = ModuleInstance(type: type, engineId: id, values: spec.params.map { $0.def }, bypass: false)
        push(m)
        if let s = selectedModule, let i = index(of: s) {
            modules.insert(m, at: i + 1)
            amp_move_module(engine, id, Int32(i + 1))
        } else {
            modules.append(m)
        }
        selectedID = m.id
        dirty = true
    }

    func remove(_ m: ModuleInstance) {
        guard let i = index(of: m) else { return }
        amp_remove_module(engine, m.engineId)
        modules.remove(at: i)
        if selectedID == m.id {
            selectedID = modules.isEmpty ? nil : modules[min(i, modules.count - 1)].id
        }
        dirty = true
    }

    func move(_ m: ModuleInstance, by delta: Int) {
        guard let i = index(of: m) else { return }
        let j = i + delta
        guard j >= 0 && j < modules.count else { return }
        modules.remove(at: i)
        modules.insert(m, at: j)
        amp_move_module(engine, m.engineId, Int32(j))
        dirty = true
    }

    func set(_ m: ModuleInstance, _ index: Int, _ v: Float) {
        let c = min(max(v, 0), 1)
        guard index < m.values.count else { return }
        m.values[index] = c
        amp_set_param(engine, m.engineId, Int32(index), c)
        dirty = true
    }

    func toggleBypass(_ m: ModuleInstance) {
        m.bypass.toggle()
        amp_set_bypass(engine, m.engineId, m.bypass ? 1 : 0)
        objectWillChange.send()
        dirty = true
    }

    private func push(_ m: ModuleInstance) {
        for (i, v) in m.values.enumerated() { amp_set_param(engine, m.engineId, Int32(i), v) }
        amp_set_bypass(engine, m.engineId, m.bypass ? 1 : 0)
    }

    // MARK: looper

    func looperRec() { amp_looper_command(engine, 0) }
    func looperPlay() { amp_looper_command(engine, 1) }
    func looperClear() { amp_looper_command(engine, 2) }

    // MARK: impulse responses

    func importIR(from url: URL, into m: ModuleInstance) {
        let access = url.startAccessingSecurityScopedResource()
        defer { if access { url.stopAccessingSecurityScopedResource() } }
        let dest = Storage.irDir.appendingPathComponent(url.lastPathComponent)
        if dest.path != url.path {
            try? FileManager.default.removeItem(at: dest)
            do { try FileManager.default.copyItem(at: url, to: dest) } catch {
                errorMessage = "Não consegui copiar o IR: \(error.localizedDescription)"
                return
            }
        }
        if loadIR(fileName: dest.lastPathComponent, into: m) {
            set(m, 0, 1.0) // switch the cab to "IR carregado"
        }
    }

    @discardableResult
    func loadIR(fileName: String, into m: ModuleInstance) -> Bool {
        let url = Storage.irDir.appendingPathComponent(fileName)
        do {
            let file = try AVAudioFile(forReading: url)
            let frames = AVAudioFrameCount(min(file.length, AVAudioFramePosition(file.processingFormat.sampleRate * 2)))
            guard frames > 0, let buf = AVAudioPCMBuffer(pcmFormat: file.processingFormat, frameCapacity: frames) else { return false }
            try file.read(into: buf, frameCount: frames)
            guard let ch = buf.floatChannelData else { return false }
            let len = amp_load_ir(engine, m.engineId, ch[0], Int32(buf.frameLength), file.processingFormat.sampleRate)
            if len > 0 {
                m.irName = fileName
                dirty = true
                return true
            }
            errorMessage = "O arquivo de IR é curto demais."
        } catch {
            errorMessage = "Não consegui ler o IR \(fileName): \(error.localizedDescription)"
        }
        return false
    }

    // MARK: presets

    func currentPreset() -> Preset {
        Preset(name: presetName,
               modules: modules.map { PresetModule(type: $0.type, bypass: $0.bypass, values: $0.values, irFile: $0.irName) },
               inputGainDB: inputGainDB, outputGainDB: outputGainDB)
    }

    func apply(_ p: Preset) {
        amp_clear_chain(engine)
        var list: [ModuleInstance] = []
        for pm in p.modules where Catalog.exists(pm.type) {
            let spec = Catalog.spec(pm.type)
            let id = amp_add_module(engine, Int32(pm.type))
            guard id > 0 else { continue }
            var vals = spec.params.map { $0.def }
            for i in 0..<min(vals.count, pm.values.count) { vals[i] = min(max(pm.values[i], 0), 1) }
            let m = ModuleInstance(type: pm.type, engineId: id, values: vals, bypass: pm.bypass)
            push(m)
            if let ir = pm.irFile { loadIR(fileName: ir, into: m) }
            list.append(m)
        }
        modules = list
        presetName = p.name
        inputGainDB = p.inputGainDB ?? inputGainDB
        outputGainDB = p.outputGainDB ?? outputGainDB
        selectedID = list.first(where: { $0.type == ModuleKind.amp })?.id ?? list.first?.id
        dirty = true
    }

    func savePreset(named name: String) {
        let clean = name.trimmingCharacters(in: .whitespacesAndNewlines)
        guard !clean.isEmpty else { return }
        presetName = clean
        let safe = clean.components(separatedBy: CharacterSet(charactersIn: "/\\:?%*|\"<>")).joined(separator: "-")
        write(currentPreset(), to: Storage.presetDir.appendingPathComponent(safe + ".json"))
    }

    func userPresets() -> [URL] {
        let urls = (try? FileManager.default.contentsOfDirectory(at: Storage.presetDir, includingPropertiesForKeys: nil)) ?? []
        return urls.filter { $0.pathExtension == "json" }.sorted { $0.lastPathComponent.lowercased() < $1.lastPathComponent.lowercased() }
    }

    func loadPreset(_ url: URL) {
        guard let d = try? Data(contentsOf: url), let p = try? JSONDecoder().decode(Preset.self, from: d) else {
            errorMessage = "Preset inválido."
            return
        }
        apply(p)
    }

    func deletePreset(_ url: URL) { try? FileManager.default.removeItem(at: url) }

    private func write(_ p: Preset, to url: URL) {
        let enc = JSONEncoder()
        enc.outputFormatting = [.prettyPrinted, .sortedKeys]
        do { try enc.encode(p).write(to: url, options: .atomic) } catch {
            errorMessage = "Não consegui salvar: \(error.localizedDescription)"
        }
    }

    func saveSession() { write(currentPreset(), to: Storage.lastSession) }

    private func loadLastSession() -> Bool {
        guard let d = try? Data(contentsOf: Storage.lastSession),
              let p = try? JSONDecoder().decode(Preset.self, from: d), !p.modules.isEmpty else { return false }
        apply(p)
        return true
    }
}
