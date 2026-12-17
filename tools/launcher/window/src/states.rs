//! Every state on the mockup sheet (`tools/mockups/launcher_window.html`), reached by what would lead there and drawn
//! to `target/launcher-states/NN.png` under its number there.

use std::fs::{self, File};
use std::path::Path;

use launcher_core::Error;
use launcher_core::feed::Listing;
use launcher_core::install::Progress;
use launcher_core::launch::{Target, Waiting};
use serde_json::json;

use crate::model::{
    Act, Answers, Asking, Effect, Found, Id, JobId, LookState, Model, News, PlayNews, Press, ServerLook, StepNews,
    Trouble, UpdateNews,
};
use crate::paint::{Fit, Painter};
use crate::scene::{HEIGHT, Hand, Look, Scene, WIDTH};
use crate::text::Font;

const SERVER: &str = "play.example.net";
const MEGABYTE: u64 = 1_000_000;

fn listing(newest: u32) -> Listing {
    let notes = [
        (43, "16", "- Trains wait for their driver."),
        (
            42,
            "15",
            "- The bridge window is back, with every look and no limits.\n- A station says why people missed their ride.\n\
             - A diagonal road can leave the end of any road.",
        ),
        (
            41,
            "09",
            "- Lines have a Stops tab, and buses show their orders read-only.\n- Dragging a motorway or a tramway shows \
             where it will go.",
        ),
        (
            40,
            "02",
            "- Fuel costs follow the running costs difficulty.\n- Van drivers walk between the door and their van.",
        ),
        (39, "01", "- Factories stand up to 32 tiles from towns."),
    ];
    let releases: Vec<_> = notes
        .iter()
        .filter(|(number, ..)| *number <= newest)
        .map(|(number, day, notes)| {
            let asset = json!({"id": number, "browser_download_url": ""});
            json!({"number": number, "notes": notes, "date": format!("2026-12-{day}"), "json": asset})
        })
        .collect();
    serde_json::from_value(json!({"releases": releases, "assets": {}})).unwrap()
}

fn never() -> bool {
    panic!("nothing runs to cancel")
}

/// Press something, with a running job that can be stopped and a disk that takes what was typed.
fn press(model: &mut Model, id: Id) -> Vec<Effect> {
    press_and_save(model, id, &mut || true)
}

fn press_and_save(model: &mut Model, id: Id, cancel: &mut dyn FnMut() -> bool) -> Vec<Effect> {
    let mut effects = model.press(id, cancel);
    if let [Effect::Save(answers)] = &effects[..] {
        let server = answers.server.clone();
        effects.extend(model.take_saved(server, cancel));
    }
    effects
}

fn saved(name: Option<&str>, server: Option<&str>) -> Effect {
    Effect::Save(Answers { name: name.map(str::to_owned), server: server.map(str::to_owned) })
}

/// Press a button that starts a job, and get its number.
fn press_play(model: &mut Model, id: Id) -> JobId {
    match press(model, id).as_slice() {
        [Effect::Play(job, _)] => *job,
        effects => panic!("{effects:?}"),
    }
}

fn type_in(model: &mut Model, id: Id, text: &str) {
    model.change_field(id, |field| {
        field.edit(crate::field::Edit::MarkAll);
        field.insert(text);
    });
}

fn load(release: u32, done: u64, total: u64) -> StepNews {
    StepNews::Downloading(Progress { release, done: done * MEGABYTE, total: total * MEGABYTE })
}

fn playing(players: u8, release: u32) -> News {
    let state = LookState::Up { players, players_max: 8, release: Some(release) };
    News::Server(ServerLook { address: SERVER.to_owned(), state })
}

fn server_is(state: LookState) -> News {
    News::Server(ServerLook { address: SERVER.to_owned(), state })
}

fn found(installed: Option<u32>) -> Found {
    Found {
        name: Some("Ana".to_owned()),
        server: Some(SERVER.to_owned()),
        installed,
        listing: installed.map(listing).unwrap_or_default(),
    }
}

/// A window that is looking for a new release, and the number of that job.
fn opened(found: Found) -> (Model, JobId) {
    let mut model = Model::new(found, None, None);
    let effects = model.start_update();
    let [Effect::Update(job)] = effects[..] else { panic!("{effects:?}") };
    (model, job)
}

