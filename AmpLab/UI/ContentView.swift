import SwiftUI
import UniformTypeIdentifiers

enum ActiveSheet: String, Identifiable {
    case add, presets, tuner, settings
    var id: String { rawValue }
}

struct ContentView: View {
    @EnvironmentObject var rig: RigModel
    @EnvironmentObject var meters: Meters
    @State private var sheet: ActiveSheet?

    var body: some View {
        VStack(spacing: 0) {
            TopBar(sheet: $sheet)
            if !rig.headset && rig.running {
                Text("Conecte a interface no fone de ouvido para evitar microfonia.")
                    .font(.caption2)
                    .foregroundColor(.black)
                    .padding(6)
                    .frame(maxWidth: .infinity)
                    .background(Color.yellow)
            }
            ChainStrip(sheet: $sheet)
            Divider().background(Color.white.opacity(0.1))
            ScrollView {
                if let m = rig.selectedModule {
                    ModuleEditor(module: m)
                        .id(m.id)
                        .padding()
                } else {
                    VStack(spacing: 12) {
                        Image(systemName: "plus.circle").font(.largeTitle)
                        Text("Toque em + para adicionar um módulo à cadeia.")
                    }
                    .foregroundColor(.secondary)
                    .padding(.top, 60)
                }
            }
            LooperBar()
        }
        .background(Theme.bg.ignoresSafeArea())
        .sheet(item: $sheet) { s in
            Group {
                switch s {
                case .add: AddModuleView()
                case .presets: PresetsView()
                case .tuner: TunerView()
                case .settings: SettingsView()
                }
            }
            .environmentObject(rig)
            .environmentObject(meters)
            .preferredColorScheme(.dark)
        }
        .alert("Aviso", isPresented: Binding(get: { rig.errorMessage != nil }, set: { if !$0 { rig.errorMessage = nil } })) {
            Button("OK", role: .cancel) {}
        } message: {
            Text(rig.errorMessage ?? "")
        }
        .onAppear {
            UIApplication.shared.isIdleTimerDisabled = true
            if !rig.running { rig.startAudio() }
        }
    }
}

// MARK: - Top bar

struct TopBar: View {
    @EnvironmentObject var rig: RigModel
    @EnvironmentObject var meters: Meters
    @Binding var sheet: ActiveSheet?

    var body: some View {
        HStack(spacing: 12) {
            Button { rig.running ? rig.stopAudio() : rig.startAudio() } label: {
                Image(systemName: "power")
                    .font(.system(size: 18, weight: .bold))
                    .foregroundColor(rig.running ? Theme.accent : .gray)
            }
            Button { sheet = .presets } label: {
                VStack(alignment: .leading, spacing: 1) {
                    Text("PRESET").font(.system(size: 9, weight: .bold)).foregroundColor(.secondary)
                    HStack(spacing: 4) {
                        Text(rig.presetName).font(.headline).foregroundColor(.white).lineLimit(1)
                        Image(systemName: "chevron.down").font(.caption).foregroundColor(.secondary)
                    }
                }
            }
            Spacer()
            LevelMeter(level: meters.inLevel, label: "IN").frame(height: 34)
            LevelMeter(level: meters.outLevel, label: "OUT").frame(height: 34)
            Button { sheet = .tuner } label: { Image(systemName: "tuningfork").font(.system(size: 18)) }
            Button { sheet = .settings } label: { Image(systemName: "slider.horizontal.3").font(.system(size: 18)) }
        }
        .foregroundColor(.white)
        .padding(.horizontal)
        .padding(.vertical, 8)
        .background(Theme.panel)
    }
}

// MARK: - Signal chain

struct ChainStrip: View {
    @EnvironmentObject var rig: RigModel
    @Binding var sheet: ActiveSheet?

