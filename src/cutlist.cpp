/*

    JaRA, a program for time-of-flight elastic recoil detection analysis
    Copyright (C) 2026 Jaakko Julin

    This program is free software; you can redistribute it and/or modify
    it under the terms of the GNU General Public License as published by
    the Free Software Foundation; either version 2 of the License, or
    (at your option) any later version.

    See LICENSE.txt for the full license.

 */

#include "cutlist.h"
#include "colorbutton.h"
#include "defaults.h"
#include "elementdialog.h"
#include "elements.h"

#include <algorithm>

#include <QAction>
#include <QClipboard>
#include <QColorDialog>
#include <QGuiApplication>
#include <QHeaderView>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QMenu>
#include <QMessageBox>
#include <QMimeData>
#include <QPushButton>

namespace {
const QString ClipboardFormat = QStringLiteral("jara-cuts");
const QString JsonMimeType = QStringLiteral("application/json");

enum Column { LabelColumn, TypeColumn, EventsColumn, CorrectionColumn, WeightColumn, DividesColumn, VerticesColumn,
              ToFEdgeColumn, ColumnCount };

QString typeName(CutType type) {
    switch(type) {
        case CutType::Recoil:
            return QStringLiteral("Recoil (ERD)");
        case CutType::Scattered:
            return QStringLiteral("Scattered (RBS)");
        case CutType::Reference:
            return QStringLiteral("Reference");
    }
    return {};
}
}

QByteArray cutsClipboardJson(const QList<Cut> &cuts, int dividingId) {
    QJsonObject root{{"format", ClipboardFormat}, {"version", 1}, {"cuts", cutsToJson(cuts)}};
    if(dividingId > 0 && std::any_of(cuts.begin(), cuts.end(), [dividingId](const Cut &cut) { return cut.id == dividingId; })) {
        root["dividingId"] = dividingId;
    }
    return QJsonDocument(root).toJson();
}

CopiedCuts cutsFromClipboardJson(const QByteArray &data) {
    const QJsonObject root = QJsonDocument::fromJson(data).object();
    if(root["format"].toString() != ClipboardFormat) {
        return {};
    }
    CopiedCuts copied;
    copied.cuts = cutsFromJson(root["cuts"].toArray());
    copied.cuts.removeIf([](const Cut &cut) {
        return (!Elements::isKnown(cut.z) && cut.type != CutType::Reference) || cut.polygon.size() < 3;
    });
    copied.dividingId = root["dividingId"].toInt();
    return copied;
}

CopiedCuts cutsInClipboard() {
    const QMimeData *mimeData = QGuiApplication::clipboard()->mimeData();
    if(!mimeData) {
        return {};
    }
    return cutsFromClipboardJson(mimeData->hasFormat(JsonMimeType) ? mimeData->data(JsonMimeType) : mimeData->text().toUtf8());
}

void copyCutsToClipboard(const QList<Cut> &cuts, int dividingId) {
    const QByteArray json = cutsClipboardJson(cuts, dividingId);
    auto *mimeData = new QMimeData;
    mimeData->setData(JsonMimeType, json);
    mimeData->setText(QString::fromUtf8(json));
    QGuiApplication::clipboard()->setMimeData(mimeData);
}

QList<int> addCopiedCuts(QWidget *parent, Measurement &measurement, const CopiedCuts &copied) {
    const QList<Cut> &cuts = copied.cuts;
    if(cuts.isEmpty()) {
        return {};
    }
    bool replace = false;
    if(!measurement.cuts.isEmpty()) {
        QMessageBox box(QMessageBox::Question, "Paste Selections",
                        QString("%1 already has %2 selection(s). Replace them with the %3 copied selection(s), or add the "
                                "copied ones to them?")
                                .arg(measurement.name)
                                .arg(measurement.cuts.size())
                                .arg(cuts.size()),
                        QMessageBox::Cancel, parent);
        box.setInformativeText("When replaced, energy spectra, depth profiles and split analyses keep a selection of the "
                               "same element or isotope and type, which takes the place of the old one. Selections "
                               "without a copied counterpart are removed from them. The copied selection that divided "
                               "its measurement divides this one.\n\nWhen added, the selection that divides this "
                               "measurement stays so.");
        QPushButton *addButton = box.addButton("Add", QMessageBox::AcceptRole);
        QPushButton *replaceButton = box.addButton("Replace", QMessageBox::DestructiveRole);
        box.setDefaultButton(addButton);
        box.exec();
        if(box.clickedButton() == replaceButton) {
            replace = true;
        } else if(box.clickedButton() != addButton) {
            return {};
        }
    }
    return measurement.addCopiedCuts(cuts, replace, copied.dividingId);
}