/// Release 42 is here and the newest, with 2 players on the server.
fn ready() -> Model {
    let (mut model, job) = opened(found(Some(42)));
    model.take(News::Update(job, UpdateNews::Step(StepNews::Listed(listing(42)))));
    model.take(News::Update(job, UpdateNews::Done(42)));
    model.take(playing(2, 42));
    model
}

/// Release 42 is here, and 43 comes in.
fn updating() -> Model {
    let (mut model, job) = opened(found(Some(42)));
    model.take(News::Update(job, UpdateNews::Step(StepNews::Listed(listing(43)))));
    model.take(News::Update(job, UpdateNews::Step(load(43, 14, 31))));
    model.take(playing(2, 43));
    model
}

fn failed(installed: Option<u32>, trouble: Trouble) -> Model {
    let (mut model, job) = opened(found(installed));
    let reached = trouble != Trouble::NoConnection;
    if reached {
        model.take(News::Update(job, UpdateNews::Step(StepNews::Listed(listing(43)))));
    }
    model.take(News::Update(job, UpdateNews::Step(StepNews::WithoutFeed(trouble))));
    let end = installed.map_or(UpdateNews::Failed(Trouble::NoRelease), UpdateNews::Done);
    model.take(News::Update(job, end));
    model.take(playing(2, if reached { 43 } else { 42 }));
    model
}

fn with_game_open() -> (Model, JobId) {
    let mut model = ready();
    let job = press_play(&mut model, Id::Join);
    model.take(News::Play(job, PlayNews::Step(StepNews::Starting(42))));
    model.take(News::Play(job, PlayNews::Started));
    (model, job)
}

fn states() -> Vec<(u32, Model, &'static str, &'static str)> {
    let mut states = Vec::new();
    let mut add = |number, model: Model, line, bar| states.push((number, model, line, bar));

    let (mut model, job) = opened(Found { name: None, server: None, ..found(None) });
    model.take(News::Update(job, UpdateNews::Step(StepNews::Listed(listing(42)))));
    model.take(News::Update(job, UpdateNews::Step(load(42, 14, 34))));
    type_in(&mut model, Id::Name, "Ana");
    add(1, model, "", "Downloading release 42, 14 of 34 MB");

    add(2, ready(), "2 playing", "Release 42, up to date");

    let mut model = updating();
    press_play(&mut model, Id::Join);
    add(3, model, "2 playing", "Downloading release 43, 14 of 31 MB");

    for (number, waiting, look, line) in [
        (4, Waiting::Off, LookState::Off, "Server is off"),
        (5, Waiting::Starting, LookState::Starting, "Server is starting"),
    ] {
        let mut model = ready();
        let job = press_play(&mut model, Id::Join);
        model.take(News::Play(job, PlayNews::Step(StepNews::Waiting(waiting))));
        model.take(server_is(look));
        add(number, model, line, "Release 42, up to date");
    }

    let mut model = ready();
    model.take(playing(2, 41));
    let job = press_play(&mut model, Id::Join);
    model.take(News::Play(job, PlayNews::Step(load(41, 2, 9))));
    add(6, model, "2 playing on release 41", "Downloading release 41, 2 of 9 MB");

    add(7, with_game_open().0, "2 playing", "The game is open");

    let (mut model, job) = with_game_open();
    model.take(News::Play(job, PlayNews::Moved(Some(Some(43)))));
    add(8, model, "Server moved to release 43", "Close the game to join again");

    let no_connection = failed(Some(42), Trouble::NoConnection);
    add(9, no_connection, "2 playing", "No connection, plays release 42");
    let nothing_here = failed(None, Trouble::NoConnection);
    add(10, nothing_here, "No connection", "The game is not downloaded yet");
    let disk_full = failed(Some(42), Trouble::DiskFull { needed: 22 * MEGABYTE, release: Some(43) });
    add(12, disk_full, "2 playing", "Disk full, free 22 MB for release 43");

    let mut model = ready();
    let job = press_play(&mut model, Id::Open);
    model.take(News::Play(job, PlayNews::Step(StepNews::Starting(42))));
    model.take(News::Play(job, PlayNews::Failed(Trouble::GameBroken)));
    add(13, model, "2 playing", "The game does not start");

    let mut model = ready();
    model.take(playing(0, 42));
    type_in(&mut model, Id::Code, "+Kq3xV8t");
    add(14, model, "Nobody playing", "Release 42, up to date");

    let mut model = ready();
    press(&mut model, Id::Credits);
    add(15, model, "2 playing", "Release 42, up to date");

    let mut model = updating();
    press_play(&mut model, Id::Open);
    add(16, model, "2 playing", "Downloading release 43, 14 of 31 MB");

    let mut model = ready();
    let job = press_play(&mut model, Id::Join);
    let lacking = StepNews::LacksSets(vec!["another version of peeps_trains.grf".to_owned()]);
    model.take(News::Play(job, PlayNews::Step(lacking)));
    add(17, model, "2 playing", "The server has another version of peeps_trains.grf");

    let (mut model, job) = opened(found(Some(42)));
    model.take(playing(2, 42));
    let progress = Progress { release: 43, done: 2 * MEGABYTE, total: 4 * MEGABYTE };
    model.take(News::Update(job, UpdateNews::Step(StepNews::UpdatingLauncher(progress))));
    add(18, model, "2 playing", "Updating the launcher, 2 of 4 MB");

    let mut model = ready();
    model.server = None;
    add(19, model, "", "Release 42, up to date");

    let mut model = ready();
    press(&mut model, Id::Server);
    add(20, model, "", "Release 42, up to date");

    let mut model = ready();
    press(&mut model, Id::Server);
    type_in(&mut model, Id::Address, "+Kq3xV8t");
    assert!(press(&mut model, Id::Done).is_empty());
    add(21, model, "That is a friend's invite code", "Release 42, up to date");

    let mut model = ready();
    let job = press_play(&mut model, Id::Join);
    model.take(News::Play(job, PlayNews::Failed(Trouble::ServerRunsOther)));
    add(22, model, "2 playing", "No connection for the server's release");

    let mut model = ready();
    model.take(playing(0, 42));
    type_in(&mut model, Id::Code, "203.0.113.31");
    let job = press_play(&mut model, Id::CodeJoin);
    model.take(News::Play(job, PlayNews::Step(StepNews::Waiting(Waiting::Off))));
    add(23, model, "Nobody playing", "The friend's game is off, joins once it is on");

    let (mut model, _) = with_game_open();
    let effects = model.start_update();
    let [Effect::Update(job)] = effects[..] else { panic!("{effects:?}") };
    model.take(News::Update(job, UpdateNews::Step(load(43, 14, 31))));
    add(24, model, "2 playing", "The game is open, downloading 14 of 31 MB");

    let mut model = ready();
    let job = press_play(&mut model, Id::Join);
    model.take(News::Play(job, PlayNews::Step(StepNews::Waiting(Waiting::NotFound))));
    model.take(server_is(LookState::NotFound));
    add(25, model, "Server not found", "Release 42, up to date");
    states
}

