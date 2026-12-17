//! Where everything in the window is, as one list of items. Drawing, clicks and the Tab key all read it.

use crate::model::{Act, Asking, Id, Line, Model, Press, Trouble};
use crate::notes::{Note, credits};
use crate::text::{Font, LINE};

pub const WIDTH: f32 = 880.0;
pub const HEIGHT: f32 = 540.0;

const GAP: f32 = 8.0;
const ROW: f32 = 32.0;
const BIG: f32 = 44.0;
const CAPTION: f32 = 26.0;
const TOP: f32 = 56.0;
const SIDE: f32 = 24.0;
const LEFT_WIDTH: f32 = 296.0;
const RIGHT_WIDTH: f32 = 512.0;
const LEFT_BODY: f32 = 236.0;
const NOTES_HEIGHT: f32 = 352.0;
const SCROLL_WIDTH: f32 = 20.0;
const BAR: f32 = 30.0;
const SERVER_CELL: f32 = 90.0;
const SAVES_CELL: f32 = 142.0;
const CREDITS_CELL: f32 = 136.0;
const THUMB_LEAST: f32 = 24.0;
/// From a field's edge to its text.
pub const FIELD_PAD: f32 = 9.0;
/// How far an arrow or a notch of the wheel scrolls.
pub const SCROLL_STEP: f32 = 3.0 * LINE;
/// How far a page goes, which leaves a line of the last one in view.
pub const NOTES_PAGE: f32 = NOTES_HEIGHT - 2.0 * LINE;

#[derive(Clone, Copy, Debug, Default, PartialEq)]
pub struct Rect {
    pub x: f32,
    pub y: f32,
    pub width: f32,
    pub height: f32,
}

impl Rect {
    pub const fn new(x: f32, y: f32, width: f32, height: f32) -> Self {
        Self { x, y, width, height }
    }

    pub fn holds(&self, (x, y): (f32, f32)) -> bool {
        (self.x..self.x + self.width).contains(&x) && (self.y..self.y + self.height).contains(&y)
    }

    pub fn inset(&self, by: f32) -> Self {
        Self::new(self.x + by, self.y + by, self.width - 2.0 * by, self.height - 2.0 * by)
    }
}

#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub enum Tone {
    Main,
    Plain,
    /// A cell of the bar, with no edge of its own.
    Cell,
}

#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub enum Ink {
    Normal,
    Soft,
    Faint,
    Yellow,
}

#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub enum Align {
    Left,
    Middle,
    Right,
}

#[derive(Clone, Debug, PartialEq)]
pub struct NoteText {
    /// From the top of the notes, before scrolling.
    pub y: f32,
    pub text: String,
    pub ink: Ink,
    pub align: Align,
}

#[derive(Clone, Debug, PartialEq)]
pub enum Look {
    Panel,
    Caption(String),
    Text {
        text: String,
        ink: Ink,
        align: Align,
    },
    Button {
        text: String,
        tone: Tone,
        press: Press,
    },
    Field {
        text: String,
        /// How far right of the text's start the next letter goes, in the one field that is typed into.
        caret: Option<f32>,
        /// How far a text too long for its field is moved left, so that its caret shows.
        shift: f32,
        marked: bool,
        hint: &'static str,
    },
    Notes {
        lines: Vec<NoteText>,
        scroll: f32,
    },
    Track,
    Arrow {
        up: bool,
    },
    Thumb,
    Bar,
    /// The done part of a download.
    Part,
    Divider,
}

#[derive(Clone, Debug, PartialEq)]
pub struct Item {
    pub id: Option<Id>,
    pub rect: Rect,
    pub look: Look,
}

/// What the mouse and the keyboard are at.
#[derive(Clone, Copy, Debug, Default, PartialEq)]
pub struct Hand {
    pub over: Option<Id>,
    /// Under a mouse button that is still down.
    pub held: Option<Id>,
    pub focus: Option<Id>,
    /// Whether the keyboard moved the focus last, so that it shows.
    pub keys: bool,
    pub scroll: f32,
}