CutList::CutList(Measurement *measurement, bool compact, QWidget *parent)
    : QTreeWidget(parent), m_measurement(measurement), m_compact(compact) {
    setRootIsDecorated(false);
    setUniformRowHeights(true);
    setSelectionMode(QAbstractItemView::ExtendedSelection);
    setContextMenuPolicy(Qt::CustomContextMenu);
    if(compact) {
        setColumnCount(1);
        setHeaderHidden(true);
    } else {
        setColumnCount(ColumnCount);
        setHeaderLabels({"Selection", "Type", "Events", "Abundance correction", "Weight", "Divides", "Vertices", "ToF edge"});
        headerItem()->setToolTip(CorrectionColumn, "Weight of the events of an isotope that represents its natural element "
                                                   "in depth profiles: 1 / natural abundance");
        headerItem()->setToolTip(WeightColumn, "Additional weight of the events in depth profiles");
        headerItem()->setToolTip(DividesColumn, "The selection divides the measurement into parts in split analyses and "
                                                "the ranges of energy spectra and depth profiles");
        headerItem()->setToolTip(ToFEdgeColumn, "Channel of the leading edge accepted in the ToF calibration");
        setColumnHidden(EventsColumn, true);
        setSortingEnabled(false);
    }

    m_copyAction = new QAction("Copy", this);
    m_copyAction->setShortcut(QKeySequence::Copy);
    m_pasteAction = new QAction("Paste", this);
    m_pasteAction->setShortcut(QKeySequence::Paste);
    for(QAction *action : {m_copyAction, m_pasteAction}) {
        action->setShortcutContext(Qt::WidgetWithChildrenShortcut); // Several measurements can be open
        addAction(action);
    }
    connect(m_copyAction, &QAction::triggered, this, &CutList::copyCuts);
    connect(m_pasteAction, &QAction::triggered, this, &CutList::pasteCuts);
    connect(this, &QTreeWidget::currentItemChanged, this, [this](QTreeWidgetItem *item) {
        emit currentCutChanged(item ? indexOfTopLevelItem(item) : -1);
    });
    connect(this, &QTreeWidget::itemSelectionChanged, this, [this]() { emit selectedCutsChanged(selectedRows()); });
    connect(this, &QTreeWidget::itemDoubleClicked, this, &CutList::editCut);
    connect(this, &QTreeWidget::customContextMenuRequested, this, &CutList::showContextMenu);
    refresh();
}

void CutList::setEvents(std::span<const ToFEEvent> events) {
    m_events = events;
    m_counts.clear();
    m_hasEvents = true;
    if(!m_compact) {
        setColumnHidden(EventsColumn, false);
    }
    refresh();
}

QList<int> CutList::selectedRows() const {
    QList<int> rows;
    for(const QModelIndex &index : selectionModel()->selectedRows()) {
        rows.append(index.row());
    }
    std::sort(rows.begin(), rows.end());
    return rows;
}

int CutList::currentRow() const {
    return currentItem() ? indexOfTopLevelItem(currentItem()) : -1;
}

void CutList::setCurrentRow(int row) {
    setCurrentItem(row >= 0 && row < topLevelItemCount() ? topLevelItem(row) : nullptr);
}

QList<int> CutList::selectedIds() const {
    QList<int> ids;
    for(int row : selectedRows()) {
        if(row < m_measurement->cuts.size()) {
            ids.append(m_measurement->cuts.at(row).id);
        }
    }
    return ids;
}

