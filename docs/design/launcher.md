# Launcher for friends

Agreed 2026-12-15 (user). A friend downloads one program that fetches the game, the sets and the settings and joins the
user's server, with nothing to set up. Built, in `tools/launcher/`: the launcher, the server program and the core
both use. How a release is made: [launcher-releases.md](launcher-releases.md).

## Decided

- A small separate program with a window. It updates the game and itself when opened, shows the release notes, and has
  Join server, Open game and Host a game buttons. Its look and states:
  [launcher-window.md](../ui/launcher-window.md).
- Both ways to host, as in Minecraft (user, 2026-12-15): Host in the launcher runs the server in the player's own game
  window, and a server program with no window hosts on a VPS that stays on.
- All our code is public in https://github.com/seherv/openttd-alive: this repo's files with the game in `jgrpp/` (user,
  2026-12-16). It is a draft until the game and the launcher are tested and polished, and its README comes later, with
  the user. An update is made from the two repos' commits, never from a working copy.
- The public repo shows no history until the user starts developing in public (user, 2026-12-16). Until then `main` is
  one commit with no parent, and an update replaces it with a force push. GitHub still opens a replaced commit by its
  id and lists it under Activity, so the repo is deleted and made again on the day that changes, if the user says so.
- Builds come from that repo's GitHub releases, and nothing needs a key.
- A friend pastes the server's address once and the launcher remembers it (user, 2026-12-16). The repo is public, so no
  release, page or file there ever holds the address.
- One release command builds Linux and Windows from the same commit and publishes only when both are ready.
- The launcher downloads only changed files and keeps its own folder, so an OpenTTD the friend has stays as it is.
  An update never touches their saves or a setting they changed.
- Every release carries the licences `tools/licences.sh` lays out, as a pack of their own.
- A world that does not load goes back one save (user, 2026-12-16).
- A VPS world pauses while nobody is online, and a setting lets its game time run on instead (user, 2026-12-16).

## What shapes it

- A client joins only with the server's exact commit and byte-identical sets, so server and friends update together.
  The commit ends the revision, and the game compares nothing before it.
- `save` says it saved before the file is written, and a file it cannot write goes to another folder without a word.
  Only a new file under the save's own name is proof.
- The game joins by invite code (`-n +code`) through the Game Coordinator. The code stays the same while the server's
  config keeps its secret.
- A host of either kind loads a save with a newer version of a set it names. A friend's sets must still match exactly.
- A release that changes only a set keeps the game's revision string, so the revision alone does not name a release.
- `-c <folder>/openttd.cfg` puts settings and saves in that folder, and `-X` shuts out every other OpenTTD folder.
- A dedicated server takes console lines on its input, and on SIGTERM quits, saving only with
  `autosave_on_exit` on, which is off by default.
- A build from this PC needs its own glibc, so a VPS needs one built in upstream's old container
  (`jgrpp/.github/workflows/release-linux.yml`).
- GitHub builds a public repo with no limit on minutes. It allows 60 questions an hour from one address with no login.
  Downloads do not count.
- A server answers a query on its game port with its revision, its sets' hashes, its date and how many play, to any
  version of the game (`SerializeNetworkGameInfo`). It answers only once its map runs. Tried on a small server.
- A save names its game and set versions, and a game refuses one written by a newer save or set version.
- `exit 0` follows a save that does not load, so the exit code says nothing. The log does, with one line of its own.
- Two of our servers on one PC both take the same port, and friends then reach either at random. A port held by another
  program leaves the server running with no network. Measured.
- The game runs on after the program that started it dies, with no console. Measured.
- A server with every player slot taken still answers a query as usual. Measured. Only its counts say it is full.
- The game reads `private.cfg` only when `openttd.cfg` has `[version] ini_version`. Measured.

## Blueprint

### Cases