#[derive(Clone, Debug, PartialEq)]
pub struct Scene {
    pub items: Vec<Item>,
    pub hand: Hand,
    /// How far the notes can scroll.
    pub scroll_most: f32,
    /// How far they scroll for each unit the thumb moves.
    pub scroll_rate: f32,
}

impl Scene {
    pub fn new(model: &Model, hand: &Hand, font: &Font) -> Self {
        let mut scene = Self { items: Vec::new(), hand: *hand, scroll_most: 0.0, scroll_rate: 0.0 };
        scene.left(model, font);
        scene.right(model, font);
        scene.bar(model, font);
        scene
    }

    pub fn at(&self, point: (f32, f32)) -> Option<Id> {
        let item = self.items.iter().rev().find(|item| item.id.is_some() && item.rect.holds(point))?;
        item.id.filter(|_| !item.is_off())
    }

    pub fn item(&self, id: Id) -> Option<&Item> {
        self.items.iter().find(|item| item.id == Some(id))
    }

    /// The next thing the Tab key goes to, around at the end.
    pub fn next_focus(&self, back: bool) -> Option<Id> {
        // The bar is laid out from its right end.
        let place = |item: &Item| if item.rect.y < HEIGHT - BAR { 0.0 } else { item.rect.x };
        let mut items: Vec<&Item> = self.items.iter().filter(|item| item.is_stop()).collect();
        items.sort_by(|one, other| place(one).total_cmp(&place(other)));
        let stops: Vec<Id> = items.into_iter().filter_map(|item| item.id).collect();
        let here = stops.iter().position(|&id| Some(id) == self.hand.focus);
        let next = match (here, back) {
            (None, false) => 0,
            (None, true) => stops.len().checked_sub(1)?,
            (Some(here), false) => (here + 1) % stops.len(),
            (Some(here), true) => (here + stops.len() - 1) % stops.len(),
        };
        stops.get(next).copied()
    }

    fn add(&mut self, id: impl Into<Option<Id>>, rect: Rect, look: Look) {
        self.items.push(Item { id: id.into(), rect, look });
    }

    fn button(&mut self, id: Id, rect: Rect, text: &str, tone: Tone, press: Press) {
        let held = press == Press::Up && self.hand.held == Some(id) && self.hand.over == Some(id);
        let press = if held { Press::In } else { press };
        self.add(id, rect, Look::Button { text: text.to_owned(), tone, press });
    }

    fn line(&mut self, rect: Rect, line: Line, font: &Font) {
        let ink = if line.problem { Ink::Yellow } else { Ink::Soft };
        self.add(None, rect, Look::Text { text: font.fit(&line.text, rect.width), ink, align: Align::Middle });
    }

    /// A panel with its caption, and the room inside it.
    fn window(&mut self, rect: Rect, caption: &str) -> Rect {
        self.add(None, rect, Look::Panel);
        let inside = rect.inset(1.0);
        self.add(None, Rect { height: CAPTION, ..inside }, Look::Caption(caption.to_owned()));
        Rect::new(inside.x, inside.y + CAPTION, inside.width, inside.height - CAPTION).inset(GAP)
    }

    fn left(&mut self, model: &Model, font: &Font) {
        let body = self.window(Rect::new(SIDE, TOP, LEFT_WIDTH, LEFT_BODY + CAPTION + 2.0), "OpenTTD Alive");
        match model.asking {
            Some(asking) => self.questions(body, model, asking, font),
            None => self.buttons(body, model, font),
        }
    }

    fn questions(&mut self, body: Rect, model: &Model, asking: Asking, font: &Font) {
        let mut y = body.y;
        let mut question = |label: &str, id: Id, hint: &'static str| {
            let text = Look::Text { text: label.to_owned(), ink: Ink::Normal, align: Align::Left };
            self.add(None, Rect::new(body.x, y + 2.0, body.width, LINE), text);
            y += 2.0 + LINE + GAP;
            self.field(id, Rect::new(body.x, y, body.width, ROW), model, hint, font);
            y += ROW + GAP;
        };
        if asking == Asking::First {
            question("Your name in the game", Id::Name, "");
        }
        question("Server address", Id::Address, if asking == Asking::First { "You can add it later" } else { "" });
        self.line(Rect::new(body.x, y - 4.0, body.width, LINE), model.address_line(), font);

