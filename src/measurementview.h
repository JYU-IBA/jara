/*

    JaRA, a program for time-of-flight elastic recoil detection analysis
    Copyright (C) 2026 Jaakko Julin

    This program is free software; you can redistribute it and/or modify
    it under the terms of the GNU General Public License as published by
    the Free Software Foundation; either version 2 of the License, or
    (at your option) any later version.

    See LICENSE.txt for the full license.

 */

#ifndef JARA_MEASUREMENTVIEW_H
#define JARA_MEASUREMENTVIEW_H

#include <QList>
#include <QPointF>
#include <QWidget>

#include "project.h"

class CutList;
class EventStore;
class HistogramWidget;
class QLabel;

// Tab in the main work area where a measurement is worked with. Uses the measurement's events from the store while it
// exists, it is replaced by a new view when they are reloaded.
class MeasurementView : public QWidget {
    Q_OBJECT

public:
    MeasurementView(EventStore &store, Measurement *measurement, QWidget *parent = nullptr);
    Measurement *measurement() const { return m_measurement; }

signals:
    void modified();

public slots:
    void refreshCuts(); // After the selections changed elsewhere

private slots:
    void polygonCompleted(const QList<QPointF> &polygon);

private:
    QWidget *createToolBar();
    QWidget *createCutPanel();

    Measurement *m_measurement;
    HistogramWidget *m_histogram = nullptr;
    CutList *m_cutList = nullptr;
    QLabel *m_statusLabel = nullptr;
    QString m_hint;
};

#endif // JARA_MEASUREMENTVIEW_H
