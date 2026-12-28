// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
//
// Makes the clips and the picture that Docs/Live.md asks for, and reads them back to check them.
//
//     swift -suppress-warnings scripts/live-media.swift <folder>
//
// It runs on the Mac without another tool. Copy the folder to the Windows PC. Every frame shows its number as
// text. The square in the middle repeats it as a color: red is the hundreds, green the tens, and blue the ones, each
// in tenths. Frame 247 is (0.2, 0.4, 0.7). In an interlaced clip each field has a number of its own.

import AppKit
import AVFoundation
import VideoToolbox

struct Failure: Error, CustomStringConvertible {
	let description: String
}

struct Clip {
	let name: String
	let width: Int
	let height: Int
	let framesPerSecond: Int32
	let seconds: Int
	var pixelAspect: (Int, Int) = (1, 1)
	var hasFields = false

	var frameCount: Int { seconds * Int(framesPerSecond) }
	/// The number of the picture in a row of a frame. The upper field comes first.
	func number(frame: Int, row: Int) -> Int { hasFields ? 2 * frame + row % 2 : frame }
}

let clips = [
	Clip(name: "Main", width: 1920, height: 1080, framesPerSecond: 24, seconds: 10),
	Clip(name: "Long", width: 1920, height: 1080, framesPerSecond: 24, seconds: 30),
	Clip(name: "Anamorphic", width: 1440, height: 1080, framesPerSecond: 24, seconds: 5, pixelAspect: (4, 3)),
	Clip(name: "Fields", width: 1920, height: 1080, framesPerSecond: 25, seconds: 10, hasFields: true),
]

func code(_ number: Int) -> [Double] { [number / 100 % 10, number / 10 % 10, number % 10].map { Double($0) / 10 } }

/// A gray ramp, a white bar that moves 8 pixels with each number, the number, and the square.
func draw(_ number: Int, _ width: Int, _ height: Int, into context: CGContext) {
	let space = CGColorSpace(name: CGColorSpace.itur_709)!
	for step in 0..<16 {
		context.setFillColor(CGColor(colorSpace: space, components: [CGFloat(step) / 20, CGFloat(step) / 20, CGFloat(step) / 20, 1])!)
		context.fill(CGRect(x: step * width / 16, y: 0, width: width / 16 + 1, height: height))
	}
	context.setFillColor(CGColor(colorSpace: space, components: [1, 1, 1, 1])!)
	context.fill(CGRect(x: number * 8 % width, y: 0, width: 24, height: height))
	context.setFillColor(CGColor(colorSpace: space, components: code(number).map { CGFloat($0) } + [1])!)
	context.fill(CGRect(x: width / 2 - 160, y: height / 2 - 160, width: 320, height: 320))
	NSGraphicsContext.current = NSGraphicsContext(cgContext: context, flipped: false)
	let look: [NSAttributedString.Key: Any] = [.font: NSFont.monospacedDigitSystemFont(ofSize: 160, weight: .bold), .foregroundColor: NSColor.white, .backgroundColor: NSColor.black]
	NSAttributedString(string: String(format: "%03d", number), attributes: look).draw(at: NSPoint(x: 80, y: height - 280))
}

func withContext(_ buffer: CVPixelBuffer, _ work: (CGContext) -> Void) {
	CVPixelBufferLockBaseAddress(buffer, [])
	let context = CGContext(data: CVPixelBufferGetBaseAddress(buffer), width: CVPixelBufferGetWidth(buffer), height: CVPixelBufferGetHeight(buffer), bitsPerComponent: 8, bytesPerRow: CVPixelBufferGetBytesPerRow(buffer),
	                        space: CGColorSpace(name: CGColorSpace.itur_709)!, bitmapInfo: CGImageAlphaInfo.premultipliedFirst.rawValue | CGBitmapInfo.byteOrder32Little.rawValue)!
	work(context)
	context.flush()
	CVPixelBufferUnlockBaseAddress(buffer, [])
}

/// Takes the odd rows from another picture of the same size.
func weave(_ lower: CVPixelBuffer, into buffer: CVPixelBuffer) {
	CVPixelBufferLockBaseAddress(lower, .readOnly)
	CVPixelBufferLockBaseAddress(buffer, [])
	let from = CVPixelBufferGetBaseAddress(lower)!
	let to = CVPixelBufferGetBaseAddress(buffer)!
	let bytes = CVPixelBufferGetWidth(buffer) * 4
	for row in stride(from: 1, to: CVPixelBufferGetHeight(buffer), by: 2) {
		memcpy(to + row * CVPixelBufferGetBytesPerRow(buffer), from + row * CVPixelBufferGetBytesPerRow(lower), bytes)
	}
	CVPixelBufferUnlockBaseAddress(buffer, [])
	CVPixelBufferUnlockBaseAddress(lower, .readOnly)
}

