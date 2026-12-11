import SwiftUI

@main
struct AmpLabApp: App {
    @StateObject private var rig = RigModel()

    var body: some Scene {
        WindowGroup {
            ContentView()
                .environmentObject(rig)
                .environmentObject(rig.meters)
                .preferredColorScheme(.dark)
        }
    }
}