fn text_of(scene: &Scene) -> Vec<&str> {
    let said = |look| match look {
        &Look::Text { ref text, .. } | &Look::Button { ref text, .. } | &Look::Caption(ref text) => Some(text.as_str()),
        _ => None,
    };
    scene.items.iter().filter_map(|item| said(&item.look)).collect()
}

fn save(painter: &mut Painter, scene: &Scene, scale: f32, path: &Path) {
    let (width, height) = ((WIDTH * scale) as u32, (HEIGHT * scale) as u32);
    let mut pixels = vec![0; (width * height) as usize];
    painter.paint(scene, Fit::new(width, height, scale), &mut pixels);
    let mut encoder = png::Encoder::new(File::create(path).unwrap(), width, height);
    encoder.set_color(png::ColorType::Rgb);
    let bytes: Vec<u8> = pixels.iter().flat_map(|pixel| pixel.to_be_bytes()[1..].to_vec()).collect();
    encoder.write_header().unwrap().write_image_data(&bytes).unwrap();
}

#[test]
fn every_state_of_the_sheet_says_what_it_shows_there() {
    let folder = Path::new(env!("CARGO_MANIFEST_DIR")).join("../target/launcher-states");
    fs::create_dir_all(&folder).unwrap();
    let mut painter = Painter::new();
    for (number, model, line, bar) in states() {
        assert_eq!(model.bar().text, bar, "state {number}");
        let said = if model.asking.is_some() { model.address_line() } else { model.server_line() };
        assert_eq!(said.text, line, "state {number}");
        let scene = Scene::new(&model, &Hand::default(), &painter.font);
        for text in text_of(&scene) {
            assert!(!text.ends_with('…'), "state {number} cuts {text}");
        }
        save(&mut painter, &scene, 1.0, &folder.join(format!("{number:02}.png")));
    }
    let larger = Scene::new(&ready(), &Hand::default(), &painter.font);
    save(&mut painter, &larger, 1.5, &folder.join("large.png"));
}

