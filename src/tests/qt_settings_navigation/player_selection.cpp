// SPDX-FileCopyrightText: Copyright 2026 Lichii Project
// SPDX-License-Identifier: GPL-3.0-or-later

#include <QSignalSpy>
#include <QStackedWidget>
#include <QTabWidget>
#include <QTest>
#include <QWidget>

#include "lichii/configuration/configuration_shared.h"
#include "lichii/spotlight/widgets.h"

namespace {

class PlayerSelectionTest final : public QObject {
    Q_OBJECT

private slots:
    void controlsAndMappingStaySynchronized();
};

void PlayerSelectionTest::controlsAndMappingStaySynchronized() {
    Spotlight::SegmentedControl player_picker(
        {QStringLiteral("P1"), QStringLiteral("P2"), QStringLiteral("P3")});
    QStackedWidget player_pages;
    QStackedWidget connected_toggles;
    QTabWidget input_tabs;
    for (int i = 0; i < 3; ++i) {
        player_pages.addWidget(new QWidget);
        connected_toggles.addWidget(new QWidget);
        input_tabs.addTab(new QWidget, QStringLiteral("P%1").arg(i + 1));
    }
    input_tabs.addTab(new QWidget, QStringLiteral("Microphone"));

    ConfigurationShared::ConnectPlayerSelection(&player_picker, &input_tabs, &player_pages,
                                                &connected_toggles);
    QSignalSpy player_changes(&player_picker, &Spotlight::SegmentedControl::CurrentChanged);
    QVERIFY(player_changes.isValid());

    player_picker.SetCurrentIndex(1);
    QCOMPARE(input_tabs.currentIndex(), 1);
    QCOMPARE(player_pages.currentIndex(), 1);
    QCOMPARE(connected_toggles.currentIndex(), 1);
    QCOMPARE(player_changes.count(), 1);

    input_tabs.setCurrentIndex(2);
    QCOMPARE(player_picker.CurrentIndex(), 2);
    QCOMPARE(player_pages.currentIndex(), 2);
    QCOMPARE(connected_toggles.currentIndex(), 2);
    QCOMPARE(player_changes.count(), 1);

    input_tabs.setCurrentIndex(3);
    QCOMPARE(player_picker.CurrentIndex(), 2);
    QCOMPARE(player_pages.currentIndex(), 2);
    QCOMPARE(connected_toggles.currentIndex(), 2);
}

} // namespace

QTEST_MAIN(PlayerSelectionTest)
#include "player_selection.moc"
