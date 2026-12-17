# Launcher window (2026-12-16)

What the launcher shows ([launcher.md](../design/launcher.md)). The user picked the look on 2026-12-16 from three: the
game's own title screen, with two of its brown windows on a map and its status bar below. They passed the
state sheet the same day. States 19 to 25 and the Server cell came after it, with the address a friend pastes once.
`tools/mockups/launcher_window.html` draws the sheet, and [launcher-code.md](../launcher-code.md) says how the window
itself draws the same states.

## Layout

- 880 by 540. Both windows and the bar keep their size and place in every state.
- Left window: Join server, one line about the server under it, Open game, Host a game, and a field for a friend's
  invite code or address with its own Join.
- Right window: What is new, the notes of the latest releases, newest first. It scrolls.
- Status bar: the release or a download on the left with one button when there is something to do, then Server, Saves
  folder and Credits. Credits takes the place of the notes, and the same button goes back. Server puts the address in
  the buttons' place, and says Back there.

## Rules

- Open game starts the game at its own menu. It is not called Play alone, since multiplayer is in that menu too.
- The line under Join server is about the server only, and the bar is about this PC only.
- A pressed button stays in and says what it waits for ("Joins when ready"). A second press cancels, until
  the game itself starts. Only one button is pressed at a time.
- The server's address is asked at the first start and can wait. With none, Add server takes Join server's place.
- Both address fields take what a friend pastes, with a port or spaces around it. An invite code as the server's
  address is refused with its reason, since a code cannot be asked which release it runs.
- When the address changes while Join server still waits, it joins the new address. A game already open on the old
  address stays open.
- A name or an address that this PC cannot save stays in its field. The bar says why until the next press.
- The keyboard reaches everything: Tab goes through the buttons and then the bar from left to right, Enter presses,
  Escape leaves a field.
- Yellow text is a problem. Green is the button to press.
- Nothing opens on top of the window. Every state is a row below.

## States

| # | State | Under Join server | Bar |
| --- | --- | --- | --- |
| 1 | first start | fields for the name and the server's address take the buttons' place, with Continue | the download, already running |
| 2 | ready | 2 playing, or Nobody playing | Release 42, up to date |
| 3 | Join pressed during a download | 2 playing | Downloading release 43, 14 of 31 MB |
| 4 | Join pressed, server off | Server is off | Release 42, up to date |
| 5 | Join pressed, server starting or full | Server is starting, or Server is full, 8 of 8 | Release 42, up to date |
| 6 | server on another release | 2 playing on release 41 | Downloading release 41, 2 of 9 MB |
| 7 | game open, buttons off | 2 playing | The game is open |
| 8 | server moved on while they played | Server moved to release 43 | Close the game to join again, Close it and join |
| 9 | GitHub out of reach or busy | 2 playing | No connection, plays release 42, Try again |
| 10 | nothing installed and no connection, buttons off | No connection | The game is not downloaded yet, Try again |
| 12 | disk full | 2 playing | Disk full, free 22 MB for release 43, Try again |
| 13 | game does not start, also after a repair | 2 playing | The game does not start, Open its log |
| 14 | invite code typed, its Join can be pressed | Nobody playing | Release 42, up to date |
| 15 | Credits | 2 playing | Release 42, up to date |
| 16 | Open game or Host pressed during a download | 2 playing | Downloading release 43, 14 of 31 MB |
| 17 | server has a set no release has | 2 playing | The server has another version of peeps_trains.grf |
| 18 | launcher updates itself, buttons off | 2 playing | Updating the launcher, 2 of 4 MB |
| 19 | no server address yet, Add server in Join server's place | nothing | Release 42, up to date |
| 20 | Server pressed | the address in a field, with Save | Release 42, up to date |
| 21 | an invite code typed as the address | That is a friend's invite code | Release 42, up to date |
| 22 | server on a release that needs a connection | 2 playing | No connection for the server's release, Try again |
| 23 | a friend's address joined, and their game is off | Nobody playing | The friend's game is off, joins once it is on |
| 24 | game open while a release downloads, buttons off | 2 playing | The game is open, downloading 14 of 31 MB |
| 25 | Join pressed, and the address leads nowhere | Server not found | Release 42, up to date |