#[test]
fn the_longest_texts_fit() {
    let font = Font::load();
    let no_cut = |model: &Model| {
        let scene = Scene::new(model, &Hand::default(), &font);
        for text in text_of(&scene) {
            assert!(!text.ends_with('…'), "{text}");
        }
    };
    let troubles = [
        Trouble::Busy,
        Trouble::Damaged { release: None },
        Trouble::DiskFull { needed: 0, release: None },
        Trouble::DiskFull { needed: 1234 * MEGABYTE, release: None },
        Trouble::LauncherBroken,
        Trouble::NeedsNewerLauncher,
    ];
    for trouble in troubles {
        no_cut(&failed(Some(42), trouble.clone()));
        no_cut(&failed(None, trouble));
    }
    let mut model = ready();
    for look in [
        LookState::Up { players: 15, players_max: 16, release: Some(1041) },
        LookState::Up { players: 16, players_max: 16, release: Some(42) },
    ] {
        model.take(server_is(look));
        no_cut(&model);
    }
    let all = [Waiting::NotFound, Waiting::Off, Waiting::Starting, Waiting::PlayersFull, Waiting::CompaniesFull];
    for waiting in all {
        let mut model = ready();
        type_in(&mut model, Id::Code, "203.0.113.31");
        let job = press_play(&mut model, Id::CodeJoin);
        model.take(News::Play(job, PlayNews::Step(StepNews::Waiting(waiting))));
        no_cut(&model);
    }
}

#[test]
fn a_second_press_cancels_and_another_button_switches() {
    let mut model = ready();
    let first = press_play(&mut model, Id::Join);
    assert_eq!(model.pressed(Id::Join), Press::In);
    let second = press_play(&mut model, Id::Host);
    assert_eq!((model.pressed(Id::Join), model.pressed(Id::Host)), (Press::Up, Press::In));
    // What the cancelled one still says changes nothing.
    model.take(News::Play(first, PlayNews::Failed(Trouble::GameBroken)));
    assert_eq!(model.pressed(Id::Host), Press::In);
    assert!(press(&mut model, Id::Host).is_empty());
    assert_eq!(model.pressed(Id::Host), Press::Up);
    model.take(News::Play(second, PlayNews::Started));
    assert!(model.game.is_none());
}

#[test]
fn a_game_that_starts_is_not_cancelled() {
    let mut model = ready();
    let job = press_play(&mut model, Id::Join);
    assert!(model.press(Id::Join, &mut || false).is_empty());
    assert!(model.press(Id::Host, &mut || false).is_empty());
    assert_eq!(model.pressed(Id::Join), Press::In);
    model.take(News::Play(job, PlayNews::Started));
    assert_eq!(model.pressed(Id::Join), Press::Off);
    model.take(News::Play(job, PlayNews::Ended));
    assert_eq!(model.pressed(Id::Join), Press::Up);
}

#[test]
fn close_it_and_join_joins_once_the_game_ends() {
    let (mut model, job) = with_game_open();
    model.take(News::Play(job, PlayNews::Moved(Some(None))));
    assert_eq!(model.server_line().text, "Server has a new release");
    assert_eq!(press(&mut model, Id::Act), [Effect::AskGameToQuit]);
    assert_eq!((model.pressed(Id::Join), model.join_text()), (Press::In, "Joins when ready"));
    assert_eq!(model.bar().text, "Waiting for the game to close");
    let effects = model.take(News::Play(job, PlayNews::Ended));
    assert!(matches!(effects[..], [Effect::Play(_, Target::Server)]), "{effects:?}");

    let (mut model, job) = with_game_open();
    model.take(News::Play(job, PlayNews::Moved(Some(Some(43)))));
    press(&mut model, Id::Act);
    // Pressed again, the game still closes but nothing joins after it.
    assert!(model.press(Id::Join, &mut never).is_empty());
    assert_eq!(model.bar().act, Some(Act::CloseAndJoin));
    assert!(model.take(News::Play(job, PlayNews::Ended)).is_empty());
}