| # | Who | Case | What happens |
| --- | --- | --- | --- |
| J1 | friend joins | first time on this server | the game opens in the server with a new company |
| J2 | friend joins | played there before | back in the company they played last, also when the company list is full |
| J3 | friend joins | the server's release is not installed, newer or older | installs that one, then J1 or J2 |
| J3c | friend joins | their release fits the server, and a newer one fits too | installs the newer one, which can bring new music, graphics or settings. Plays their own when it cannot be downloaded |
| J4 | friend joins | GitHub out of reach | installed releases. If the server runs another one, says so |
| J5 | friend joins | server is off, starting, or out of player or company slots | the launcher says which, and keeps trying until the friend stops it |
| J6 | friend joins | by a friend's invite code | joins with the latest release. A host on an older one gets "versions differ". With an address instead of a code, J3 to J5 hold too |
| J7 | friend joins | the server runs a set or game no release has | opens the nearest release (see Joins) and names the sets it lacks |
| J8 | friend joins | the server moved to a new release while they played | the launcher says so, and offers to close the game and join again |
| J9 | friend joins | their company was bought or went bankrupt | J1 |
| J10 | friend joins | new PC, or the key was lost | picks the company in the game's client list, and the new key goes with them |
| J11 | friend joins | their company has a password | joins as a spectator and types it |
| P1 | opens the game | first install | asks for a name and the server's address once, then the game's menu with our sets and settings |
| P2 | opens the game | a newer release | saves and settings stay, old worlds load with the new sets, unless its notes say they do not |
| P3 | opens the game | added or reordered sets, changed a set's options | kept |
| P4 | opens the game | a release adds a set | new worlds have it, old worlds run without it |
| P5 | opens the game | a release changes a starting setting | changes where the player never did |
| H1 | hosts in the window | new world or an earlier one | the game opens at its Start server window |
| H2 | hosts in the window | a world saved before a set changed | loads, and friends join it |
| S1 | VPS | first run, no world | makes one, prints the address and the invite code |
| S2 | VPS | a save given (a `.sav` file) | used only while there is no world yet, so a restart never goes back to it. One that does not load is not kept. Its owner gets their company by J2 |
| S3 | VPS | started again | hosts the newest save by file time on the release it last ran on, and says which. Never a new world while a save exists, a renamed bad one included |
| S12 | VPS | the game says the newest save does not load, or dies 3 times while it loads | tries the one before, and renames the bad one once an older one runs |
| S13 | VPS | no save loads | stops and says so |
| S14 | VPS | something already answers on the port | stops and says so, before it starts a game |
| S4 | VPS | new release while friends play | downloads, warns in chat, saves under its own name, restarts on it |
| S5 | VPS | the new release does not load the save from S4, or crashes 3 times before its world played 10 minutes (a paused one does not count) | back to the old release and that save, and never takes that release again |
| S6 | VPS | crashes or does not get ready later on | checks the release's files against their hashes, starts again on the same save. After 3 crashes with no 10 played minutes between, takes a newer release if one is out, else stops |
| S7 | VPS | GitHub out of reach or slow | keeps hosting, asks again every 15 minutes. Only the first start ever waits for it |
| S8 | VPS | the release asks for a newer server program | warns in chat, saves, stops the game, replaces itself, starts on the new release |
| S15 | VPS | the server program dies | Linux tells the game to quit, and it saves first |
| S16 | VPS | asked to stop, or its terminal closes without `nohup`, also while it changes over | the game saves and quits, and nothing starts after it. Says so when the game saved nothing |
| S9 | VPS | disk too full for a download or a save | no changeover, the old game keeps running, says so. A new release that cannot be made ready waits for the next start of the program |
| S10 | VPS | the owner types a line | goes to the game's console |
| S11 | VPS | nobody connected | the world pauses, unless `pause_when_empty = no` in `server.cfg` |
| U1 | launcher | older than the release asks for | tries the new program once, replaces itself and reopens, then goes on. A new program that does not run on this PC is not used, and the old release plays. A server already on the new one cannot be joined, and the launcher says why |
| U2 | launcher | a download is cut off or damaged | its hash fails, it downloads again, the old release still plays |
| U3 | launcher | a game is open on the same folder | updates download, the start buttons wait and say the game is open |
| U5 | launcher | GitHub is busy, after too many questions from one address | says so, the installed release still plays |
| U6 | launcher | disk full | says so, the old release still plays |
| U7 | launcher | the game does not start, or a file is gone or has another size | checks the release against its hashes and replaces what is wrong, file by file |
| U8 | launcher | left open while a release comes out | asks the feed again when a button is pressed |

Left out: macOS, a server program for Windows, code signing, a list of several servers (the code field takes any), and
moving saves over from the old Windows zip, since worlds before the first release are test worlds.

### Parts

- Feed: the releases of the public repo. Each has a number, `release.json`, the packs, the notes, the launcher and the
  server program. Its tag is on the commit it was built from, which is the source the GPL asks for. That commit has no
  parent either while the repo shows no history, and an old release goes together with its tag.
- Server address: `server.txt` in the launcher's folder, as the friend pasted it. An address only, since an invite code
  cannot be asked which release it runs.
- Starting settings: `tools/launcher/defaults.cfg`, with the set list, its order and options, and `ini_version`. Written
  the way the game writes it back, or a rewritten value looks like the player's change. It replaces the copy of the
  user's own config in the Windows zip, and ships as a pack.
