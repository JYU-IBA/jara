/*

    JaRA, a program for time-of-flight elastic recoil detection analysis
    Copyright (C) 2026 Jaakko Julin

    This program is free software; you can redistribute it and/or modify
    it under the terms of the GNU General Public License as published by
    the Free Software Foundation; either version 2 of the License, or
    (at your option) any later version.

    See LICENSE.txt for the full license.

 */

#include "eventstore.h"
#include "project.h"

#include <algorithm>

#include <QApplication>

EventStore::EventStore(Project &project) : m_project(project) {}

EventStore::Entry &EventStore::use(Measurement *measurement, QObject *user) {
    Entry &entry = m_entries[measurement];
    if(!entry.users.contains(user)) {
        entry.users.append(user);
        connect(user, &QObject::destroyed, this, &EventStore::userDestroyed, Qt::UniqueConnection);
    }
    return entry;
}

void EventStore::read(const Measurement *measurement, Entry &entry) {
    entry.events = std::make_unique<MeasurementEvents>();
    MeasurementEvents &events = *entry.events;
    events.path = measurement->path;
    if(events.path.isEmpty()) {
        events.errorMessage = QStringLiteral("The measurement has no data file.");
        return;
    }
    QApplication::setOverrideCursor(Qt::WaitCursor);
    QString errorMessage;
    if(!loadAscFile(events.path, events.list, errorMessage, &events.sha256)) {
        events.list = {};
        events.sha256.clear();
        events.errorMessage = QString("Could not load %1: %2").arg(events.path, errorMessage);
    }
    QApplication::restoreOverrideCursor();
}

const MeasurementEvents &EventStore::events(Measurement *measurement, QObject *user) {
    Entry &entry = use(measurement, user);
    if(!entry.events) {
        read(measurement, entry);
        const MeasurementEvents &events = *entry.events;
        if(events.isLoaded()) {
            if(measurement->sha256.isEmpty()) {
                measurement->sha256 = events.sha256; // Not known yet, saves reading the file for it
            }
            if(measurement->countCutEvents(events.list)) {
                emit cutEventsCounted(measurement);
            }
        }
    }
    return *entry.events;
}

void EventStore::release(Measurement *measurement, QObject *user) {
    const auto found = m_entries.find(measurement);
    if(found == m_entries.end()) {
        return;
    }
    found->second.users.removeAll(user);
    if(found->second.users.isEmpty()) {
        m_entries.erase(found);
    }
}

void EventStore::userDestroyed(QObject *user) {
    std::erase_if(m_entries, [user](auto &entry) {
        entry.second.users.removeAll(user);
        return entry.second.users.isEmpty();
    });
}

const MeasurementEvents *EventStore::loadedEvents(const Measurement *measurement) const {
    const auto found = m_entries.find(measurement);
    return found != m_entries.end() ? found->second.events.get() : nullptr;
}

void EventStore::reload(Measurement *measurement, QObject *user) {
    m_unreadable.remove(measurement);
    if(loadedEvents(measurement)) {
        emit eventsChanged(measurement);
        // Users may have released the events meanwhile
        if(const auto found = m_entries.find(measurement); found != m_entries.end()) {
            found->second.events.reset();
        }
    }
    Entry &entry = use(measurement, user);
    read(measurement, entry);
    const MeasurementEvents &events = *entry.events;
    if(!events.isLoaded()) {
        m_unreadable.insert(measurement);
        return; // The counts and the checksum stay those of the file as it was
    }
    if(events.sha256 != measurement->sha256) {
        measurement->sha256 = events.sha256;
        measurement->clearCutEvents();
    }
    if(measurement->countCutEvents(events.list)) {
        emit cutEventsCounted(measurement);
    }
}

void EventStore::countCutEvents() {
    QSet<const Measurement *> current;
    QList<Measurement *> counted;
    m_project.forEachMeasurement([this, &current, &counted](Measurement *measurement) {
        current.insert(measurement);
        const MeasurementEvents *events = loadedEvents(measurement);
        if(events && events->isLoaded() && measurement->countCutEvents(events->list)) {
            counted.append(measurement);
        }
    });
    std::erase_if(m_entries, [&current](const auto &entry) { return !current.contains(entry.first); });
    m_unreadable.intersect(current);
    for(Measurement *measurement : counted) {
        emit cutEventsCounted(measurement);
    }
}

void EventStore::countCutEvents(Measurement *measurement) {
    const bool uncounted = std::any_of(measurement->cuts.begin(), measurement->cuts.end(),
                                       [](const Cut &cut) { return !cut.events; });
    if(!uncounted || m_unreadable.contains(measurement)) {
        return;
    }
    QObject counter; // Uses the events while counting, they are counted in events()
    const MeasurementEvents &events = this->events(measurement, &counter);
    if(!events.isLoaded()) {
        m_unreadable.insert(measurement);
    } else if(measurement->countCutEvents(events.list)) {
        emit cutEventsCounted(measurement);
    }
    release(measurement, &counter);
}
