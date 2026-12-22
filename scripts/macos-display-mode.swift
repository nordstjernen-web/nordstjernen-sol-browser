// macos-display-mode.swift - list the display modes and switch to the one closest above WIDTH x HEIGHT.
import CoreGraphics

let width = Int(CommandLine.arguments[1])!, height = Int(CommandLine.arguments[2])!
let display = CGMainDisplayID()
let options = [kCGDisplayShowDuplicateLowResolutionModes: true] as CFDictionary
let modes = (CGDisplayCopyAllDisplayModes(display, options) as? [CGDisplayMode]) ?? []
for mode in modes {
    print("mode \(mode.width)x\(mode.height) pixels \(mode.pixelWidth)x\(mode.pixelHeight)")
}
let fitting = modes.filter { $0.width >= width && $0.height >= height }
if let best = fitting.min(by: { ($0.width * $0.height, -$0.pixelWidth) < ($1.width * $1.height, -$1.pixelWidth) }) {
    let result = CGDisplaySetDisplayMode(display, best, nil)
    print("set \(best.width)x\(best.height): \(result.rawValue)")
} else {
    print("no mode is large enough")
}
