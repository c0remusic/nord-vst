# Full gate for one commit: both build trees, both ctest runs, one verdict line.
#
#   pwsh -NoProfile -File .claude/skills/gate/gate.ps1 -Commit <sha-or-ref>
#
# Runs in a dedicated worktree so the main checkout stays free. The worktree's
# build trees are reused between runs (a cold build takes ~15 min; CMake caches
# absolute paths, so the worktree is never moved). The log's last line is the
# verdict, and the master guard hook (.claude/hooks/git_guard.py) reads it:
#
#   GATE GREEN <full-sha>
#   GATE RED <full-sha> <reason>

param(
    [Parameter(Mandatory = $true)][string]$Commit,
    [string]$Worktree = 'C:\dev\misc\nord-vst\.claude\worktrees\gate25',
    [string]$Juce = 'C:/dev/misc/juce-9.0.6'
)
$ErrorActionPreference = 'Continue'
$repo = 'C:\dev\misc\nord-vst'
$sha = "$(git -C $repo rev-parse --verify "$Commit^{commit}")".Trim()
if (-not $sha) { Write-Error "unknown commit $Commit"; exit 2 }

$logDir = Join-Path $env:TEMP 'nordvst-gate'
New-Item -ItemType Directory -Force $logDir | Out-Null
$log = Join-Path $logDir "$sha.log"

if (-not (Test-Path $Worktree)) { git -C $repo worktree add --detach $Worktree $sha | Out-Null }
Set-Location $Worktree
git checkout -q -- .
git checkout -q --detach $sha
if ((git rev-parse HEAD).Trim() -ne $sha) { Write-Error "worktree did not move to $sha"; exit 2 }

# content/ is not versioned: link the main checkout's folders in.
foreach ($d in Get-ChildItem (Join-Path $repo 'content') -Directory) {
    $p = Join-Path "$Worktree\content" $d.Name
    if (-not (Test-Path $p)) { New-Item -ItemType Junction -Path $p -Target $d.FullName | Out-Null }
}

"HEAD $sha tree $(git rev-parse 'HEAD^{tree}')" | Out-File $log
$red = @()
function Step([string]$name, [scriptblock]$body) {
    & $body *>> $log
    if ($LASTEXITCODE -ne 0) { $script:red += $name }
}

Step 'configure tests' { cmake -S . -B build-tests -G 'Visual Studio 18 2026' -DNORDVST_BUILD_PLUGIN=OFF }
Step 'build tests' { cmake --build build-tests --config Release --parallel }
'=== TESTS TREE' | Out-File $log -Append
Step 'ctest tests' { ctest --test-dir build-tests -C Release --output-on-failure --no-tests=error }
Step 'configure plugin' { cmake -S . -B build -G 'Visual Studio 18 2026' -DNORDVST_BUILD_PLUGIN=ON "-DFETCHCONTENT_SOURCE_DIR_JUCE=$Juce" }
Step 'build plugin' { cmake --build build --config Release --parallel }
'=== PLUGIN TREE' | Out-File $log -Append
Step 'ctest plugin' { ctest --test-dir build -C Release -LE slow --output-on-failure --no-tests=error }

# Tests labelled `slow` (stage_import, ~28 min) run last, and only on a green
# fast tier: a red one already decides the verdict. The FAST line lands in the
# log as soon as it is known. Every ctest step passes --no-tests=error: a filter
# or a tree that selects nothing exits 0 otherwise ("No tests were found!!!"),
# which counted a slow step on a branch without stage_import as green.
$fast = if ($red.Count -eq 0) { "FAST GREEN $sha" } else { "FAST RED $sha $($red -join ', ')" }
$fast | Out-File $log -Append
Write-Output $fast
if ($red.Count -eq 0) {
    '=== SLOW' | Out-File $log -Append
    Step 'ctest slow' { ctest --test-dir build -C Release -L slow --output-on-failure --no-tests=error }
}

$verdict = if ($red.Count -eq 0) { "GATE GREEN $sha" } else { "GATE RED $sha $($red -join ', ')" }
$verdict | Out-File $log -Append
Write-Output $verdict
Write-Output "log: $log"
if ($red.Count -ne 0) { exit 1 }
