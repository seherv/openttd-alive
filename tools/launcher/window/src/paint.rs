//! Draws a scene into pixels, in the look of the game's own windows.

use crate::model::Press;
use crate::scene::{Align, FIELD_PAD, HEIGHT, Hand, Ink, Item, Look, NOTES_PAD, Rect, Scene, Tone, WIDTH};
use crate::text::{Font, LINE, SIZE};

type Color = u32;

const TEXT: Color = 0xe9e4d2;
const TEXT_SOFT: Color = 0xddd5bb;
const TEXT_FAINT: Color = 0xc8bfa4;
const TEXT_HINT: Color = 0xb5ac91;
const TEXT_OFF: Color = 0xa39a80;
const TEXT_MAIN_OFF: Color = 0xa9b09a;
const YELLOW: Color = 0xf0c94e;
const SHADOW: Color = 0x1d1a14;

const PANEL: Color = 0x6b6149;
const PANEL_OVER: Color = 0x786d54;
const PANEL_OFF: Color = 0x5f563f;
const PANEL_IN: Color = 0x554c37;
const STRIP: Color = 0x574e3a;
const SUNK: Color = 0x4d4534;
const FIELD: Color = 0x38321f;
const MAIN: Color = 0x3f6a35;
const MAIN_OVER: Color = 0x48783d;
const MAIN_OFF: Color = 0x46553a;
const MAIN_IN: Color = 0x355a2d;
const MAIN_IN_OVER: Color = 0x3d6534;
const AROUND: Color = 0x2b2a26;

/// The light and the dark edge of a raised thing. A sunk one has them the other way around.
type Edges = (Color, Color);
const EDGES: Edges = (0x948868, 0x3c3527);
const EDGES_BIG: Edges = (0xa69a78, 0x3c3527);
const EDGES_MAIN: Edges = (0x78a36a, 0x213a1b);
const EDGES_MAIN_OFF: Edges = (0x6d8062, 0x2c3a26);

/// Where the window's corner falls on the picture behind it.
const TITLE_CORNER: (f32, f32) = (170.0, 90.0);

struct Picture {
    width: usize,
    height: usize,
    pixels: Vec<Color>,
}

impl Picture {
    fn title() -> Self {
        let file: &[u8] = include_bytes!("../assets/title.png");
        let (width, height, bytes) = read_png(file);
        let channels = bytes.len() / (width * height);
        let color = |pixel: &[u8]| u32::from_be_bytes([0, pixel[0], pixel[1], pixel[2]]);
        Self { width, height, pixels: bytes.chunks_exact(channels).map(color).collect() }
    }

    /// The color at a place between pixels.
    fn at(&self, x: f32, y: f32) -> Color {
        let (x, y) = (x.max(0.0), y.max(0.0));
        let (left, top) = ((x as usize).min(self.width - 1), (y as usize).min(self.height - 1));
        let (right, bottom) = ((left + 1).min(self.width - 1), (top + 1).min(self.height - 1));
        let row = |y: usize| blend(self.pixels[y * self.width + left], self.pixels[y * self.width + right], x.fract());
        blend(row(top), row(bottom), y.fract())
    }
}

/// The width, the height and the bytes of a picture built into the program.
pub fn read_png(file: &[u8]) -> (usize, usize, Vec<u8>) {
    let mut reader = png::Decoder::new(std::io::Cursor::new(file)).read_info().expect("a picture built in is whole");
    let mut bytes = vec![0; reader.output_buffer_size().expect("a picture built in is small")];
    let info = reader.next_frame(&mut bytes).expect("a picture built in is whole");
    (info.width as usize, info.height as usize, bytes)
}

fn blend(under: Color, over: Color, part: f32) -> Color {
    let channel = |shift: u32| {
        let (under, over) = ((under >> shift & 0xff) as f32, (over >> shift & 0xff) as f32);
        ((under + (over - under) * part).round() as u32) << shift
    };
    channel(16) | channel(8) | channel(0)
}

/// Where the window's units fall on a surface, centered when it is larger.
#[derive(Clone, Copy, Debug, PartialEq)]
pub struct Fit {
    pub width: u32,
    pub height: u32,
    pub scale: f32,
    left: i32,
    top: i32,
}