    var body: some View {
        ScrollViewReader { proxy in
            ScrollView(.horizontal, showsIndicators: false) {
                HStack(spacing: 4) {
                    Jack(text: "IN")
                    ForEach(rig.modules) { m in
                        ModuleTile(module: m, selected: rig.selectedID == m.id)
                            .id(m.id)
                            .onTapGesture { withAnimation(.easeOut(duration: 0.15)) { rig.selectedID = m.id } }
                            .contextMenu {
                                Button { rig.toggleBypass(m) } label: { Label(m.bypass ? "Ligar" : "Desligar", systemImage: "power") }
                                Button { rig.move(m, by: -1) } label: { Label("Mover para a esquerda", systemImage: "arrow.left") }
                                Button { rig.move(m, by: 1) } label: { Label("Mover para a direita", systemImage: "arrow.right") }
                                Button(role: .destructive) { rig.remove(m) } label: { Label("Remover", systemImage: "trash") }
                            }
                        Cable()
                    }
                    Button { sheet = .add } label: {
                        RoundedRectangle(cornerRadius: 10)
                            .strokeBorder(Color.white.opacity(0.3), style: StrokeStyle(lineWidth: 1.5, dash: [5]))
                            .frame(width: 58, height: 84)
                            .overlay(Image(systemName: "plus").font(.title2).foregroundColor(.white.opacity(0.7)))
                    }
                    Jack(text: "OUT")
                }
                .padding(.horizontal, 10)
                .padding(.vertical, 12)
            }
            .onChange(of: rig.selectedID) { id in
                if let id = id { withAnimation { proxy.scrollTo(id, anchor: .center) } }
            }
        }
        .background(Theme.bg)
    }
}

struct Jack: View {
    let text: String
    var body: some View {
        Text(text)
            .font(.system(size: 10, weight: .heavy))
            .foregroundColor(.secondary)
            .frame(width: 30)
    }
}

struct Cable: View {
    var body: some View {
        Rectangle().fill(Color.white.opacity(0.25)).frame(width: 10, height: 2)
    }
}

struct ModuleTile: View {
    @ObservedObject var module: ModuleInstance
    let selected: Bool

    var body: some View {
        let spec = module.spec
        VStack(spacing: 6) {
            Circle()
                .fill(module.bypass ? Color.black.opacity(0.6) : Color.red)
                .frame(width: 7, height: 7)
                .shadow(color: module.bypass ? .clear : .red, radius: 4)
            Text(spec.short)
                .font(.system(size: 11, weight: .heavy))
                .foregroundColor(.black.opacity(0.8))
                .lineLimit(1)
                .minimumScaleFactor(0.6)
            Spacer(minLength: 0)
            RoundedRectangle(cornerRadius: 3)
                .fill(Color.black.opacity(0.35))
                .frame(height: 16)
        }
        .padding(7)
        .frame(width: 58, height: 84)
        .background(
            RoundedRectangle(cornerRadius: 10)
                .fill(LinearGradient(colors: [spec.color, spec.color.opacity(0.7)], startPoint: .top, endPoint: .bottom))
        )
        .opacity(module.bypass ? 0.45 : 1)
        .overlay(RoundedRectangle(cornerRadius: 10).stroke(selected ? Color.white : Color.clear, lineWidth: 2))
        .scaleEffect(selected ? 1.05 : 1)
    }
}

// MARK: - Module editor

struct ModuleEditor: View {
    @EnvironmentObject var rig: RigModel
    @ObservedObject var module: ModuleInstance
    @State private var showImporter = false

    private let columns = [GridItem(.flexible()), GridItem(.flexible()), GridItem(.flexible())]

    var body: some View {
        let spec = module.spec
        let knobIdx = spec.params.indices.filter { spec.params[$0].isKnob }
        let otherIdx = spec.params.indices.filter { !spec.params[$0].isKnob }

        VStack(alignment: .leading, spacing: 16) {
            HStack {
                RoundedRectangle(cornerRadius: 4).fill(spec.color).frame(width: 14, height: 14)
                Text(spec.name).font(.title3.bold())
                Spacer()
                Button { rig.toggleBypass(module) } label: {
                    Text(module.bypass ? "DESLIGADO" : "LIGADO")
                        .font(.caption.weight(.heavy))
                        .padding(.horizontal, 12).padding(.vertical, 6)
                        .background(Capsule().fill(module.bypass ? Theme.panel2 : spec.color))
                        .foregroundColor(module.bypass ? .white : .black)
                }
            }
            Text(spec.subtitle).font(.footnote).foregroundColor(.secondary)

            ForEach(otherIdx, id: \.self) { i in
                let p = spec.params[i]
                switch p.kind {
                case .choice(let opts):
                    ChoiceRow(label: p.name, options: opts, value: module.values[i], color: spec.color) { rig.set(module, i, $0) }
                case .toggle:
                    Toggle(p.name, isOn: Binding(get: { module.values[i] > 0.5 }, set: { rig.set(module, i, $0 ? 1 : 0) }))
                        .tint(spec.color)
                case .knob:
                    EmptyView()
                }
            }

            LazyVGrid(columns: columns, spacing: 18) {
                ForEach(knobIdx, id: \.self) { i in
                    let p = spec.params[i]
                    Knob(label: p.name, value: module.values[i], defaultValue: p.def, display: p.format(module.values[i]), color: spec.color) {
                        rig.set(module, i, $0)
                    }
                }
            }
            .padding(.vertical, 12)
            .background(RoundedRectangle(cornerRadius: 14).fill(Theme.panel))

            if module.type == ModuleKind.cab {
                VStack(alignment: .leading, spacing: 8) {
                    Text("IMPULSE RESPONSE").font(.caption2.weight(.bold)).foregroundColor(.secondary)
                    Text(module.irName ?? "Nenhum IR carregado. Arquivos .wav de até ~20 ms são usados por inteiro (1024 amostras).")
                        .font(.footnote)
                    Button { showImporter = true } label: {
                        Label("Carregar IR (.wav)", systemImage: "square.and.arrow.down")
                    }
                    .buttonStyle(.bordered)
                    .tint(spec.color)
                }
            }

            HStack {
                Button { rig.move(module, by: -1) } label: { Image(systemName: "arrow.left") }
                Button { rig.move(module, by: 1) } label: { Image(systemName: "arrow.right") }
                Spacer()
                Button(role: .destructive) { rig.remove(module) } label: { Label("Remover", systemImage: "trash") }
            }
            .buttonStyle(.bordered)
            Text("Dica: arraste os knobs para cima ou para a direita. Toque duas vezes para voltar ao padrão.")
                .font(.caption2)
                .foregroundColor(.secondary)
        }
        .foregroundColor(.white)
        .fileImporter(isPresented: $showImporter, allowedContentTypes: [UTType.wav, UTType.audio]) { result in
            if case .success(let url) = result { rig.importIR(from: url, into: module) }
        }
    }
}

