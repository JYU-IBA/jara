/*

    JaRA, a program for time-of-flight elastic recoil detection analysis
    Copyright (C) 2026 Jaakko Julin

    This program is free software; you can redistribute it and/or modify
    it under the terms of the GNU General Public License as published by
    the Free Software Foundation; either version 2 of the License, or
    (at your option) any later version.

    See LICENSE.txt for the full license.

 */

#ifndef JARA_CUTLIST_H
#define JARA_CUTLIST_H

#include <span>

#include <QHash>
#include <QList>
#include <QTreeWidget>

#include "project.h"
#include "tofedata.h"

class QAction;

// Selections copied from a measurement, with their ids there
struct CopiedCuts {
    QList<Cut> cuts;
    int dividingId = 0; // Of the copied cut that divides its measurement, 0 when none of them does
    bool isEmpty() const { return cuts.isEmpty(); }
};

// Selections in the clipboard and in drags are JSON: {"format": "jara-cuts", "version": 1, "cuts": [...],
// "dividingId": id}, cuts as in project files. dividingId is left out unless one of the cuts has it.
QByteArray cutsClipboardJson(const QList<Cut> &cuts, int dividingId);
// The usable cuts of such JSON, empty when it is not one
CopiedCuts cutsFromClipboardJson(const QByteArray &data);
CopiedCuts cutsInClipboard();
void copyCutsToClipboard(const QList<Cut> &cuts, int dividingId);

// Adds copied cuts to a measurement. When it already has selections, the user chooses whether the copied ones replace
// them or are added to them (see Measurement::addCopiedCuts()). Returns the ids of the added cuts, empty when
// canceled.
QList<int> addCopiedCuts(QWidget *parent, Measurement &measurement, const CopiedCuts &copied);

// The selections of a measurement, with a context menu to change their properties, remove, copy and paste them.
// Compact: one column with the label and the event count, as next to the ToF-E histogram. Otherwise each property in
// its own column.
class CutList : public QTreeWidget {
    Q_OBJECT

public:
    CutList(Measurement *measurement, bool compact, QWidget *parent = nullptr);
    // Event counts are shown when the events are known. Not owned, must stay valid.
    void setEvents(std::span<const ToFEEvent> events);
    void refresh(); // After the selections changed elsewhere, the current and selected ones stay so by id
    // Sorts the selections after they were added or their elements changed and makes the given ones current and
    // selected
    void sortAndSelect(int currentId, const QList<int> &selectedIds);
    QList<int> selectedRows() const; // Ascending
    int currentRow() const;
    void setCurrentRow(int row);
    // Copy and paste, with shortcuts that work within the widget the actions are added to (this list, and e.g. the
    // tab it is in)
    QAction *copyAction() const { return m_copyAction; }
    QAction *pasteAction() const { return m_pasteAction; }

signals:
    void modified();
    void currentCutChanged(int row); // -1 for none
    void selectedCutsChanged(const QList<int> &rows);
    void message(const QString &text); // E.g. "Copied 2 selections", for a status line

private:
    void showContextMenu(const QPoint &pos);
    void editCut(); // All properties of the current selection
    void changeColor();
    void resetColors(); // All selections get the colors of their elements from the preferences
    void setCutType(CutType type); // Of the selected cuts
    void setRepresentsElement(bool represents); // Of the selected cuts that can represent their element
    void setReferenceCut(int row); // Divides the measurement, -1 for none (all events)
    void removeCuts();
    void copyCuts();
    void pasteCuts();
    QList<int> selectedIds() const;

    Measurement *m_measurement;
    bool m_compact;
    std::span<const ToFEEvent> m_events;
    bool m_hasEvents = false;
    // Event counts by cut id with the polygon they were counted in, counted again only when the polygon changes
    QHash<int, std::pair<QList<QPointF>, qsizetype>> m_counts;
    QAction *m_copyAction;
    QAction *m_pasteAction;
};

#endif // JARA_CUTLIST_H
