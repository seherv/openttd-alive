//! The window itself: what the mouse, the keys and the jobs do to the model, and the drawing after it.

use std::ffi::OsString;
use std::num::NonZeroU32;
use std::path::{Path, PathBuf};
use std::process::{Command, Stdio};
use std::sync::Arc;
use std::time::{Duration, Instant};

use arboard::Clipboard;
use launcher_core::data::Data;
use launcher_core::error::At;
use launcher_core::launch::{Launcher, Target};
use launcher_core::{Error, update};
use softbuffer::{Context, Surface};
use winit::application::ApplicationHandler;
use winit::dpi::LogicalSize;
use winit::event::{ElementState, KeyEvent, MouseButton, MouseScrollDelta, WindowEvent};
use winit::event_loop::{ActiveEventLoop, EventLoop, OwnedDisplayHandle};
use winit::keyboard::{Key, ModifiersState, NamedKey};
use winit::window::{CursorIcon, Icon, Window, WindowId};

use crate::field::Edit;
use crate::jobs::Jobs;
use crate::model::{Answers, Asking, Effect, Found, Id, Model, News};
#[cfg(target_os = "linux")]
use crate::paint::read_png;
use crate::paint::{Fit, Painter};
use crate::scene::{FIELD_PAD, HEIGHT, Hand, Look, NOTES_PAGE, SCROLL_STEP, Scene, WIDTH};

const TITLE: &str = "OpenTTD Alive";
/// The number `build.rs` gives the icon in the program.
#[cfg(windows)]
const ICON: u16 = 1;
/// A window left open looks for a new release again when someone comes back to it after this long.
const LOOK_AGAIN: Duration = Duration::from_secs(30 * 60);

/// Args:
///     wanted: A button to press as soon as the window is open.
///     code: What to leave in the field for a friend's game.
pub fn run(launcher: Launcher, wanted: Option<Target>, code: Option<&str>) -> Result<(), String> {
    let no_window = |problem: &dyn std::fmt::Display| format!("cannot open a window, {problem}\ntry --no-window");
    let event_loop = EventLoop::<News>::with_user_event().build().map_err(|problem| no_window(&problem))?;
    let news = event_loop.create_proxy();
    let launcher = Arc::new(launcher);
    let jobs = Jobs::new(Arc::clone(&launcher), Arc::new(move |item| drop(news.send_event(item))));
    let found = Found {
        name: Data::new(&launcher.folder).player_name(),
        server: launcher.server(),
        installed: launcher.folder.installed().first().map(|release| release.head.number),
        listing: launcher.feed.last_listing(),
    };
    jobs.ask(found.server.clone());
    let mut app = App::new(launcher, jobs, Model::new(found, wanted, code));
    event_loop.run_app(&mut app).map_err(|problem| no_window(&problem))?;
    app.failed.map_or(Ok(()), |problem| Err(no_window(&problem)))
}

struct Screen {
    window: Arc<Window>,
    surface: Surface<OwnedDisplayHandle, Arc<Window>>,
    fit: Fit,
}

struct App {
    launcher: Arc<Launcher>,
    jobs: Jobs,
    model: Model,
    painter: Painter,
    hand: Hand,
    scene: Scene,
    screen: Option<Screen>,
    failed: Option<String>,
    mouse: (f32, f32),
    /// Where on the thumb the mouse took it.
    thumb_grip: f32,
    keys_down: ModifiersState,
    clipboard: Option<Clipboard>,
    /// The questions the focus was last set for.
    asked: Option<Asking>,
    looked: Instant,
}

impl App {
    fn new(launcher: Arc<Launcher>, jobs: Jobs, model: Model) -> Self {
        let painter = Painter::new();
        let hand = Hand::default();
        let scene = Scene::new(&model, &hand, &painter.font);
        let mut app = Self {
            launcher,
            jobs,
            model,
            painter,
            hand,
            scene,
            screen: None,
            failed: None,
            mouse: (-1.0, -1.0),
            thumb_grip: 0.0,
            keys_down: ModifiersState::empty(),
            clipboard: None,
            asked: None,
            looked: Instant::now(),
        };
        let mut effects = app.model.start_update();
        effects.extend(app.model.start_wanted());
        app.apply(effects);
        app
    }

