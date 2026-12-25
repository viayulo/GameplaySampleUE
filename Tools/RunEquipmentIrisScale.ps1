# Win64 Development Editor, one dedicated server and a separate observing game process.
# The editor-only module is loaded explicitly in both peers. No map or config is saved.
param(
    [Parameter(Mandatory)] [string] $EngineRoot,
    [int[]] $PawnCounts = @(32, 64),
    [ValidateRange(60, 600)] [int] $TimeoutSeconds = 180,
    [switch] $BarePawns,
    [ValidateRange(1,100)] [int] $Repetitions = 1,
    [switch] $FailOnBudget
)

$ErrorActionPreference = 'Stop'
if (!$PawnCounts.Count -or @($PawnCounts | Where-Object { $_ -notin @(32, 64) }).Count) {
    throw 'Use 32, 64 or both pawn counts.'
}
$root = (Resolve-Path -LiteralPath (Join-Path $PSScriptRoot '..')).Path
$project = Join-Path $root 'GameplaySample.uproject'
$editor = Join-Path $EngineRoot 'Engine/Binaries/Win64/UnrealEditor-Cmd.exe'
$logs = Join-Path ([IO.Path]::GetTempPath()) ("EquipmentIrisScale-" + [guid]::NewGuid())
$null = New-Item -ItemType Directory -Path $logs
Write-Host "Equipment Iris scale logs in $logs"

function Start-IrisScalePeer([string] $Role, [int] $Count, [string] $Launch) {
    $commands = 'Module Load GameplaySampleNet,t.MaxFPS 30'
    if ($Role -eq 'Server') { $commands += ',Equipment.IrisScale' }
    $log = Join-Path $logs "$iteration-$Count-$Role.log"
    $arguments = @(
        "`"$project`"", $Launch, '-MULTIHOME=127.0.0.1', "-EquipmentIrisScalePawns=$Count", "-EquipmentIrisScaleBare=$([int]$BarePawns.IsPresent)",
        "-ExecCmds=`"$commands`"", "-abslog=`"$log`"", '-forcelogflush',
        '-ini:EditorPerProjectUserSettings:[/Script/ModelContextProtocol.ModelContextProtocolSettings]:bAutoStartServer=False',
        '-NoSaveConfig', '-unattended', '-nopause', '-nop4', '-nosplash', '-NoLiveCoding',
        '-NullRHI', '-NoSound', '-LLM', '-EnablePlugins=Iris', '-UseIrisReplication=1',
        '-ini:Engine:[SystemSettings]:net.SubObjects.DefaultUseSubObjectReplicationList=1,[SystemSettings]:net.IsPushModelEnabled=1'
    )
    Start-Process -FilePath $editor -WorkingDirectory $root -WindowStyle Hidden -ArgumentList $arguments -PassThru
}

function Invoke-IrisScaleRun([int] $Count) {
    $server = $null
    $client = $null
    $timer = [Diagnostics.Stopwatch]::StartNew()
    $serverLog = Join-Path $logs "$iteration-$Count-Server.log"
    try {
        $server = Start-IrisScalePeer 'Server' $Count '/Engine/Maps/Entry?game=/Script/Engine.GameModeBase -server -port=0'
        while ($true) {
            if ($server.HasExited) { throw "Server exited before listening. Check $serverLog" }
            if ($timer.Elapsed.TotalSeconds -gt $TimeoutSeconds) { throw "Server readiness timeout. Check $serverLog" }
            Start-Sleep -Milliseconds 250
            $content = Get-Content -LiteralPath $serverLog -Raw -ErrorAction SilentlyContinue
            if ($content -match "EquipmentIrisScale SERVER ARMED pawns=$Count" -and
                $content -match 'IpNetDriver listening on port (\d+)') {
                $port = [int] $Matches[1]
                break
            }
        }
        Write-Host "Connecting observer for $Count pawns on port $port"
        $client = Start-IrisScalePeer 'Client' $Count "127.0.0.1:$port -game"
        while (!$server.HasExited -or !$client.HasExited) {
            if ($timer.Elapsed.TotalSeconds -gt $TimeoutSeconds) { throw "Timed out at $Count pawns. Check $logs" }
            foreach ($process in @($server, $client)) {
                if ($process.HasExited -and $process.ExitCode -ne 0) {
                    throw "Peer $($process.Id) exited with $($process.ExitCode). Check $logs"
                }
            }
            Start-Sleep -Milliseconds 250
        }
        if ($server.ExitCode -ne 0 -or $client.ExitCode -ne 0) { throw "Peer failure. Check $logs" }
        foreach ($role in @('Server', 'Client')) {
            $path = Join-Path $logs "$iteration-$Count-$role.log"
            $content = Get-Content -LiteralPath $path -Raw
            if ($content -notmatch "EquipmentIrisScale $role READY pawns=$Count lagMs=80" -or
                $content -notmatch "EquipmentIrisScale $role PASS" -or
                $content -match 'Error:|Ensure condition failed|Fatal error:|Assertion failed:') {
                throw "$role did not complete cleanly. Check $path"
            }
        }
    }
    finally {
        foreach ($process in @($client, $server)) {
            if ($process -and !$process.HasExited) { Stop-Process -InputObject $process }
        }
    }
    Read-IrisScaleResults $Count $serverLog
}

