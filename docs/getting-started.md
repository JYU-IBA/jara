# Getting started

## Projects

A project (`*.json`) holds samples, their measurements and the settings of the experiment. It only refers to the data
files, which are never copied or moved. Paths inside the project's folder are stored relative to the project file,
so the folder can be moved as a whole. What a project file records about its saves is described in
[Project files](project-files.md).

The project panel on the left shows the project information first, then the settings, the samples, the reports and
last the files attached to the project as a whole.
Clicking an item, or pressing Enter, opens it in the current tab, like a link in a web browser. Ctrl-click (⌘-click on
macOS), middle-click or **Open in New Tab** in its context menu opens it in a new tab, and **+** next to the tabs or
File → New Tab adds an empty one. An item that is already open in a tab is shown there. Tabs can be dragged out into
windows of their own. Items are renamed in place in the tree: choose **Rename** in their context menu or press F2.

The project information has the project's **name**, shown in the tree and in reports (the file name when empty), its
file, when it was created and last saved, by whom and how many times, **notes**, and the files attached to the project
as a whole: **Add Files to Project...** in the context menu of the tree or the Sample menu attaches them, e.g. a
measurement plan, a log or photos, and they are listed last in the tree. Attached files can be dragged between the project and samples:
dropped on a sample or an item under it, a file moves to that sample, dropped anywhere else in the tree it moves to
the project.

- **File → New / Open / Save**. Recent projects are under File → Open Recent.
- **File → New Window** opens another window for another project, e.g. to copy samples and measurements between
  projects by dragging them or with Copy and Paste. Each window has its own project and tabs; a project that is
  already open in a window is shown there instead of being opened twice. When a window has a project, **New
  Project**, **Open Project** and **Open Recent** ask whether to make or open the other project in this window or in a new window.
  In this window, the project is replaced after asking whether to save its unsaved changes. Quit closes all windows.
- **File → Export Archive** writes the project and copies of its data files into a `.tar.gz` or `.zip`, so that it
  can be opened elsewhere.
- **File → Export as Potku Project** writes the project as a Potku project with copies of its measurements and their
  selections, as a `.tar.gz` or `.zip` archive or as a `NAME.potku` directory, see [Exporting to Potku](potku-export.md).
- **File → Open Project** also opens a Potku project (its `.request` file) as a new project, and **Import...** imports
  one into the open project, see [Importing from Potku](potku-import.md).
- When a project is opened, the files it refers to are checked against the SHA-256 checksums stored when they were
  added. Missing and changed files are reported.

## Samples and measurements

- **Sample → Add Sample**, then **Add Measurements...** to add ToF-E event files (`*.asc`) to it. Files can also be
  dropped on a sample in the tree. Measurements are named after their files without the `.asc` extension.
- **File → Import Event Data...** makes measurement files from list-mode files (`*.evnt`) and adds them to
  existing or new samples, see [Coincidence files](coincidences.md).
- **Add Files...** attaches any other files to a sample, e.g. notes or images. Double-click a file to open it in its own program.
- A sample shows its name, description, metadata entries (right-click the table to add or
  remove them) and the descriptions of its attached files.
- A measurement file has one event per line, ToF and energy in channels in the first two columns; further columns
  are ignored. The order of the lines is the order the events were measured in, which the
  [split analysis](split-analysis.md) relies on.
- Measurements can be dragged to another sample.
- **Copy** (Ctrl+C, ⌘C on macOS) in the context menu of a sample or a measurement and **Paste** (Ctrl+V) copy it
  within the project or to another project open in another JaRA. A pasted sample becomes a new sample; a pasted
  measurement is added to the current sample, or to a new sample named after its own when no sample is current. The
  measurement keeps its selections, energy spectra, depth profiles and split analyses, and refers to the same data
  file. The settings it uses come along: settings that are already in the project, the same by name and values, are
  used as they are, others are added.
- Samples and measurements can also be dragged to another window or another JaRA with another project open. They are copied as when
  pasted: a sample becomes a new sample, a measurement is added to the sample it is dropped on, or to a new sample when
  dropped elsewhere. Within a project, a dragged measurement moves to the sample it is dropped on.

A measurement shows its name, description and data file, and the experimental, detector
and physics settings assigned to it, see [Settings](settings.md). The tab also shows the beam, the angles and the exit
angle that follow from them.

## Working with a measurement

Each measurement has its **ToF-E histogram** and its **Selections** under it. Open the histogram to draw
[selections](selections.md); the Selections item lists them with their properties and copies them to other
measurements, see [Copying selections](selections.md#copying-selections). Right-click a measurement in the tree to add analyses to it:

- **Add Energy Spectrum**, see [Energy spectra](energy-spectra.md)
- **Add Depth Profile**, see [Depth profiles](depth-profiles.md)
- **Add Split Analysis**, see [Split analysis](split-analysis.md)

They appear under the measurement and are saved in the project. The data file of a measurement is read when a tab or
window needs it, once for all of them, and freed when none of them is open; a file changed outside JaRA is read again
with **Reload Data** in the context menu of the measurement, which also records the file's new checksum. **Duplicate** in their context menu makes a copy with
all of their settings under the same measurement. Depth profiles can be dragged to another measurement, which copies
them. [Reports](reports.md) collect depth profiles of several measurements into a PDF.

## Plots

All plots work the same way:

- **Zoom Box**: drag to zoom, double-click to show everything. **Move**: drag to move the view.
- The mouse wheel or a pinch zooms around the cursor, two-finger scrolling moves the view.
- The legend can be dragged to any corner.
- Right-click for the linear/logarithmic scale and the options of the plot.

## Exporting

Energy spectra, depth profiles and split analyses have an **Export...** button. The file type is chosen in the save
dialog:

- **Text (`.txt`)**: a few comment lines starting with `#` describe the data, then a `#` line with the column names and
  tab-separated values.
- **CSV (`.csv`)**: the column names (quoted) on the first row and the values, nothing else.

Energies and depths are given as the left edge, the centre and the right edge of each bin.