    fn apply(&mut self, effects: Vec<Effect>) {
        for effect in effects {
            let done = match effect {
                Effect::Play(job, target) => {
                    self.jobs.play(job, target);
                    Ok(())
                }
                Effect::Update(job) => {
                    self.looked = Instant::now();
                    self.jobs.update(job);
                    Ok(())
                }
                Effect::Save(answers) => self.save(&answers).map(|()| {
                    self.jobs.ask(answers.server.clone());
                    let effects = self.model.take_saved(answers.server, &mut || self.jobs.cancel());
                    self.apply(effects);
                }),
                Effect::AskGameToQuit => {
                    self.jobs.ask_game_to_quit();
                    Ok(())
                }
                Effect::OpenSaves => self.open_saves(),
                Effect::OpenLog => open(&self.newest_log()),
                Effect::Restart(target) => Err(update::restart(self.arguments(target))),
            };
            if let Err(problem) = done {
                self.model.take_problem(&problem);
            }
        }
        self.refresh();
    }

    fn save(&self, answers: &Answers) -> Result<(), Error> {
        if let Some(name) = &answers.name {
            Data::new(&self.launcher.folder).set_player_name(name)?;
        }
        self.launcher.set_server(answers.server.as_deref())
    }

    /// What the next launcher needs to open as this one is now.
    fn arguments(&self, target: Option<Target>) -> Vec<OsString> {
        let mut arguments: Vec<OsString> = vec!["--folder".into(), self.launcher.folder.root.clone().into()];
        match target {
            Some(Target::Server) => arguments.push("--join".into()),
            Some(Target::Friend(friend)) => arguments.extend(["--join".into(), friend.into()]),
            Some(Target::Menu) => arguments.push("--menu".into()),
            Some(Target::Host) => arguments.push("--host".into()),
            None => {}
        }
        let code = self.model.code.text();
        if !code.is_empty() {
            arguments.extend(["--code".into(), code.into()]);
        }
        arguments
    }

    fn open_saves(&self) -> Result<(), Error> {
        let folder = Data::new(&self.launcher.folder).save_folder();
        std::fs::create_dir_all(&folder).at(&folder)?;
        open(&folder)
    }

    /// The game writes a crash log of its own when it can, which says more than what it printed.
    fn newest_log(&self) -> PathBuf {
        let is_crash_log = |path: &PathBuf| {
            let name = path.file_name().unwrap_or_default().to_string_lossy();
            name.starts_with("crash") && name.ends_with(".log")
        };
        let files = self.launcher.folder.data().read_dir().into_iter().flatten().flatten().map(|entry| entry.path());
        let written = |path: &PathBuf| path.metadata().and_then(|about| about.modified()).ok();
        let logs = files.filter(is_crash_log).chain([self.launcher.folder.game_log()]);
        logs.max_by_key(written).unwrap_or_default()
    }

    /// Build the scene again, and draw it when it changed.
    fn refresh(&mut self) {
        if self.asked != self.model.asking {
            self.asked = self.model.asking;
            self.hand.keys = false;
            self.hand.focus = match self.model.asking {
                Some(Asking::First) if self.model.name.text().is_empty() => Some(Id::Name),
                Some(_) => Some(Id::Address),
                None => None,
            };
        }
        let mut scene = Scene::new(&self.model, &self.hand, &self.painter.font);
        let over = scene.at(self.mouse);
        let focus = self.hand.focus.filter(|&id| scene.item(id).is_some());
        if over != self.hand.over || focus != self.hand.focus {
            self.hand.over = over;
            self.hand.focus = focus;
            scene = Scene::new(&self.model, &self.hand, &self.painter.font);
        }
        self.hand.scroll = scene.hand.scroll;
        if scene == self.scene {
            return;
        }
        self.scene = scene;
        if let Some(screen) = &self.screen {
            let is_field = over.and_then(|id| self.scene.item(id)).is_some_and(|item| item.is_field());
            let icon = match over {
                Some(Id::Track | Id::Thumb | Id::ScrollUp | Id::ScrollDown) | None => CursorIcon::Default,
                Some(_) if is_field => CursorIcon::Text,
                Some(_) => CursorIcon::Pointer,
            };
            screen.window.set_cursor(icon);
            screen.window.request_redraw();
        }
    }

