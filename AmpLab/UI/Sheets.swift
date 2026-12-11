import SwiftUI

// MARK: - Add module

struct AddModuleView: View {
    @EnvironmentObject var rig: RigModel
    @Environment(\.dismiss) private var dismiss

    var body: some View {
        NavigationView {
            List {
                ForEach(Catalog.categories, id: \.self) { cat in
                    Section(header: Text(cat)) {
                        ForEach(Catalog.all.filter { $0.category == cat }, id: \.type) { spec in
                            Button {
                                rig.add(type: spec.type)
                                dismiss()
                            } label: {
                                HStack(spacing: 12) {
                                    RoundedRectangle(cornerRadius: 6).fill(spec.color).frame(width: 30, height: 40)
                                        .overlay(Text(spec.short).font(.system(size: 7, weight: .heavy)).foregroundColor(.black))
                                    VStack(alignment: .leading, spacing: 2) {
                                        Text(spec.name).foregroundColor(.primary)
                                        Text(spec.subtitle).font(.caption).foregroundColor(.secondary)
                                    }
                                }
                            }
                        }
                    }
                }
            }
            .navigationTitle("Adicionar módulo")
            .navigationBarTitleDisplayMode(.inline)
            .toolbar { ToolbarItem(placement: .cancellationAction) { Button("Fechar") { dismiss() } } }
        }
        .navigationViewStyle(.stack)
    }
}

// MARK: - Presets

struct PresetsView: View {
    @EnvironmentObject var rig: RigModel
    @Environment(\.dismiss) private var dismiss
    @State private var newName = ""
    @State private var files: [URL] = []

    var body: some View {
        NavigationView {
            List {
                Section(header: Text("Salvar o rig atual")) {
                    HStack {
                        TextField("Nome do preset", text: $newName)
                        Button("Salvar") {
                            rig.savePreset(named: newName)
                            newName = ""
                            files = rig.userPresets()
                        }
                        .disabled(newName.trimmingCharacters(in: .whitespaces).isEmpty)
                    }
                }
                Section(header: Text("Meus presets")) {
                    if files.isEmpty {
                        Text("Nenhum preset salvo ainda.").foregroundColor(.secondary)
                    }
                    ForEach(files, id: \.self) { url in
                        Button {
                            rig.loadPreset(url)
                            dismiss()
                        } label: {
                            Text(url.deletingPathExtension().lastPathComponent).foregroundColor(.primary)
                        }
                    }
                    .onDelete { idx in
                        for i in idx { rig.deletePreset(files[i]) }
                        files = rig.userPresets()
                    }
                }
                Section(header: Text("Presets de fábrica")) {
                    ForEach(FactoryPresets.all.indices, id: \.self) { i in
                        Button {
                            rig.apply(FactoryPresets.all[i])
                            dismiss()
                        } label: {
                            Text(FactoryPresets.all[i].name).foregroundColor(.primary)
                        }
                    }
                }
                Section(footer: Text("Os presets e IRs ficam no app Arquivos > No meu iPhone > AmpLab, para copiar ou fazer backup.")) {
                    EmptyView()
                }
            }
            .navigationTitle("Presets")
            .navigationBarTitleDisplayMode(.inline)
            .toolbar { ToolbarItem(placement: .cancellationAction) { Button("Fechar") { dismiss() } } }
            .onAppear { files = rig.userPresets() }
        }
        .navigationViewStyle(.stack)
    }
}

// MARK: - Tuner

final class TunerModel: ObservableObject {
    @Published var freq: Float = 0
    @Published var note = "—"
    @Published var cents: Float = 0
    private var timer: Timer?
    private var history: [Float] = []
    private static let names = ["C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B"]

    func start(engine: OpaquePointer) {
        timer = Timer.scheduledTimer(withTimeInterval: 0.1, repeats: true) { [weak self] _ in
            self?.update(amp_tuner_detect(engine))
        }
    }
    func stop() { timer?.invalidate(); timer = nil }

    private func update(_ f: Float) {
        guard f > 0 else {
            history.removeAll()
            if freq != 0 { freq = 0; note = "—"; cents = 0 }
            return
        }
        history.append(f)
        if history.count > 5 { history.removeFirst() }
        let median = history.sorted()[history.count / 2]
        let midi = 69 + 12 * log2(median / 440)
        let nearest = midi.rounded()
        let idx = ((Int(nearest) % 12) + 12) % 12
        freq = median
        note = TunerModel.names[idx] + "\(Int(nearest) / 12 - 1)"
        cents = (midi - nearest) * 100
    }
}

struct TunerView: View {
    @EnvironmentObject var rig: RigModel
    @Environment(\.dismiss) private var dismiss
    @StateObject private var tuner = TunerModel()
    @State private var mute = true

