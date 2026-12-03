# Importing from Potku

A [Potku](https://github.com/JYU-IBA/potku) project (a request) is read from its `.request` file, in its `NAME.potku`
directory:

- **File → Open Project...** opens it as a new project, which is not saved until you save it.
- **Import...** in an open project imports it like a JaRA project, choosing which settings, samples and measurements
  to add.

The Potku project is not changed. Its measurements are referred to where they are, in
`NAME.potku/Sample_*/Measurement_*/Data/`, so the Potku project must stay in place (or be moved together with the
JaRA project file below it).

## What is imported

What Potku's `tofe_list` and `erd_depth` use for depth profiles, see also [Exporting to Potku](potku-export.md):

- **Samples and measurements**, with their names and descriptions. Unnamed samples are named by their directories
  (`Sample_01`). Measurements without a data file (`Data/*.asc`) are left out.
- **Selections** from `Data/NAME.selections`, the polygons with their colors and weight factors. ERD selections are
  recoils, RBS selections scattered ions of their scattering element. An isotope whose weight factor is 1 / its
  natural abundance, as the export writes an isotope standing for its element, stands for its element again. The cut
  files are not read: the selections are applied to the data in JaRA.
- **Settings** of the request (`Default`) and of measurements with their own settings. Equal settings are shared,
  named after the request's defaults (`Default`) or the first measurement that has them.
  - Experimental settings: beam ion and energy, incident angle (Potku's target angle). A beam ion without a mass
    number is taken as its most abundant isotope.
  - Detector settings: scattering angle (detector angle), ToF calibration, ToF length (the distance between the last
    two ToF foils, as Potku computes it) and the timing detector foil: carbon of the areal density of the first layer
    of the ToF start foil, as `tofe_list` takes it.
  - Efficiencies from `Detector/Efficiency_files`. What follows a dash in the file name is a comment, as in Potku
    (`1H-2019.eff` is of ¹H). The file of an element (`H.eff`) is the curve of its most abundant isotope, which JaRA
    uses for selections of the element.
  - Angle calibration: Potku's angle of an event is slope × timing + offset from the detector angle. The detector
    distance and window width are those of the energy detector, the foil farthest from the sample (the first size of
    a rectangle, the width in the scattering plane). The window centre is −offset / slope, the half-width keeps the
    angles at its edges, a negative slope is a reversed calibration. It applies to all ToF channels, as in Potku.
- **A depth profile** for each measurement with selections, from Potku's depth profile settings: density, stopping
  and output steps, maximum depth (number of depth steps × stopping step) and the normalization interval (depths for
  concentration scaling), set by hand, not automatic. Isotopes are kept apart, as in Potku. It includes the selections
  of Potku's latest depth profile of the measurement (`Depth_profiles/widget_depth_profile.save`), or all of them.

## What is not imported

- Physics settings: Potku's cross section and number of iterations are settings of the program. Measurements use
  JaRA's default physics settings.
- Cut files, energy spectra, composition changes, simulations and Potku's depth profile results.
- The run (fluence, charge), the target and the foils other than the ToF start foil and the energy detector.

What could not be imported as it is, is listed after the import.
