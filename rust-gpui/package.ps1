param([string]$Profile)
$ErrorActionPreference = 'Stop'
$mt = (Get-ChildItem 'C:\Program Files (x86)\Windows Kits\10\bin\*\x64\mt.exe' |
    Sort-Object FullName | Select-Object -Last 1).FullName
if (!$mt) { throw 'Windows SDK manifest tool (mt.exe) is required.' }
$source = "target/$Profile/vhd-explorer-gpui.exe"
$xml = "target/$Profile/gpui.manifest"
& $mt -nologo "-inputresource:$source;#1" "-out:$xml"
if ($LASTEXITCODE) { throw 'Cannot read GPUI manifest.' }
[xml]$doc = Get-Content $xml -Raw
# The filesystem bridge receives UTF-8 paths and calls Windows narrow APIs.
$settings = $doc.SelectSingleNode("//*[local-name()='windowsSettings']")
$codePage = $doc.CreateElement('activeCodePage', 'http://schemas.microsoft.com/SMI/2019/WindowsSettings')
$codePage.InnerText = 'UTF-8'
[void]$settings.AppendChild($codePage)

$exe = '../build/vhd-explorer-gpui.exe'
$doc.SelectSingleNode("//*[local-name()='requestedExecutionLevel']").SetAttribute('level', 'requireAdministrator')
$doc.Save((Resolve-Path $xml).Path)
Copy-Item $source $exe -Force
& $mt -nologo -manifest $xml "-outputresource:$exe;#1"
if ($LASTEXITCODE) { throw "Cannot embed manifest in $exe" }
# Keep the previous admin shortcut working.
Copy-Item $exe '../build/vhd-explorer-gpui-admin.exe' -Force
Write-Host "Built $exe (administrator)"
if ($Profile -eq 'release') {
    Add-Type -AssemblyName System.IO.Compression.FileSystem
    $temp = Join-Path "$PSScriptRoot/../build" ([IO.Path]::GetRandomFileName())
    $zip = [IO.Compression.ZipFile]::Open($temp, 'Create')
    try {
        foreach ($file in @($exe, '../build/ExplorerFS.dll', '../LICENSE', '../README.md', '../lwext4/LICENSE')) {
            $name = if ($file -eq '../lwext4/LICENSE') { 'LICENSE-lwext4' } else { Split-Path $file -Leaf }
            [void][IO.Compression.ZipFileExtensions]::CreateEntryFromFile($zip, (Resolve-Path $file).Path, $name)
        }
    } finally {
        $zip.Dispose()
    }
    Move-Item $temp '../build/VHD-Explorer-win-x64.zip' -Force
}