void CutList::refresh() {
    // The current and selected selections are kept by id, the rows may have changed
    const int row = currentRow();
    const QTreeWidgetItem *current = currentItem();
    const int currentId = current ? current->data(0, Qt::UserRole).toInt() : 0;
    QList<int> selected;
    for(const QTreeWidgetItem *item : selectedItems()) {
        selected.append(item->data(0, Qt::UserRole).toInt());
    }
    {
        const QSignalBlocker blocker(this);
        clear();
        for(const Cut &cut : m_measurement->cuts) {
            const bool divides = cut.id == m_measurement->referenceCutId;
            qsizetype events = -1;
            if(m_hasEvents) {
                const auto counted = m_counts.constFind(cut.id);
                if(counted != m_counts.cend() && counted->first == cut.polygon) {
                    events = counted->second;
                } else {
                    events = static_cast<qsizetype>(countEventsIn(m_events, cut.polygon));
                    m_counts.insert(cut.id, {cut.polygon, events});
                }
            }
            auto *item = new QTreeWidgetItem;
            item->setData(0, Qt::UserRole, cut.id);
            item->setIcon(LabelColumn, colorSwatch(cut.color));
            const bool corrected = cut.representsElement && isAnalyzed(cut);
            if(m_compact) {
                item->setText(0, QString("%1%2%3")
                                         .arg(cutLabel(cut))
                                         .arg(events >= 0 ? QString(" — %1 events").arg(events) : QString())
                                         .arg(divides ? QStringLiteral(" — divides") : QString()));
            } else {
                item->setText(LabelColumn, cutLabel(cut));
                item->setText(TypeColumn, typeName(cut.type));
                item->setText(EventsColumn, events >= 0 ? QString::number(events) : QString());
                item->setTextAlignment(EventsColumn, Qt::AlignRight | Qt::AlignVCenter);
                item->setText(CorrectionColumn, corrected ? QString("1 / %1 = %2%3")
                                                                    .arg(cutAbundance(cut), 0, 'g', 4)
                                                                    .arg(abundanceCorrection(cut), 0, 'g', 5)
                                                                    .arg(cut.abundance ? QString(" (set)") : QString())
                                                          : QString());
                item->setText(WeightColumn, isAnalyzed(cut) ? QString::number(cut.weight, 'g', 6) : QString());
                item->setText(DividesColumn, divides ? QStringLiteral("Yes") : QString());
                item->setText(VerticesColumn, QString::number(cut.polygon.size()));
                item->setTextAlignment(VerticesColumn, Qt::AlignRight | Qt::AlignVCenter);
                item->setText(ToFEdgeColumn, cut.tofEdge ? QString("%1%2")
                                                                   .arg(cut.tofEdge->channel, 0, 'f', 1)
                                                                   .arg(cut.tofEdge->manual ? QString(" (manual)") : QString())
                                                         : QString());
            }
            if(divides) {
                QFont font = item->font(0);
                font.setBold(true);
                for(int column = 0; column < columnCount(); column++) {
                    item->setFont(column, font);
                }
            }
            QStringList toolTip;
            if(divides) {
                toolTip.append("Divides the measurement into parts in split analyses and the ranges of energy spectra and "
                               "depth profiles");
            }
            if(corrected) {
                toolTip.append(QString("Represents natural %1 in depth profiles, events weighted by 1 / %2%3")
                                       .arg(Elements::symbol(cut.z))
                                       .arg(cutAbundance(cut), 0, 'g', 4)
                                       .arg(cut.abundance ? QString(" (set by the user)") : QString()));
            }
            if(cut.weight != 1 && isAnalyzed(cut)) {
                toolTip.append(QString("Additional weight %1 in depth profiles").arg(cut.weight));
            }
            for(int column = 0; column < columnCount(); column++) {
                item->setToolTip(column, toolTip.join(QLatin1Char('\n')));
            }
            addTopLevelItem(item);
        }
        for(int i = 0; i < topLevelItemCount(); i++) {
            QTreeWidgetItem *item = topLevelItem(i);
            const int id = item->data(0, Qt::UserRole).toInt();
            if(id == currentId && currentId != 0) {
                setCurrentItem(item, 0, QItemSelectionModel::NoUpdate);
            }
            item->setSelected(selected.contains(id));
        }
        if(!currentItem() && topLevelItemCount() > 0 && row >= 0) {
            setCurrentItem(topLevelItem(std::min(row, topLevelItemCount() - 1)), 0, QItemSelectionModel::NoUpdate);
        }
    }
    if(!m_compact) {
        for(int column = 0; column < ColumnCount; column++) {
            resizeColumnToContents(column);
        }
    }
    emit currentCutChanged(currentRow());
    emit selectedCutsChanged(selectedRows());
}

