// SPDX-FileCopyrightText: Copyright 2026 Eden Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

#include <QFile>
#include <QApplication>
#include <QDoubleSpinBox>
#include <QImage>
#include <QLineEdit>
#include <QSignalSpy>
#include <QSlider>
#include <QSpinBox>
#include <QTemporaryDir>
#include <QTest>
#include <QTimer>
#include <QtEndian>

#include <cmath>

#include "lichii/configuration/shared_widget.h"
#include "lichii/nup_dialogs.h"
#include "lichii/spotlight/settings_page.h"

namespace {

QByteArray ReadRecord(const QString& path, int package, quint16 type) {
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly) || !file.seek(0x80 + 0x30 + package * 0x40 + 0x20)) {
        return {};
    }
    const auto extent = file.read(12);
    if (extent.size() != 12 || !file.seek(qFromLittleEndian<quint64>(extent.constData()))) {
        return {};
    }
    const auto block = file.read(qFromLittleEndian<quint32>(extent.constData() + 8));
    for (qsizetype pos = 0; pos + 8 <= block.size();) {
        const auto* header = block.constData() + pos;
        const qsizetype size = qFromLittleEndian<quint32>(header + 4);
        if (size > block.size() - pos - 8) {
            return {};
        }
        if (qFromLittleEndian<quint16>(header) == type) {
            return block.mid(pos, 8 + size);
        }
        pos += 8 + size;
    }
    return {};
}

class NupDialogTest : public QObject {
    Q_OBJECT

private slots:
    void renamePreservesBuildIds();
    void publisherEdits_data();
    void publisherEdits();
    void cropZoomNumberStaysInSyncWithSlider();
    void sliderRestoreDoesNotTriggerOverride();
    void offStepValueSurvivesSliderBinding();
    void integerSpinProxyUsesNormalizedSource();
    void doubleSpinProxyUsesNormalizedSource();
};

void NupDialogTest::renamePreservesBuildIds() {
    const auto fixture = QFINDTESTDATA("shifted_base_update.nup");
    QVERIFY(!fixture.isEmpty());
    QTemporaryDir temp;
    QVERIFY(temp.isValid());
    const auto path = temp.filePath(QStringLiteral("edited.nup"));
    QVERIFY(QFile::copy(fixture, path));
    const auto archive = std::filesystem::path(path.toStdU16String());
    const auto base_id = ReadRecord(fixture, 0, 0x0006);
    const auto update_id = ReadRecord(fixture, 1, 0x0006);
    QCOMPARE(base_id.size(), 40);
    QCOMPARE(update_id.size(), 40);
    QVERIFY(base_id != update_id);

    ArchiveEditDialog dialog(ArchiveEditDialog::Format::Nup, archive,
                             FileSys::Nup::ProbeNupMetadata(archive));
    auto* name = dialog.findChild<QLineEdit*>(QStringLiteral("nupEditName"));
    QVERIFY(name);
    QTest::keyClicks(name, QStringLiteral("Edited title"));
    const auto edit = dialog.Edit();
    QVERIFY(edit.title_name == std::string("Edited title"));
    std::string error;
    QVERIFY2(FileSys::Nup::EditNupMetadata(archive, edit, &error) ==
                 FileSys::Nup::EditResult::Success,
             error.c_str());
    QCOMPARE(ReadRecord(path, 0, 0x0006), base_id);
    QCOMPARE(ReadRecord(path, 1, 0x0006), update_id);
}

void NupDialogTest::publisherEdits_data() {
    QTest::addColumn<bool>("shifted");
    QTest::addColumn<bool>("clear");

    QTest::newRow("shifted-replace") << true << false;
    QTest::newRow("shifted-clear") << true << true;
    QTest::newRow("spec-replace") << false << false;
    QTest::newRow("spec-clear") << false << true;
}

void NupDialogTest::publisherEdits() {
    QFETCH(bool, shifted);
    QFETCH(bool, clear);
    const auto fixture =
        QFINDTESTDATA(shifted ? "shifted_base_update.nup" : "spec_base_update.nup");
    QVERIFY(!fixture.isEmpty());
    QTemporaryDir temp;
    QVERIFY(temp.isValid());
    const auto path = temp.filePath(QStringLiteral("edited.nup"));
    QVERIFY(QFile::copy(fixture, path));
    const auto archive = std::filesystem::path(path.toStdU16String());
    QCOMPARE(ReadRecord(fixture, 0, 0x0006).size(), 40);

    ArchiveEditDialog dialog(ArchiveEditDialog::Format::Nup, archive,
                             FileSys::Nup::ProbeNupMetadata(archive));
    auto* publisher = dialog.findChild<QLineEdit*>(QStringLiteral("nupEditPublisher"));
    QVERIFY(publisher);
    publisher->selectAll();
    const auto text = clear ? QString{} : QStringLiteral("Edited publisher");
    if (clear) {
        QTest::keyClick(publisher, Qt::Key_Backspace);
    } else {
        QTest::keyClicks(publisher, text);
    }
    const auto edit = dialog.Edit();
    QVERIFY(edit.publisher == text.toStdString());
    std::string error;
    const auto result = FileSys::Nup::EditNupMetadata(archive, edit, &error);
    if (shifted) {
        QFile edited(path);
        QFile original(fixture);
        QVERIFY(edited.open(QIODevice::ReadOnly));
        QVERIFY(original.open(QIODevice::ReadOnly));
        QCOMPARE(edited.readAll(), original.readAll());
        QCOMPARE(result, FileSys::Nup::EditResult::InvalidSource);
    } else {
        QVERIFY2(result == FileSys::Nup::EditResult::Success, error.c_str());
        QCOMPARE(ReadRecord(path, 0, 0x0006).mid(8), text.toUtf8());
        QCOMPARE(ReadRecord(path, 0, 0x0007), ReadRecord(fixture, 0, 0x0007));
        QCOMPARE(ReadRecord(path, 1, 0x0007), ReadRecord(fixture, 1, 0x0007));
    }
}

