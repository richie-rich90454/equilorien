# Measures CLI process startup time and approximate peak working set on Windows.
# Run from the repository root:
#   pwsh -NoProfile -File benchmarks/measure-cli.ps1 -Runs 20
# The CLI is a headless proxy for application launch: the Qt desktop front end
# is not built by this benchmark configuration.
param(
    [string]$Cli = "$PSScriptRoot\..\build\work-perf\bin\equilorien-cli.exe",
    [int]$Runs = 20
)

$Cli = (Resolve-Path $Cli).Path
$mingw = Join-Path $PSScriptRoot '..\.deps\Qt\Tools\mingw1310_64\bin'
$env:PATH = "$mingw;$env:PATH"

function Measure-Startup([string[]]$CliArgs) {
    $sw = [System.Diagnostics.Stopwatch]::StartNew()
    & $Cli @CliArgs | Out-Null
    $sw.Stop()
    $sw.Elapsed.TotalMilliseconds
}

# First invocation in a fresh shell. Windows' file cache is not flushed, so
# this is only an approximation of a cold launch, not a true cold start.
$firstMs = Measure-Startup @('--help')

$warm = for ($i = 0; $i -lt $Runs; $i++) { Measure-Startup @('--help') }
$sorted = $warm | Sort-Object
$median = if ($Runs % 2) { $sorted[[int](($Runs - 1) / 2)] } else { ($sorted[$Runs / 2 - 1] + $sorted[$Runs / 2]) / 2 }

# Approximate peak working set: sample the child while it runs a real workload.
$p = Start-Process -FilePath $Cli -ArgumentList 'benchmark', 'synthetic-large' -NoNewWindow -PassThru `
    -RedirectStandardOutput (Join-Path $env:TEMP 'equilorien-measure-cli.log')
$peak = 0L
$low = [long]::MaxValue
while (-not $p.HasExited) {
    $p.Refresh()
    $ws = $p.WorkingSet64
    if ($ws -gt $peak) { $peak = $ws }
    if ($ws -lt $low) { $low = $ws }
    Start-Sleep -Milliseconds 1
}

"cli=$Cli"
"runs=$Runs command='--help'"
("first_run_ms={0:N2} (approximate cold: OS file cache not flushed)" -f $firstMs)
("warm_min_ms={0:N2} warm_median_ms={1:N2} warm_max_ms={2:N2}" -f $sorted[0], $median, $sorted[-1])
("working_set_benchmark_synthetic_large_MB min={0:N2} peak_sampled={1:N2}" -f ($low / 1MB), ($peak / 1MB))