void CutList::sortAndSelect(int currentId, const QList<int> &selectedIds) {
    m_measurement->sortCuts();
    {
        const QSignalBlocker blocker(this);
        clearSelection();
        setCurrentItem(nullptr);
    }
    refresh();
    QSignalBlocker blocker(this);
    for(int i = 0; i < topLevelItemCount(); i++) {
        QTreeWidgetItem *item = topLevelItem(i);
        const int id = item->data(0, Qt::UserRole).toInt();
        if(id == currentId) {
            setCurrentItem(item, 0, QItemSelectionModel::NoUpdate);
        }
        item->setSelected(selectedIds.contains(id));
    }
    blocker.unblock();
    emit currentCutChanged(currentRow());
    emit selectedCutsChanged(selectedRows());
}

void CutList::showContextMenu(const QPoint &pos) {
    // Right-clicking an unselected selection selects only it
    QTreeWidgetItem *clicked = itemAt(pos);
    if(clicked && !clicked->isSelected()) {
        setCurrentItem(clicked);
    }
    const QList<int> rows = selectedRows();
    const qsizetype count = rows.size();
    const QList<Cut> &cuts = m_measurement->cuts;
    m_copyAction->setEnabled(count > 0);
    m_pasteAction->setEnabled(!cutsInClipboard().isEmpty());
    QMenu menu;
    menu.setToolTipsVisible(true);
    menu.addAction("Properties...", this, &CutList::editCut)->setEnabled(count == 1);
    menu.addAction("Change Color...", this, &CutList::changeColor)->setEnabled(count > 0);
    const bool custom = std::any_of(cuts.begin(), cuts.end(), [](const Cut &cut) {
        return cut.color != Defaults::elementColor(cut.z);
    });
    menu.addAction("Reset All Colors", this, &CutList::resetColors)->setEnabled(custom);
    // Checked when all selected selections have the type. Only references can be without an element.
    auto addTypeAction = [this, &menu, &rows, &cuts, count](const QString &text, CutType type) {
        QAction *action = menu.addAction(text, this, [this, type]() { setCutType(type); });
        action->setCheckable(true);
        action->setChecked(count > 0 && std::all_of(rows.begin(), rows.end(), [&cuts, type](int row) {
                               return cuts.at(row).type == type;
                           }));
        action->setEnabled(count > 0 && (type == CutType::Reference || std::all_of(rows.begin(), rows.end(), [&cuts](int row) {
                                             return cuts.at(row).z > 0;
                                         })));
    };
    menu.addSeparator();
    addTypeAction("Recoil (ERD)", CutType::Recoil);
    addTypeAction("Scattered (RBS)", CutType::Scattered);
    addTypeAction("Reference", CutType::Reference);
    QAction *reference = menu.addAction("Divides the Measurement", this, [this](bool checked) {
        setReferenceCut(checked ? currentRow() : -1);
    });
    reference->setCheckable(true);
    reference->setEnabled(count == 1);
    reference->setChecked(count == 1 && cuts.at(rows.first()).id == m_measurement->referenceCutId);
    reference->setToolTip("The counts of this selection divide the measurement into parts in split analyses and the "
                          "ranges of energy spectra and depth profiles. Without one, all events count.");
    // Checked when all selected selections represent their element, only isotopes that occur naturally can
    const bool canRepresent = count > 0 && std::all_of(rows.begin(), rows.end(), [&cuts](int row) {
        return canRepresentElement(cuts.at(row).z, cuts.at(row).a);
    });
    QAction *represents = menu.addAction("Represents Natural Element", this, &CutList::setRepresentsElement);
    represents->setCheckable(true);
    represents->setChecked(canRepresent && std::all_of(rows.begin(), rows.end(), [&cuts](int row) {
        return cuts.at(row).representsElement;
    }));
    represents->setEnabled(canRepresent);
    represents->setToolTip("In depth profiles, the events of the isotope are weighted by 1 / its natural abundance "
                           "and the profile is labeled with the element");
    menu.addSeparator();
    menu.addAction(count > 1 ? QString("Remove %1 Selections").arg(count) : QString("Remove"), this, &CutList::removeCuts)
            ->setEnabled(count > 0);
    menu.addSeparator();
    menu.addAction(m_copyAction);
    menu.addAction(m_pasteAction);
    menu.exec(viewport()->mapToGlobal(pos));
    // The shortcuts stay available, they check what there is to copy or paste themselves
    m_copyAction->setEnabled(true);
    m_pasteAction->setEnabled(true);
}

