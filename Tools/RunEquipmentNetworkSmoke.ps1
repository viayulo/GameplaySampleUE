param(
    [Parameter(Mandatory)] [string] $EngineRoot,
    [switch] $Generic,
    [ValidateRange(15, 600)] [int] $TimeoutSeconds = 120
)

$ErrorActionPreference = 'Stop'
$root = (Resolve-Path -LiteralPath (Join-Path $PSScriptRoot '..')).Path
$project = Join-Path $root 'GameplaySample.uproject'
$editor = Join-Path $EngineRoot 'Engine/Binaries/Win64/UnrealEditor-Cmd.exe'
$model = if ($Generic) { 'Generic' } else { 'Iris' }
$logDir = Join-Path ([IO.Path]::GetTempPath()) ("EquipmentNetSmoke-" + [guid]::NewGuid())
$null = New-Item -ItemType Directory -Path $logDir
Write-Output "EquipmentNetSmoke $model logs in $logDir"

function Start-EquipmentPeer([string] $Name, [string] $Launch) {
    $log = Join-Path $logDir "$Name.log"
    $arguments = @(
        "`"$project`"", $Launch, '-MULTIHOME=127.0.0.1', '-EquipmentNetSmoke',
        '-ExecCmds="Module Load GameplaySampleNet"', "-abslog=`"$log`"", '-forcelogflush',
        # The editor MCP listener would bind the same HTTP port on both peers.
        '-ini:EditorPerProjectUserSettings:[/Script/ModelContextProtocol.ModelContextProtocolSettings]:bAutoStartServer=False',
        '-NoSaveConfig', '-unattended', '-nopause', '-nop4', '-nosplash',
        '-NullRHI', '-NoSound', '-NoLiveCoding'
    )
    if ($Generic) { $arguments += '-UseIrisReplication=0' }
    else {
        $arguments += @(
            '-EnablePlugins=Iris', '-UseIrisReplication=1',
            '-ini:Engine:[SystemSettings]:net.SubObjects.DefaultUseSubObjectReplicationList=1,[SystemSettings]:net.IsPushModelEnabled=1'
        )
    }
    Start-Process -FilePath $editor -WorkingDirectory $root -ArgumentList $arguments -WindowStyle Hidden -PassThru
}

$server = $null
$client = $null
$timer = [Diagnostics.Stopwatch]::StartNew()
try {
    $server = Start-EquipmentPeer 'Server' '/Engine/Maps/Entry?game=/Script/Engine.GameModeBase -server -port=0'
    while ($true) {
        if ($server.HasExited) { throw "Server exited before listening ($($server.ExitCode))" }
        if ($timer.Elapsed.TotalSeconds -gt $TimeoutSeconds) { throw 'Timed out waiting for server readiness' }
        Start-Sleep -Milliseconds 250
        $log = Get-Content -LiteralPath (Join-Path $logDir 'Server.log') -Raw -ErrorAction SilentlyContinue
        if ($log -match "EquipmentNetSmoke SERVER READY $model" -and $log -match 'IpNetDriver listening on port (\d+)') {
            $port = [int] $Matches[1]
            break
        }
    }
    Write-Output "Connecting client to 127.0.0.1:$port"
    $client = Start-EquipmentPeer 'Client' "127.0.0.1:$port -game"
    while (!$client.HasExited -or !$server.HasExited) {
        if ($timer.Elapsed.TotalSeconds -gt $TimeoutSeconds) { throw 'Timed out waiting for shot and stow reconciliation' }
        foreach ($process in @($server, $client)) {
            if ($process.HasExited -and $process.ExitCode -ne 0) { throw "Peer $($process.Id) exited with $($process.ExitCode)" }
        }
        Start-Sleep -Milliseconds 250
    }
    if ($server.ExitCode -ne 0 -or $client.ExitCode -ne 0) { throw 'Unsuccessful peer exit' }
    foreach ($peer in @('Server', 'Client')) {
        $log = Get-Content -LiteralPath (Join-Path $logDir "$peer.log") -Raw
        if ($log -notmatch "EquipmentNetSmoke $peer READY $model" -or $log -notmatch "EquipmentNetSmoke $peer PASS" -or
            $log -match 'Error:|Ensure condition failed|Fatal error:|Assertion failed:') {
            throw "$peer failed. Check $logDir\$peer.log"
        }
        Write-Output "$peer passed with $model"
    }
}
finally {
    foreach ($process in @($client, $server)) {
        if ($process -and !$process.HasExited) { Stop-Process -InputObject $process }
    }
}