        let bottom = Rect::new(body.x, body.y + body.height - BIG, body.width, BIG);
        let press = if model.can_finish() { Press::Up } else { Press::Off };
        self.button(Id::Done, bottom, if asking == Asking::First { "Continue" } else { "Save" }, Tone::Main, press);
    }

    fn buttons(&mut self, body: Rect, model: &Model, font: &Font) {
        let row = |y: f32| Rect::new(body.x, body.y + y, body.width, BIG);
        self.button(Id::Join, row(0.0), model.join_text(), Tone::Main, model.pressed(Id::Join));
        self.line(Rect { height: LINE, ..row(BIG + GAP / 2.0) }, model.server_line(), font);
        let open = BIG + GAP + LINE + GAP / 2.0;
        self.button(Id::Open, row(open), model.open_text(), Tone::Plain, model.pressed(Id::Open));
        let host = open + BIG + GAP;
        self.button(Id::Host, row(host), model.host_text(), Tone::Plain, model.pressed(Id::Host));

        let code = Rect { height: ROW, ..row(host + BIG + GAP) };
        let join_width = 64.0;
        let field = Rect { width: code.width - join_width - GAP / 2.0, ..code };
        self.field(Id::Code, field, model, "Friend's invite code", font);
        let join = Rect { x: code.x + code.width - join_width, width: join_width, ..code };
        self.button(Id::CodeJoin, join, "Join", Tone::Plain, model.pressed(Id::CodeJoin));
    }

    fn field(&mut self, id: Id, rect: Rect, model: &Model, hint: &'static str, font: &Font) {
        let Some(field) = model.field(id) else { return };
        let caret = (self.hand.focus == Some(id)).then(|| font.width(&field.before_caret()));
        let shift = caret.map_or(0.0, |caret| (caret - (rect.width - 2.0 * FIELD_PAD - 1.0)).max(0.0));
        self.add(id, rect, Look::Field { text: field.text(), caret, shift, marked: field.is_marked(), hint });
    }

    fn right(&mut self, model: &Model, font: &Font) {
        let height = NOTES_HEIGHT + CAPTION + 2.0 * GAP + 2.0;
        let caption = if model.credits { "Credits" } else { "What is new" };
        let body = self.window(Rect::new(WIDTH - SIDE - RIGHT_WIDTH, TOP, RIGHT_WIDTH, height), caption);
        let notes = Rect { width: body.width - SCROLL_WIDTH, ..body };

        let width = notes.width - 2.0 * NOTES_PAD.0 - 2.0;
        let credits = if model.credits { credits() } else { Vec::new() };
        let (lines, long) = if model.credits {
            note_lines(&credits, width, font)
        } else if model.notes.is_empty() {
            let text = match model.feed_trouble {
                _ if model.update.is_some() => "Asking GitHub.",
                Some(Trouble::NoRelease) => "Nothing is out yet.",
                _ => "Shows once there is a connection.",
            };
            let line = NoteText { y: 2.0, text: text.to_owned(), ink: Ink::Normal, align: Align::Left };
            (vec![line], LINE)
        } else {
            note_lines(&model.notes, width, font)
        };
        let shown = NOTES_HEIGHT - 2.0;
        let whole = long + 2.0 * NOTES_PAD.1;
        self.scroll_most = (whole - shown).max(0.0);
        self.hand.scroll = self.hand.scroll.clamp(0.0, self.scroll_most);
        self.add(None, notes, Look::Notes { lines, scroll: self.hand.scroll });
        self.scroll_bar(Rect::new(notes.x + notes.width, body.y, SCROLL_WIDTH, NOTES_HEIGHT), shown / whole);
    }

    fn scroll_bar(&mut self, rect: Rect, share: f32) {
        self.add(Id::Track, rect, Look::Track);
        let inside = Rect::new(rect.x, rect.y + 1.0, rect.width - 1.0, rect.height - 2.0);
        let arrow = Rect { height: SCROLL_WIDTH, ..inside };
        let room = inside.height - 2.0 * SCROLL_WIDTH;
        self.add(Id::ScrollUp, arrow, Look::Arrow { up: true });
        self.add(Id::ScrollDown, Rect { y: arrow.y + SCROLL_WIDTH + room, ..arrow }, Look::Arrow { up: false });
        if self.scroll_most == 0.0 {
            return;
        }
        let height = (room * share).max(THUMB_LEAST).round();
        self.scroll_rate = self.scroll_most / (room - height);
        let y = arrow.y + SCROLL_WIDTH + (self.hand.scroll / self.scroll_rate).round();
        self.add(Id::Thumb, Rect { y, height, ..inside }, Look::Thumb);
    }

    fn bar(&mut self, model: &Model, font: &Font) {
        let whole = Rect::new(0.0, HEIGHT - BAR, WIDTH, BAR);
        self.add(None, whole, Look::Bar);
        let inside = whole.inset(1.0);
        let mut right = inside.x + inside.width;
        let cells = [
            (Id::Credits, CREDITS_CELL, if model.credits { "What is new" } else { "Credits" }),
            (Id::Saves, SAVES_CELL, "Saves folder"),
            (Id::Server, SERVER_CELL, if model.asking == Some(Asking::Server) { "Back" } else { "Server" }),
        ];
        for (id, width, text) in cells {
            right -= width;
            // The first questions have nothing to go back to.
            let press = if id == Id::Server && model.asking == Some(Asking::First) { Press::Off } else { Press::Up };
            let cell = Rect { x: right, width, ..inside };
            self.button(id, cell, text, Tone::Cell, press);
            self.add(None, Rect { width: 2.0, ..cell }, Look::Divider);
        }

        let bar = model.bar();
        if let Some(act) = bar.act {
            let text = match act {
                Act::TryAgain => "Try again",
                Act::OpenLog => "Open its log",
                Act::CloseAndJoin => "Close it and join",
            };
            let width = (font.width(text) + 30.0).ceil();
            right -= width;
            self.button(Id::Act, Rect { x: right, width, ..inside }, text, Tone::Main, Press::Up);
        }
        if let Some(part) = bar.part {
            let room = right - inside.x - 8.0;
            self.add(None, Rect::new(inside.x + 4.0, inside.y + 4.0, room * part.clamp(0.0, 1.0), 20.0), Look::Part);
        }
        let text = Rect { x: 13.0, width: right - 13.0 - 12.0, ..inside };
        let ink = if bar.problem { Ink::Yellow } else { Ink::Normal };
        self.add(None, text, Look::Text { text: font.fit(&bar.text, text.width), ink, align: Align::Left });
    }
}