#[test]
fn a_new_launcher_opens_with_the_pressed_button_and_never_over_typing() {
    let (mut model, job) = opened(found(Some(42)));
    press(&mut model, Id::Server);
    assert!(model.take(News::Update(job, UpdateNews::NewLauncher)).is_empty());
    assert_eq!(press(&mut model, Id::Server), [Effect::Restart(None)]);

    let (mut model, job) = opened(found(Some(42)));
    press_play(&mut model, Id::Host);
    let effects = model.take(News::Update(job, UpdateNews::NewLauncher));
    assert_eq!(effects, [Effect::Restart(Some(Target::Host))]);

    let (mut model, job) = opened(Found { name: None, server: None, ..found(None) });
    assert!(model.take(News::Update(job, UpdateNews::NewLauncher)).is_empty());
    type_in(&mut model, Id::Name, "Ana");
    type_in(&mut model, Id::Address, SERVER);
    assert_eq!(press(&mut model, Id::Done), [saved(Some("Ana"), Some(SERVER)), Effect::Restart(None)]);

    let (mut model, _) = with_game_open();
    let effects = model.start_update();
    let [Effect::Update(job)] = effects[..] else { panic!("{effects:?}") };
    assert!(model.take(News::Update(job, UpdateNews::NewLauncher)).is_empty());
}

#[test]
fn a_friends_code_given_at_the_start_is_in_its_field_and_pressed() {
    let mut model = Model::new(found(Some(42)), Some(Target::Friend("+Kq3xV8t".to_owned())), None);
    assert!(matches!(&model.start_wanted()[..], [Effect::Play(_, Target::Friend(code))] if code == "+Kq3xV8t"));
    assert_eq!((model.code.text().as_str(), model.pressed(Id::CodeJoin)), ("+Kq3xV8t", Press::In));
}

#[test]
fn the_first_start_needs_a_name_and_no_address() {
    let mut model = Model::new(Found { name: None, server: None, ..found(Some(42)) }, Some(Target::Menu), None);
    assert!(model.start_wanted().is_empty());
    assert!(!model.can_finish());
    type_in(&mut model, Id::Name, "  ");
    assert!(press(&mut model, Id::Done).is_empty());
    type_in(&mut model, Id::Name, "Ana");
    let effects = press(&mut model, Id::Done);
    assert_eq!(effects, [saved(Some("Ana"), None), Effect::Play(1, Target::Menu)]);
    assert!(model.asking.is_none());
}

#[test]
fn an_address_is_changed_and_an_old_answer_dropped() {
    let mut model = ready();
    press(&mut model, Id::Server);
    type_in(&mut model, Id::Address, " other.example.net ");
    assert_eq!(press(&mut model, Id::Done), [saved(None, Some("other.example.net"))]);
    assert_eq!(model.server_line().text, "Asking the server");
    model.take(playing(5, 42));
    assert_eq!(model.server_line().text, "Asking the server");

    press(&mut model, Id::Server);
    type_in(&mut model, Id::Address, "");
    assert_eq!(press(&mut model, Id::Done), [saved(None, None)]);
    assert_eq!(model.join_text(), "Add server");
    assert!(model.press(Id::Join, &mut never).is_empty());
    assert!(model.asking.is_some());
}

#[test]
fn someone_elses_game_turns_the_buttons_off_until_it_closes() {
    let mut model = ready();
    model.take(News::GameOpen(true));
    assert_eq!((model.pressed(Id::Join), model.pressed(Id::Open)), (Press::Off, Press::Off));
    model.take(News::GameOpen(false));
    assert_eq!(model.pressed(Id::Join), Press::Up);
    press_play(&mut model, Id::Join);
    // The job holds the game's lock itself when it starts.
    model.take(News::GameOpen(true));
    assert!(model.game.is_none());
}

#[test]
fn tab_goes_around_everything_that_can_be_pressed() {
    let font = Font::load();
    let model = ready();
    let mut hand = Hand::default();
    let mut seen = Vec::new();
    for _ in 0..8 {
        hand.focus = Scene::new(&model, &hand, &font).next_focus(false);
        seen.extend(hand.focus);
    }
    let around = [Id::Join, Id::Open, Id::Host, Id::Code, Id::Server, Id::Saves, Id::Credits, Id::Join];
    assert_eq!(seen, around);
    assert_eq!(Scene::new(&model, &hand, &font).next_focus(true), Some(Id::Credits));
}

fn change_address(model: &mut Model, address: &str, cancel: &mut dyn FnMut() -> bool) -> Vec<Effect> {
    press(model, Id::Server);
    type_in(model, Id::Address, address);
    press_and_save(model, Id::Done, cancel)
}