void CutList::editCut() {
    const int row = currentRow();
    if(row < 0) {
        return;
    }
    Cut &cut = m_measurement->cuts[row];
    ElementDialog dialog(cut.z, cut.a, this);
    dialog.setWindowTitle(QString("%1 Selection").arg(cutLabel(cut)));
    // A selection with the default color of its element gets the default color of the new element
    dialog.setColorSelectable(cut.color, cut.color == Defaults::elementColor(cut.z));
    dialog.setTypeSelectable(cut.type);
    dialog.setCutPropertiesSelectable(cut.representsElement, cut.abundance, cut.weight);
    if(dialog.exec() != QDialog::Accepted) {
        return;
    }
    cut.z = dialog.z();
    cut.a = dialog.a();
    cut.color = dialog.color();
    cut.type = dialog.type();
    cut.representsElement = dialog.representsElement();
    cut.abundance = dialog.abundance();
    cut.weight = dialog.weight();
    if(cut.type == CutType::Reference && !m_measurement->referenceCut()) {
        m_measurement->referenceCutId = cut.id;
    }
    const int id = cut.id;
    sortAndSelect(id, {id});
    emit modified();
}

void CutList::changeColor() {
    const QList<int> rows = selectedRows();
    if(rows.isEmpty()) {
        return;
    }
    const QColor color = QColorDialog::getColor(m_measurement->cuts.at(rows.first()).color, this, "Selection Color");
    if(!color.isValid()) {
        return;
    }
    for(int row : rows) {
        m_measurement->cuts[row].color = color;
    }
    refresh();
    emit modified();
}

void CutList::resetColors() {
    for(Cut &cut : m_measurement->cuts) {
        cut.color = Defaults::elementColor(cut.z);
    }
    refresh();
    emit modified();
}

void CutList::setRepresentsElement(bool represents) {
    for(int row : selectedRows()) {
        Cut &cut = m_measurement->cuts[row];
        cut.representsElement = represents && canRepresentElement(cut.z, cut.a);
    }
    refresh();
    emit modified();
}

void CutList::setCutType(CutType type) {
    const QList<int> rows = selectedRows();
    for(int row : rows) {
        Cut &cut = m_measurement->cuts[row];
        if(cut.z > 0 || type == CutType::Reference) { // Only references can be without an element
            cut.type = type;
        }
    }
    if(type == CutType::Reference && !m_measurement->referenceCut() && !rows.isEmpty()) {
        m_measurement->referenceCutId = m_measurement->cuts.at(rows.first()).id;
    }
    const int current = currentRow();
    sortAndSelect(current >= 0 ? m_measurement->cuts.at(current).id : 0, selectedIds());
    emit modified();
}

void CutList::setReferenceCut(int row) {
    m_measurement->referenceCutId = row >= 0 ? m_measurement->cuts.at(row).id : 0;
    refresh();
    emit modified();
}

void CutList::removeCuts() {
    const QList<int> rows = selectedRows();
    if(rows.isEmpty()) {
        return;
    }
    const Cut &first = m_measurement->cuts.at(rows.first());
    const QString question = rows.size() > 1 ? QString("Remove %1 selections?").arg(rows.size())
                                             : QString("Remove the %1 selection?").arg(cutLabel(first));
    if(QMessageBox::question(this, "Remove Selections", question) != QMessageBox::Yes) {
        return;
    }
    for(auto row = rows.crbegin(); row != rows.crend(); ++row) {
        m_measurement->removeCut(*row);
    }
    refresh();
    emit modified();
}

void CutList::copyCuts() {
    QList<Cut> cuts;
    for(int row : selectedRows()) {
        cuts.append(m_measurement->cuts.at(row));
    }
    if(cuts.isEmpty()) {
        return;
    }
    copyCutsToClipboard(cuts, m_measurement->referenceCutId);
    emit message(QString("Copied %1 selection(s).").arg(cuts.size()));
}

void CutList::pasteCuts() {
    const QList<int> ids = addCopiedCuts(this, *m_measurement, cutsInClipboard());
    if(ids.isEmpty()) {
        return;
    }
    // The pasted selections are selected
    sortAndSelect(ids.first(), ids);
    emit message(QString("Pasted %1 selection(s).").arg(ids.size()));
    emit modified();
}
