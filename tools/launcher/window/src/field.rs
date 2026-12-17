//! One line of text someone types or pastes into.

#[derive(Clone, Debug, Default, PartialEq, Eq)]
pub struct Field {
    letters: Vec<char>,
    caret: usize,
    /// All of it is marked, and the next letter replaces it.
    marked: bool,
    most_bytes: usize,
}

#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub enum Edit {
    Left,
    Right,
    Start,
    End,
    RubLeft,
    RubRight,
    MarkAll,
}

impl Field {
    pub fn new(text: &str, most_bytes: usize) -> Self {
        let mut field = Self { most_bytes, ..Self::default() };
        field.insert(text);
        field
    }

    pub fn text(&self) -> String {
        self.letters.iter().collect()
    }

    pub fn before_caret(&self) -> String {
        self.letters[..self.caret].iter().collect()
    }

    pub fn is_marked(&self) -> bool {
        self.marked
    }

    /// Put text in at the caret, as much of it as there is room for. Two lines stay apart by a space.
    pub fn insert(&mut self, text: &str) {
        self.rub_marked();
        let spaced = text.chars().map(|letter| if letter.is_whitespace() { ' ' } else { letter });
        for letter in spaced.filter(|letter| !letter.is_control()) {
            if self.text().len() + letter.len_utf8() > self.most_bytes {
                return;
            }
            self.letters.insert(self.caret, letter);
            self.caret += 1;
        }
    }

    pub fn edit(&mut self, edit: Edit) {
        let was_marked = std::mem::take(&mut self.marked);
        match edit {
            Edit::RubLeft | Edit::RubRight if was_marked => {
                self.marked = true;
                self.rub_marked();
            }
            Edit::RubLeft if self.caret > 0 => {
                self.caret -= 1;
                self.letters.remove(self.caret);
            }
            Edit::RubRight if self.caret < self.letters.len() => drop(self.letters.remove(self.caret)),
            Edit::RubLeft | Edit::RubRight => {}
            Edit::Left if was_marked => self.caret = 0,
            Edit::Right if was_marked => self.caret = self.letters.len(),
            Edit::Left => self.caret = self.caret.saturating_sub(1),
            Edit::Right => self.caret = (self.caret + 1).min(self.letters.len()),
            Edit::Start => self.caret = 0,
            Edit::End => self.caret = self.letters.len(),
            Edit::MarkAll => {
                self.caret = self.letters.len();
                self.marked = !self.letters.is_empty();
            }
        }
    }

    /// Put the caret where `is_before` stops holding for the text left of it.
    pub fn place_caret(&mut self, is_before: impl Fn(&str) -> bool) {
        self.marked = false;
        let holds = |&length: &usize| is_before(&self.letters[..length].iter().collect::<String>());
        self.caret = (1..=self.letters.len()).take_while(holds).last().unwrap_or(0);
    }

    fn rub_marked(&mut self) {
        if std::mem::take(&mut self.marked) {
            self.letters.clear();
            self.caret = 0;
        }
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn letters_go_in_at_the_caret_and_a_marked_text_is_replaced() {
        let mut field = Field::new("Aa", 24);
        field.edit(Edit::Left);
        field.insert("n");
        assert_eq!((field.text(), field.before_caret()), ("Ana".into(), "An".into()));
        field.edit(Edit::RubLeft);
        field.edit(Edit::RubRight);
        assert_eq!(field.text(), "A");
        field.edit(Edit::MarkAll);
        field.insert("B\u{7}é\nc");
        assert_eq!(field.text(), "Bé c");
        field.edit(Edit::MarkAll);
        field.edit(Edit::RubRight);
        assert_eq!(field.text(), "");
        field.edit(Edit::RubLeft);
        assert_eq!(field.text(), "");
    }

    #[test]
    fn a_text_too_long_is_cut_at_a_whole_letter() {
        assert_eq!(Field::new("ñññ", 5).text(), "ññ");
    }

    #[test]
    fn a_click_puts_the_caret_between_two_letters() {
        let mut field = Field::new("abcdef", 24);
        field.place_caret(|text| text.len() <= 3);
        assert_eq!(field.before_caret(), "abc");
        field.place_caret(|_| false);
        assert_eq!(field.before_caret(), "");
    }
}