#[test]
fn a_waiting_join_goes_on_to_the_new_address() {
    let mut model = ready();
    let first = press_play(&mut model, Id::Join);
    model.take(News::Play(first, PlayNews::Step(StepNews::Waiting(Waiting::Off))));
    let effects = change_address(&mut model, "other.example.net", &mut || true);
    assert_eq!(effects, [saved(None, Some("other.example.net")), Effect::Play(first + 1, Target::Server)]);

    assert_eq!(change_address(&mut model, "", &mut || true), [saved(None, None)]);
    assert_eq!((model.join_text(), model.pressed(Id::Join)), ("Add server", Press::Up));
    assert!(model.play.is_none());
}

#[test]
fn a_game_on_the_old_address_stays_there() {
    let old = Target::Friend(SERVER.to_owned());
    let mut model = ready();
    let job = press_play(&mut model, Id::Join);
    model.take(News::Play(job, PlayNews::Step(StepNews::Starting(42))));
    let effects = change_address(&mut model, "other.example.net", &mut || false);
    assert_eq!(effects, [saved(None, Some("other.example.net"))]);
    model.take(News::Play(job, PlayNews::Started));
    assert_eq!(model.game.as_ref().and_then(|game| game.target.as_ref()), Some(&old));

    let (mut model, job) = with_game_open();
    change_address(&mut model, "other.example.net", &mut never);
    model.take(News::Play(job, PlayNews::Moved(Some(Some(43)))));
    assert_eq!(model.server_line().text, "Asking the server");
    press(&mut model, Id::Act);
    let effects = model.take(News::Play(job, PlayNews::Ended));
    assert!(matches!(&effects[..], [Effect::Play(_, target)] if *target == old), "{effects:?}");

    // Asked to close before the change, it is the new address that comes next.
    for (address, joins) in [("other.example.net", true), ("", false)] {
        let (mut model, job) = with_game_open();
        model.take(News::Play(job, PlayNews::Moved(Some(Some(43)))));
        press(&mut model, Id::Act);
        change_address(&mut model, address, &mut never);
        let effects = model.take(News::Play(job, PlayNews::Ended));
        assert_eq!(matches!(&effects[..], [Effect::Play(_, Target::Server)]), joins, "{effects:?}");
    }
}

#[test]
fn a_cancelled_press_takes_its_launcher_download_along() {
    let mut model = ready();
    let job = press_play(&mut model, Id::Join);
    let progress = Progress { release: 43, done: 2 * MEGABYTE, total: 4 * MEGABYTE };
    model.take(News::Play(job, PlayNews::Step(StepNews::UpdatingLauncher(progress))));
    assert_eq!((model.pressed(Id::Join), model.pressed(Id::Open)), (Press::In, Press::Off));
    press(&mut model, Id::Join);
    assert_eq!((model.pressed(Id::Join), model.pressed(Id::Open)), (Press::Up, Press::Up));
    assert_eq!(model.bar().text, "Release 42, up to date");
}

#[test]
fn two_jobs_at_one_new_launcher_show_the_one_that_moves() {
    let (mut model, update) = opened(found(Some(42)));
    let play = press_play(&mut model, Id::Join);
    let at = |done| StepNews::UpdatingLauncher(Progress { release: 43, done: done * MEGABYTE, total: 4 * MEGABYTE });
    for done in 1..4 {
        model.take(News::Update(update, UpdateNews::Step(at(done))));
        model.take(News::Play(play, PlayNews::Step(at(0))));
        assert_eq!(model.bar().text, format!("Updating the launcher, {done} of 4 MB"));
    }
}

#[test]
fn an_emptied_code_field_still_ends_what_its_button_started() {
    let mut model = ready();
    type_in(&mut model, Id::Code, "203.0.113.31");
    press_play(&mut model, Id::CodeJoin);
    type_in(&mut model, Id::Code, "");
    assert!(press(&mut model, Id::CodeJoin).is_empty());
    assert!(model.play.is_none());
    assert!(model.press(Id::CodeJoin, &mut never).is_empty());

    type_in(&mut model, Id::Code, "203.0.113.31");
    let job = press_play(&mut model, Id::CodeJoin);
    model.take(News::Play(job, PlayNews::Started));
    model.take(News::Play(job, PlayNews::Moved(Some(None))));
    press(&mut model, Id::Act);
    type_in(&mut model, Id::Code, "");
    assert_eq!(model.pressed(Id::CodeJoin), Press::In);
    press(&mut model, Id::CodeJoin);
    assert!(model.take(News::Play(job, PlayNews::Ended)).is_empty());
}

