# Serves the app to the browser of this computer only.
$ErrorActionPreference = 'Stop'
$url = 'http://localhost:8123/'
$root = [IO.Path]::GetFullPath((Join-Path $PSScriptRoot 'app')) + [IO.Path]::DirectorySeparatorChar
$types = @{
    '.html' = 'text/html'; '.js' = 'text/javascript'; '.json' = 'application/json'
    '.wasm' = 'application/wasm'; '.png' = 'image/png'; '.ttf' = 'font/ttf'; '.txt' = 'text/plain'
}
$server = New-Object Net.HttpListener
$server.Prefixes.Add($url)
try { $server.Start() } catch {
    Write-Host "Something already runs at $url, probably TreeSheets."
    Start-Process $url
    exit 1
}
Write-Host "TreeSheets runs at $url until you close this window."
Start-Process $url
while ($true) {
    $context = $server.GetContext()
    $response = $context.Response
    try {
        $path = [Uri]::UnescapeDataString($context.Request.Url.AbsolutePath).TrimStart('/')
        if (!$path) { $path = 'index.html' }
        $file = [IO.Path]::GetFullPath((Join-Path $root $path))
        if ($file.StartsWith($root) -and [IO.File]::Exists($file)) {
            $bytes = [IO.File]::ReadAllBytes($file)
            $type = $types[[IO.Path]::GetExtension($file)]
            if ($type) { $response.ContentType = $type }
            $response.Headers.Add('Cache-Control', 'no-cache') # or an update would mix with the old files
            $response.ContentLength64 = $bytes.Length
            if ($context.Request.HttpMethod -ne 'HEAD') {
                $response.OutputStream.Write($bytes, 0, $bytes.Length)
            }
        } else { $response.StatusCode = 404 }
        $response.Close()
    } catch { $response.Abort() } # the browser went away
}