impl Fit {
    /// Args:
    ///     wanted: Pixels for each unit on this display, less when the surface is too small for that.
    pub fn new(width: u32, height: u32, wanted: f32) -> Self {
        let scale = wanted.min(width as f32 / WIDTH).min(height as f32 / HEIGHT);
        let before = |whole: u32, used: f32| ((whole as f32 - used * scale) / 2.0).max(0.0) as i32;
        Self { width, height, scale, left: before(width, WIDTH), top: before(height, HEIGHT) }
    }

    /// The place in the window's units under a pixel.
    pub fn units(&self, x: f64, y: f64) -> (f32, f32) {
        ((x as f32 - self.left as f32) / self.scale, (y as f32 - self.top as f32) / self.scale)
    }

    fn x(&self, units: f32) -> i32 {
        self.left + (units * self.scale).round() as i32
    }

    fn y(&self, units: f32) -> i32 {
        self.top + (units * self.scale).round() as i32
    }

    /// A line one unit thick, at least one pixel.
    fn thick(&self, units: f32) -> i32 {
        (units * self.scale).round().max(1.0) as i32
    }

    fn area(&self, rect: Rect) -> Area {
        let (right, bottom) = (self.x(rect.x + rect.width), self.y(rect.y + rect.height));
        Area { left: self.x(rect.x), top: self.y(rect.y), right, bottom }
    }
}

#[derive(Clone, Copy)]
struct Area {
    left: i32,
    top: i32,
    right: i32,
    bottom: i32,
}

impl Area {
    fn within(self, other: Self) -> Self {
        Self {
            left: self.left.max(other.left),
            top: self.top.max(other.top),
            right: self.right.min(other.right),
            bottom: self.bottom.min(other.bottom),
        }
    }

    fn inset(self, by: i32) -> Self {
        Self { left: self.left + by, top: self.top + by, right: self.right - by, bottom: self.bottom - by }
    }
}

pub struct Painter {
    pub font: Font,
    title: Picture,
    /// The picture behind everything, made once for each size.
    behind: Option<(Fit, Vec<Color>)>,
}

impl Painter {
    pub fn new() -> Self {
        Self { font: Font::load(), title: Picture::title(), behind: None }
    }

    pub fn paint(&mut self, scene: &Scene, fit: Fit, pixels: &mut [Color]) {
        if self.behind.as_ref().is_none_or(|(made_for, _)| *made_for != fit) {
            self.behind = Some((fit, self.draw_behind(fit)));
        }
        if let Some((_, behind)) = &self.behind {
            pixels.copy_from_slice(behind);
        }
        let all = Area { left: 0, top: 0, right: fit.width as i32, bottom: fit.height as i32 };
        let mut brush = Brush { pixels, fit, all, clip: all, font: &self.font };
        for item in &scene.items {
            brush.item(item, &scene.hand);
        }
    }

    fn draw_behind(&self, fit: Fit) -> Vec<Color> {
        let mut pixels = vec![AROUND; (fit.width * fit.height) as usize];
        let area = fit.area(Rect::new(0.0, 0.0, WIDTH, HEIGHT));
        // Pixels that fall on whole ones of the picture stay crisp.
        let crisp = fit.scale.fract() == 0.0;
        let source = |pixel: i32, start: i32, corner: f32| {
            let units = (pixel - start) as f32 / fit.scale;
            corner + if crisp { units.floor() } else { units }
        };
        for y in area.top..area.bottom.min(fit.height as i32) {
            for x in area.left..area.right.min(fit.width as i32) {
                let color = self.title.at(source(x, area.left, TITLE_CORNER.0), source(y, area.top, TITLE_CORNER.1));
                pixels[(y * fit.width as i32 + x) as usize] = color;
            }
        }
        pixels
    }
}

struct Brush<'a> {
    pixels: &'a mut [Color],
    fit: Fit,
    all: Area,
    clip: Area,
    font: &'a Font,
}