#[test]
fn a_release_heard_of_by_a_press_is_fetched() {
    let mut model = ready();
    let job = press_play(&mut model, Id::Join);
    let effects = model.take(News::Play(job, PlayNews::Step(StepNews::Listed(listing(43)))));
    assert!(matches!(effects[..], [Effect::Update(_)]), "{effects:?}");
    assert_eq!(model.bar().text, "Release 42, looking for a newer one");
    assert!(model.take(News::Play(job, PlayNews::Step(StepNews::Starting(42)))).is_empty());
}

#[test]
fn a_full_disk_is_told_until_the_release_is_here() {
    let mut model = failed(Some(42), Trouble::DiskFull { needed: 22 * MEGABYTE, release: Some(43) });
    let job = press_play(&mut model, Id::Open);
    let effects = model.take(News::Play(job, PlayNews::Step(StepNews::Listed(listing(43)))));
    assert!(effects.is_empty(), "{effects:?}");
    assert_eq!(model.bar().text, "Disk full, free 22 MB for release 43");
    model.take(News::Play(job, PlayNews::Step(StepNews::Starting(43))));
    model.take(News::Play(job, PlayNews::Started));
    model.take(News::Play(job, PlayNews::Ended));
    assert_eq!(model.bar().text, "Release 43, up to date");
}

#[test]
fn a_trouble_names_the_release_it_came_with() {
    let mut model = ready();
    let job = press_play(&mut model, Id::Join);
    model.take(News::Play(job, PlayNews::Step(load(41, 0, 0))));
    let full = Trouble::DiskFull { needed: 22 * MEGABYTE, release: None };
    model.take(News::Play(job, PlayNews::Failed(full)));
    assert_eq!(model.bar().text, "Disk full, free 22 MB for release 41");
}

#[test]
fn a_press_with_no_connection_and_nothing_here_says_so() {
    let mut model = failed(None, Trouble::NoConnection);
    let job = press_play(&mut model, Id::Open);
    model.take(News::Play(job, PlayNews::Step(StepNews::WithoutFeed(Trouble::NoConnection))));
    model.take(News::Play(job, PlayNews::Failed(Trouble::NoRelease)));
    assert_eq!(model.bar().text, "The game is not downloaded yet");
    model.take(server_is(LookState::NotFound));
    assert_eq!(model.server_line().text, "No connection");
}

#[test]
fn a_join_wanted_at_the_start_waits_for_the_address() {
    let opened = || {
        let mut model = Model::new(Found { server: None, ..found(Some(42)) }, Some(Target::Server), None);
        assert!(model.start_wanted().is_empty());
        model
    };
    let mut model = opened();
    type_in(&mut model, Id::Address, SERVER);
    let effects = press(&mut model, Id::Done);
    assert_eq!(effects, [saved(None, Some(SERVER)), Effect::Play(1, Target::Server)]);

    for id in [Id::Done, Id::Server] {
        let mut model = opened();
        assert!(press(&mut model, id).is_empty());
        assert_eq!((model.asking, model.wanted), (None, None));
    }
}

#[test]
fn only_a_failed_restart_keeps_the_old_launcher() {
    let (mut model, play) = with_game_open();
    let effects = model.start_update();
    let [Effect::Update(update)] = effects[..] else { panic!("{effects:?}") };
    model.take(News::Update(update, UpdateNews::NewLauncher));
    model.take_problem(&Error::OutOfReach("no program for folders".to_owned()));
    assert_eq!(model.take(News::Play(play, PlayNews::Ended)), [Effect::Restart(None)]);

    let mut model = ready();
    let play = press_play(&mut model, Id::Open);
    let effects = model.take(News::Play(play, PlayNews::NewLauncher));
    assert_eq!(effects, [Effect::Restart(Some(Target::Menu))]);
    model.take_problem(&Error::UpdateFailed);
    assert_eq!((model.pressed(Id::Open), model.bar().text.as_str()), (Press::Up, "The new launcher does not run"));
}

#[test]
fn a_code_kept_through_a_restart_is_not_pressed() {
    let mut model = Model::new(found(Some(42)), Some(Target::Menu), Some("203.0.113."));
    assert!(matches!(model.start_wanted()[..], [Effect::Play(_, Target::Menu)]));
    assert_eq!(model.code.text(), "203.0.113.");
}

