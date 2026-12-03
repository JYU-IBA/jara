/*

    JaRA, a program for time-of-flight elastic recoil detection analysis
    Copyright (C) 2026 Jaakko Julin

    This program is free software; you can redistribute it and/or modify
    it under the terms of the GNU General Public License as published by
    the Free Software Foundation; either version 2 of the License, or
    (at your option) any later version.

    See LICENSE.txt for the full license.

 */

#ifndef JARA_ENERGYSPECTRUMVIEW_H
#define JARA_ENERGYSPECTRUMVIEW_H

#include <vector>

#include <QWidget>

#include "energyspectrum.h"
#include "spectrumplotwidget.h"
#include "tofedata.h"

class EventStore;
struct EnergySpectrum;
struct Measurement;
class QDoubleSpinBox;
class QLabel;
class QListWidget;
class QListWidgetItem;
class MeasurementRangeWidget;

// Tab in the main work area showing an energy spectrum of a measurement. Uses the measurement's events from the store,
// it is replaced by a new view when they are reloaded. Changes made here recalculate the spectrum right away. Changes
// made elsewhere, to the selections or the ToF calibration, only mark the spectrum as out of date until it is
// refreshed.
class EnergySpectrumView : public QWidget {
    Q_OBJECT

public:
    EnergySpectrumView(EventStore &store, Measurement *measurement, EnergySpectrum *spectrum, QWidget *parent = nullptr);
    Measurement *measurement() const { return m_measurement; }
    EnergySpectrum *spectrum() const { return m_spectrum; }
    QString title() const; // Measurement and spectrum names, marked when out of date
    bool isStale() const { return m_stale; }

public slots:
    void recalculate();
    void checkStale(); // Call after the project has changed, also updates the selections shown

signals:
    void modified();
    void titleChanged();

private slots:
    void selectionItemChanged(QListWidgetItem *item);
    void exportSpectrum();

private:
    QWidget *createToolBar();
    QWidget *createStaleBar();
    QWidget *createSelectionPanel();
    void updateSelectionList();
    void updateCurves(SpectrumPlotWidget::ViewChange viewChange);
    void setStale(bool stale);

    Measurement *m_measurement;
    EnergySpectrum *m_spectrum;
    // Of the store, valid while the view exists: it is replaced by a new view when they are reloaded
    const std::vector<ToFEEvent> *m_events = nullptr;
    EnergySpectrumInputs m_calculatedInputs;
    EnergySpectrumResult m_result;
    bool m_stale = false;
    SpectrumPlotWidget *m_plot = nullptr;
    QDoubleSpinBox *m_binWidthSpin = nullptr;
    QListWidget *m_selectionList = nullptr;
    MeasurementRangeWidget *m_rangeWidget = nullptr;
    QWidget *m_staleBar = nullptr;
    QLabel *m_errorLabel = nullptr;
    QLabel *m_statusLabel = nullptr;
    QString m_hint;
};

#endif // JARA_ENERGYSPECTRUMVIEW_H
