package com.strlen.treesheets

import android.app.Activity
import android.content.Intent
import android.net.Uri
import android.provider.OpenableColumns
import io.flutter.embedding.android.FlutterActivity
import io.flutter.embedding.engine.FlutterEngine
import io.flutter.plugin.common.MethodCall
import io.flutter.plugin.common.MethodChannel
import java.io.File
import java.io.FileNotFoundException
import java.util.UUID
import java.util.concurrent.Executors

// Opens and saves documents where the file dialogs of Android find them, also in other apps such as
// Google Drive or Cryptomator. Those give no path, so the cells read and write a copy in the app,
// which this copies from the document when opened, and back to it when saved.
class MainActivity : FlutterActivity() {
    private var result: MethodChannel.Result? = null // of the file dialog that shows
    private val documents = mutableMapOf<String, Uri>() // by the path of their copy
    private val worker = Executors.newSingleThreadExecutor() // as other apps may take a while

    override fun configureFlutterEngine(flutterEngine: FlutterEngine) {
        super.configureFlutterEngine(flutterEngine)
        MethodChannel(flutterEngine.dartExecutor.binaryMessenger, "treesheets/documents")
            .setMethodCallHandler(::handle)
    }

    override fun onDestroy() {
        worker.shutdown() // after what is still being saved
        super.onDestroy()
    }

    private fun handle(call: MethodCall, result: MethodChannel.Result) {
        when (call.method) {
            "open" -> pick(OPEN, Intent(Intent.ACTION_OPEN_DOCUMENT).setType("*/*"), result)
            "create" -> // a document, with the name suggested, to which "save" then writes
                pick(
                    CREATE,
                    Intent(Intent.ACTION_CREATE_DOCUMENT)
                        .setType("application/octet-stream")
                        .putExtra(Intent.EXTRA_TITLE, call.arguments as String),
                    result,
                )
            "save" -> { // writes the copy at the path back to its document, if it has one
                val path = call.arguments as String
                val uri = documents[path] ?: return result.success(null)
                work(result) {
                    // Without t, what is left of a longer document would stay.
                    val to = contentResolver.openOutputStream(uri, "wt")
                        ?: throw FileNotFoundException(uri.toString())
                    to.use { File(path).inputStream().use { from -> from.copyTo(it) } }
                    null
                }
            }
            "unsaved" -> // the folder for unsaved changes, see files.dart
                result.success(File(noBackupFilesDir, "unsaved").path)
            else -> result.notImplemented()
        }
    }

    // Shows a file dialog. The result is the path of the copy, or null if it was canceled.
    private fun pick(request: Int, intent: Intent, result: MethodChannel.Result) {
        if (this.result != null) return result.success(null)
        try {
            startActivityForResult(intent.addCategory(Intent.CATEGORY_OPENABLE), request)
            this.result = result
        } catch (e: Exception) { // if there is no app for them
            result.error("documents", e.localizedMessage ?: e.toString(), null)
        }
    }

    override fun onActivityResult(requestCode: Int, resultCode: Int, data: Intent?) {
        if (requestCode != OPEN && requestCode != CREATE) {
            return super.onActivityResult(requestCode, resultCode, data)
        }
        val result = result ?: return
        this.result = null
        val uri = data?.data
        if (resultCode != Activity.RESULT_OK || uri == null) return result.success(null)
        val known = documents.entries.find { it.value == uri }?.key
        work(result, { documents[it as String] = uri }) {
            val copy = known?.let(::File) ?: newCopy(uri)
            if (requestCode == OPEN) {
                val from = contentResolver.openInputStream(uri)
                    ?: throw FileNotFoundException(uri.toString())
                from.use { copy.outputStream().use { to -> it.copyTo(to) } }
            }
            copy.path
        }
    }

    // In a folder of its own, so that the copy keeps the name of the document.
    private fun newCopy(uri: Uri): File {
        val name = contentResolver
            .query(uri, arrayOf(OpenableColumns.DISPLAY_NAME), null, null, null)
            ?.use { if (it.moveToFirst()) it.getString(0) else null }
        val folder = File(copies, UUID.randomUUID().toString())
        folder.mkdirs()
        return File(folder, (name ?: "Untitled.cts").replace('/', '_'))
    }

    // The copies, of which those of the last time are deleted. Android neither backs these up, as
    // documents may come from an encrypted place, nor deletes them while the app runs.
    private val copies by lazy {
        File(noBackupFilesDir, "documents").also {
            if (!cleaned) it.deleteRecursively()
            cleaned = true
        }
    }

    // Does task in the background, and then gives what it returns, or its error.
    private fun work(result: MethodChannel.Result, done: (Any?) -> Unit = {}, task: () -> Any?) =
        worker.execute {
            try {
                val value = task()
                runOnUiThread {
                    done(value)
                    result.success(value)
                }
            } catch (e: Exception) { // of any kind, as other apps throw them
                runOnUiThread {
                    result.error("documents", e.localizedMessage ?: e.toString(), null)
                }
            }
        }

    companion object {
        private const val OPEN = 1
        private const val CREATE = 2
        private var cleaned = false
    }
}
