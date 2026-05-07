# tikzeqt

tikzeqt is an Ubuntu-friendly rebuild of TikzEdt, the combined WYSIWYG/text
editor for editing <a href="http://www.texample.net/tikz/examples/">TikZ</a>
code. It keeps the spirit and workflow of the original TikzEdt project, but the
application is being reconstructed around Qt so it can be compiled and used
natively on Ubuntu.

The historical TikzEdt project and documentation are available at
<a href="http://www.tikzedt.org/">www.tikzedt.org</a>.

## About This Fork

The original TikzEdt application was built around Windows/WPF. tikzeqt focuses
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
./build-ubuntu/TikzEdtQt
```

The app invokes `pdflatex` at runtime, so a working TeX Live installation must be
available in `PATH`.

tikzeqt currently supports text editing, LaTeX compilation, PDF
preview, file open/save, and a basic WYSIWYG overlay: after compiling, numeric
TikZ coordinates such as `(0,0)` and `(1.5,2)` appear as draggable handles on
the preview. Dragging a handle rewrites the corresponding coordinate in the text
editor and recompiles the preview. The preview also recompiles automatically
when the source text changes and once when the program starts. Ctrl-click
handles to select multiple vertices, or drag a rectangle over an area of the
preview to select all handles inside it. Drag any selected handle to move the
whole selection together.
The controls below the preview include:

- `Zoom +`, `Zoom -`, and `Fit`: increase/decrease preview zoom or fit the
  rendered picture to the available panel.
- `Grid`: shows/hides the overlay grid and enables/disables snap-to-grid.
- `Step`: grid spacing in TikZ centimeters. For example, `0.5 cm` restricts
  dragged vertices to multiples of `0.5`.
- `DPI`: PDF render resolution. The default is `240`, which gives a sharper
  preview than the original low-resolution 72 DPI render.

The editor includes LaTeX/TikZ syntax highlighting, `Ctrl+/` to comment or
uncomment selected lines, and a `Multi` toggle for simple column-style
multi-line editing. Enable `Multi`, select several lines, and type to insert at
the cursor column on each selected line.

The Ubuntu port also recreates the original WYSIWYG tools toolbar with
`Select/Move`, `Node`, `Edge`, `Path`, `Smooth`, `Bezier`, `Rect`, `Ellipse`,
`Arc/Pie`, `Arc Edit`, `Grid Tool`, node style, edge style, polar mode, and
absolute/relative coordinate mode. Currently implemented tools:

- `Select/Move`: select, area-select, snap, and move existing coordinates.
- `Node`: click on the preview to insert a `\node... at (...) {};` command.
- `Edge`: click existing handles to give unnamed vertices aliases such as
  `(v1)` and `(v2)`, then insert a reference-based edge like
  `\draw (v1) edge (v2);`.
- `Path`: click points to build a straight path. Existing handles are converted
  to aliases and referenced by name, while free points remain numeric
  coordinates. Right click or double click to finish and insert the `\draw`
  command.

The remaining tools are present so their Windows behavior can be ported
incrementally.

The original Windows/WPF application contains a richer overlay system with
selection, node/path tools, scopes, styles, and parser-backed editing. The Qt
port is being rebuilt from that design incrementally.