function Read-IrisScaleFields([string[]] $Lines, [string] $Record, [string[]] $Required) {
    $rows = @($Lines | Where-Object { $_.Contains("EquipmentIrisScale $Record ") })
    if ($rows.Count -ne 1) { throw "Expected exactly one $Record record in the server log." }
    $fields = [ordered]@{}
    foreach ($pair in [regex]::Matches($rows[0], '([A-Za-z0-9]+)=([0-9,]+)')) {
        $fields[$pair.Groups[1].Value] = [int64] $pair.Groups[2].Value.Replace(',', '')
    }
    foreach ($key in $Required) {
        if (!$fields.Contains($key)) { throw "Missing $key in $Record." }
    }
    [pscustomobject] $fields
}

function Read-IrisScaleResults([int] $Count, [string] $ServerLog) {
    $lines = Get-Content -LiteralPath $ServerLog
    $windows = [ordered]@{}
    foreach ($window in @('Entry', 'Idle', 'Active')) {
        $row = Read-IrisScaleFields $lines "METRIC window=$window" @(
            'pawns', 'relevant', 'rate', 'frames', 'elapsedMs', 'bytes', 'packets', 'tracked',
            'saturated', 'meanNs', 'p95Ns', 'peakNs', 'stateBytes'
        )
        if ($row.pawns -ne $Count -or $row.relevant -ne $Count / 2 -or $row.tracked -le 0 -or
            $row.frames -le 0 -or $row.stateBytes -le 0 -or $row.meanNs -le 0 -or $row.elapsedMs -le 0) {
            throw "Invalid $window sample. Check $ServerLog"
        }
        $windows[$window] = $row
    }
    $memory = Read-IrisScaleFields $lines 'MEMORY' @('baselineBytes', 'peakDeltaBytes', 'shots', 'swaps', 'replacements')
    $swaps = if ($BarePawns) { 0 } else { $Count / 2 * 9 }
    if ($windows.Idle.frames -ne 180 -or $windows.Active.frames -ne 270 -or
        $memory.shots -ne $swaps * 5 -or $memory.swaps -ne $swaps -or
        $memory.replacements -ne $memory.swaps -or $memory.peakDeltaBytes -lt $windows.Idle.stateBytes) {
        throw "Incorrect workload or incomplete IrisState measurement. Check $ServerLog"
    }

    # Gate aggregate live-state growth, the full entry window and the arithmetic mean per flush.
    # Keep P95 and maximum flush times in the JSON so spikes remain visible.
    $exceeded = @()
    if ($memory.peakDeltaBytes -gt 65536 * $Count) { $exceeded += 'IrisState > 64 KiB/pawn' }
    if ($windows.Entry.bytes -gt 16384 * $windows.Entry.relevant) { $exceeded += 'Entry > 16 KiB/relevant pawn' }
    if ($windows.Entry.saturated -gt 0) { $exceeded += 'Entry saturated' }
    if ($windows.Idle.meanNs -gt 300000) { $exceeded += 'Idle mean > 0.3 ms' }
    if ($windows.Active.meanNs -gt 1500000) { $exceeded += 'Active mean > 1.5 ms' }
    [pscustomobject]@{
        Repetition = $iteration
        BarePawns = $BarePawns.IsPresent
        Pawns = $Count
        Relevant = $windows.Entry.relevant
        PeakIrisStateKiBPerPawn = [Math]::Round($memory.peakDeltaBytes / 1024 / $Count, 3)
        EntryKiBPerPawn = [Math]::Round($windows.Entry.bytes / 1024 / $windows.Entry.relevant, 3)
        EntrySaturatedFrames = $windows.Entry.saturated
        IdleMeanMs = $windows.Idle.meanNs / 1e6
        ActiveMeanMs = $windows.Active.meanNs / 1e6
        Exceeded = $exceeded
        Windows = $windows
        Memory = $memory
    }
}

$runs = @(foreach ($iteration in 1..$Repetitions) {
    foreach ($count in ($PawnCounts | Select-Object -Unique)) { Invoke-IrisScaleRun $count }
})
$result = [ordered]@{
    TimestampUtc = [DateTime]::UtcNow.ToString('o')
    Build = (Get-Item -LiteralPath $editor).VersionInfo.ProductVersion
    Host = [Environment]::OSVersion.VersionString
    Processor = $env:PROCESSOR_IDENTIFIER
    LogicalProcessors = [Environment]::ProcessorCount
    DelayMsEachDirection = 80
    TargetFps = 30
    Runs = $runs
}
$path = Join-Path $logs 'Results.json'
$result | ConvertTo-Json -Depth 8 | Set-Content -LiteralPath $path -Encoding UTF8
Write-Host "Full window metrics and gate results in $path"
$runs | Select-Object Pawns, Relevant, PeakIrisStateKiBPerPawn, EntryKiBPerPawn, EntrySaturatedFrames, IdleMeanMs, ActiveMeanMs, Exceeded
if ($FailOnBudget -and ($runs | Where-Object { $_.Exceeded.Count })) {
    throw "Benchmark completed with a budget breach. Review $path"
}
