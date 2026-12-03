# Exporting to Potku

**File → Export as Potku Project...** writes the project as a [Potku](https://github.com/JYU-IBA/potku) project (a
request), a directory `NAME.potku` with `NAME.request` in it, which Potku opens (File → Open request). It can be
written as:

- a `.tar.gz` or `.zip` archive, with the directory named after the project file, or
- the directory itself: choose *Potku project directories* in the dialog, or give a name ending with `.potku`. The
  request is named after the directory. An existing directory is not overwritten. The directory is written under a
  temporary name next to it and renamed when complete, so a failed export leaves nothing behind.

The contents are the same either way. The project in JaRA is not changed.

The export is for Potku's depth profiles, made with `tofe_list` and `erd_depth` from the cut files and the `tof.in`
Potku writes from the settings. Potku's simulation settings (MCERD) are Potku's defaults and are not meant to be used
as they are.

## What is exported

- **Samples and measurements**, in their order, as `Sample_NN-name` and `Measurement_NN-name` directories. Characters
  that are not allowed in file names, and dots, which separate the parts of Potku's cut file names, are replaced with
  `_` (`sample_01.asc` becomes `sample_01_asc`). The description of a measurement is kept.
- **Data**: a copy of each measurement file as Potku reads it, whole numbers only and without comment lines. A third
  column (the timing of the [angle calibration](angle-calibration.md)) is kept. Values that are not whole numbers are
  rounded and reported. Measurements whose data file cannot be read are left out.
- **Selections**, as polygons in `Data/NAME.selections`, with their colors. Recoils are ERD selections, scattered ions
  RBS selections of the incident ion scattered from the selection's element. The weight of a selection is its weight
  factor; an isotope that represents its element keeps its mass number and has its weight divided by the natural
  abundance. Potku makes the cut files (`Data/Cuts`) when the selections are saved in it, so save them in each
  measurement before making energy spectra or depth profiles.
- **Settings**: the settings of the first measurement are the request's defaults (`Default`). Measurements with the same
  settings use them, the others have their own.
  - Beam ion and energy, incident angle (Potku's target angle) and scattering angle (detector angle).
  - ToF calibration. The detector has Potku's four default foils: the ToF start foil has the material and areal
    density of the timing detector foil (as a layer of 2.25 g/cm³), the ToF stop foil is one ToF length after it and
    the energy detector is at its distance, with its window width as the first size of the rectangle (the width in
    the scattering plane, the second size being the height, 14 mm), when they are set.
  - Efficiencies, as `Detector/Efficiency_files/1H.eff` and so on, energy in MeV and efficiency. `tofe_list` reads the
    file named after a selection's element or isotope, so the curve JaRA uses for a selection of an element, that of
    its most abundant isotope, is also written under the element's name (`H.eff`).
  - Angle calibration: Potku's angle of an event is linear in the timing. The calibration is linearized so that the
    edges of the detector window keep their angles, with the window centre at the reference ToF channel. A centre that
    depends on the ToF is reported, as only its value at the reference ToF is used. The calibration is left out when the
    first depth profile of the measurement has no kinematic correction.
  - Depth profile parameters from the first depth profile of the measurement, or the defaults of new ones: density,
    stopping and output steps, maximum depth (as the number of stopping steps) and the normalization interval
    (Potku's depths for concentration scaling). An automatic maximum depth or normalization interval is found by
    calculating the profile as its tab does, which can take a while; when the profile cannot be calculated, the stored
    values are exported and this is reported.
  - The bin width of the first energy spectrum and the number of parts of the first split analysis.

Missing experimental or detector settings get Potku's defaults, and this is reported.

## What is not exported

- Reference selections, Potku has none. Their parts of the measurement (ranges of spectra and depth profiles) are not
  used.
- Physics settings. `erd_depth` uses JIBAL's stopping, and the cross section (Andersen screening by default, as in
  JaRA) and the number of iterations are Potku's global settings. Physics settings other than the defaults are
  reported.
- The material of the timing detector foil: `tofe_list` takes the foil as carbon of the same areal density. Other
  materials are reported.
- Parts of the measurement: `erd_depth` uses all events. Depth profiles using only a part are reported.
- Energy spectra, depth profiles, split analyses and reports themselves, apart from the parameters above.
- The run (fluence, charge), the target and the simulation settings: Potku's defaults.
- Notes, metadata and attached files of the project and samples.

What could not be exported as it is, is listed after the export.