    fn open_screen(&mut self, event_loop: &ActiveEventLoop) -> Result<(), String> {
        let attributes = Window::default_attributes()
            .with_title(TITLE)
            .with_inner_size(LogicalSize::new(WIDTH, HEIGHT))
            .with_resizable(false);
        #[cfg(windows)]
        let attributes = {
            use winit::platform::windows::{IconExtWindows, WindowAttributesExtWindows};
            let scale = event_loop.primary_monitor().map_or(1.0, |monitor| monitor.scale_factor());
            let icon = |side| Icon::from_resource(ICON, Some(LogicalSize::new(side, side).to_physical(scale))).ok();
            attributes.with_window_icon(icon(16)).with_taskbar_icon(icon(32))
        };
        #[cfg(target_os = "linux")]
        let attributes = {
            use winit::platform::{wayland, x11};
            let (width, height, icon) = read_png(include_bytes!("../assets/icon/64.png"));
            let icon = Icon::from_rgba(icon, width as u32, height as u32).map_err(|problem| problem.to_string())?;
            let attributes = attributes.with_window_icon(Some(icon));
            let named = x11::WindowAttributesExtX11::with_name(attributes, "openttd-alive", "openttd-alive");
            wayland::WindowAttributesExtWayland::with_name(named, "openttd-alive", "openttd-alive")
        };
        let window = Arc::new(event_loop.create_window(attributes).map_err(|problem| problem.to_string())?);
        let context = Context::new(event_loop.owned_display_handle()).map_err(|problem| problem.to_string())?;
        let surface = Surface::new(&context, Arc::clone(&window)).map_err(|problem| problem.to_string())?;
        let size = window.inner_size();
        let fit = Fit::new(size.width, size.height, window.scale_factor() as f32);
        window.request_redraw();
        self.screen = Some(Screen { window, surface, fit });
        Ok(())
    }

    fn draw(&mut self) -> Result<(), softbuffer::SoftBufferError> {
        let Some(screen) = &mut self.screen else { return Ok(()) };
        let (Some(width), Some(height)) = (NonZeroU32::new(screen.fit.width), NonZeroU32::new(screen.fit.height))
        else {
            return Ok(());
        };
        screen.surface.resize(width, height)?;
        let mut pixels = screen.surface.buffer_mut()?;
        self.painter.paint(&self.scene, screen.fit, &mut pixels);
        screen.window.pre_present_notify();
        pixels.present()
    }

    fn press(&mut self, id: Id) {
        if self.scene.item(id).is_none_or(|item| item.is_off()) {
            return;
        }
        if id == Id::Credits {
            self.hand.scroll = 0.0;
        }
        let jobs = &self.jobs;
        let effects = self.model.press(id, &mut || jobs.cancel());
        self.apply(effects);
    }

    fn mouse_down(&mut self) {
        let over = self.scene.at(self.mouse);
        self.hand.held = over;
        self.hand.keys = false;
        self.hand.focus = over.filter(|&id| self.scene.item(id).is_some_and(|item| item.is_field()));
        match over {
            Some(Id::ScrollUp) => self.hand.scroll -= SCROLL_STEP,
            Some(Id::ScrollDown) => self.hand.scroll += SCROLL_STEP,
            Some(id @ (Id::Thumb | Id::Track)) => {
                let thumb = self.scene.item(Id::Thumb).map(|item| item.rect).unwrap_or_default();
                self.thumb_grip = self.mouse.1 - thumb.y;
                if id == Id::Track {
                    self.hand.scroll += if self.thumb_grip < 0.0 { -NOTES_PAGE } else { NOTES_PAGE };
                }
            }
            _ => self.place_caret(),
        }
        self.refresh();
    }