- Core (Rust library): reads the feed, installs a release, prepares `data/`, asks a server what it runs, starts the game.
- Launcher (Rust, Windows and Linux): the window over the core.
- Server program (Rust, Linux, `openttd-alive-server`): the core with no window, which keeps the game running.
- Game, done: an option that opens the Start server window (`-H`), H2, and J2. The key of whoever plays a company is on
  its `allow_list`, and on no other company's. A server moves a key with one command that only a server may send, and a
  single player game puts it right when it saves. A server answers a join's request for a new company by moving a known
  key to its own, and opening a save does the same. The game saves a key when it makes it, since a crash lost it.
- Game, done: a log line when a server's world runs, beside the one it has for a save that does not load, and one with
  the invite code.

### Joins

| Where they meet | Owner | Why both sides agree |
| --- | --- | --- |
| release command ([launcher-releases.md](launcher-releases.md)) and core | `release.json` | the core's own code writes it and reads it |
| friend and server | the running server | the launcher asks it and starts the highest release with its commit that holds every set it lists, else the highest with its commit, else the latest |
| "ready" and "does not load" for S3 to S6 | the game | it prints a line for each, and the server program reads only those. An answer on the port could be another game's |
| release files and the player's files | `releases/<n>/` is ours, `data/` theirs | an update never writes in `data/`, only a start does (next 3 rows) |
| the set list | the player | the core adds and removes our sets only, from its note of what it added last |
| starting settings | the player | the core writes a value only where it still holds the last default |
| player name | the player | the core writes it before the first start, since `-H` and `-n` open the plain menu without one, the game after that |
| two launchers on one folder | a lock file each for the download, the program's own update and the game | the second waits or says the game is open |
| two starts on one `data/` | the open lock file | the game inherits it from whoever starts it, so it frees when the last one ends. A browser the game opens does not inherit it |
| launcher and game at Host | the game | the launcher passes one option, the game owns the window |
| Linux desktop and VPS | one Linux build | the VPS runs the same file with `-D` |
| a new release and the server's world | the good release | a new one starts only from a save the good one just wrote in a running world, so a save that does not load is never the new release's fault |
| a world and a release | the game's load code | a save is tried, never guessed at. A server takes an updated set as single player does |
| server program and its game's settings | `server.cfg` | the owner sets the name, the port, who sees the server and the pause there, and the server program writes them to the game at every start |

Everything sits in one folder per user (`%LOCALAPPDATA%/openttd-alive`, `~/.local/share/openttd-alive`), wherever the
launcher itself is, so a fresh launcher finds the saves. The server program has its own,
`~/.local/share/openttd-alive-server`, so hosting and playing on one PC share no settings, saves or lock.

### Data

| Part | Must tell apart | Carried by |
| --- | --- | --- |
| which release | every change of game or set | a number that only grows, the highest in the list. GitHub's "latest" goes by commit date |
| release a server runs | any release, or none of ours | its revision and set hashes, both listed in `release.json` |
| which packs to fetch | changed or not, per pack | the pack's sha256, which is also its file name |
| install state | none, whole, half done, being deleted | `releases/<n>/` is whole, any other name is not. Renamed last, and first on delete |
| feed state | reached, busy, out of reach | the status of the answer, 403 and 429 for busy |
| server state | off, starting or cut off, out of players, out of companies, up | no connection, no answer in time, the counts and limits in the answer |
| server's game | ready, save does not load, neither in time, ended by itself | the two log lines, a time limit, the process |
| save to host | loads, does not load | the game's own line. Newest first, crash saves left out |
| releases the server skips | skipped by S5 or not | a list on disk beside its releases |
| last starting values | the default written last, per setting | a copy of `defaults.cfg` as last applied, in the launcher's folder |
| `release.json` format | any later format | number and lowest core version first, in fields that never change |

Installed releases kept: the latest, the one before, the one starting now and the one last joined on the server. A
server program keeps the one it runs and the last good one, also when the feed no longer has it, since an older one may refuse
its saves. Moving a server's folder must keep the file times (`cp -a`), since they say which save is newest.

### Invariants

- A release folder is whole or absent. Check: stop the core while it downloads, unpacks and deletes, then start again.
- An update changes nothing in `data/`. A start changes only what the joins name. Check: compare the folder each time.
- A launcher install joins a server on any kept release. Check: two releases, both ways round, on this PC, and the
  Windows one on GitHub's Windows runner.
- The server has a save the old release can load before it changes over. Check: S5 with a release made to fail.
- The public repo holds no key, no address of a person, no private link and no home or scratch path. Check:
  `tools/release/public_check.py`, before each push. No outside art is missing from its credits. Check: by hand, when art
  is added.
- A player who comes back gets their company. Check: `tools/launcher/host_check.py`, with the list full, after a killed
  game, in a world first played alone and in one a friend saved.

### Skeleton

Built. `tools/launcher/launcher_check.py --build <game build>` runs every J, P, H, S and U row with the real Linux game
against a local web server that plays GitHub (`fake_github.py`: up, busy, silent, cut off), and prints a line
each.
