# Packs the released ZIP files of x64 and arm64 in $zips into $out, a bundle for the Microsoft
# Store, which signs it: pack.ps1 <version> <zips> <out>
param([string]$version, [string]$zips, [string]$out)
$ErrorActionPreference = 'Stop'
$PSNativeCommandUseErrorActionPreference = $true
$sdk = Get-ChildItem "${env:ProgramFiles(x86)}\Windows Kits\10\bin\10.*\x64\makeappx.exe" |
    Sort-Object { [version]$_.Directory.Parent.Name } | Select-Object -Last 1
$makeappx = $sdk.FullName
$makepri = Join-Path $sdk.DirectoryName makepri.exe
$work = Join-Path ([IO.Path]::GetTempPath()) "msix-$PID"
$packages = New-Item -ItemType Directory "$work\packages"
foreach ($arch in 'x64', 'arm64') {
    Expand-Archive "$zips\TreeSheets-$version-win$arch.zip" "$work\$arch"
    $dir = "$work\$arch\TreeSheets-$version-win$arch"
    Copy-Item "$PSScriptRoot\*.png" $dir
    (Get-Content -Raw "$PSScriptRoot\AppxManifest.xml").Replace('@VERSION@', $version).Replace(
        '@ARCH@', $arch) | Set-Content "$dir\AppxManifest.xml"
    # The index by which Windows finds the sizes of the logos
    & $makepri createconfig /cf "$work\$arch.xml" /dq en-US /o
    # All of them in this package, rather than in one for each scale
    $config = [xml](Get-Content -Raw "$work\$arch.xml")
    $config.resources.RemoveChild($config.resources['packaging']) | Out-Null
    $config.Save("$work\$arch.xml")
    & $makepri new /pr $dir /cf "$work\$arch.xml" /mn "$dir\AppxManifest.xml" `
        /of "$dir\resources.pri" /o
    & $makeappx pack /o /d $dir /p "$packages\TreeSheets-$arch.msix"
}
& $makeappx bundle /o /bv "$version.0" /d $packages /p $out
Remove-Item -Recurse $work
