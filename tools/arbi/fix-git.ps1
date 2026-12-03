# ARBI MPE 1 - make m1-oscillator a self-contained git repo.
# Keeps every uncommitted change and untracked file. Run in PowerShell (not as admin).
$ErrorActionPreference = "Stop"
$Repo = "G:\FM1 Emulated\FM1 Dev\FM1 MPE\m1-oscillator"
$Safe = "G:\FM1 Emulated\FM1 Dev\FM1 MPE\m1-oscillator-safety-20261203"
$Tmp  = "G:\FM1 Emulated\FM1 Dev\FM1 MPE\m1-oscillator-gitdir-tmp"
Set-Location $Repo

# 1. Record the current state
$Head   = (git rev-parse HEAD).Trim()
$Branch = (git branch --show-current).Trim()
$Common = (git rev-parse --path-format=absolute --git-common-dir).Trim()
$AutoCrlf = (git config --get core.autocrlf) ; $FileMode = (git config --get core.filemode)
"HEAD=$Head BRANCH=$Branch"
git status --porcelain=v1 --untracked-files=all | Set-Content "$env:TEMP\m1_status_before.txt"

# 2. Safety copy of the whole working tree (build\ skipped, it is 2.4 GB of outputs) + a patch of all changes
robocopy $Repo $Safe /E /XD "$Repo\build" /NFL /NDL /NP /NJH | Out-Null
git diff HEAD --binary --output="$Safe\_uncommitted.patch"
"Safety copy: $Safe"

# 3. Copy the full history into a standalone git folder
git clone --no-checkout --no-local $Common $Tmp
git -C $Tmp fetch $Common "+refs/heads/*:refs/heads/*" --update-head-ok
git -C $Tmp fetch $Common "+refs/tags/*:refs/tags/*"
git -C $Tmp remote remove origin

# 4. Swap the link file for the real .git folder; rebuild the index only (working files untouched)
Rename-Item "$Repo\.git" ".git-worktree-link.old"
Move-Item "$Tmp\.git" "$Repo\.git"
Remove-Item $Tmp -Recurse -Force
if ($AutoCrlf) { git config core.autocrlf $AutoCrlf }
if ($FileMode) { git config core.filemode $FileMode }
git symbolic-ref HEAD "refs/heads/$Branch"
git reset --mixed $Head

# 5. Verify
"--- after ---"
git rev-parse --show-toplevel
git rev-parse --git-dir
git branch --show-current
git rev-parse --short HEAD
git status --porcelain=v1 --untracked-files=all | Set-Content "$env:TEMP\m1_status_after.txt"
$d = Compare-Object (Get-Content "$env:TEMP\m1_status_before.txt") (Get-Content "$env:TEMP\m1_status_after.txt")
if ($d) { "STATUS DIFFERS:"; $d } else { "STATUS IDENTICAL - all changes kept" }
"--- WSL ---"
wsl -d Ubuntu-22.04 -- bash -lc 'cd "/mnt/g/FM1 Emulated/FM1 Dev/FM1 MPE/m1-oscillator" && git config --global --get-all safe.directory; git rev-parse --short HEAD && git status --short | wc -l'
