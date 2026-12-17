//! The game's own font, at the one size the window uses. Widths are in the window's units, before any scaling.

use std::cell::RefCell;
use std::collections::HashMap;
use std::rc::Rc;

use ab_glyph::{Font as _, FontRef, GlyphId, PxScale, ScaleFont as _, point};
use ttf_parser::Face;
use ttf_parser::gpos::{PairAdjustment, PositioningSubtable};

pub const SIZE: f32 = 18.0;
pub const LINE: f32 = 24.0;
const ELLIPSIS: char = '…';
/// Letters go to quarters of a pixel, since whole ones space them unevenly.
const STEPS: f32 = 4.0;

/// How much of each pixel a letter covers, and where its box starts from the letter's origin.
pub struct Shape {
    pub left: i32,
    pub top: i32,
    pub width: usize,
    pub cover: Vec<f32>,
}

type Lines = Rc<[String]>;

pub struct Font {
    font: FontRef<'static>,
    /// Which letters stand closer together. The other reader of this font does not know this kind of table.
    pairs: Vec<PairAdjustment<'static>>,
    shapes: RefCell<HashMap<(GlyphId, u32, i32), Rc<Shape>>>,
    /// The lines of each text wrapped so far. A long list of notes is laid out at every move of the pointer.
    wrapped: RefCell<HashMap<(String, u32), Lines>>,
}

impl Font {
    pub fn load() -> Self {
        let file: &'static [u8] = include_bytes!("../assets/font.ttf");
        let font = FontRef::try_from_slice(file).expect("the font built in is whole");
        let face = Face::parse(file, 0).expect("the font built in is whole");
        let places = face.tables().gpos.into_iter().flat_map(|places| places.lookups);
        let tables = places.flat_map(|lookup| lookup.subtables.into_iter::<PositioningSubtable>());
        let pairs =
            tables.filter_map(|table| if let PositioningSubtable::Pair(pairs) = table { Some(pairs) } else { None });
        let pairs = pairs.collect();
        Self { font, pairs, shapes: RefCell::default(), wrapped: RefCell::default() }
    }

    /// How much farther right than its own width a letter puts the next one, in the font's units.
    fn kern(&self, letter: GlyphId, next: GlyphId) -> f32 {
        let (letter, next) = (ttf_parser::GlyphId(letter.0), ttf_parser::GlyphId(next.0));
        let by_pair =
            self.pairs.iter().filter(|pairs| pairs.coverage().contains(letter)).filter_map(|pairs| match pairs {
                PairAdjustment::Format1 { coverage, sets } => sets.get(coverage.get(letter)?)?.get(next),
                PairAdjustment::Format2 { classes, matrix, .. } => {
                    matrix.get((classes.0.get(letter), classes.1.get(next)))
                }
            });
        by_pair.map(|(first, _)| f32::from(first.x_advance)).sum()
    }

    /// Each letter with how far right of the text's start it goes, and where the text ends, at a size in pixels.
    fn places(&self, text: &str, pixels: f32) -> (Vec<(GlyphId, f32)>, f32) {
        let unit = pixels / self.font.units_per_em().unwrap_or(1000.0);
        let mut right = 0.0;
        let mut places: Vec<(GlyphId, f32)> = Vec::with_capacity(text.len());
        for glyph in text.chars().map(|letter| self.font.glyph_id(letter)) {
            if let Some((before, _)) = places.last() {
                right += self.kern(*before, glyph) * unit;
            }
            places.push((glyph, right));
            right += self.font.h_advance_unscaled(glyph) * unit;
        }
        (places, right)
    }

    /// The font's height counts from its highest to its lowest line, and a size in a stylesheet does not.
    fn scale(&self, pixels: f32) -> PxScale {
        let units = self.font.units_per_em().unwrap_or(1000.0);
        PxScale::from(pixels * self.font.height_unscaled() / units)
    }

    /// How far below the top of a line its letters stand.
    pub fn baseline(&self) -> f32 {
        let font = self.font.as_scaled(self.scale(SIZE));
        (LINE + font.ascent() + font.descent()) / 2.0
    }

    pub fn width(&self, text: &str) -> f32 {
        self.places(text, SIZE).1
    }

    /// Each letter's shape with the pixel it goes to, for a text that starts at this place.
    pub fn shapes(&self, text: &str, pixels: f32, start: f32) -> Vec<(i32, Rc<Shape>)> {
        let shape = |(glyph, right): (GlyphId, f32)| {
            let steps = ((start + right) * STEPS).round() as i32;
            (steps.div_euclid(STEPS as i32), self.shape(glyph, pixels, steps.rem_euclid(STEPS as i32)))
        };
        self.places(text, pixels).0.into_iter().map(shape).collect()
    }

    fn shape(&self, glyph: GlyphId, pixels: f32, step: i32) -> Rc<Shape> {
        let draw = || {
            let corner = point(step as f32 / STEPS, 0.0);
            let Some(outline) = self.font.outline_glyph(glyph.with_scale_and_position(self.scale(pixels), corner))
            else {
                return Shape { left: 0, top: 0, width: 1, cover: Vec::new() };
            };
            let bounds = outline.px_bounds();
            let width = bounds.width() as usize;
            let mut cover = vec![0.0; width * bounds.height() as usize];
            outline.draw(|x, y, part| cover[y as usize * width + x as usize] = part.min(1.0));
            Shape { left: bounds.min.x as i32, top: bounds.min.y as i32, width, cover }
        };
        self.shapes.borrow_mut().entry((glyph, pixels.to_bits(), step)).or_insert_with(|| Rc::new(draw())).clone()
    }

    /// The text, cut short with an ellipsis where it is wider than this.
    pub fn fit(&self, text: &str, width: f32) -> String {
        if self.width(text) <= width {
            return text.to_owned();
        }
        let mut short = text.to_owned();
        while short.pop().is_some() {
            let cut = format!("{}{ELLIPSIS}", short.trim_end());
            if self.width(&cut) <= width {
                return cut;
            }
        }
        String::new()
    }

    /// The text in lines no wider than this. A word wider than a line is cut.
    pub fn wrap(&self, text: &str, width: f32) -> Lines {
        let key = (text.to_owned(), width.to_bits());
        self.wrapped.borrow_mut().entry(key).or_insert_with(|| self.lines(text, width).into()).clone()
    }

    fn lines(&self, text: &str, width: f32) -> Vec<String> {
        let mut lines = vec![String::new()];
        for word in text.split_whitespace() {
            let line = lines.last_mut().expect("never empty");
            let longer = if line.is_empty() { word.to_owned() } else { format!("{line} {word}") };
            if self.width(&longer) <= width {
                *line = longer;
            } else if line.is_empty() {
                *line = self.fit(word, width);
            } else {
                lines.push(self.fit(word, width));
            }
        }
        lines
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn long_text_is_wrapped_or_cut_to_its_width() {
        let font = Font::load();
        let text = "Lines have a Stops tab, and buses show their orders read-only.";
        let lines = font.wrap(text, 448.0);
        assert_eq!(*lines, ["Lines have a Stops tab, and buses show their", "orders read-only."]);
        let word = "w".repeat(200);
        assert!(font.width(&font.wrap(&word, 448.0)[0]) <= 448.0);
        assert!(font.fit(text, 200.0).ends_with('…'));
        assert!(font.width(&font.fit(text, 200.0)) <= 200.0);
        assert_eq!(font.fit("Back", 200.0), "Back");
        assert_eq!(*font.wrap("", 448.0), [""]);
    }
}
