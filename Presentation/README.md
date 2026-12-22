# Presentation

**Parallel Segmented File Downloader** – CS110 semester project, SEECS, NUST.
Saad Rizwan · Hafiz Muhammad Umais Amjad.

- **Open the slides:** https://claude.ai/artifact/59hei2LKpcDguVoVAknmoJ
  (press the Play button to present; click to move through each animation)
- **PDF:** open the link, press the Download button, choose PDF.
- **Every slide explained:** [Slides-Explained.md](Slides-Explained.md)

## The 13 slides

| # | Slide | What it shows |
|---|-------|---------------|
| 1 | Title | Project name, team, course |
| 2 | What we built, and why | Introduction, motivation and features in one slide |
| 3 | What it's made of | Tools and technologies: libcurl, Qt 6, SQLite, C++17, CMake, Git |
| 4 | Three layers, one flow | System architecture: user interface → main logic → file handling, and the web server |
| 5 | One download, start to finish | Flowchart with decisions and error paths |
| 6 | Ask, split, download, join | The five steps of one parallel download |
| 7 | Two parts, one contract | Work distribution |
| 8 | The app, live | Project demonstration (6 steps) |
| 9 | Built for a messy network and bad input | Reliability and error handling |
| 10 | Checked part by part, then as a whole | Testing and results |
| 11 | The SDLC, step by step | How we followed the Software Development Life Cycle |
| 12 | Next: Haul, the full product | Future work |
| 13 | Open-source release | 15 January 2027 announcement |

## Source files

[`deck/`](deck/) holds the slide source: `deck.json` (slide order and fonts),
`deck.css` (the shared style and animations) and one HTML file per slide in
`deck/slides/`. They are built for the Claude slides viewer, so open the link
above to see them with their animations.