func newBuffer(_ pool: CVPixelBufferPool) throws -> CVPixelBuffer {
	var buffer: CVPixelBuffer?
	guard CVPixelBufferPoolCreatePixelBuffer(nil, pool, &buffer) == kCVReturnSuccess, let buffer else { throw Failure(description: "no memory for a frame") }
	return buffer
}

func write(_ clip: Clip, to url: URL) async throws {
	let writer = try AVAssetWriter(outputURL: url, fileType: .mov)
	var settings: [String: Any] = [
		AVVideoCodecKey: AVVideoCodecType.proRes422,
		AVVideoWidthKey: clip.width,
		AVVideoHeightKey: clip.height,
		AVVideoColorPropertiesKey: [AVVideoColorPrimariesKey: AVVideoColorPrimaries_ITU_R_709_2, AVVideoTransferFunctionKey: AVVideoTransferFunction_ITU_R_709_2, AVVideoYCbCrMatrixKey: AVVideoYCbCrMatrix_ITU_R_709_2],
		AVVideoPixelAspectRatioKey: [AVVideoPixelAspectRatioHorizontalSpacingKey: clip.pixelAspect.0, AVVideoPixelAspectRatioVerticalSpacingKey: clip.pixelAspect.1],
	]
	if clip.hasFields {
		settings[AVVideoCompressionPropertiesKey] = [kVTCompressionPropertyKey_FieldCount as String: 2, kVTCompressionPropertyKey_FieldDetail as String: kCMFormatDescriptionFieldDetail_SpatialFirstLineEarly as String]
	}
	let input = AVAssetWriterInput(mediaType: .video, outputSettings: settings)
	let attributes: [String: Any] = [kCVPixelBufferPixelFormatTypeKey as String: kCVPixelFormatType_32BGRA, kCVPixelBufferWidthKey as String: clip.width, kCVPixelBufferHeightKey as String: clip.height]
	let adaptor = AVAssetWriterInputPixelBufferAdaptor(assetWriterInput: input, sourcePixelBufferAttributes: attributes)
	writer.add(input)
	guard writer.startWriting() else { throw writer.error ?? Failure(description: "\(clip.name) cannot be written") }
	writer.startSession(atSourceTime: .zero)
	for frame in 0..<clip.frameCount {
		while !input.isReadyForMoreMediaData {
			guard writer.status == .writing else { throw writer.error ?? Failure(description: "\(clip.name) stopped at frame \(frame)") }
			try await Task.sleep(nanoseconds: 1_000_000)
		}
		try autoreleasepool {
			let buffer = try newBuffer(adaptor.pixelBufferPool!)
			withContext(buffer) { draw(clip.number(frame: frame, row: 0), clip.width, clip.height, into: $0) }
			if clip.hasFields {
				let lower = try newBuffer(adaptor.pixelBufferPool!)
				withContext(lower) { draw(clip.number(frame: frame, row: 1), clip.width, clip.height, into: $0) }
				weave(lower, into: buffer)
			}
			guard adaptor.append(buffer, withPresentationTime: CMTime(value: CMTimeValue(frame), timescale: clip.framesPerSecond)) else {
				throw writer.error ?? Failure(description: "\(clip.name) refused frame \(frame)")
			}
		}
	}
	input.markAsFinished()
	writer.endSession(atSourceTime: CMTime(value: CMTimeValue(clip.frameCount), timescale: clip.framesPerSecond))
	await writer.finishWriting()
	guard writer.status == .completed else { throw writer.error ?? Failure(description: "\(clip.name) did not finish") }
}

