# TikzEqt

TikzEqt is an Ubuntu-friendly rebuild of TikzEdt, the combined WYSIWYG/text
editor for editing <a href="http://www.texample.net/tikz/examples/">TikZ</a>
code. It keeps the spirit and workflow of the original TikzEdt project, but the
application is being reconstructed around Qt so it can be compiled and used
natively on Ubuntu.

The historical TikzEdt project and documentation are available at
<a href="http://www.tikzedt.org/">www.tikzedt.org</a>.

## About This Fork

The original TikzEdt application was built around Windows/WPF. TikzEqt focuses
on bringing that editor experience to Ubuntu with a native Qt interface,
retaining the important workflows: editing TikZ source, compiling with LaTeX,
previewing the rendered PDF, and gradually rebuilding the WYSIWYG overlay tools.

This repository still contains the original Windows code for reference. The
active Ubuntu port lives in `TikzEdtQt`.

## Native Ubuntu build

The historical WPF application is Windows-oriented. For Ubuntu, use the Qt port in
`TikzEdtQt`, which now has both qmake and CMake build files.

Install build dependencies:

```bash
sudo apt-get update
sudo apt-get install -y build-essential cmake pkg-config qtbase5-dev libqt5svg5-dev libpoppler-qt5-dev texlive-latex-base texlive-pictures
```

Build with CMake:

```bash
./scripts/build-ubuntu.sh
```

Run:

```bash
./build-ubuntu/TikzEqt
```

The app invokes `pdflatex` at runtime, so a working TeX Live installation must be
available in `PATH`.

## Original Components Kept

The repository still includes the historical Windows/WPF TikzEdt application.
That code remains the reference for parser-backed editing, overlay selection,
node/path tools, scopes, styles, and raster-aware coordinate transforms.

The Qt port keeps the original editor workflow:

- edit TikZ source and compile it with LaTeX;
- preview the rendered PDF beside the source;
- expose TikZ coordinates as draggable WYSIWYG handles;
- use familiar tools such as `Select/Move`, `Node`, `Edge`, `Path`, `Smooth`,
  `Bezier`, `Rect`, `Ellipse`, `Arc/Pie`, `Arc Edit`, and `Grid Tool`;
- reuse the original snippets XML and snippet thumbnails.

## New And Updated Qt Components

TikzEqt now builds as a native Ubuntu Qt application. The official binary is
`build-ubuntu/TikzEqt`.

Current Qt-side updates include:

- CMake/qmake build support and `scripts/build-ubuntu.sh`.
- LaTeX/TikZ syntax highlighting, `Ctrl+/` comment toggling, and simple
  column-style multi-line editing.
- PDF preview rendered through Poppler with zoom, fit, grid, grid step, DPI, and
  overlay visibility controls.
- WYSIWYG coordinate handles with click selection, Ctrl-click multi-selection,
  area selection, snap-to-grid, and grouped movement.
- Parser support for comments, Beamer overlay timing, and simple TikZ
  translations: `shift`, `xshift`, and `yshift`.
- Implemented tools for selecting/moving, inserting nodes, creating reference
  edges, drawing paths, smooth paths, Bezier paths, rectangles, ellipses, grids,
  arcs, and arc editing.
- Snippets panel with filtering, previews, thumbnails, context actions, and
  style insertion/use actions.

## Beamer Mode

The Beamer toolbar adds a preview mode for TikZ code inside a single Beamer
frame. It supports overlay commands such as `\only`, `\uncover`, `\visible`,
`\invisible`, `\onslide`, `\alt`, related overlay environments, and direct TikZ
overlay specs like `\draw<2-> ...;`.

Beamer mode provides:

- checkbox activation;
- previous/next page buttons;
- current/total page display;
- an `All nodes` checkbox to show every editable node regardless of overlay
  timing;
- a red dashed frame around the Beamer page;
- fixed page-centered positioning so adding new drawings does not move the
  overlay coordinate system.

Dynamic overlay specs using `+` are treated conservatively as visible because
fully resolving them requires simulating Beamer's internal overlay counter.
