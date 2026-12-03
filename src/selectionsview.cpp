/*

    JaRA, a program for time-of-flight elastic recoil detection analysis
    Copyright (C) 2026 Jaakko Julin

    This program is free software; you can redistribute it and/or modify
    it under the terms of the GNU General Public License as published by
    the Free Software Foundation; either version 2 of the License, or
    (at your option) any later version.

    See LICENSE.txt for the full license.

 */

#include "selectionsview.h"
#include "cutlist.h"
#include "eventstore.h"

#include <QLabel>
#include <QVBoxLayout>

SelectionsView::SelectionsView(EventStore &store, Measurement *measurement, QWidget *parent)
    : QWidget(parent), m_store(store), m_measurement(measurement) {
    auto *hint = new QLabel("Right-click selections to change, remove, copy or paste them, double-click to edit their "
                            "properties. Selections are drawn in the ToF-E histogram.");
    hint->setWordWrap(true);
    hint->setForegroundRole(QPalette::PlaceholderText);
    m_cutList = new CutList(measurement, false);
    addAction(m_cutList->copyAction());
    addAction(m_cutList->pasteAction());
    m_statusLabel = new QLabel;
    m_statusLabel->setMinimumHeight(m_statusLabel->fontMetrics().height());

    auto *layout = new QVBoxLayout(this);
    layout->addWidget(hint);
    layout->addWidget(m_cutList, 1);
    layout->addWidget(m_statusLabel);

    connect(m_cutList, &CutList::modified, this, &SelectionsView::modified);
    connect(m_cutList, &CutList::message, m_statusLabel, &QLabel::setText);
    refresh();
}

void SelectionsView::refresh() {
    m_store.countCutEvents(m_measurement);
    m_cutList->refresh();
}
