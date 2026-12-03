# Coincidence files

File → **Import Event Data...** finds ToF-E coincidences in list-mode files (`*.evnt`), writes them as
measurement files (`*.asc`) and adds them to samples.

## List-mode files

A list-mode file has one signal per line: the ADC number, the channel and the timestamp in clock ticks. The header
with the metadata of the measurement at the beginning of the file is skipped: **Skip lines** in the list of files is
at first the number of lines before the first line that looks like a signal, exactly three integers, and can be
changed, e.g. when a line of the header happens to look like one. After the skipped lines, only lines with exactly
three integers are read, other lines are ignored and counted in the preview. Files are read in chunks and processed as
a stream, so their length is not limited by memory.

**Max events** in the list of files limits the coincidences written from a file, **All** by default. The first ones in
time order are written, and the file is read only as far as needed for them.

## Coincidence parameters

The coincidence parameters depend on the detector system and are part of the
[detector settings](settings.md#detector-settings), where **Coincidences** shows them and **Edit...** opens them. Times
are in clock ticks.

- **ToF ADC** and **E ADC**: the ADC numbers of the ToF and energy signals. Signals of other ADCs are ignored.
- **Trigger**: E or ToF. Time differences are measured from the signals of this ADC.
- **Window low** and **high**: a signal of the other ADC is in coincidence with a trigger signal when its timestamp
  minus the trigger's is inside the window (both ends included). All signals in the window are considered, the search
  is not limited to the next few lines. The window depends on the delays of the detector system and is not set at first;
  files cannot be converted without it.
- **Reorder span**: signals are put in time order in a buffer this long. A signal that comes in the file later than
  this after newer signals is dropped and counted as out of order.
- **Pairing**: when a trigger has several signals in its window, or a signal is in the window of several triggers:
  - **One-to-one, closest to the window centre** (default): each signal is used at most once. The pairs closest to
    the centre of the window are taken first.
  - **Discard ambiguous**: only triggers with a single signal in their window, which is in the window of no other
    trigger.
  - **All combinations**: every pair in the window, so a signal can appear in several events.

## The dialog

The files are listed with the `.asc` file written for each and the sample it is added to: an existing sample, or a
new name, which creates a sample. **Write to** chooses where the files are written: next to the `.evnt` files, or in
the project directory, the folder of the project file (once the project has been saved). The choice is remembered.
The written file is named after the `.evnt` file by default; double-click it in the list to change it. A name is put in
the chosen directory, `.asc` is added when it has no extension, and an absolute path is used as it is. Files go to the current sample by
default, otherwise to a new sample named after the file.

The coincidence parameters, the ADCs included, start from the chosen detector settings and can be changed in the
dialog. They are stored in the detector settings when the files are converted.

The plots show the time differences of the selected file over the window and some more on both sides: against the
ToF channel, and below that as a distribution with one bin per tick. The distribution's vertical axis follows the
bins in view; its scale (logarithmic by default) is changed from its context menu and remembered. The window is
marked in both plots, and its edges can be dragged with the mouse, which changes the window low and high. When the
window is not set, both edges are at zero: drag them to the peak of the time differences, widening the plot around the
window if the peak is not in view. The plots
are calculated again only when the window no longer fits in them, so that the zoom is kept; **Refresh Plots**
calculates them again for the current window and margin. Below the plots are the counts of signals, of pairs in the window and of
ambiguous signals, and the number of coincidences with the pairing. Long files are previewed from their beginning,
which the statistics then say; converting always reads the whole file.

**Convert** asks before overwriting existing `.asc` files. The written files have the ToF and E channels and the time
difference (ticks) in three columns, in the order of the trigger timestamps. They are added as measurements with the
chosen detector settings; a file already measured in its sample is not added again, its checksum is updated.

File → Preferences → Coincidences has the default coincidence parameters of new detector settings, and sets how much
is shown around the window (100 ticks by default), how many events are read for the preview and the scale of the
distribution.
