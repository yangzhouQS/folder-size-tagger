# cli-test.ps1 - end-to-end test of the headless CLI (/list /apply /undo)
# usage: powershell -NoProfile -ExecutionPolicy Bypass -File tests\cli-test.ps1
# keep this file pure ASCII + CRLF (CJK / emoji fixture names are built from char codes)
$ErrorActionPreference = 'Stop'
[Console]::OutputEncoding = [System.Text.Encoding]::UTF8

$root = Split-Path -Parent $PSScriptRoot
$exe = Join-Path $root 'build\folder-size-tagger.exe'
if (-not (Test-Path -LiteralPath $exe)) {
    Write-Host 'FAIL: build\folder-size-tagger.exe not found, run build.bat first'
    exit 1
}

$fx = Join-Path $env:TEMP ('fst-cli-test-' + $PID)
if (Test-Path -LiteralPath $fx) { Remove-Item -LiteralPath $fx -Recurse -Force }
New-Item -ItemType Directory -Path $fx | Out-Null

function New-File([string]$path, [int]$size) {
    $fs = [System.IO.File]::Create($path)
    if ($size -gt 0) { $fs.SetLength($size) }
    $fs.Dispose()
    # backdate: freshly written files would otherwise be skipped as "recently modified"
    [System.IO.File]::SetLastWriteTime($path, (Get-Date).AddHours(-2))
}

$cjk = [string]::Join('', ([char]0x8BFE, [char]0x7A0B))
$emoji = [char]::ConvertFromUtf32(0x1F4C1)

$alpha = Join-Path $fx 'alpha'
$beta = Join-Path $fx 'beta'
$gamma = Join-Path $fx ($cjk + '-' + $emoji)
$dl = Join-Path $fx 'dl'
foreach ($d in $alpha, $beta, $gamma, $dl) { New-Item -ItemType Directory -Path $d | Out-Null }
New-File (Join-Path $alpha 'a.bin') 2000000
New-File (Join-Path $alpha 'b.bin') 500000
New-File (Join-Path $alpha 'c.bin') 1000
New-Item -ItemType Directory -Path (Join-Path $beta 'sub') | Out-Null
New-File (Join-Path $beta 'sub\y.bin') 300
New-File (Join-Path $gamma 'g.bin') 5
New-File (Join-Path $dl 'part.baiduyun.downloading') 10
New-File (Join-Path $fx 'plain.txt') 7
$plain = Join-Path $fx 'plain.txt'
$missing = Join-Path $fx 'no-such-dir'

$script:pass = 0
$script:fail = 0
function Check([bool]$cond, [string]$name) {
    if ($cond) { $script:pass++ } else { $script:fail++; Write-Host ('FAIL: ' + $name) }
}

function Run([string[]]$argv) {
    $out = & $exe @argv | Out-String
    return @{ Text = $out; Code = $LASTEXITCODE }
}

try {
    # ---------- /list ----------
    $r = Run(@('/list', $alpha, $beta, $gamma, $dl, $plain, $missing))
    Check ($r.Code -eq 0) 'list exit code'
    $j = $r.Text | ConvertFrom-Json
    Check ($j.ok -eq $true -and $j.count -eq 6) 'list count'
    $byName = @{}
    foreach ($it in $j.items) { $byName[[System.IO.Path]::GetFileName($it.path)] = $it }
    Check ($byName['alpha'].status -eq 'ready') 'alpha ready'
    Check ($byName['alpha'].bytes -eq 2501000) 'alpha bytes'
    Check ($byName['alpha'].files -eq 3) 'alpha files'
    Check ($byName['alpha'].size -eq '2.3M') 'alpha size text'
    Check ($byName['alpha'].newName -eq 'alpha-2.3M') 'alpha new name'
    Check ($byName['beta'].status -eq 'ready' -and $byName['beta'].size -eq '0.0002M') 'beta size'
    $gkey = $cjk + '-' + $emoji
    Check ($byName[$gkey].status -eq 'ready') 'cjk+emoji name ready'
    Check ($byName[$gkey].newName -eq ($gkey + '-0.000004M')) 'cjk+emoji new name'
    Check ($byName['dl'].status -eq 'skip_partial') 'partial download skipped'
    Check ($byName['plain.txt'].error -eq 'not_a_directory') 'plain file is not a directory'
    Check ($byName['no-such-dir'].status -eq 'missing') 'missing path'

    # ---------- /apply ----------
    $r = Run(@('/apply', '/y', $alpha, $beta, $gamma, $dl))
    $j = $r.Text | ConvertFrom-Json
    Check ($r.Code -eq 0 -and $j.ok -eq $true) 'apply exit code'
    Check ($j.renamed -eq 3 -and $j.failed -eq 0 -and $j.skipped -eq 1) 'apply summary'
    Check (Test-Path -LiteralPath ($alpha + '-2.3M')) 'alpha renamed on disk'
    Check (Test-Path -LiteralPath ($beta + '-0.0002M')) 'beta renamed on disk'
    Check (Test-Path -LiteralPath ($gamma + '-0.000004M')) 'cjk renamed on disk'
    Check (Test-Path -LiteralPath $dl) 'partial download folder untouched'

    # ---------- idempotent + /parent ----------
    $r = Run(@('/apply', '/y', ($alpha + '-2.3M')))
    $j = $r.Text | ConvertFrom-Json
    Check ($j.renamed -eq 0 -and $j.items[0].status -eq 'unchanged') 'apply twice is idempotent'
    Check ($j.items[0].newName -eq 'alpha-2.3M') 'suffix not doubled'
    $r = Run(@('/list', '/parent', $fx))
    $j = $r.Text | ConvertFrom-Json
    Check ($j.count -eq 4) '/parent expands first-level folders only'

    # ---------- /undo (latest log = the apply above) ----------
    $r = Run(@('/undo'))
    $j = $r.Text | ConvertFrom-Json
    Check ($r.Code -eq 0 -and $j.restored -eq 3 -and $j.failed -eq 0) 'undo summary'
    Check (Test-Path -LiteralPath $beta) 'beta restored'
    Check (Test-Path -LiteralPath $gamma) 'cjk folder restored'
    Check (-not (Test-Path -LiteralPath ($gamma + '-0.000004M'))) 'suffixed name gone after undo'

    # ---------- /strip ----------
    $r = Run(@('/apply', '/y', $alpha))
    $j = $r.Text | ConvertFrom-Json
    Check ($j.renamed -eq 1) 're-apply alpha'
    $r = Run(@('/strip', '/y', ($alpha + '-2.3M')))
    $j = $r.Text | ConvertFrom-Json
    Check ($j.changed -eq 1 -and (Test-Path -LiteralPath $alpha)) '/strip removes the suffix'

    # ---------- usage ----------
    $r = Run(@('/bogus'))
    Check ($r.Code -eq 2 -and ($r.Text | ConvertFrom-Json).error -eq 'usage') 'usage error exit code'
}
finally {
    if (Test-Path -LiteralPath $fx) { Remove-Item -LiteralPath $fx -Recurse -Force }
}

Write-Host ('PASS={0} FAIL={1}' -f $script:pass, $script:fail)
if ($script:fail -gt 0) { exit 1 }
exit 0