    var body: some View {
        NavigationView {
            VStack(spacing: 28) {
                Spacer()
                Text(tuner.note)
                    .font(.system(size: 96, weight: .bold, design: .rounded))
                    .foregroundColor(abs(tuner.cents) < 5 && tuner.freq > 0 ? .green : .white)
                GeometryReader { geo in
                    let w = geo.size.width
                    ZStack {
                        Capsule().fill(Theme.panel2).frame(height: 8)
                        Rectangle().fill(Color.green).frame(width: 2, height: 30)
                        Circle()
                            .fill(abs(tuner.cents) < 5 ? Color.green : Theme.accent)
                            .frame(width: 22, height: 22)
                            .offset(x: CGFloat(max(-50, min(50, tuner.cents)) / 50) * (w / 2 - 12))
                            .opacity(tuner.freq > 0 ? 1 : 0.2)
                    }
                    .frame(width: w, height: 30)
                }
                .frame(height: 30)
                .padding(.horizontal, 30)
                Text(tuner.freq > 0 ? String(format: "%.1f Hz   %+.0f cents", tuner.freq, tuner.cents) : "Toque uma corda")
                    .font(.headline.monospacedDigit())
                    .foregroundColor(.secondary)
                Toggle("Silenciar saída enquanto afina", isOn: $mute)
                    .padding(.horizontal, 30)
                Spacer()
            }
            .navigationTitle("Afinador")
            .navigationBarTitleDisplayMode(.inline)
            .toolbar { ToolbarItem(placement: .cancellationAction) { Button("Fechar") { dismiss() } } }
        }
        .navigationViewStyle(.stack)
        .onAppear { tuner.start(engine: rig.engine); rig.tunerMute = mute }
        .onDisappear { tuner.stop(); rig.tunerMute = false }
        .onChange(of: mute) { rig.tunerMute = $0 }
    }
}

// MARK: - Settings

struct SettingsView: View {
    @EnvironmentObject var rig: RigModel
    @Environment(\.dismiss) private var dismiss
    private let buffers = [64, 128, 256, 512]

    var body: some View {
        NavigationView {
            Form {
                Section(header: Text("Áudio")) {
                    HStack { Text("Status"); Spacer(); Text(rig.running ? "Ligado" : "Desligado").foregroundColor(rig.running ? .green : .red) }
                    Text(rig.routeText).font(.footnote).foregroundColor(.secondary)
                    HStack { Text("Taxa de amostragem"); Spacer(); Text(String(format: "%.0f Hz", rig.sampleRate)).foregroundColor(.secondary) }
                    HStack { Text("Latência estimada"); Spacer(); Text(String(format: "%.1f ms", rig.latencyMs)).foregroundColor(.secondary) }
                    HStack { Text("Uso do processador (áudio)"); Spacer(); Text(String(format: "%.0f%%", rig.cpu * 100)).foregroundColor(rig.cpu > 0.7 ? .red : .secondary) }
                    Picker("Buffer", selection: Binding(get: { rig.bufferFrames }, set: { rig.setBufferFrames($0) })) {
                        ForEach(buffers, id: \.self) { Text("\($0) amostras").tag($0) }
                    }
                    Text("Buffer menor = menos atraso, mais uso de CPU. Se ouvir estalos, aumente.")
                        .font(.caption).foregroundColor(.secondary)
                }
                Section(header: Text("Níveis")) {
                    VStack(alignment: .leading) {
                        Text(String(format: "Ganho de entrada: %+.0f dB", rig.inputGainDB))
                        Slider(value: $rig.inputGainDB, in: -12...24, step: 1)
                    }
                    VStack(alignment: .leading) {
                        Text(String(format: "Volume de saída: %+.0f dB", rig.outputGainDB))
                        Slider(value: $rig.outputGainDB, in: -24...12, step: 1)
                    }
                    Toggle("Silenciar saída", isOn: $rig.monitorMuted)
                    Text("Ajuste o ganho de entrada para o medidor IN ficar no verde/amarelo quando você toca forte.")
                        .font(.caption).foregroundColor(.secondary)
                }
                Section(header: Text("Sobre")) {
                    Text("AmpLab 0.1 — motor de som próprio: pré-amp com tone stack passivo, estágio de potência com 5 topologias, caixas simuladas ou IR, efeitos e looper de 60 s.")
                        .font(.footnote)
                }
            }
            .navigationTitle("Ajustes")
            .navigationBarTitleDisplayMode(.inline)
            .toolbar { ToolbarItem(placement: .cancellationAction) { Button("Fechar") { dismiss() } } }
        }
        .navigationViewStyle(.stack)
    }
}
