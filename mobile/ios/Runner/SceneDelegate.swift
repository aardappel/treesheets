import Flutter
import UIKit

class SceneDelegate: FlutterSceneDelegate {
  var documents: Documents? { (UIApplication.shared.delegate as? AppDelegate)?.documents }

  // Opens the documents that other apps open in this one, see Documents.
  override func scene(
    _ scene: UIScene, willConnectTo session: UISceneSession,
    options connectionOptions: UIScene.ConnectionOptions
  ) {
    super.scene(scene, willConnectTo: session, options: connectionOptions)
    documents?.open(connectionOptions.urlContexts.map(\.url))
  }

  override func scene(_ scene: UIScene, openURLContexts URLContexts: Set<UIOpenURLContext>) {
    super.scene(scene, openURLContexts: URLContexts)
    documents?.open(URLContexts.map(\.url))
  }
}