    fn place_caret(&mut self) {
        let Some(item) = self.hand.focus.and_then(|id| self.scene.item(id)) else { return };
        let Look::Field { shift, .. } = item.look else { return };
        let there = self.mouse.0 - item.rect.x - FIELD_PAD + shift;
        let font = &self.painter.font;
        // The caret goes after a letter from its middle on.
        let is_before = |text: &str| {
            let without_last = text.char_indices().next_back().map_or("", |(start, _)| &text[..start]);
            (font.width(without_last) + font.width(text)) / 2.0 <= there
        };
        if let Some(field) = item.id.and_then(|id| self.model.field_mut(id)) {
            field.place_caret(is_before);
        }
    }

    fn mouse_up(&mut self) {
        let held = self.hand.held.take();
        match held {
            Some(Id::ScrollUp | Id::ScrollDown | Id::Thumb | Id::Track) | None => self.refresh(),
            Some(id) if self.scene.at(self.mouse) == Some(id) => self.press(id),
            Some(_) => self.refresh(),
        }
    }

    fn mouse_moved(&mut self) {
        if self.hand.held == Some(Id::Thumb)
            && let Some(up) = self.scene.item(Id::ScrollUp)
        {
            let top = up.rect.y + up.rect.height;
            self.hand.scroll = (self.mouse.1 - self.thumb_grip - top) * self.scene.scroll_rate;
        }
        self.refresh();
    }

    fn key(&mut self, event: &KeyEvent) {
        let field = self.hand.focus.filter(|&id| self.model.field(id).is_some());
        let (control, shift) = (self.keys_down.control_key(), self.keys_down.shift_key());
        match (&event.logical_key, field) {
            (Key::Named(NamedKey::Tab), _) => {
                self.hand.focus = self.scene.next_focus(shift);
                self.hand.keys = true;
            }
            (Key::Named(NamedKey::Enter), _) if !event.repeat => return self.enter(),
            (Key::Named(NamedKey::Space), None) if !event.repeat => {
                if let Some(id) = self.hand.focus {
                    return self.press(id);
                }
            }
            (Key::Named(NamedKey::Escape), _) if !event.repeat => return self.escape(),
            (Key::Named(NamedKey::ArrowUp), _) => self.hand.scroll -= SCROLL_STEP,
            (Key::Named(NamedKey::ArrowDown), _) => self.hand.scroll += SCROLL_STEP,
            (Key::Named(NamedKey::PageUp), _) => self.hand.scroll -= NOTES_PAGE,
            (Key::Named(NamedKey::PageDown), _) => self.hand.scroll += NOTES_PAGE,
            (Key::Named(NamedKey::Insert), Some(id)) if shift => self.paste(id),
            (Key::Character(letter), Some(id)) if control => self.shortcut(letter, id),
            (key, Some(id)) => self.type_key(key, event.text.as_deref(), id),
            _ => {}
        }
        self.refresh();
    }

    fn type_key(&mut self, key: &Key, text: Option<&str>, id: Id) {
        let edit = match key {
            Key::Named(NamedKey::ArrowLeft) => Some(Edit::Left),
            Key::Named(NamedKey::ArrowRight) => Some(Edit::Right),
            Key::Named(NamedKey::Home) => Some(Edit::Start),
            Key::Named(NamedKey::End) => Some(Edit::End),
            Key::Named(NamedKey::Backspace) => Some(Edit::RubLeft),
            Key::Named(NamedKey::Delete) => Some(Edit::RubRight),
            _ => None,
        };
        let has_letters = text.is_some_and(|text| text.chars().any(|letter| !letter.is_control()));
        match (edit, text) {
            (Some(edit), _) => self.model.change_field(id, |field| field.edit(edit)),
            (None, Some(text)) if has_letters => self.model.change_field(id, |field| field.insert(text)),
            _ => {}
        }
    }

    fn shortcut(&mut self, letter: &str, id: Id) {
        let text = self.model.field(id).map(|field| field.text()).unwrap_or_default();
        match letter.to_lowercase().as_str() {
            "a" => self.model.change_field(id, |field| field.edit(Edit::MarkAll)),
            "v" => self.paste(id),
            cut @ ("c" | "x") if self.model.field(id).is_some_and(|field| field.is_marked()) => {
                let copied = self.clipboard().is_some_and(|clipboard| clipboard.set_text(text).is_ok());
                if cut == "x" && copied {
                    self.model.change_field(id, |field| field.edit(Edit::RubLeft));
                }
            }
            _ => {}
        }
    }

