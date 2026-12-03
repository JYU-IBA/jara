/*

    JaRA, a program for time-of-flight elastic recoil detection analysis
    Copyright (C) 2026 Jaakko Julin

    This program is free software; you can redistribute it and/or modify
    it under the terms of the GNU General Public License as published by
    the Free Software Foundation; either version 2 of the License, or
    (at your option) any later version.

    See LICENSE.txt for the full license.

 */

#include "measurementview.h"
#include "cutlist.h"
#include "defaults.h"
#include "elementdialog.h"
#include "elements.h"
#include "histogramwidget.h"
#include "project.h"

#include <QActionGroup>
#include <QApplication>
#include <QClipboard>
#include <QColorDialog>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLabel>
#include <QListWidget>
#include <QMenu>
#include <QMessageBox>
#include <QMimeData>
#include <QSplitter>
#include <QToolBar>
#include <QVBoxLayout>

namespace {
const QString SelectHint = QStringLiteral(
        "Click to add vertices. Enter or the first vertex completes, Backspace undoes, Esc cancels.");
const QString EditHint = QStringLiteral(
        "Drag vertices or selections. Double-click an edge to add a vertex, right-click one to remove it.");

}

MeasurementView::MeasurementView(Measurement *measurement, QWidget *parent) : QWidget(parent), m_measurement(measurement) {
    auto *layout = new QVBoxLayout(this);

    QString errorMessage;
    bool loaded = false;
    if(measurement->path.isEmpty()) {
        errorMessage = "The measurement has no data file.";
    } else {
        QApplication::setOverrideCursor(Qt::WaitCursor);
        loaded = loadAscFile(measurement->path, m_events, errorMessage);
        QApplication::restoreOverrideCursor();
    }
    if(!loaded) {
        auto *label = new QLabel(QString("Could not load %1:\n%2").arg(measurement->path, errorMessage));
        label->setAlignment(Qt::AlignCenter);
        label->setWordWrap(true);
        layout->addWidget(label);
        return;
    }

    auto *infoLabel = new QLabel(QString("%1 — %2 events").arg(measurement->path).arg(m_events.size()));
    infoLabel->setTextInteractionFlags(Qt::TextSelectableByMouse);
    m_histogram = new HistogramWidget;
    m_histogram->setEvents(&m_events);
    m_histogram->setCuts(&measurement->cuts);
    m_statusLabel = new QLabel;
    m_statusLabel->setMinimumHeight(m_statusLabel->fontMetrics().height()); // Cursor info, or the hint of the mode

    auto *splitter = new QSplitter;
    splitter->addWidget(m_histogram);
    splitter->addWidget(createCutPanel());
    splitter->setStretchFactor(0, 1);
    splitter->setSizes({800, 220});

    layout->addWidget(createToolBar());
    layout->addWidget(infoLabel);
    layout->addWidget(splitter, 1);
    layout->addWidget(m_statusLabel);

    connect(m_histogram, &HistogramWidget::cursorInfoChanged, this, [this](const QString &text) {
        m_statusLabel->setText(text.isEmpty() ? m_hint : text);
    });
    connect(m_histogram, &HistogramWidget::polygonCompleted, this, &MeasurementView::polygonCompleted);
    connect(m_histogram, &HistogramWidget::cutClicked, this, [this](int index) { m_cutList->setCurrentRow(index); });
    connect(m_histogram, &HistogramWidget::cutEdited, this, [this]() {
        m_cutList->refresh(); // The event counts
        emit modified();
    });
}

QWidget *MeasurementView::createToolBar() {
    auto *toolBar = new QToolBar;
    toolBar->setToolButtonStyle(Qt::ToolButtonTextOnly);
    QAction *zoomIn = toolBar->addAction("Zoom In", m_histogram, &HistogramWidget::zoomIn);
    zoomIn->setShortcut(QKeySequence::ZoomIn);
    QAction *zoomOut = toolBar->addAction("Zoom Out", m_histogram, &HistogramWidget::zoomOut);
    zoomOut->setShortcut(QKeySequence::ZoomOut);
    // Shortcuts apply only in this tab, several measurements can be open
    for(QAction *action : {zoomIn, zoomOut}) {
        action->setShortcutContext(Qt::WidgetWithChildrenShortcut);
        addAction(action);
    }
    toolBar->addAction("Show All", m_histogram, &HistogramWidget::resetZoom);
    toolBar->addSeparator();

    auto *modes = new QActionGroup(this);
    auto addMode = [this, toolBar, modes](const QString &text, HistogramWidget::Mode mode, const QString &hint) {
        QAction *action = toolBar->addAction(text);
        action->setCheckable(true);
        modes->addAction(action);
        connect(action, &QAction::triggered, this, [this, mode, hint]() {
            m_histogram->setMode(mode);
            m_hint = hint;
            m_statusLabel->setText(hint);
            m_histogram->setFocus();
        });
        return action;
    };
    QAction *zoomMode = addMode("Zoom Box", HistogramWidget::Mode::Zoom, {});
    zoomMode->setChecked(true);
    zoomMode->setToolTip("Drag to zoom, double-click to show everything");
    addMode("Move", HistogramWidget::Mode::Move, {})->setToolTip("Drag to move the view");
    addMode("Select", HistogramWidget::Mode::Select, SelectHint);
    addMode("Edit", HistogramWidget::Mode::Edit, EditHint);
    return toolBar;
}

QWidget *MeasurementView::createCutPanel() {
    m_cutList = new CutList(m_measurement, true);
    m_cutList->setEvents(m_events);
    // Copy and paste also work with the focus on the histogram
    addAction(m_cutList->copyAction());
    addAction(m_cutList->pasteAction());

    auto *panel = new QWidget;
    auto *layout = new QVBoxLayout(panel);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->addWidget(new QLabel("Selections"));
    layout->addWidget(m_cutList);

    connect(m_cutList, &CutList::currentCutChanged, m_histogram, &HistogramWidget::setHighlightedCut);
    connect(m_cutList, &CutList::selectedCutsChanged, m_histogram, [this](const QList<int> &rows) {
        m_histogram->setSelectedCuts(rows);
        m_histogram->update();
    });
    connect(m_cutList, &CutList::modified, this, [this]() {
        m_histogram->update();
        emit modified();
    });
    connect(m_cutList, &CutList::message, m_statusLabel, &QLabel::setText);
    return panel;
}

void MeasurementView::refreshCuts() {
    if(m_cutList) {
        m_cutList->refresh();
        m_histogram->update();
    }
}

void MeasurementView::polygonCompleted(const QList<QPointF> &polygon) {
    ElementDialog dialog(0, 0, this);
    dialog.setWindowTitle("New Selection");
    dialog.setColorSelectable(QColor(), true);
    dialog.setTypeSelectable(CutType::Recoil);
    dialog.setCutPropertiesSelectable(false, std::nullopt, 1);
    if(dialog.exec() != QDialog::Accepted) {
        return; // The selection is discarded
    }
    Cut cut{m_measurement->newCutId(), dialog.z(), dialog.a(), polygon, dialog.color(), dialog.type()};
    cut.representsElement = dialog.representsElement();
    cut.abundance = dialog.abundance();
    cut.weight = dialog.weight();
    m_measurement->cuts.append(cut);
    // The first reference divides the measurement
    if(cut.type == CutType::Reference && !m_measurement->referenceCut()) {
        m_measurement->referenceCutId = cut.id;
    }
    m_cutList->sortAndSelect(cut.id, {cut.id});
    m_histogram->update();
    emit modified();
}