impl Item {
    pub fn is_off(&self) -> bool {
        matches!(self.look, Look::Button { press: Press::Off, .. })
    }

    pub fn is_field(&self) -> bool {
        matches!(self.look, Look::Field { .. })
    }

    fn is_stop(&self) -> bool {
        (self.is_field() || matches!(self.look, Look::Button { .. })) && !self.is_off()
    }
}

/// The space at the sides and at the top of the notes.
pub const NOTES_PAD: (f32, f32) = (12.0, 8.0);

/// The lines of the notes with where each is, and how long they are together.
fn note_lines(notes: &[Note], width: f32, font: &Font) -> (Vec<NoteText>, f32) {
    let mut lines = Vec::new();
    let mut y = 0.0;
    for note in notes {
        let head = font.fit(&note.head, width - font.width(&note.side) - GAP);
        lines.push(NoteText { y, text: head, ink: Ink::Yellow, align: Align::Left });
        lines.push(NoteText { y, text: note.side.clone(), ink: Ink::Faint, align: Align::Right });
        y += LINE;
        for text in &note.lines {
            y += 2.0;
            for text in font.wrap(text, width).iter().cloned() {
                lines.push(NoteText { y, text, ink: Ink::Normal, align: Align::Left });
                y += LINE;
            }
            y += 2.0;
        }
        y += 12.0;
    }
    (lines, (y - 12.0).max(0.0))
}