/// Reads every frame back: the count, the color of the square in both fields, the pixel aspect, and the field order.
func check(_ clip: Clip, at url: URL) async throws {
	let asset = AVURLAsset(url: url)
	guard let track = try await asset.loadTracks(withMediaType: .video).first, let format = try await track.load(.formatDescriptions).first else { throw Failure(description: "\(clip.name) has no video") }
	let size = CMVideoFormatDescriptionGetDimensions(format)
	guard size.width == clip.width, size.height == clip.height else { throw Failure(description: "\(clip.name) is \(size.width) x \(size.height)") }
	let aspect = CMFormatDescriptionGetExtension(format, extensionKey: kCMFormatDescriptionExtension_PixelAspectRatio) as? [String: Int]
	let found = (aspect?[kCMFormatDescriptionKey_PixelAspectRatioHorizontalSpacing as String] ?? 1, aspect?[kCMFormatDescriptionKey_PixelAspectRatioVerticalSpacing as String] ?? 1)
	guard found.0 * clip.pixelAspect.1 == found.1 * clip.pixelAspect.0 else { throw Failure(description: "\(clip.name) has the pixel aspect \(found)") }
	let fields = CMFormatDescriptionGetExtension(format, extensionKey: kCMFormatDescriptionExtension_FieldCount) as? Int ?? 1
	let detail = CMFormatDescriptionGetExtension(format, extensionKey: kCMFormatDescriptionExtension_FieldDetail) as? String
	guard fields == (clip.hasFields ? 2 : 1), !clip.hasFields || detail == kCMFormatDescriptionFieldDetail_SpatialFirstLineEarly as String else { throw Failure(description: "\(clip.name) states \(fields) fields, \(detail ?? "no order")") }

	let reader = try AVAssetReader(asset: asset)
	let output = AVAssetReaderTrackOutput(track: track, outputSettings: [kCVPixelBufferPixelFormatTypeKey as String: kCVPixelFormatType_32BGRA])
	reader.add(output)
	guard reader.startReading() else { throw reader.error ?? Failure(description: "\(clip.name) cannot be read") }
	var frame = 0
	while let sample = output.copyNextSampleBuffer() {
		guard let buffer = CMSampleBufferGetImageBuffer(sample) else { continue }
		CVPixelBufferLockBaseAddress(buffer, .readOnly)
		defer { CVPixelBufferUnlockBaseAddress(buffer, .readOnly) }
		let base = CVPixelBufferGetBaseAddress(buffer)!.assumingMemoryBound(to: UInt8.self)
		for row in [clip.height / 2, clip.height / 2 + 1] {
			let pixel = base + row * CVPixelBufferGetBytesPerRow(buffer) + clip.width / 2 * 4
			let color = [2, 1, 0].map { Double(pixel[$0]) / 255 }
			let wanted = code(clip.number(frame: frame, row: row))
			guard zip(color, wanted).allSatisfy({ abs($0 - $1) < 0.03 }) else { throw Failure(description: "\(clip.name), frame \(frame), row \(row): \(color) in place of \(wanted)") }
		}
		frame += 1
	}
	guard reader.status == .completed, frame == clip.frameCount else { throw reader.error ?? Failure(description: "\(clip.name) has \(frame) frames") }
}

/// Pure red whose alpha falls from 1 at the left to 0 at the right, with color that is not multiplied by alpha.
func writeFade(to url: URL) throws {
	let (width, height) = (1920, 1080)
	var bytes = Data(count: width * height * 4)
	for row in 0..<height {
		for column in 0..<width {
			bytes[(row * width + column) * 4] = 255
			bytes[(row * width + column) * 4 + 3] = UInt8(255 - column * 255 / (width - 1))
		}
	}
	let image = CGImage(width: width, height: height, bitsPerComponent: 8, bitsPerPixel: 32, bytesPerRow: width * 4, space: CGColorSpace(name: CGColorSpace.sRGB)!, bitmapInfo: CGBitmapInfo(rawValue: CGImageAlphaInfo.last.rawValue),
	                    provider: CGDataProvider(data: bytes as CFData)!, decode: nil, shouldInterpolate: false, intent: .defaultIntent)!
	guard let file = CGImageDestinationCreateWithURL(url as CFURL, "public.png" as CFString, 1, nil) else { throw Failure(description: "Fade cannot be written") }
	CGImageDestinationAddImage(file, image, nil)
	guard CGImageDestinationFinalize(file) else { throw Failure(description: "Fade cannot be written") }
	guard let source = CGImageSourceCreateWithURL(url as CFURL, nil), let read = CGImageSourceCreateImageAtIndex(source, 0, nil), read.alphaInfo == .last, let data = read.dataProvider?.data as Data? else { throw Failure(description: "Fade has no straight alpha") }
	let middle = height / 2 * read.bytesPerRow + width / 2 * 4
	guard data[middle] == 255, data[middle + 1] == 0, (126...129).contains(data[middle + 3]) else { throw Failure(description: "Fade has another color in the middle") }
}

guard CommandLine.arguments.count == 2 else {
	print("swift -suppress-warnings scripts/live-media.swift <folder>")
	exit(2)
}
let folder = URL(fileURLWithPath: CommandLine.arguments[1], isDirectory: true)
do {
	try FileManager.default.createDirectory(at: folder, withIntermediateDirectories: true)
	let taken = (clips.map { $0.name + ".mov" } + ["Fade.png"]).filter { FileManager.default.fileExists(atPath: folder.appendingPathComponent($0).path) }
	guard taken.isEmpty else { throw Failure(description: "\(folder.path) already holds \(taken.joined(separator: ", ")). Name another folder.") }
	try writeFade(to: folder.appendingPathComponent("Fade.png"))
	print("Fade.png")
	try await withThrowingTaskGroup(of: String.self) { group in
		for clip in clips {
			group.addTask {
				let url = folder.appendingPathComponent(clip.name + ".mov")
				try await write(clip, to: url)
				try await check(clip, at: url)
				return "\(clip.name).mov: \(clip.frameCount) frames of \(clip.width) x \(clip.height)"
			}
		}
		for try await line in group {
			print(line)
		}
	}
} catch {
	FileHandle.standardError.write("failed: \(error)\n".data(using: .utf8)!)
	exit(1)
}
