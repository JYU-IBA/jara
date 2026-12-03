# Changelog

All notable changes to JaRA are documented in this file.

The format is based on [Keep a Changelog](https://keepachangelog.com/en/1.1.0/), and JaRA uses
[Semantic Versioning](https://semver.org/spec/v2.0.0.html). Add changes under [Unreleased] as they are made;
`release_scripts/bump_version.sh` moves them under the new version.

## [Unreleased]

## [0.2.3] - 2026-12-03

### Added

- File → Export as Potku Project writes the project as a Potku project (request), as a `.tar.gz` or `.zip` archive or
  as a `NAME.potku` directory: samples, measurements with copies of their data, selections as polygons, settings,
  efficiencies, a linearized angle calibration and the parameters of the first depth profile, with an automatic maximum
  depth and normalization interval as calculated, for depth profiles with Potku's `tofe_list` and `erd_depth`. What they cannot do as JaRA does, e.g.
  reference selections and non-carbon timing foils, is listed after the export. See docs/potku-export.md.
- Potku projects (`.request`) can be opened as new projects with File → Open Project, or imported into the open
  project with Import...: samples, measurements referring to the data files in the Potku project, selections, the
  settings of Potku's `tof.in` including efficiencies and the angle calibration, and a depth profile with Potku's depth
  profile settings and selections. See docs/potku-import.md.
- Samples and measurements can be copied and pasted with Copy and Paste (Ctrl+C, Ctrl+V) in the project tree,
  within a project or to another JaRA: a pasted sample becomes a new sample, a pasted measurement is added to the current
  sample. Their analyses come along, and the settings they use unless the same settings are already in the project.
- Samples and measurements can be dragged to another JaRA, where they are copied as when pasted: a measurement goes to
  the sample it is dropped on, or to a new sample.
- Each measurement has a **Selections** item in the project tree. It opens a tab with the selections in a table
  (colour, element, type, number of events, abundance correction, weight, dividing the measurement, vertices, ToF
  edge), where they can be edited, removed, copied and pasted as in the list next to the histogram. The item can be copied and pasted or
  dragged onto another measurement, also in another window or JaRA, to copy all selections. When the measurement has
  selections, the copied ones replace them (taking the place of selections of the same element and type in spectra,
  depth profiles and split analyses) or are added to them, as the user chooses. Pasting in a selection list asks too.
  Replacing, the copied selection that divided its measurement divides this one; adding, the measurement keeps the
  selection that divides it, or gets the copied one when it had none.
- File → New Window opens another window with a project of its own, so that two projects can be open in one JaRA and
  samples and measurements dragged or copied between them. A project already open in another window is shown there,
  and is not saved over from another window. Making or opening a project when the window has one asks whether to do it in
  this window, after asking to save the changes, or in a new window. Quit closes all windows.
- **Reload Data** in the context menu of a measurement reads its data file again, e.g. after it was changed outside
  JaRA, and takes the checksum of the file as read, so that the change is not reported when the project is opened.
  The open tabs of the measurement are replaced by new ones. Converting a coincidence file again over a measurement's
  data file reloads it too.

### Changed

- Import Event Data skips the header of each coincidence file: **Skip lines** in the list of files starts at the number
  of lines before the first line that looks like a signal and can be edited. **Max events** limits the coincidences
  written from each file.
- The data file of a measurement is read once and shared by the tabs and windows using it (histogram, spectra, depth
  profiles, split analyses, calibrations), and freed when none of them is open. A changed file is not read again until
  the data is reloaded.
- The number of events in each selection is kept with the selection and saved in the project file. It is counted when
  the measurement's data is in memory, and again only when the polygon or the data changes.
- Import Event Data can write the converted files next to the coincidence files or in the project directory, and
  the name of each written file can be edited in the list.
- The ToF and E ADCs can be set in the Import Event Data dialog, as the other coincidence parameters. They were set
  only in the detector settings.
- Files attached to the project as a whole are listed last in the project tree, after the reports, instead of under
  the project information. They are added with **Add Files to Project...** in the context menu of the tree or the
  Sample menu. Attached files can be dragged between samples and the project: dropped on a sample or an item under it
  they move to that sample, dropped anywhere else to the project.
- New settings start from round values of a typical ToF-ERDA setup until File → Preferences has defaults of its own:
  beam energy 10 MeV (no incident ion), incident angle 20°, scattering angle 40°, ToF length 1 m, detector distance
  1 m and window width 10 mm. They were zero, or the minimum allowed. The ToF calibration is still not set.
- The coincidence window of new detector settings is not set at first, as it depends on the detector system. Files
  cannot be converted before it is set; in the Import Event Data dialog both of its edges start at zero and can be
  dragged to the peak of the time differences.

## [0.2.2] - 2026-11-25

### Added

- Project and settings files record the version of JaRA that saved them, in `savedWithVersion`.
- Projects count their saves, in `saveCount`, shown in the project information.
- Projects record the user name of who saved them, from the environment (`USER`, or `USERNAME` on Windows), in
  `savedBy`, shown in the project information.
- A preference for the JIBAL configuration file: the one installed with JaRA (the default), JIBAL's user
  configuration or a file chosen by the user. It takes effect when JaRA is restarted. The About dialog and
  `--check-installation` show the configuration file in use. Projects record the JIBAL version and the configuration
  file they were saved with and where it comes from, in `savedWithJibal`.

### Changed

- The version of JaRA is a semantic version, with the commits since the release and uncommitted changes as build
  metadata, e.g. `0.2.1+3.gabcdef0.dirty` instead of `v0.2.1-3-gabcdef0-dirty`.

## [0.2.1] - 2026-11-25

### Added

- Angle calibration: the centre of the window against ToF can be constant, linear, quadratic or cubic, fitted to the
  centres of the ToF slices. The slices can have equal counts or equal widths in ToF.
- Angle calibration: a minimum ToF besides the maximum, both set with draggable lines that do not cross. By default
  the range is from zero to the longest ToF of the data.
- Angle calibration: the residuals of the slice centres from the fitted centre, and χ²/ndf of the slices.

### Changed

- Angle calibration: the slices are fitted in two passes. The second uses the width and resolution of the window with
  the shift of the centre taken out, so that the shift does not widen them.
- Angle calibration: the window is drawn only over the ToF range of the fit.
- Events with a ToF outside the range of the angle calibration get no kinematic correction.
- The depth of each event is calculated on its own, in parallel, from its detected energy back through the stopping
  bins. With the kinematic correction, each event has its own kinematic factor, exit angle and cross section.
- Rutherford cross sections with the Andersen screening correction are calculated in JaRA, as JIBAL calculates them.
- Depth profiles that are out of date after a settings edit are recalculated when their tab is shown, not at once.
- The angle calibration in project files: the centre is a list of polynomial coefficients about a reference ToF, with
  the ToF range of the fit. Calibrations made with earlier versions must be made again.

## [0.2.0] - 2026-11-25

### Added

- Packages on the GitHub releases page: a Linux AppImage, a Windows zip and MSI installer and a macOS disk image.
- Build instructions for Ubuntu with its packaged libraries.

### Changed

- JaRA is licensed under the GPL v2 or later.
- Stopping is taken from the points of the stopping files without re-tabulation, interpolated linearly in energy as
  JIBAL does.
- Depths in the depth profile log are written as e15 at./cm².

## [0.1.4] - 2026-11-23

### Added

- Angle calibration tool, which fits the timing coordinate of the events, with timing smoothing, and a kinematic
  correction of each event in depth profiles, an option of each profile.
- Conversion of list-mode coincidence files (`*.evnt`) into ToF-E event files, with a plot of the time differences for
  choosing the timing window.
- Files attached to the project as a whole, and images attached to samples shown in a tab of their own.
- Areal densities of renormalized averages, also in exports.
- The application icon.
- A macOS disk image made with `release_scripts/deploy_mac.sh`.

### Changed

- Settings and preferences are grouped in group boxes, and form layouts look the same on all platforms.
- Elements and isotopes are kept in order of Z, then mass number.
- Bins and averages without events are shown as an exact 0 at.%; averages not clearly above zero as upper limits.
- New projects are saved right away, and the project directory is the default location of file dialogs.

### Removed

- The automatic mass selection, which did not work well enough.

## [0.1.3] - 2026-11-19

### Added

- Reports: a PDF of depth profiles with their average concentrations by element, the settings, the plots and split
  analyses in an appendix.
- Project information, with the project's name, notes and creation and save times.
- Duplicating settings, energy spectra, depth profiles and split analyses from their context menus.
- Selections of a depth profile can use a narrower part of the measurement.

### Changed

- Project tree items open with a click in the current tab, or in a new tab with Ctrl/Cmd-click or a middle click.
- Samples, measurements and the project information are edited in tabs of their own, and items are renamed in place.
- The zoom of depth profile plots is remembered in the project.

## [0.1.2] - 2026-11-19

### Added

- Reference selections, split analyses, and ranges of the measurement for energy spectra and depth profiles.
- A dialog for all properties of a selection, with an additional weight and natural abundances for isotopes.
- Checksums of the referenced files in projects, checked on opening, and exporting a project as an archive.
- Selection labels in depth profile plots, and legends that can be dragged to any corner.
- CSV export.
- A README and documentation.

### Changed

- Isotopes of an element are summed in depth profiles unless shown separately.
- Depth profiles are averaged over the normalization interval by default.

### Fixed

- A crash when a check box in a list or table was changed.

## [0.1.1] - 2026-11-19

First tagged version.

[Unreleased]: https://github.com/JYU-IBA/jara/compare/v0.2.3...HEAD
[0.2.3]: https://github.com/JYU-IBA/jara/compare/v0.2.2...v0.2.3
[0.2.2]: https://github.com/JYU-IBA/jara/compare/v0.2.1...v0.2.2
[0.2.1]: https://github.com/JYU-IBA/jara/compare/v0.2.0...v0.2.1
[0.2.0]: https://github.com/JYU-IBA/jara/compare/v0.1.4...v0.2.0
[0.1.4]: https://github.com/JYU-IBA/jara/compare/v0.1.3...v0.1.4
[0.1.3]: https://github.com/JYU-IBA/jara/compare/v0.1.2...v0.1.3
[0.1.2]: https://github.com/JYU-IBA/jara/compare/v0.1.1...v0.1.2
[0.1.1]: https://github.com/JYU-IBA/jara/releases/tag/v0.1.1
