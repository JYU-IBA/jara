/*

    JaRA, a program for time-of-flight elastic recoil detection analysis
    Copyright (C) 2026 Jaakko Julin

    This program is free software; you can redistribute it and/or modify
    it under the terms of the GNU General Public License as published by
    the Free Software Foundation; either version 2 of the License, or
    (at your option) any later version.

    See LICENSE.txt for the full license.

 */

#ifndef JARA_SELECTIONSVIEW_H
#define JARA_SELECTIONSVIEW_H

#include <QWidget>

#include "project.h"

class CutList;
class QLabel;

// Tab with the selections of a measurement and their properties, without loading its data. They are edited, removed,
// copied and pasted as in the list next to the ToF-E histogram.
class SelectionsView : public QWidget {
    Q_OBJECT

public:
    explicit SelectionsView(Measurement *measurement, QWidget *parent = nullptr);
    Measurement *measurement() const { return m_measurement; }
    void refresh(); // After the selections changed elsewhere

signals:
    void modified();

private:
    Measurement *m_measurement;
    CutList *m_cutList;
    QLabel *m_statusLabel;
};

#endif // JARA_SELECTIONSVIEW_H
