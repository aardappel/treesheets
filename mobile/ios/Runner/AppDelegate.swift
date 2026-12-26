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
      documents.channel = FlutterMethodChannel(
        name: "treesheets/documents", binaryMessenger: registrar.messenger())
      documents.channel!.setMethodCallHandler(documents.handle)
    }
  }
}

// Opens and saves documents where the document picker of iOS finds them, also in other apps such
// as iCloud Drive or Dropbox: the cells read and write a copy in the app, which this copies from
// the document when opened, and back to it when saved, coordinated with the app that holds it.
// Other apps open documents in this one as well (see SceneDelegate), which "take" gives.
class Documents: NSObject, UIDocumentPickerDelegate {
  var channel: FlutterMethodChannel?
  var result: FlutterResult?
  var copy: URL?  // the copy that "saveas" exports
  var documents: [String: URL] = [:]  // by the path of their copy
  var opened: [String] = []  // the copies of what other apps opened, until taken
  var failures: [String] = []  // of opening those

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
    case "take":
      result(["opened": opened, "failures": failures])
      opened = []
      failures = []
    case "save":  // writes the copy at path back to its document, if it has one
      guard let document = documents[path!] else { return result(nil) }
      result(coordinate(from: URL(fileURLWithPath: path!), to: document, writing: true))
    case "unsaved":  // the folder for unsaved changes, see files.dart
      var folder = FileManager.default.urls(for: .applicationSupportDirectory, in: .userDomainMask)[0]
        .appendingPathComponent("unsaved")
      try? FileManager.default.createDirectory(at: folder, withIntermediateDirectories: true)
      var values = URLResourceValues()
      values.isExcludedFromBackup = true
      try? folder.setResourceValues(values)
      result(folder.path)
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
    if let copy {
      _ = url.startAccessingSecurityScopedResource()  // kept for the later saves
      self.copy = nil
      documents[copy.path] = url
      return finish(url.lastPathComponent)
    }
    let (local, error) = copy(of: url)
    finish(local ?? FlutterError(code: "open", message: error, details: nil))
  }

  // Copies the documents other apps opened, for "take", and tells the app.
  func open(_ urls: [URL]) {
    for url in urls {
      let (local, error) = copy(of: url)
      if let local { opened.append(local) } else if let error { failures.append(error) }
    }
    if !urls.isEmpty { channel?.invokeMethod("opened", arguments: nil) }
  }

  // The path of the copy of the document at url, the same while the app runs, or else the error.
  func copy(of url: URL) -> (String?, String?) {
    if let local = documents.first(where: { $0.value == url })?.key { return (local, nil) }
    _ = url.startAccessingSecurityScopedResource()  // kept for the later saves
    // A folder of its own, so that the copy keeps the name of the document.
    let local = FileManager.default.temporaryDirectory
      .appendingPathComponent(UUID().uuidString)
      .appendingPathComponent(url.lastPathComponent)
    try? FileManager.default.createDirectory(
      at: local.deletingLastPathComponent(), withIntermediateDirectories: true)
    if let error = coordinate(from: url, to: local, writing: false) { return (nil, error) }
    documents[local.path] = url
    return (local.path, nil)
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
