# Run selected private Lua sources on the real native host, with an isolated opt-in copy.
param([Parameter(Mandatory = $true)][string]$Data, [string]$Exe = 'build/native-lua/mw3ds-native.exe',
      [string]$Lua = '', [string]$Start = 'Seyda Neen', [ValidateRange(10, 3600)][int]$Wait = 120)
$ErrorActionPreference = 'Stop'
$root = Split-Path (Split-Path $PSScriptRoot -Parent) -Parent
function FullPath([string]$path) {
    if ([IO.Path]::IsPathRooted($path)) { return [IO.Path]::GetFullPath($path) }
    return [IO.Path]::GetFullPath((Join-Path $root $path))
}
$dataPath = FullPath $Data
$exePath = FullPath $Exe
$luaPath = if ($Lua) { FullPath $Lua } else { Join-Path $dataPath 'lua' }
$orderPath = Join-Path $luaPath 'load-order.json'
if ($Lua -and -not (Test-Path -LiteralPath $orderPath)) { $orderPath = Join-Path $luaPath 'fixture.json' }
if (-not (Test-Path -LiteralPath $orderPath -PathType Leaf)) { throw 'The data pack needs lua/load-order.json.' }
if (-not (Test-Path -LiteralPath $exePath -PathType Leaf)) { throw 'Build the native executable with MW3DS_NATIVE_LUA_DIR first.' }
$order = Get-Content -LiteralPath $orderPath -Raw | ConvertFrom-Json
$entries = @($order.lua_order | ForEach-Object { $_.scripts })
$expected = $entries.Count
$startup = @($entries | Where-Object { $_.flags -in @('GLOBAL', 'PLAYER') })
if ($expected -eq 0) { throw 'The selected profile has no script entries.' }
$run = Join-Path $root ('build/lua-profile-checks/' + (Get-Date -Format 'yyyyMMdd-HHmmss') + '-' + [guid]::NewGuid().ToString('N').Substring(0, 6))
$copy = Join-Path $run 'data'
$sd = Join-Path $run 'sd'
$app = Join-Path $sd '3ds/mw3ds'
New-Item -ItemType Directory -Path $copy, $app -Force | Out-Null
foreach ($item in Get-ChildItem -LiteralPath $dataPath -Force) {
    $destination = Join-Path $copy $item.Name
    if ($item.Name -eq 'lua') { continue }
    elseif ($item.PSIsContainer) { New-Item -ItemType Junction -Path $destination -Target $item.FullName | Out-Null }
    else { Copy-Item -LiteralPath $item.FullName -Destination $destination }
}
Copy-Item -LiteralPath $luaPath -Destination (Join-Path $copy 'lua') -Recurse
# Synthetic source fixtures use a distinct filename; the runtime manifest is private.
Copy-Item -LiteralPath $orderPath -Destination (Join-Path $copy 'lua/load-order.json') -Force
# Only this run's copied Lua folder is armed; active emulator packs are unchanged.
Set-Content -LiteralPath (Join-Path $copy 'lua/enabled.txt') -Value 'on' -Encoding ascii
Set-Content -LiteralPath (Join-Path $app 'start.txt') -Value $Start -Encoding ascii
$cell = $Start -replace ' ', '_'
Set-Content -LiteralPath (Join-Path $app 'autoinput.txt') -Encoding ascii -Value @(
    '0.3 0 0 0 0 SEED:11', '2 0 0 0', "0.1 0 0 0 0 EXPECT:cell:$cell"
)
$previous = @{}
foreach ($name in @('NATIVE_SD', 'MW3DS_DATA', 'NATIVE_DRAW', 'NATIVE_AUDIO')) {
    $previous[$name] = [Environment]::GetEnvironmentVariable($name)
}
try {
    $env:NATIVE_SD = $sd
    $env:MW3DS_DATA = $copy
    $env:NATIVE_DRAW = '0'
    [Environment]::SetEnvironmentVariable('NATIVE_AUDIO', $null)
    $process = Start-Process -FilePath $exePath -WorkingDirectory $root -PassThru -WindowStyle Hidden
    if (-not $process.WaitForExit($Wait * 1000)) { $process.Kill(); throw "Lua profile startup timed out; see $run" }
    $process.Refresh()
    $lines = Get-Content -LiteralPath (Join-Path $app 'log.txt')
    $ready = [bool]($lines | Where-Object { $_ -match 'Lua VM: ready' })
    $counts = $lines | Select-String 'Lua: (\d+)/(\d+) scripts loaded' | Select-Object -Last 1
    $loaded = if ($counts) { [int]$counts.Matches[0].Groups[1].Value } else { 0 }
    $attempted = if ($counts) { [int]$counts.Matches[0].Groups[2].Value } else { 0 }
    $diagnostics = @($lines | Where-Object {
        $_ -match 'Lua scripts/.+?:|Lua: .*scope unsupported|Lua: (unsafe|missing|out of memory|invalid|enabled but)'
    })
    $loadedPaths = @($lines | Select-String 'Lua: loaded (.+) \(\d+ KB\)' | ForEach-Object { $_.Matches[0].Groups[1].Value })
    $missing = @($startup | Where-Object { $_.path -notin $loadedPaths })
    $rejectedScopes = @($lines | Where-Object { $_ -match 'Lua: .*scope unsupported' })
    $failedPaths = @($diagnostics | Select-String 'Lua (scripts/.+?\.lua)(?: onInit)?:' |
        ForEach-Object { $_.Matches[0].Groups[1].Value } | Where-Object { $_ -notin $loadedPaths } | Sort-Object -Unique)
    $runtimeErrors = @($lines | Where-Object { $_ -match 'Lua [^:]+ (onUpdate|timer):' })
    $other = @($lines | Where-Object { $_ -match 'expect: FAIL|monitor:|drive: FAIL|world: failed to load|save: .*FAILED' })
    $finished = [bool]($lines | Where-Object { $_ -match 'autoinput: end' })
    $expectations = @($lines | Where-Object { $_ -match 'expect: PASS' }).Count
    $passed = $process.ExitCode -eq 0 -and $ready -and $finished -and $expectations -eq 1 -and
        $attempted -eq $expected -and $loaded -ge $startup.Count -and $missing.Count -eq 0 -and
        $rejectedScopes.Count -eq 0 -and $failedPaths.Count -eq 0 -and $runtimeErrors.Count -eq 0 -and $other.Count -eq 0
    $result = [ordered]@{ passed = $passed; vmReady = $ready; expected = $expected; attempted = $attempted;
        loaded = $loaded; requiredStartup = $startup.Count; missingStartup = $missing.Count;
        rejectedScopes = $rejectedScopes.Count; failedScripts = $failedPaths.Count; runtimeErrors = $runtimeErrors.Count;
        otherErrors = $other.Count; finished = $finished;
        exitCode = $process.ExitCode; luaSource = $luaPath;
        loadOrderSha256 = (Get-FileHash -LiteralPath $orderPath -Algorithm SHA256).Hash }
    $result | ConvertTo-Json | Set-Content -LiteralPath (Join-Path $run 'result.json') -Encoding utf8
    $diagnostics | Set-Content -LiteralPath (Join-Path $run 'lua-diagnostics.txt') -Encoding utf8
    $result | ConvertTo-Json -Compress
    "Lua profile result: $run"
    if (-not $passed) { throw "Lua profile check failed: $($missing.Count) missing startup scripts; $($rejectedScopes.Count) unsupported scopes; $($failedPaths.Count) failed scripts; $($runtimeErrors.Count) runtime errors." }
} finally {
    foreach ($name in $previous.Keys) { [Environment]::SetEnvironmentVariable($name, $previous[$name]) }
}
