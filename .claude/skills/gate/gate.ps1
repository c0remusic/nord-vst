# Full gate for one commit: both build trees, every test, one verdict line.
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
Step 'configure plugin' { cmake -S . -B build -G 'Visual Studio 18 2026' -DNORDVST_BUILD_PLUGIN=ON "-DFETCHCONTENT_SOURCE_DIR_JUCE=$Juce" }
Step 'build plugin' { cmake --build build --config Release --parallel }
'=== TESTS' | Out-File $log -Append
# The plugin tree holds every test of the tests-only tree, built with the same settings, so they run
# once, here; the tests-only build proves the engines still build without JUCE. One job a core of the
# 3700X; a test whose verdict is on time is RUN_SERIAL in CMakeLists.txt. --no-tests=error: a tree
# that selects nothing exits 0 otherwise ("No tests were found!!!").
Step 'ctest' { ctest --test-dir build -C Release -j 8 --output-on-failure --no-tests=error }
# A tree that lost stage_import would be green without it.
if (-not (ctest --test-dir build -C Release -N -L slow | Select-String 'stage_import')) { $red += 'stage_import missing' }

$verdict = if ($red.Count -eq 0) { "GATE GREEN $sha" } else { "GATE RED $sha $($red -join ', ')" }
$verdict | Out-File $log -Append
Write-Output $verdict
Write-Output "log: $log"
if ($red.Count -ne 0) { exit 1 }
