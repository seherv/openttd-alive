# Station rating tooltip (2026-10-09)

- An Outstanding rating gives the statue bonus (DESIGN.md Company ratings). The tooltip's statue line keeps its label
  and gains a reason (user, 2026-10-09, picked over renaming the label "Statue or Outstanding rating"), so it still says
  truly whether a statue stands. A statue, with or without Outstanding, reads "Statue in town: yes". Outstanding with no
  statue reads "Statue in town: no, Outstanding rating", the value in green since the bonus is given. Detailed mode
  reads "Statue in town (max 10%): no, Outstanding rating, +10%", and with neither "Statue in town (max 10%): no, +0%".
- Built 2026-10-09 (jgrpp 504e50d). The max and percent parts keep JGR's format, so detailed mode reads "Statue in town (max +10%): no, Outstanding rating, +10%", and with neither "Statue in town (max +10%): no, 0%".
