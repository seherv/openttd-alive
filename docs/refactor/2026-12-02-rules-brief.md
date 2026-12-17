# Refactor round 2026-12-02: the brief every rules audit follows

The prototype is finished. This audit checks that the game's rules agree with each other, with the record and with
the code. It reads only. The round page is [2026-12-02.md](2026-12-02.md). Your prompt names your theme.

## What counts as a finding

- Two rules that disagree: two design pages that decide opposite things, or give different numbers for one thing,
  with no later page that settles it. A later dated decision beats an earlier one, so a superseded line is only a
  stale record.
- A rule that holds for one sibling and not the next with no recorded reason: a vehicle type, a cargo, a station
  kind, a job kind, a store kind, a town size, a human company against one of ours run by PeepsAI. Example of the
  question to ask: drivers, fuel, wear, receiving hours, relief stops, staff. Which modes have each, and is the gap
  decided or forgotten?
- Code that does not do what the latest decision says. Cite the code line you read. Never infer code from a page.
- Money: a price, fee, wage, payment or refund that prints money or sinks it, two prices for one thing, a cost one
  side pays and the mirror case skips. Check the sums with the numbers in the code.
- Units and clocks: tenths against whole units, a peep day against a calendar month, stock pace against
  `DriveTicks`, a figure in a window that counts something else than the rule it shows.
- A rule the player pays for and cannot see: a penalty, hold or refusal with no window line, news item or error
  text that names it.
- A rule that was built and nothing reaches, or a decision marked built that the code lacks.

Not findings: tuning opinions, numbers marked as defaults to tune by playing, items TODO.md already lists as open,
desyncs, code style.

## How to work

- Read AGENTS.md, DESIGN.md and REDESIGN.md (the indexes), TODO.md, then the design pages of your theme and the code
  docs pages AGENTS.md maps for it. Read code under `~/Workspace/openttd-alive/jgrpp/src` to check a
  claim, with grep first and the function in full before you cite it.
- Change no file but your report page. No subagents. No builds and no game runs.
- Mark progress with `job step N/4 "label"`: pages read, cross-check, code check, report.
- Time box 45 minutes. Keep at most the 25 findings that matter most, most severe first. Do not pad.

## The report page

`docs/refactor/2026-12-02-<theme>.md`, under 25 KB, lines under 300 characters, plain words, no em-dashes. Each
finding is one entry:

- the two places that disagree (`page.md:line` or `file.cpp:line`, both sides)
- what the player would see, as one concrete case in play
- severity: severe when it breaks money or a visible flow, else small
- kind, one of:
  - `code`: the record is clear and the code differs. Say which region of the round page owns the file.
  - `record`: the code is right and a page is stale. Name the line to fix.
  - `decision`: the user must choose. Give 2 or 3 options, say what each means in play first and its cost second,
    and name your pick.

End with a table of the sibling checks you ran (rule by mode or kind, with yes, no, or decided-no and the page), so
gaps you judged fine are on record too. Your final message is 10 lines at most: counts by kind and severity, and the
three findings you would put first.
