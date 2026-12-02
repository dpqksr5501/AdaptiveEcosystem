# Runs separate Standalone processes so collection, training, and loading cross restarts.
param(
    [string]$EngineRoot = 'C:/Program Files/Epic Games/UE_5.8',
    [switch]$AuthorRegion,
    [ValidateRange(60,1800)][int]$TimeoutSeconds = 300
)

$ErrorActionPreference = 'Stop'
$testRoot = (Resolve-Path (Join-Path $PSScriptRoot '../..')).Path
$editor = Join-Path $EngineRoot 'Engine/Binaries/Win64/UnrealEditor-Cmd.exe'
$project = Join-Path $testRoot 'AdaptiveEcosystem.uproject'
$saved = Join-Path $testRoot 'Saved/DeerTestRegion'
$evidence = Join-Path $saved ('Verification/' + [Guid]::NewGuid().ToString('N'))
$map = '/Game/JWJ/1102_Integration_JWJ'
if (!(Test-Path -LiteralPath $editor)) { throw "Editor not found: $editor" }
New-Item -ItemType Directory -Path $evidence | Out-Null

function Invoke-EditorRun([string]$Name, [string[]]$Options) {
    if (Get-Process UnrealBuildTool,dotnet,UnrealEditor,UnrealEditor-Cmd,LiveCodingConsole,MSBuild,ShaderCompileWorker -ErrorAction SilentlyContinue) {
        throw 'An editor or build is already running.'
    }
    $log = Join-Path $evidence ($Name + '.log')
    $arguments = @($project, $map, '-unattended', '-nop4', '-nosplash', '-noautosave',
        '-NullRHI', '-nosound', '-nosteam', '-FORCELOGFLUSH', "-abslog=$log") + $Options
    $quoted = ($arguments | ForEach-Object { '"' + $_ + '"' }) -join ' '
    Write-Host "Running $Name"
    $process = Start-Process -FilePath $editor -ArgumentList $quoted -WorkingDirectory $testRoot -WindowStyle Hidden -PassThru
    $deadline = [DateTime]::UtcNow.AddSeconds($TimeoutSeconds)
    while (!$process.WaitForExit(1000)) {
        if ([DateTime]::UtcNow -ge $deadline) {
            throw "Timed out: $Name (PID $($process.Id)). Process was left running. Log: $log"
        }
    }
    if ($process.ExitCode -ne 0 -or !(Test-Path -LiteralPath $log)) {
        throw "Editor startup or execution failed: $Name, exit $($process.ExitCode), log $log"
    }
    Get-Content -LiteralPath $log -Raw
}

function Invoke-Observation([string]$Name, [int]$Mode, [string[]]$Options = @()) {
    $log = Invoke-EditorRun $Name (@('-game','-benchmark','-fps=8',
        "-EcoTestRegionMode=$Mode", '-testexit=[EcoTestRegion] Complete n=+[EcoTestRegion] Rejected:') + $Options)
    $run = [regex]::Match($log, '\[EcoTestRegion\] Ready run=([0-9a-f]+).*?deer=1 wolf=1')
    $complete = [regex]::Match($log, '\[EcoTestRegion\] Complete n=(\d+)')
    if (!$run.Success -or !$complete.Success -or $log.Contains('[EcoTestRegion] Rejected:')) {
        throw "Experiment did not complete: $Name. Inspect $evidence."
    }
    $summary = Join-Path $saved ("Traces/" + $run.Groups[1].Value + '_summary.tsv')
    $rows = @(Import-Csv -LiteralPath $summary -Delimiter ([char]9))
    if ($rows.Count -ne [int]$complete.Groups[1].Value) { throw "Incomplete summary: $summary" }
    $rows
}

if ($AuthorRegion) {
    $setup = Join-Path $PSScriptRoot 'setup_jwj_1102_deer_test_region.py'
    $log = Invoke-EditorRun '00-Author' @("-ExecutePythonScript=$setup")
    if (!$log.Contains('DEER_TEST_REGION_READY')) { throw "Map authoring failed. Inspect $evidence." }
}

$baseline = @(Invoke-Observation '01-R7e' 1)
$repeat = @(Invoke-Observation '02-R7e-repeat' 1)
$conditions = @('episode','scenario','seed','start_hp_ratio','start_energy_ratio')
$results = $conditions + @('termination','chase_5s','first_detect_step','first_chase_step',
    'first_drop_step','visible_intake','first_feed_after_drop_step','first_feed_after_drop_recency','watch_ticks','reacquired')
$before = ($baseline | Select-Object $results | ConvertTo-Csv -NoTypeInformation) -join [char]10
$after = ($repeat | Select-Object $results | ConvertTo-Csv -NoTypeInformation) -join [char]10
if ($before -ne $after) { throw "R7e outcomes differ on the same seeds. Inspect $evidence." }

Invoke-Observation '03-Collect-first' 3 @('-EcoTestRegionCandidate=R7e','-EcoTestRegionSamplingSeed=81241') | Out-Null
Invoke-Observation '04-Collect-second' 3 @('-EcoTestRegionCandidate=R7e','-EcoTestRegionSamplingSeed=81242') | Out-Null
$training = Invoke-EditorRun '05-Train' @('-game','-EcoTestRegionMode=0','-seconds=120',
    '-ExecCmds=eco.TestRegion.Train R7e','-testexit=Saved candidate-')
$model = [regex]::Match($training, 'Saved (candidate-[0-9a-f]+), parent=R7e episodes=(\d+) decisions=(\d+)')
if (!$model.Success) { throw "C++ training did not save a candidate. Inspect $evidence." }
$candidateId = $model.Groups[1].Value
$modelPath = Join-Path $saved ("Candidates/$candidateId.bin")
if (!(Test-Path -LiteralPath $modelPath)) { throw "Candidate file missing: $modelPath" }

$control = @(Invoke-Observation '06-Mask-control' 4)
$candidate = @(Invoke-Observation '07-Candidate' 2 @("-EcoTestRegionCandidate=$candidateId"))
$expected = ($baseline | Select-Object $conditions | ConvertTo-Csv -NoTypeInformation) -join [char]10
$report = foreach ($group in @(@{Mode='R7e'; Rows=$baseline},
    @{Mode='MaskControl'; Rows=$control}, @{Mode=$candidateId; Rows=$candidate})) {
    $rows = $group.Rows
    $actual = ($rows | Select-Object $conditions | ConvertTo-Csv -NoTypeInformation) -join [char]10
    if ($actual -ne $expected) { throw "Evaluation configurations differ. Inspect $evidence." }
    [pscustomobject]@{
        Policy = $group.Mode
        Encounters = $rows.Count
        Captured = @($rows | Where-Object { $_.termination -eq 'captured' }).Count
        Starved = @($rows | Where-Object { $_.termination -eq 'starved' }).Count
        NaturalDrops = @($rows | Where-Object { [int]$_.first_drop_step -ge 0 }).Count
        Reacquired = @($rows | Where-Object { [int]$_.reacquired -ne 0 }).Count
        Vigilance = @($rows | Where-Object { [int]$_.watch_ticks -gt 0 }).Count
        LowRiskFeeding = @($rows | Where-Object { [int]$_.low_recency_feed_resumed_step -ge 0 }).Count
    }
}
$report | Export-Csv -LiteralPath (Join-Path $evidence 'Comparison.csv') -NoTypeInformation
$report | Format-Table
Write-Output "DEER_TEST_REGION_VERIFIED $candidateId $evidence"
