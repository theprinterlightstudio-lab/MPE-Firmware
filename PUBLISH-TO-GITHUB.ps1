# ARBI MPE 1: put this folder on GitHub (source, web suite in site/, the firmware package, the local tester).
#
#   1. On github.com: New repository, name e.g. arbi-mpe-1, NO readme / licence / .gitignore (empty).
#   2. In PowerShell, in this folder:
#        powershell -ExecutionPolicy Bypass -File .\PUBLISH-TO-GITHUB.ps1 -User YOUR_GITHUB_NAME -Repo arbi-mpe-1
#   3. Public repo: Settings > Pages > Source: GitHub Actions. The site appears at https://YOUR_GITHUB_NAME.github.io/arbi-mpe-1/
#
# What it does: makes firmware/engines ordinary files (it was a submodule link to monch1962/felucca-engines that this
# folder never checked out: the files here are the ones the firmware is built with), refreshes site/ (web/make_suite.py
# in WSL), commits everything that is not ignored (see .gitignore: build/, ref/, .arbi_tmp/ and the Equator2 name maps
# stay on this PC) on a branch "main", and pushes it. Your other branches stay as they are. Run it again to push updates.
param(
  [Parameter(Mandatory = $true)][string]$User,
  [string]$Repo = "arbi-mpe-1",
  [string]$Message = "ARBI MPE 1: firmware, web suite (installer, editor, sound designer, sequencer), virtual FM-1, local tester"
)
$ErrorActionPreference = "Stop"
Set-Location -LiteralPath $PSScriptRoot
function Run([string]$what) { Write-Host "> $what" -ForegroundColor DarkGray; Invoke-Expression $what; if ($LASTEXITCODE) { throw "failed: $what" } }

if (-not (git config user.name)) { throw "Set your git name first: git config --global user.name ""Your Name""" }
if (-not (git config user.email)) { throw "Set your git email first: git config --global user.email you@example.com" }

# 1. the web suite, fresh (needs WSL Ubuntu-22.04 and build/ARBI-MPE-1.fwsc; skipped when they are missing)
if (Test-Path "build\ARBI-MPE-1.fwsc") {
  wsl -d Ubuntu-22.04 --cd "$PSScriptRoot" -- python3 web/make_suite.py build/ARBI-MPE-1.fwsc site
  if ($LASTEXITCODE) { Write-Warning "make_suite.py failed: publishing site/ as it is" }
}

# 2. firmware/engines: a submodule link -> plain files in this repo
if ((git ls-files -s firmware/engines) -match "^160000") {
  Run "git rm --cached -q firmware/engines"
  if (Test-Path ".gitmodules") { Run "git rm -q --cached .gitmodules"; Remove-Item ".gitmodules" }
}

# 3. one commit with everything, on main
$branch = (git rev-parse --abbrev-ref HEAD).Trim()
if ($branch -ne "main") {
  git show-ref --verify --quiet refs/heads/main
  if (-not $LASTEXITCODE) { throw "A branch 'main' already exists and you are on '$branch'. Switch to main first (git switch main) or ask Claude." }
  Run "git switch -q -c main"                      # carries every uncommitted change along
}
Run "git add -A"
git diff --cached --quiet
if ($LASTEXITCODE) { Run "git commit -q -m ""$Message""" } else { Write-Host "Nothing new to commit." }

# 4. push
$url = "https://github.com/$User/$Repo.git"
if ((git remote) -contains "github") { Run "git remote set-url github $url" } else { Run "git remote add github $url" }
Run "git push -u github main"
Write-Host ""
Write-Host "Done: https://github.com/$User/$Repo" -ForegroundColor Green
Write-Host "Web suite (public repo, after Settings > Pages > Source: GitHub Actions): https://$User.github.io/$Repo/" -ForegroundColor Green
if ($branch -ne "main") { Write-Host "You are now on branch main (it holds everything $branch had, plus this commit)." }
