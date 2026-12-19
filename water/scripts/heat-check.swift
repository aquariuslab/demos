// Run from the repository root with swift scripts/heat-check.swift.
// Schedule independent experiments from the Mac's actual thermal pressure.
// This controls only validation. It has no role in the liquid temperature,
// its random words, or the display resolution.
import Foundation
let system = ProcessInfo.processInfo
func slots() -> Int {
    switch system.thermalState {
    case .nominal: return 4
    case .fair: return 3
    case .serious: return 2
    case .critical: return 1
    @unknown default: return 1
    }
}
func launch(_ args: [String]) throws -> Process {
    let p = Process()
    p.executableURL = URL(fileURLWithPath: "/usr/bin/env")
    p.arguments = args
    try p.run()
    return p
}
func finish(_ p: Process) {
    p.waitUntilExit()
    if p.terminationStatus != 0 { exit(p.terminationStatus) }
}
let binary = FileManager.default.temporaryDirectory.appendingPathComponent("water-" + UUID().uuidString)
defer { try? FileManager.default.removeItem(at: binary) }
finish(try launch(["clang","-O2","-ffp-contract=off","-std=c11","tests/heat.c","-o",binary.path]))
finish(try launch([binary.path]))
finish(try launch(["clang","-O2","-ffp-contract=off","-std=c11","tests/film.c","native/film.c","-o",binary.path]))
finish(try launch([binary.path]))
finish(try launch(["clang","-O2","-ffp-contract=off","-std=c11","tests/dispersion.c","native/film.c","-o",binary.path]))
finish(try launch([binary.path]))
var queue = ["tumbler", "bowl", "flask", "goblet"]
var active = [Process]()
while !queue.isEmpty || !active.isEmpty {
    active.removeAll { p in
        if p.isRunning { return false }
        finish(p)
        return true
    }
    while !queue.isEmpty && active.count < slots() {
        active.append(try launch(["node", "tests/heat.mjs", queue.removeFirst()]))
    }
    if !active.isEmpty { Thread.sleep(forTimeInterval: 0.04) }
}
