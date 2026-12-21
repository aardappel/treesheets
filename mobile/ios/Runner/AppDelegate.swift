import Flutter
import UIKit
import UniformTypeIdentifiers

@main
@objc class AppDelegate: FlutterAppDelegate, FlutterImplicitEngineDelegate {
  let documents = Documents()

  override func application(
    _ application: UIApplication,
    didFinishLaunchingWithOptions launchOptions: [UIApplication.LaunchOptionsKey: Any]?
  ) -> Bool {
    return super.application(application, didFinishLaunchingWithOptions: launchOptions)
  }

  func didInitializeImplicitFlutterEngine(_ engineBridge: FlutterImplicitEngineBridge) {
    GeneratedPluginRegistrant.register(with: engineBridge.pluginRegistry)
    if let registrar = engineBridge.pluginRegistry.registrar(forPlugin: "Documents") {
      FlutterMethodChannel(name: "treesheets/documents", binaryMessenger: registrar.messenger())
        .setMethodCallHandler(documents.handle)
    }
  }
}

// Opens and saves documents where the document picker of iOS finds them, also in other apps such
// as iCloud Drive or Dropbox: the cells read and write a copy in the app, which this copies from
// the document when opened, and back to it when saved, coordinated with the app that holds it.
class Documents: NSObject, UIDocumentPickerDelegate {
  var result: FlutterResult?
  var copy: URL?  // the copy that "saveas" exports
  var documents: [String: URL] = [:]  // by the path of their copy

  func handle(_ call: FlutterMethodCall, result: @escaping FlutterResult) {
    let path = call.arguments as? String
    switch call.method {
    case "open":
      // TreeSheets documents, as Info.plist declares them.
      let cts = UTType(exportedAs: "com.strlen.treesheets.cts")
      pick(UIDocumentPickerViewController(forOpeningContentTypes: [cts], asCopy: false), result)
    case "saveas":  // exports the copy at path, after which "save" writes to where it went
      copy = URL(fileURLWithPath: path!)
      pick(UIDocumentPickerViewController(forExporting: [copy!], asCopy: true), result)
    case "save":  // writes the copy at path back to its document, if it has one
      guard let document = documents[path!] else { return result(nil) }
      result(coordinate(from: URL(fileURLWithPath: path!), to: document, writing: true))
    default:
      result(FlutterMethodNotImplemented)
    }
  }

  func pick(_ picker: UIDocumentPickerViewController, _ result: @escaping FlutterResult) {
    let root = UIApplication.shared.connectedScenes
      .compactMap { ($0 as? UIWindowScene)?.keyWindow?.rootViewController }.first
    guard let root else { return result(nil) }
    self.result = result
    picker.delegate = self
    var top = root
    while let presented = top.presentedViewController { top = presented }
    top.present(picker, animated: true)
  }

  func documentPicker(_ controller: UIDocumentPickerViewController, didPickDocumentsAt urls: [URL]) {
    guard let url = urls.first else { return finish(nil) }
    // Kept for the later saves while the app runs.
    _ = url.startAccessingSecurityScopedResource()
    if let copy {
      self.copy = nil
      documents[copy.path] = url
      return finish(url.lastPathComponent)
    }
    // A folder of its own, so that the copy keeps the name of the document.
    let local = FileManager.default.temporaryDirectory
      .appendingPathComponent(UUID().uuidString)
      .appendingPathComponent(url.lastPathComponent)
    try? FileManager.default.createDirectory(
      at: local.deletingLastPathComponent(), withIntermediateDirectories: true)
    if let error = coordinate(from: url, to: local, writing: false) {
      return finish(FlutterError(code: "open", message: error, details: nil))
    }
    documents[local.path] = url
    finish(local.path)
  }

  func documentPickerWasCancelled(_ controller: UIDocumentPickerViewController) {
    copy = nil
    finish(nil)
  }

  func finish(_ value: Any?) {
    result?(value)
    result = nil
  }

  // Copies from to to, reading from or writing to the document, as its app allows. The error, if
  // any.
  func coordinate(from: URL, to: URL, writing: Bool) -> String? {
    var failure: String?
    var error: NSError?
    let copy = { (from: URL, to: URL) in
      do {
        try Data(contentsOf: from).write(to: to)
      } catch {
        failure = error.localizedDescription
      }
    }
    if writing {
      NSFileCoordinator().coordinate(writingItemAt: to, options: .forReplacing, error: &error) {
        copy(from, $0)
      }
    } else {
      NSFileCoordinator().coordinate(readingItemAt: from, options: [], error: &error) {
        copy($0, to)
      }
    }
    return failure ?? error?.localizedDescription
  }
}
