# Launcher releases

How a release gets made, tried and published. What a friend's launcher and a VPS do with one is in
[launcher.md](launcher.md). The command is `tools/release/release.py`.

## Decided

- One command makes a release (user, 2026-12-15). It takes a file with the notes friends read in the launcher.
- No release goes out, and no Windows build gets care, until the game is fully tested and the public repo has its README
  (user, 2026-12-17). The command is written before that, to be ready (user, 2026-12-17).
- GitHub builds the games and the programs, since a Windows game needs Windows and a VPS needs an old Linux. The sets,
  the packing and the checks run on this PC.
- `--try FOLDER` runs all of it on this PC, with the folder in GitHub's place and the local Linux build. It sends nothing.
- `--draft` stops before the release turns public.
- Every release is installed and played on Windows before it turns public, on a PC of GitHub's (user, 2026-12-17).
- Nobody runs it for real unless the user asks for a release or an update of the public repo, since both replace what the
  public sees.

## Blueprint

### Cases

| # | Case | What happens |
| --- | --- | --- |
| R1 | the game changed since the last release | GitHub builds it for both systems, and the release goes out when both are up |
| R2 | a build or a check fails | publishes nothing. The next try goes on from the builds that worked |
| R2b | it fails on Windows, or its Windows game plays another way than the Linux one | only the hidden draft is there, and the next try replaces it |
| R3 | only sets, settings or texts changed | reuses the built games and programs, new number |
| R3b | another session changes a set or commits while GitHub builds | the release holds the files as they were checked, on the commits they were checked with |
| R4 | a release turns out bad, and its worlds load in an older one | `--again N` puts release N's game and sets out under a new number. The launcher and the server program stay the newest, since those out there never go back |
| R5 | a release turns out bad, and its worlds do not load in the older one | `--again N` stops, so only a fixed release goes out |
| R6 | old worlds do not load in the new release | stops, unless `--breaks-worlds` says it is meant. Then the notes say it, and the trial checks that the VPS stays back by S5, friends follow it by J3, and Open game can start the kept release |
| R7 | the launcher or the server program changed | builds both with a higher core version, so the ones out there replace themselves |
| R8 | a file, its name or the notes hold a key, a private link, a home path or an address | names the file and the line, and sends nothing |
| R9 | the upload is cut off, or the command is stopped | the draft shows to nobody, and the next try starts it over |
| R10 | a set is not built, or a file the release is made of is not committed | names it and stops first |
| R11 | the public repo has a commit this command did not make, as an edit on GitHub's site | stops and names it, since the push would wipe it. `--over COMMIT` replaces it once its changes are here |
| R12 | a release was deleted | its number is never used again, since a friend may still have it |

Left out: deleting old releases, since GitHub takes no limit on them, and a release for one system alone.

### Parts

- `release.py`: the order of the steps, the number, the core version, and what to build.
- `snapshot.py`: the commit the public repo shows, made from both repos' committed files. The same files always make the
  same commit, so a second try finds the builds of the first.
- `public_check.py`: R8, over every file of that commit, pictures' texts and saves included.
- `hub.py`: GitHub through `gh`, and the folder that stands in for it. Nothing else knows which of the two it talks to.
- `.github/workflows/release-builds.yml`: the four builds, each made only when the command asks for it.
- `tools/launcher/stage.py` and `release_pack`: lay out and pack the files, with the licences of every library in them.
- `.github/workflows/windows-check.yml` and `windows_check.py`: on a GitHub PC, the `.exe`'s version and icon, a first
  install, the launcher's cases, and the test save. An older release that goes out again gets only the first three.
- `save_run.py`: plays the test save for 2 months in the installed release, there and here, and compares the month logs.
- `release_check.py`: installs and plays the packed files with the packed programs, before anyone else can see them.
- `release_test.py`: every R case above against the stand-in.

### Joins

| Where they meet | Owner | Why both sides agree |
| --- | --- | --- |
| the command and a build on GitHub | the build's name | it ends in a hash of all the build is made of, which the command works out from the commit |
| the command and the run it started | the commit | the command names it, the run builds that one and has it in its title. `main` can move before a run starts |
| a build and who made it | the run it came from | only a run of this repo on `main` counts, since a pull request can upload a build under any name |
| the command and its Windows run | the draft's own id | the run has it in its title, and downloads the files of that id |
| the test save and the game that plays it | the commit | the Windows run and the run here both take them from the draft's commit, not from what `main` is by then |
| the Windows check and the launcher in the draft | the commit | an older release that goes out again has the last release's launcher, so it takes the check from that one |
| the programs of a system | `PROGRAMS` in `release.py` | the test compares it with what the workflow uploads. Windows has no server program |
| this PC's files and the commit | the first step | it copies the sets, the settings and the licences before anything is built, with both commits fixed, and looks for changes before and after |
| a library in the Linux game and its licence | the package it came from | `library_licences.sh` asks the build's own container for both, and stops at a library with none |
| the draft and the release that turns public | the draft's own id | two drafts can have the same tag |
| the Linux game, the Windows game and a build on this PC | `jgrpp/.ottdrev` in the commit | all read their revision from it, or make the same one from the same commit |
| a release and its source | the release's tag | it is on the commit its game and sets were built from. R4 uses release N's own commit |
| a release and the programs in it | the core version | it is the number of the release that first had them, so it only grows, and that release's tag holds their source. Each program is asked for its own before the upload |
| the packer and the programs | the same core version | the packer is built with the number the programs got |
| the draft and the files on this PC | each file's sha256 | GitHub's own hash of every upload is compared after the upload, and again after the Windows run, which may change a draft |
| this PC's GitHub state and another session's | the commit `main` had | the push names it, and GitHub refuses it when `main` moved since |

### Data

| Part | Must tell apart | Carried by |
| --- | --- | --- |
| which number | any release that went public, deleted ones too | the highest tag plus one. A draft has no tag and counts for nothing |
| build the game again | every commit of the game, every change to how it is built | a hash of both, in the build's name |
| build the programs again | every change to their source or how they are built, and the core version | the same |
| raise the core version | changed or not since the programs out there were built | the ids git gives the source folders and the build file, here and in the commit of the release the core version names |
| does the last release's world load | loads, does not, the game never came up | what the last release's own server program prints as it changes over |

### Invariants

- The public sees nothing before the files are up and checked. Check: R2 and R9, the draft turns public last.
- The programs that ship are the ones tried. Check: `release_check.py` takes them from the files to upload.
- A world of the last release plays on in this one, with its friends' companies. Check: its own server program hosts the
  test save that release had, a friend joins, and both move to the new release.
- A first install works with nothing else on the PC. Check: a new server makes a world and a new launcher joins it.
- A game from GitHub runs on a Linux from 2018 on. Check: no file asks for a newer glibc than 2.28.
- Both systems' games play alike. Check: the test save gives the same month logs in each for 2 months, `save_run.py`.
- What a run on GitHub keeps holds nothing of the release, since anyone can download it. Check: `windows_check.py` copies
  only logs and pictures.

### Skeleton

`release_test.py` runs each R case through the whole command with the stand-in, small packs and stub builds, in 10
seconds. A `--try` release then runs it with the real game, sets and programs.
