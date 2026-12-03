# Selections

Open the ToF-E histogram under a measurement in the project tree. The toolbar switches between modes:

- **Zoom Box** and **Move**, as in all [plots](getting-started.md#plots)
- **Select**: click to add the vertices of a polygon. Enter or clicking the first vertex completes it, Backspace
  removes the last vertex, Esc cancels.
- **Edit**: drag vertices or whole selections, double-click an edge to add a vertex, right-click a vertex to remove it.

## Properties

A completed polygon opens the properties dialog; double-click a selection in the list (or choose **Properties...**
from its context menu) to open it again.

- **Element** and optionally the **isotope**. Without an isotope, the average mass of the natural element is used.
- **Color**, by default the colour of the element from the preferences
- **Type**:
  - **Recoil (ERD)**: recoiled target atoms
  - **Scattered (RBS)**: incident ions scattered from the target atom. They are labelled with the target atom and an
    asterisk (`Si*`), their energy is calculated with the mass of the incident ion.
  - **Reference**: not used in energy spectra or depth profiles, only to divide the measurement into parts, see
    [Split analysis](split-analysis.md). The element is optional: leave it empty for a region of the histogram
    (labelled `Ref 3` and so on), or give one (`Si (ref)`).
- **Represents the natural element**: for an isotope that occurs naturally. In depth profiles its events are
  weighted by 1 / natural abundance and the profile is labelled with the element. The abundance comes from JIBAL
  (shown in the dialog) but can be changed; the dialog shows the resulting correction.
- **Additional weight** (0–100, default 1) multiplies the weights of the selection's events in depth profiles.

## The selection list

The list next to the histogram shows the selections with their event counts. Selections are kept in order of the
element (Z), then the mass number (the element before its isotopes), recoils before scattered ions and references;
references without an element come last. Energy spectra, depth profiles, their legends and tables follow the same
order, and so do efficiency curves, stopping corrections and the elements of materials. Its context menu can change the type or
colour of several selections at once, reset all colours, remove selections, and copy and paste selections between
measurements (also with Ctrl/Cmd+C and Ctrl/Cmd+V). **Divides the Measurement** makes a selection the one that divides
the measurement in split analyses and in the ranges of spectra and profiles; it is shown in bold.

## The Selections tab

**Selections** under a measurement in the project tree opens a tab with its selections in a table: colour, element or
isotope, type, the number of events in it, the abundance correction of an isotope that represents its natural element,
the additional weight, whether it divides the measurement, the number of vertices and the ToF edge accepted in the
[ToF calibration](tof-calibration.md). The events of a selection are counted once and again only when the selection's
polygon or the data changes: editing the polygon, copying the selection to another measurement, **Reload Data**, or a
data file found changed when the project is opened. Selections without a count are counted when the tab shows them,
reading the data file if it is not in memory already and freeing it after. When the file cannot be read, the count
stays empty until **Reload Data**. The counts are saved with the selections in the project file. The context menu is
the same as in the list next to the histogram: properties (also with a double-click), colour, type, removing, copying
and pasting. Changes show in the histogram and the other tabs right away.

## Copying selections

All selections of a measurement are copied by copying or dragging its **Selections** item in the project tree:

- **Copy Selections** (or Ctrl/Cmd+C on the item), then **Paste Selections** (Ctrl/Cmd+V) on another measurement or
  any item under it. Copied selections can also be pasted in a selection list, and selections copied from a list can
  be pasted in the tree.
- Drag the **Selections** item onto another measurement or an item under it, also in another window or another JaRA.

When the measurement already has selections, JaRA asks whether the copied ones **replace** them or are **added** to
them. When they are replaced, a copied selection takes the place of an old one of the same element or isotope and type,
so that energy spectra, depth profiles and split analyses keep using it (with its accepted ToF edge); old selections
without a copied counterpart are removed, also from them. Added selections are new ones. Copied selections do not
bring ToF edges, which belong to the data they were found in.

The selection that **divides the measurement** comes along: when replacing, the copied selection that divided its own
measurement divides this one (and none does when none of the copied ones did). When adding, the selection that already
divides this measurement stays so; the copied one divides it only when none did.