impl Brush<'_> {
    fn item(&mut self, item: &Item, hand: &Hand) {
        let rect = item.rect;
        let over = item.id.is_some() && hand.over == item.id && hand.held.is_none_or(|held| Some(held) == item.id);
        let focus = item.id.is_some() && hand.focus == item.id;
        match &item.look {
            Look::Panel => self.raised(rect, PANEL, EDGES, 1.0),
            Look::Bar => self.raised(rect, STRIP, EDGES, 1.0),
            Look::Caption(text) => {
                self.raised(rect, STRIP, EDGES, 1.0);
                self.text_in(Rect { y: rect.y + 1.0, ..rect }, text, TEXT, Align::Middle, true);
            }
            Look::Text { text, ink, align } => self.text_in(rect, text, ink_color(*ink), *align, true),
            Look::Button { text, tone, press } => {
                self.button(rect, text, *tone, *press, over);
                if focus && hand.keys {
                    let gap = if *tone == Tone::Cell { 2 } else { 4 };
                    let edge = self.fit.thick(1.0);
                    self.frame(self.fit.area(rect).inset(edge * gap), edge, (TEXT, TEXT));
                }
            }
            Look::Field { text, caret, shift, marked, hint } => {
                self.sunk(rect, FIELD);
                if focus {
                    self.frame(self.fit.area(rect), self.fit.thick(1.0), (EDGES_BIG.0, EDGES_BIG.0));
                }
                self.clip = self.fit.area(rect).inset(self.fit.thick(2.0));
                let inside = Rect { x: rect.x + FIELD_PAD - shift, ..rect };
                if *marked {
                    let width = self.font.width(text);
                    self.fill(Rect::new(inside.x, rect.y + 4.0, width, rect.height - 8.0), MAIN);
                }
                let (said, color) = if text.is_empty() { (*hint, TEXT_HINT) } else { (text.as_str(), TEXT) };
                self.text_in(inside, said, color, Align::Left, true);
                if let Some(caret) = caret.filter(|_| !marked) {
                    let mut line = self.fit.area(Rect::new(inside.x + caret, rect.y + 6.0, 1.0, rect.height - 12.0));
                    line.right = line.left + self.fit.thick(1.0);
                    self.fill_area(line, TEXT);
                }
                self.clip = self.all;
            }
            Look::Notes { lines, scroll } => {
                self.sunk(rect, SUNK);
                self.clip = self.fit.area(rect).inset(self.fit.thick(1.0));
                let pad = NOTES_PAD;
                for line in lines {
                    let y = rect.y + 1.0 + pad.1 + line.y - scroll;
                    if y + LINE < rect.y || y > rect.y + rect.height {
                        continue;
                    }
                    let place = Rect::new(rect.x + 1.0 + pad.0, y, rect.width - 2.0 - 2.0 * pad.0, LINE);
                    self.text_in(place, &line.text, ink_color(line.ink), line.align, true);
                }
                self.clip = self.all;
            }
            Look::Track => {
                self.fill(rect, EDGES.1);
                self.fill(Rect::new(rect.x, rect.y + 1.0, rect.width - 1.0, rect.height - 2.0), SUNK);
            }
            Look::Thumb => self.raised(rect, if over { PANEL_OVER } else { PANEL }, EDGES, 1.0),
            Look::Arrow { up } => {
                self.raised(rect, if over { PANEL_OVER } else { PANEL }, EDGES, 1.0);
                self.arrow(rect, *up);
            }
            Look::Part => self.fill(rect, MAIN),
            Look::Divider => {
                self.fill(Rect { width: 1.0, ..rect }, EDGES.1);
                self.fill(Rect { x: rect.x + 1.0, width: 1.0, ..rect }, EDGES.0);
            }
        }
    }

    fn button(&mut self, rect: Rect, text: &str, tone: Tone, press: Press, over: bool) {
        // A thin button has thin edges.
        let edge = if rect.height > 40.0 { 2.0 } else { 1.0 };
        let sunk = |edges: Edges| (edges.1, edges.0);
        let text_color = match (tone, press) {
            (Tone::Main, Press::Off) => TEXT_MAIN_OFF,
            (_, Press::Off) => TEXT_OFF,
            _ => TEXT,
        };
        let plain = if edge > 1.0 { EDGES_BIG } else { EDGES };
        match (tone, press) {
            (Tone::Cell, Press::Up) if over => self.fill(rect, PANEL),
            (Tone::Cell, Press::In) => self.fill(rect, PANEL_IN),
            (Tone::Cell, _) => {}
            (Tone::Main, Press::Up) => self.raised(rect, if over { MAIN_OVER } else { MAIN }, EDGES_MAIN, edge),
            (Tone::Main, Press::Off) => self.raised(rect, MAIN_OFF, EDGES_MAIN_OFF, edge),
            (_, Press::In) => self.raised(rect, if over { MAIN_IN_OVER } else { MAIN_IN }, sunk(EDGES_MAIN), edge),
            (Tone::Plain, Press::Up) => self.raised(rect, if over { PANEL_OVER } else { PANEL }, plain, edge),
            (Tone::Plain, Press::Off) => self.raised(rect, PANEL_OFF, plain, edge),
        }
        self.text_in(rect, text, text_color, Align::Middle, press != Press::Off);
    }

    fn arrow(&mut self, rect: Rect, up: bool) {
        let area = self.fit.area(rect);
        let (middle, half) = ((area.left + area.right) / 2, self.fit.thick(4.0));
        let top = (area.top + area.bottom - half) / 2;
        for row in 0..half {
            let wide = if up { row } else { half - 1 - row };
            let line =
                Area { left: middle - wide - 1, right: middle + wide + 1, top: top + row, bottom: top + row + 1 };
            self.fill_area(line, TEXT);
        }
    }

    fn raised(&mut self, rect: Rect, color: Color, edges: Edges, edge: f32) {
        self.fill(rect, color);
        self.frame(self.fit.area(rect), self.fit.thick(edge), edges);
    }

    fn sunk(&mut self, rect: Rect, color: Color) {
        self.raised(rect, color, (EDGES.1, EDGES.0), 1.0);
    }

    /// Edges along the inside of an area, the first color at its top and left.
    fn frame(&mut self, area: Area, thick: i32, edges: Edges) {
        for step in 0..thick {
            let ring = area.inset(step);
            self.fill_area(Area { bottom: ring.top + 1, ..ring }, edges.0);
            self.fill_area(Area { right: ring.left + 1, ..ring }, edges.0);
            self.fill_area(Area { top: ring.bottom - 1, ..ring }, edges.1);
            self.fill_area(Area { left: ring.right - 1, ..ring }, edges.1);
        }
    }

    fn fill(&mut self, rect: Rect, color: Color) {
        self.fill_area(self.fit.area(rect), color);
    }

    fn fill_area(&mut self, area: Area, color: Color) {
        let area = area.within(self.clip).within(self.all);
        if area.left >= area.right {
            return;
        }
        for y in area.top..area.bottom {
            let row = (y * self.fit.width as i32) as usize;
            self.pixels[row + area.left as usize..row + area.right as usize].fill(color);
        }
    }

    /// One line of text in the middle of a rect's height.
    fn text_in(&mut self, rect: Rect, text: &str, color: Color, align: Align, shadow: bool) {
        let left = match align {
            Align::Left => rect.x,
            Align::Middle => rect.x + (rect.width - self.font.width(text)) / 2.0,
            Align::Right => rect.x + rect.width - self.font.width(text),
        };
        let baseline = self.fit.y(rect.y + (rect.height - LINE) / 2.0 + self.font.baseline());
        let letters = self.font.shapes(text, SIZE * self.fit.scale, left * self.fit.scale);
        let drop = self.fit.thick(1.0);
        let passes = [(drop, SHADOW), (0, color)];
        for (by, color) in passes.into_iter().skip(usize::from(!shadow)) {
            for (right, shape) in &letters {
                let corner = (self.fit.left + right + shape.left + by, baseline + shape.top + by);
                for (index, &cover) in shape.cover.iter().enumerate() {
                    let (x, y) = ((index % shape.width) as i32, (index / shape.width) as i32);
                    self.dab(corner.0 + x, corner.1 + y, color, cover);
                }
            }
        }
    }

    fn dab(&mut self, x: i32, y: i32, color: Color, cover: f32) {
        let clip = self.clip.within(self.all);
        if cover <= 0.0 || !(clip.left..clip.right).contains(&x) || !(clip.top..clip.bottom).contains(&y) {
            return;
        }
        let pixel = &mut self.pixels[(y * self.fit.width as i32 + x) as usize];
        *pixel = blend(*pixel, color, cover);
    }
}

fn ink_color(ink: Ink) -> Color {
    match ink {
        Ink::Normal => TEXT,
        Ink::Soft => TEXT_SOFT,
        Ink::Faint => TEXT_FAINT,
        Ink::Yellow => YELLOW,
    }
}
