# ARBI MPE 1 - fresh AC79 build + full host tests in WSL. Logs land in build\hf_build.log and build\hf_tests.log.
$Repo = "G:\FM1 Emulated\FM1 Dev\FM1 MPE\m1-oscillator"
$Old  = "$Repo\.git-worktree-link.old"
if (Test-Path $Old) { Move-Item $Old "G:\FM1 Emulated\FM1 Dev\FM1 MPE\m1-oscillator-safety-20261203\" -Force }
# All the work is in build-and-test.sh, so no paths with spaces pass through PowerShell.
wsl -d Ubuntu-22.04 --cd $Repo -- bash tools/arbi/build-and-test.sh