void NupDialogTest::cropZoomNumberStaysInSyncWithSlider() {
    QImage image(128, 80, QImage::Format_ARGB32);
    image.fill(Qt::white);
    bool field_found = false;
    bool percent_suffix = false;
    int slider_after_number = -1;
    int number_after_slider = -1;
    QTimer timer;
    timer.setSingleShot(true);
    connect(&timer, &QTimer::timeout, &timer, [&] {
        auto* dialog = qobject_cast<QDialog*>(QApplication::activeModalWidget());
        if (dialog == nullptr) {
            return;
        }
        auto* slider = dialog->findChild<QSlider*>();
        QSpinBox* field = nullptr;
        for (auto* candidate : dialog->findChildren<QSpinBox*>()) {
            if (candidate->isVisible() &&
                candidate->accessibleName() == QStringLiteral("Zoom")) {
                field = candidate;
                break;
            }
        }
        if (slider == nullptr || field == nullptr) {
            dialog->reject();
            return;
        }
        field_found = true;
        percent_suffix = field->suffix() == QStringLiteral("%");
        field->setValue(230);
        slider_after_number = slider->value();
        slider->setValue(260);
        number_after_slider = field->value();
        dialog->reject();
    });
    timer.start();

    const auto crop = ChooseIconCrop(image, nullptr);
    QVERIFY(!crop.has_value());
    QVERIFY(field_found);
    QVERIFY(percent_suffix);
    QCOMPARE(slider_after_number, 230);
    QCOMPARE(number_after_slider, 260);
}

void NupDialogTest::sliderRestoreDoesNotTriggerOverride() {
    QSlider slider;
    slider.setRange(0, 100);
    QSpinBox spinbox;
    spinbox.setRange(0, 100);
    ConfigurationShared::LinkSliderToSpinBox(
        &slider, &spinbox,
        [](int value) { return value == 25 ? 88 : value; },
        [](int value) { return value == 88 ? 24 : value; });
    QSignalSpy actions(&slider, &QAbstractSlider::actionTriggered);

    slider.setValue(25);

    QCOMPARE(spinbox.value(), 88);
    QCOMPARE(slider.value(), 25);
    QCOMPARE(actions.count(), 0);
}

void NupDialogTest::offStepValueSurvivesSliderBinding() {
    QSlider slider;
    slider.setRange(0, 4);
    QDoubleSpinBox spinbox;
    spinbox.setDecimals(2);
    spinbox.setRange(0.0, 1.0);
    spinbox.setSingleStep(0.25);
    spinbox.setValue(0.30);

    ConfigurationShared::LinkSliderToSpinBox(
        &slider, &spinbox, [](int position) { return position * 0.25; },
        [](double value) { return static_cast<int>(std::lround(value / 0.25)); });

    QCOMPARE(spinbox.value(), 0.30);
    QCOMPARE(slider.value(), 1);
}

void NupDialogTest::integerSpinProxyUsesNormalizedSource() {
    QSlider slider;
    slider.setRange(0, 5);
    QSpinBox source;
    source.setRange(0, 10);
    source.setSingleStep(2);
    ConfigurationShared::LinkSliderToSpinBox(
        &slider, &source, [](int position) { return position * 2; },
        [](int value) { return (value + 1) / 2; });
    auto* field = Spotlight::SettingsPage::BindSpin(&source, false);
    auto* proxy = field->findChild<QSpinBox*>();
    QVERIFY(proxy);

    source.setValue(1);

    QCOMPARE(source.value(), 2);
    QCOMPARE(proxy->value(), 2);
}

void NupDialogTest::doubleSpinProxyUsesNormalizedSource() {
    QSlider slider;
    slider.setRange(0, 5);
    QDoubleSpinBox source;
    source.setRange(0.0, 10.0);
    source.setSingleStep(2.0);
    source.setDecimals(1);
    ConfigurationShared::LinkSliderToSpinBox(
        &slider, &source, [](int position) { return position * 2.0; },
        [](double value) { return static_cast<int>(std::lround(value / 2.0)); });
    auto* field = Spotlight::SettingsPage::BindSpin(&source, false);
    auto* proxy = field->findChild<QDoubleSpinBox*>();
    QVERIFY(proxy);

    source.setValue(1.0);

    QCOMPARE(source.value(), 2.0);
    QCOMPARE(proxy->value(), 2.0);
}

} // namespace

QTEST_MAIN(NupDialogTest)
#include "nup_dialog.moc"

#if !defined(QT_STATICPLUGIN) || defined(__APPLE__)
#define VMA_IMPLEMENTATION
#include "video_core/vulkan_common/vma.h"
#endif
