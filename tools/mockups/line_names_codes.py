"""Town codes and train letters tried on real town names, for the line names mockup (docs/ui/many-lines.md)."""
import re
import unicodedata
from collections.abc import Callable, Iterable, Iterator

SMALL_WORDS = {"de", "del", "la", "las", "los", "el", "y"}
JOINED_STARTS = ("Torre", "Villa", "Valde", "Casa", "Castro", "Canta", "Bena", "Fuente", "Monte")


def plain(text: str) -> str:
	return "".join(letter for letter in unicodedata.normalize("NFD", text) if not unicodedata.combining(letter))


def name_parts(name: str) -> list[str]:
	"""The words that count, with a joined name such as Casapelícano split in two."""
	parts: list[str] = []
	for word in re.split(r"[ \-]+", plain(name)):
		if word.lower() in SMALL_WORDS:
			continue
		start = next((start for start in JOINED_STARTS if word.startswith(start) and len(word) > len(start) + 2), None)
		parts += [word] if start is None else [start, word[len(start):]]
	return parts


def code_choices(name: str) -> Iterator[str]:
	parts = name_parts(name)
	if len(parts) == 1:
		word = parts[0]
		yield word[:2]
		yield from (word[:2] + letter for letter in word[2:])
		return
	first, second, *rest = parts
	yield first[0] + second[0]
	if rest:
		yield first[0] + second[0] + rest[0][0]
	yield from (first[0] + second[0] + letter for letter in second[1:])
	yield from (first[0] + letter + second[0] for letter in first[1:])


def letter_choices(name: str) -> Iterator[str]:
	parts = name_parts(name)
	yield from (part[0] for part in parts)
	yield from (letter for part in parts for letter in part[1:] if letter not in "aeiou")
	yield from code_choices(name)


def first_free(names: Iterable[str], choices: Callable[[str], Iterator[str]]) -> dict[str, str]:
	taken: dict[str, str] = {}
	for name in names:
		taken[next(code.upper() for code in choices(name) if code.upper() not in taken)] = name
	return taken


def town_codes(names: Iterable[str]) -> dict[str, str]:
	return first_free(names, code_choices)


def rail_letters(names: Iterable[str]) -> dict[str, str]:
	return first_free(names, letter_choices)