#[test]
fn what_cannot_be_saved_is_asked_again() {
    let full = Error::DiskFull { needed: 0, folder: "launcher".into() };
    let mut model = Model::new(Found { name: None, server: None, ..found(Some(42)) }, Some(Target::Menu), None);
    type_in(&mut model, Id::Name, "Ana");
    assert_eq!(model.press(Id::Done, &mut never), [saved(Some("Ana"), None)]);
    model.take_problem(&full);
    assert_eq!((model.asking, model.bar().text.as_str()), (Some(Asking::First), "Disk full, no room"));
    assert_eq!(press(&mut model, Id::Done), [saved(Some("Ana"), None), Effect::Play(1, Target::Menu)]);

    let mut model = ready();
    press(&mut model, Id::Server);
    type_in(&mut model, Id::Address, "other.example.net");
    model.press(Id::Done, &mut never);
    model.take_problem(&full);
    assert_eq!((model.asking, model.server.as_deref()), (Some(Asking::Server), Some(SERVER)));
    press(&mut model, Id::Server);
    assert_eq!((model.server_line().text.as_str(), model.bar().text.as_str()), ("2 playing", "Release 42, up to date"));
}

#[test]
fn what_this_pc_refuses_hides_no_trouble_with_the_release() {
    let mut model = failed(Some(42), Trouble::DiskFull { needed: 22 * MEGABYTE, release: Some(43) });
    let before = model.bar();
    model.take_problem(&Error::OutOfReach("no program for folders".to_owned()));
    assert_eq!(model.bar().act, None);
    press(&mut model, Id::Credits);
    assert_eq!(model.bar(), before);
}

#[test]
fn a_press_that_failed_is_not_told_after_what_failed_is_here() {
    let update_to_43 = |model: &mut Model| {
        let effects = model.start_update();
        let [Effect::Update(update)] = effects[..] else { panic!("{effects:?}") };
        model.take(News::Update(update, UpdateNews::Step(StepNews::Listed(listing(43)))));
        model.take(News::Update(update, UpdateNews::Step(load(43, 14, 31))));
        model.take(News::Update(update, UpdateNews::Done(43)));
    };
    let full = Trouble::DiskFull { needed: MEGABYTE, release: Some(41) };
    for trouble in [Trouble::NoConnection, Trouble::Busy, Trouble::ServerRunsOther, full] {
        let mut model = ready();
        let job = press_play(&mut model, Id::Join);
        model.take(News::Play(job, PlayNews::Failed(trouble)));
        update_to_43(&mut model);
        assert_eq!(model.bar().text, "Release 43, up to date");
    }
    let mut model = ready();
    let job = press_play(&mut model, Id::Join);
    model.take(News::Play(job, PlayNews::Failed(Trouble::GameBroken)));
    update_to_43(&mut model);
    assert_eq!(model.bar().act, Some(Act::OpenLog));
}

#[test]
fn a_damaged_older_release_goes_by_its_own_number() {
    let mut model = ready();
    let job = press_play(&mut model, Id::Join);
    let damaged = Trouble::Damaged { release: Some(41) };
    model.take(News::Play(job, PlayNews::Step(StepNews::WithoutFeed(damaged.clone()))));
    model.take(News::Play(job, PlayNews::Failed(Trouble::NeedsNewerLauncher)));
    assert_eq!(model.bar().text, "Release 41 did not download whole");
}

#[test]
fn a_friend_who_is_up_is_not_waited_for() {
    let mut model = ready();
    type_in(&mut model, Id::Code, "203.0.113.31");
    let job = press_play(&mut model, Id::CodeJoin);
    model.take(News::Play(job, PlayNews::Step(StepNews::Waiting(Waiting::Off))));
    assert!(model.bar().problem);
    model.take(News::Play(job, PlayNews::Step(StepNews::Listed(listing(42)))));
    assert!(!model.bar().problem, "{}", model.bar().text);
}

#[test]
fn no_connection_is_over_once_a_press_got_the_release() {
    let (mut model, update) = opened(found(None));
    model.take(News::Update(update, UpdateNews::Step(StepNews::Listed(listing(43)))));
    let job = press_play(&mut model, Id::Open);
    model.take(News::Play(job, PlayNews::Step(StepNews::Listed(listing(43)))));
    model.take(News::Update(update, UpdateNews::Failed(Trouble::NoConnection)));
    for step in [load(43, 30, 31), StepNews::Starting(43)] {
        model.take(News::Play(job, PlayNews::Step(step)));
    }
    model.take(News::Play(job, PlayNews::Started));
    assert!(model.take(News::Play(job, PlayNews::Ended)).is_empty());
    assert_eq!(model.bar().text, "Release 43, up to date");
}