    fn paste(&mut self, id: Id) {
        if let Some(text) = self.clipboard().and_then(|clipboard| clipboard.get_text().ok()) {
            self.model.change_field(id, |field| field.insert(text.trim()));
        }
    }

    /// Opened at the first use and kept, since what is copied here goes when it closes.
    fn clipboard(&mut self) -> Option<&mut Clipboard> {
        if self.clipboard.is_none() {
            self.clipboard = Clipboard::new().ok();
        }
        self.clipboard.as_mut()
    }

    fn enter(&mut self) {
        match self.hand.focus {
            Some(Id::Name) => {
                self.hand.focus = Some(Id::Address);
                self.refresh();
            }
            Some(Id::Address) => self.press(Id::Done),
            Some(Id::Code) => self.press(Id::CodeJoin),
            Some(id) => self.press(id),
            None if self.model.asking.is_some() => self.press(Id::Done),
            None => self.press(Id::Join),
        }
    }

    fn escape(&mut self) {
        if self.model.asking == Some(Asking::Server) {
            return self.press(Id::Server);
        }
        if self.model.credits {
            return self.press(Id::Credits);
        }
        if self.model.asking.is_none() {
            self.hand.focus = None;
        }
        self.refresh();
    }
}

impl ApplicationHandler<News> for App {
    fn resumed(&mut self, event_loop: &ActiveEventLoop) {
        if self.screen.is_none()
            && let Err(problem) = self.open_screen(event_loop)
        {
            self.failed = Some(problem);
            event_loop.exit();
        }
    }

    fn user_event(&mut self, _event_loop: &ActiveEventLoop, news: News) {
        let effects = self.model.take(news);
        self.apply(effects);
    }

    fn window_event(&mut self, event_loop: &ActiveEventLoop, _window: WindowId, event: WindowEvent) {
        match event {
            WindowEvent::CloseRequested => event_loop.exit(),
            WindowEvent::RedrawRequested => {
                if let Err(problem) = self.draw() {
                    self.failed = Some(problem.to_string());
                    event_loop.exit();
                }
            }
            WindowEvent::Resized(size) => {
                if let Some(screen) = &mut self.screen {
                    screen.fit = Fit::new(size.width, size.height, screen.window.scale_factor() as f32);
                    screen.window.request_redraw();
                }
            }
            WindowEvent::Focused(true) if self.looked.elapsed() > LOOK_AGAIN => {
                let effects = self.model.start_update();
                self.apply(effects);
            }
            WindowEvent::ModifiersChanged(keys) => self.keys_down = keys.state(),
            WindowEvent::KeyboardInput { event, .. } if event.state == ElementState::Pressed => self.key(&event),
            WindowEvent::CursorMoved { position, .. } => {
                if let Some(screen) = &self.screen {
                    self.mouse = screen.fit.units(position.x, position.y);
                }
                self.mouse_moved();
            }
            WindowEvent::CursorLeft { .. } if self.hand.held.is_none() => {
                self.mouse = (-1.0, -1.0);
                self.refresh();
            }
            WindowEvent::MouseInput { button: MouseButton::Left, state, .. } => match state {
                ElementState::Pressed => self.mouse_down(),
                ElementState::Released => self.mouse_up(),
            },
            WindowEvent::MouseWheel { delta, .. } => {
                let scale = self.screen.as_ref().map_or(1.0, |screen| screen.fit.scale);
                self.hand.scroll -= match delta {
                    MouseScrollDelta::LineDelta(_, lines) => lines * SCROLL_STEP,
                    MouseScrollDelta::PixelDelta(pixels) => pixels.y as f32 / scale,
                };
                self.refresh();
            }
            _ => {}
        }
    }
}

/// Open a folder or a file with the program this PC uses for it.
fn open(path: &Path) -> Result<(), Error> {
    let opener = if cfg!(windows) { "explorer" } else { "xdg-open" };
    let mut command = Command::new(opener);
    command.arg(path).stdin(Stdio::null()).stdout(Stdio::null()).stderr(Stdio::null());
    let mut opened = command.spawn().at(path)?;
    std::thread::spawn(move || opened.wait());
    Ok(())
}
