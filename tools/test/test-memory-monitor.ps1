# Exercise the real native engine with constant and increasing unaccounted linear
# allocations. Requires a converted world containing both named interiors.
param([Parameter(Mandatory = $true)][string]$Data, [string]$Exe = '', [string]$Output = '',
      [ValidateRange(10, 3600)][int]$Wait = 120)
$ErrorActionPreference = 'Stop'
$root = Split-Path (Split-Path $PSScriptRoot -Parent) -Parent
function LocalPath([string]$path) {
    if ([IO.Path]::IsPathRooted($path)) { return [IO.Path]::GetFullPath($path) }
    return [IO.Path]::GetFullPath((Join-Path $root $path))
}
$dataPath = LocalPath $Data
$exePath = if ($Exe) { LocalPath $Exe } else { Join-Path $root 'build/native/mw3ds-native.exe' }
if (-not (Test-Path -LiteralPath $dataPath -PathType Container)) { throw "Data folder missing: $dataPath" }
if (-not (Test-Path -LiteralPath $exePath -PathType Leaf)) { throw "Native program missing: $exePath" }
$outputRoot = if ($Output) { LocalPath $Output } else { Join-Path $root 'build/memory-monitor-controls' }
$runName = (Get-Date -Format 'yyyyMMdd-HHmmss') + '-' + [guid]::NewGuid().ToString('N').Substring(0, 6)
$run = Join-Path $outputRoot $runName
New-Item -ItemType Directory -Path $run -Force | Out-Null
$previous = @{}
foreach ($name in @('NATIVE_SD', 'MW3DS_DATA', 'NATIVE_DRAW', 'NATIVE_AUDIO')) {
    $previous[$name] = [Environment]::GetEnvironmentVariable($name)
}
$results = [Collections.Generic.List[object]]::new()
try {
    foreach ($kind in @('steady', 'loss')) {
        $sd = Join-Path $run $kind
        $app = Join-Path $sd '3ds/mw3ds'
        New-Item -ItemType Directory -Path $app -Force | Out-Null
        $inputs = [Collections.Generic.List[string]]::new()
        $inputs.Add('0.3 0 0 0 0 GOD:2')
        $inputs.Add('0.3 0 0 0 0 SEED:11')
        for ($i = 1; $i -le 10; $i++) {
            $kb = if ($kind -eq 'loss') { $i * 512 } else { 5120 }
            $inputs.Add("0.3 0 0 0 0 MEMHOLD:$kb")
            $inputs.Add('0.3 0 0 0 0 GOTO:Caldera,_Guild_of_Mages')
            $inputs.Add('2 0 0 0')
            $inputs.Add('0.1 0 0 0 0 EXPECT:cell:Caldera,_Guild_of_Mages')
            $inputs.Add("0.3 0 0 0 0 GOTO:Balmora,_Caius_Cosades'_House")
            $inputs.Add('2 0 0 0')
            $inputs.Add("0.1 0 0 0 0 EXPECT:cell:Balmora,_Caius_Cosades'_House")
        }
        $inputs.Add('0.3 0 0 0 0 MEMHOLD:0')
        Set-Content -LiteralPath (Join-Path $app 'autoinput.txt') -Value $inputs -Encoding ascii
        Set-Content -LiteralPath (Join-Path $app 'start.txt') -Value "Balmora, Caius Cosades' House" -Encoding ascii
        $env:NATIVE_SD = $sd
        $env:MW3DS_DATA = $dataPath
        $env:NATIVE_DRAW = '0'
        [Environment]::SetEnvironmentVariable('NATIVE_AUDIO', $null)
        $proc = Start-Process -FilePath $exePath -WorkingDirectory $root -PassThru -WindowStyle Hidden
        $deadline = (Get-Date).AddSeconds($Wait)
        while (-not $proc.HasExited -and (Get-Date) -lt $deadline) { $null = $proc.WaitForExit(1000) }
        if (-not $proc.HasExited) { $proc.Kill(); throw "$kind control timed out" }
        $proc.Refresh()
        $lines = Get-Content -LiteralPath (Join-Path $app 'log.txt')
        $memory = @($lines | Where-Object { $_ -match 'monitor: linear memory beyond retained resources falls' })
        $other = @($lines | Where-Object {
            ($_ -match 'monitor: ' -and $_ -notmatch 'monitor: linear memory beyond retained resources falls') -or
            $_ -match 'expect: FAIL|drive: FAIL|world: failed to load|script error|zfile: .*inflate failed|save: .*FAILED'
        })
        $pass = @($lines | Where-Object { $_ -match 'expect: PASS' }).Count
        $ended = [bool]($lines | Where-Object { $_ -match 'autoinput: end' })
        $expectedWarnings = if ($kind -eq 'loss') { 2 } else { 0 }
        $good = $proc.ExitCode -eq 0 -and $ended -and $pass -eq 20 -and $other.Count -eq 0 -and $memory.Count -eq $expectedWarnings
        $result = [ordered]@{ kind = $kind; passed = $good; finished = $ended; expectations = $pass;
            memoryWarnings = $memory.Count; otherErrors = $other.Count; exitCode = $proc.ExitCode }
        $results.Add($result)
        $result | ConvertTo-Json | Set-Content -LiteralPath (Join-Path $run "$kind-result.json")
        $result | ConvertTo-Json -Compress
        $memory
        $other | Select-Object -First 5
        if (-not $good) { throw "$kind control failed; see $run" }
    }
    [ordered]@{ passed = $true; controls = @($results.ToArray()) } | ConvertTo-Json -Depth 5 |
        Set-Content -LiteralPath (Join-Path $run 'result.json')
    "Memory monitor controls passed: $run"
} finally {
    foreach ($name in $previous.Keys) { [Environment]::SetEnvironmentVariable($name, $previous[$name]) }
}