// MARK: - Looper

struct LooperBar: View {
    @EnvironmentObject var rig: RigModel
    @EnvironmentObject var meters: Meters

    private var stateText: String {
        switch meters.looperState {
        case LooperState.recording: return "GRAVANDO"
        case LooperState.playing: return "TOCANDO"
        case LooperState.overdubbing: return "OVERDUB"
        case LooperState.stopped: return "PARADO"
        default: return "VAZIO"
        }
    }
    private var recLabel: String {
        switch meters.looperState {
        case LooperState.recording: return "Fechar"
        case LooperState.playing: return "Overdub"
        case LooperState.overdubbing: return "Fim dub"
        case LooperState.stopped: return "Overdub"
        default: return "Gravar"
        }
    }
    private var stateColor: Color {
        switch meters.looperState {
        case LooperState.recording, LooperState.overdubbing: return .red
        case LooperState.playing: return .green
        default: return .secondary
        }
    }

    var body: some View {
        VStack(spacing: 8) {
            HStack {
                Text("LOOPER").font(.caption.weight(.heavy))
                Circle().fill(stateColor).frame(width: 7, height: 7)
                Text(stateText).font(.caption2.weight(.bold)).foregroundColor(stateColor)
                Spacer()
                Text(String(format: "%.1f s", meters.looperLen)).font(.caption.monospacedDigit()).foregroundColor(.secondary)
            }
            ProgressView(value: Double(min(max(meters.looperPos, 0), 1)))
                .tint(stateColor)
            HStack(spacing: 10) {
                LoopButton(title: recLabel, icon: "record.circle", color: .red) { rig.looperRec() }
                LoopButton(title: meters.looperState == LooperState.playing || meters.looperState == LooperState.overdubbing ? "Parar" : "Tocar",
                           icon: meters.looperState == LooperState.playing || meters.looperState == LooperState.overdubbing ? "stop.fill" : "play.fill",
                           color: .green) { rig.looperPlay() }
                LoopButton(title: "Limpar", icon: "trash", color: .gray) { rig.looperClear() }
                VStack(spacing: 0) {
                    Slider(value: $rig.looperLevel, in: 0...1.5)
                    Text("Volume do loop").font(.system(size: 9)).foregroundColor(.secondary)
                }
            }
        }
        .foregroundColor(.white)
        .padding(.horizontal)
        .padding(.top, 10)
        .padding(.bottom, 6)
        .background(Theme.panel.ignoresSafeArea(edges: .bottom))
    }
}

struct LoopButton: View {
    let title: String
    let icon: String
    let color: Color
    let action: () -> Void
    var body: some View {
        Button(action: action) {
            VStack(spacing: 3) {
                Image(systemName: icon).font(.system(size: 20, weight: .bold))
                Text(title).font(.system(size: 10, weight: .semibold)).lineLimit(1)
            }
            .frame(width: 62, height: 48)
            .background(RoundedRectangle(cornerRadius: 10).fill(Theme.panel2))
            .foregroundColor(color)
        }
        .buttonStyle(.plain)
    }
}
