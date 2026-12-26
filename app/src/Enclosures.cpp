#include "Enclosures.h"

#include <QCheckBox>
#include <QComboBox>
#include <QCoreApplication>
#include <QDialog>
#include <QDialogButtonBox>
#include <QDir>
#include <QDoubleSpinBox>
#include <QFileDialog>
#include <QFileInfo>
#include <QFormLayout>
#include <QHeaderView>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QPushButton>
#include <QTabWidget>
#include <QTreeWidget>
#include <QVBoxLayout>
#include <algorithm>
#include <cmath>

#include "Findings.h"
#include "LibraryEditor.h"
#include "PartPreview.h"
#include "ctrleda/core/BoardShape.h"
#include "ctrleda/core/Zones.h"
#include "ctrleda/io/BoardFile.h"
#include "ctrleda/io/View3d.h"

using namespace ctrleda;

namespace enclosures {
namespace {

QString tr(const char* text) { return QCoreApplication::translate("MainWindow", text); }

QString fieldOf(const core::Footprint& footprint, const char* name) {
    const auto found = footprint.fields.find(name);
    return found == footprint.fields.end() ? QString() : QString::fromStdString(found->second);
}

QDoubleSpinBox* length(QWidget* parent, double value, double low, double high, double step) {
    auto* box = new QDoubleSpinBox(parent);
    box->setDecimals(2);
    box->setRange(low, high);
    box->setSingleStep(step);
    box->setValue(value);
    box->setSuffix(QStringLiteral(" mm"));
    return box;
}

QString number(double mm) { return QString::number(std::round(mm * 100) / 100, 'g', 6); }

}  // namespace

QString sizeOf(const core::EnclosurePlace& place) {
    if (place.rings.empty()) return {};
    const core::OutlineSize size = core::outlineSize(place.rings.front());
    if (size.circle) return tr("%1 mm round").arg(number(core::toMm(size.width())));
    return QStringLiteral("%1 × %2 mm").arg(number(core::toMm(size.width())), number(core::toMm(size.height())));
}

QString whereIs(const core::EnclosurePlace& place) {
    // The way the board faces in the enclosure: its z.
    const double up = place.x[0] * place.y[1] - place.x[1] * place.y[0];
    if (std::abs(up) > 0.7) return tr("lying, %1 mm high").arg(number(place.origin[2]));
    const double side = place.x[1] * place.y[2] - place.x[2] * place.y[1];
    return std::abs(side) > 0.7 ? tr("standing across, at %1 mm").arg(number(place.origin[0])) : tr("standing, at %1 mm").arg(number(place.origin[1]));
}

QString missingFittings(const core::FittingsReport& report) {
    QStringList names;
    for (const std::string& name : report.missing) names << QString::fromStdString(name);
    names.removeDuplicates();
    return tr("The enclosure has connectors that no library here holds: %1").arg(names.join(QStringLiteral(", ")));
}

bool keep(QWidget* parent, mcp::Session& session, int footprint, const std::vector<int>& selected) {
    const core::Footprint& box = session.board.footprints[static_cast<std::size_t>(footprint)];
    QDialog dialog(parent);
    dialog.setObjectName(QStringLiteral("keepEnclosure"));
    dialog.setWindowTitle(tr("Save the Enclosure with Its Connectors"));
    dialog.resize(560, 480);
    auto* all = new QVBoxLayout(&dialog);
    auto* note = new QLabel(tr("The ticked parts belong to the enclosure from now on: where it is inserted next, they come to the board and to the schematic at the same places."), &dialog);
    note->setWordWrap(true);
    all->addWidget(note);
    auto* list = new QTreeWidget(&dialog);
    list->setObjectName(QStringLiteral("fittingParts"));
    list->setRootIsDecorated(false);
    list->setHeaderLabels({tr("Reference"), tr("Value"), tr("Footprint")});
    for (std::size_t i = 0; i < session.board.footprints.size(); ++i) {
        const core::Footprint& part = session.board.footprints[i];
        if (core::isEnclosure(part)) continue;
        const QString reference = QString::fromStdString(part.reference);
        const bool connector = reference.startsWith(QLatin1Char('J')) || reference.startsWith(QLatin1Char('X')) || reference.startsWith(QLatin1Char('P'));
        const bool picked = std::find(selected.begin(), selected.end(), static_cast<int>(i)) != selected.end();
        auto* item = new QTreeWidgetItem(list, {reference, QString::fromStdString(part.value), QString::fromStdString(part.name)});
        item->setData(0, Qt::UserRole, static_cast<int>(i));
        item->setCheckState(0, part.fitted || picked || (selected.empty() && connector) ? Qt::Checked : Qt::Unchecked);
    }
    for (int c = 0; c < 2; ++c) list->resizeColumnToContents(c);
    all->addWidget(list, 1);
    auto* form = new QFormLayout;
    auto* name = new QLineEdit(&dialog);
    name->setObjectName(QStringLiteral("enclosureName"));
    const QString own = QString::fromStdString(box.name);
    name->setText(session.ownFootprints.count(box.name) ? own : own + QStringLiteral("_connectors"));
    form->addRow(tr("Name in my library"), name);
    all->addLayout(form);
    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Save | QDialogButtonBox::Cancel, &dialog);
    all->addWidget(buttons);
    QObject::connect(name, &QLineEdit::textChanged, &dialog, [&](const QString& text) { buttons->button(QDialogButtonBox::Save)->setEnabled(!text.trimmed().isEmpty()); });
    QObject::connect(buttons, &QDialogButtonBox::accepted, &dialog, &QDialog::accept);
    QObject::connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    if (dialog.exec() != QDialog::Accepted) return false;
    const std::string called = name->text().trimmed().toStdString();
    if (session.library.count(called) &&
        QMessageBox::question(parent, dialog.windowTitle(), tr("The library has a part %1 already. Replace it?").arg(QString::fromStdString(called))) != QMessageBox::Yes) return false;
    std::vector<int> parts;
    for (int i = 0; i < list->topLevelItemCount(); ++i) {
        if (list->topLevelItem(i)->checkState(0) == Qt::Checked) parts.push_back(list->topLevelItem(i)->data(0, Qt::UserRole).toInt());
    }
    session.keepEnclosure(footprint, parts, called);
    const QString path = LibraryEditor::ownLibraryPath();
    try {
        QDir().mkpath(QFileInfo(path).absolutePath());
        session.saveOwnLibrary(path.toStdString());
    } catch (const std::exception& error) {
        QMessageBox::warning(parent, dialog.windowTitle(), findings::inLanguage(error.what()));
        return false;
    }
    return true;
}

bool choose(QWidget* parent, const mcp::Session& session, bool outline, Choice& choice) {
    QDialog dialog(parent);
    dialog.setObjectName(QStringLiteral("insertEnclosure"));
    dialog.setWindowTitle(tr("Insert Enclosure"));
    dialog.resize(820, 700);
    auto* all = new QVBoxLayout(&dialog);
    auto* tabs = new QTabWidget(&dialog);
    all->addWidget(tabs, 1);

    auto* fromLibrary = new QWidget(tabs);
    auto* column = new QVBoxLayout(fromLibrary);
    auto* filter = new QLineEdit(fromLibrary);
    filter->setObjectName(QStringLiteral("enclosureFilter"));
    filter->setClearButtonEnabled(true);
    filter->setPlaceholderText(tr("Search: name, manufacturer, size"));
    column->addWidget(filter);
    auto* list = new QTreeWidget(fromLibrary);
    list->setObjectName(QStringLiteral("enclosureList"));
    list->setColumnCount(3);
    list->setHeaderLabels({tr("Enclosure"), tr("Boards"), tr("Description")});
    column->addWidget(list, 3);
    auto* placeRow = new QFormLayout;
    auto* places = new QComboBox(fromLibrary);
    places->setObjectName(QStringLiteral("enclosurePlace"));
    placeRow->addRow(tr("This board goes to"), places);
    column->addLayout(placeRow);
    auto* preview = new PartPreview(fromLibrary);
    column->addWidget(preview, 2);
    tabs->addTab(fromLibrary, tr("From the Library"));

    auto* own = new QWidget(tabs);
    auto* form = new QFormLayout(own);
    auto* gap = length(own, choice.gap, 0, 100, 0.05);
    auto* wall = length(own, choice.wall, 0.2, 50, 0.05);
    auto* height = length(own, choice.height, 1, 1000, 1);
    auto* standoff = length(own, choice.standoff, 0, 200, 0.5);
    form->addRow(tr("Room around the board"), gap);
    form->addRow(tr("Wall thickness"), wall);
    form->addRow(tr("Outer height"), height);
    form->addRow(tr("Board above the floor"), standoff);
    auto* lid = new QCheckBox(tr("With a lid"), own);
    lid->setObjectName(QStringLiteral("lid"));
    form->addRow(lid);
    auto* note = new QLabel(outline ? tr("A tray open at the top, made to fit the board. It is seen in the 3D view only\n"
                                         "and never reaches the manufacturing files.")
                                    : tr("The board needs an outline first."), own);
    form->addRow(note);
    tabs->addTab(own, tr("Own, by Its Sizes"));

    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, &dialog);
    auto* more = buttons->addButton(tr("More Enclosures..."), QDialogButtonBox::ResetRole);
    more->setObjectName(QStringLiteral("moreEnclosures"));
    more->setToolTip(tr("Enclosures of manufacturers come as library packs from the net"));
    all->addWidget(buttons);
    QObject::connect(more, &QPushButton::clicked, &dialog, [&] {
        choice.morePacks = true;
        dialog.reject();
    });
    QObject::connect(buttons, &QDialogButtonBox::accepted, &dialog, &QDialog::accept);
    QObject::connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);

    // By their libraries: each maker and series has one.
    const auto chosen = [&]() -> const core::Footprint* {
        const QTreeWidgetItem* item = list->currentItem();
        if (!item || !item->parent()) return nullptr;
        const auto found = session.library.find(item->data(0, Qt::UserRole).toString().toStdString());
        return found == session.library.end() ? nullptr : &found->second;
    };
    const auto fill = [&] {
        const QStringList words = filter->text().toLower().split(QLatin1Char(' '), Qt::SkipEmptyParts);
        list->clear();
        std::map<QString, QTreeWidgetItem*> groups;
        for (const auto& [name, footprint] : session.library) {
            if (!core::isEnclosure(footprint)) continue;
            QString text = QString::fromStdString(name);
            for (const auto& [key, content] : footprint.fields) text += QLatin1Char(' ') + QString::fromStdString(content);
            text = text.toLower();
            if (!std::all_of(words.begin(), words.end(), [&](const QString& word) { return text.contains(word); })) continue;
            const QString library = QString::fromStdString(session.libraryOfFootprint(name)).replace(QLatin1Char('_'), QLatin1Char(' '));
            QTreeWidgetItem*& group = groups[library];
            if (!group) {
                group = new QTreeWidgetItem(list, {library});
                group->setFlags(Qt::ItemIsEnabled);
            }
            const QString mpn = fieldOf(footprint, "mpn");
            auto* item = new QTreeWidgetItem(group, {mpn.isEmpty() ? QString::fromStdString(name) : mpn,
                                                     footprint.places.empty() ? QStringLiteral("1") : tr("%1 places").arg(footprint.places.size()), fieldOf(footprint, "description")});
            item->setData(0, Qt::UserRole, QString::fromStdString(name));
        }
        QTreeWidgetItem* first = nullptr;
        for (const auto& [name, group] : groups) {
            group->setText(0, QStringLiteral("%1  (%2)").arg(name).arg(group->childCount()));
            group->setExpanded(groups.size() == 1 || !words.isEmpty());
            if (!first) first = group->child(0);
        }
        list->resizeColumnToContents(0);
        if (first) {
            first->parent()->setExpanded(true);
            list->setCurrentItem(first);
        }
        buttons->button(QDialogButtonBox::Ok)->setEnabled(tabs->currentIndex() == 0 ? chosen() != nullptr : outline);
    };
    const auto show = [&] {
        const core::Footprint* footprint = chosen();
        if (!footprint) {
            preview->show(nullptr, nullptr);
            return;
        }
        core::Board alone;
        alone.footprints.push_back(*footprint);
        if (!alone.footprints[0].model && !footprint->modelName.empty()) alone.footprints[0].model = session.findModel(footprint->modelName, footprint->name);
        (void)core::takePlace(alone, 0, places->currentIndex());
        preview->show(session.symbolFor(*footprint), &alone.footprints[0], alone.footprints[0].model);
    };
    QObject::connect(list, &QTreeWidget::currentItemChanged, &dialog, [&] {
        const core::Footprint* footprint = chosen();
        {
            const QSignalBlocker quiet(places);
            places->clear();
            if (footprint) {
                for (const core::EnclosurePlace& place : footprint->places) {
                    QString text = QStringLiteral("%1 – %2, %3").arg(QString::fromStdString(place.name), sizeOf(place), whereIs(place));
                    if (!place.fittings.empty()) text += QStringLiteral(", ") + tr("with %1 connectors").arg(place.fittings.size());
                    places->addItem(text);
                }
                if (footprint->places.empty()) places->addItem(tr("Its only place"));
            }
            places->setEnabled(footprint && footprint->places.size() > 1);
        }
        buttons->button(QDialogButtonBox::Ok)->setEnabled(tabs->currentIndex() == 0 ? footprint != nullptr : outline);
        show();
    });
    QObject::connect(places, &QComboBox::currentIndexChanged, &dialog, show);
    QObject::connect(filter, &QLineEdit::textChanged, &dialog, fill);
    QObject::connect(list, &QTreeWidget::itemDoubleClicked, &dialog, [&](QTreeWidgetItem* item) {
        if (item->parent()) dialog.accept();
    });
    QObject::connect(tabs, &QTabWidget::currentChanged, &dialog, [&] { buttons->button(QDialogButtonBox::Ok)->setEnabled(tabs->currentIndex() == 0 ? chosen() != nullptr : outline); });
    fill();
    show();
    if (list->topLevelItemCount() == 0) tabs->setCurrentIndex(1);   // no library with enclosures is there
    filter->setFocus();
    if (dialog.exec() != QDialog::Accepted) return false;
    choice.own = tabs->currentIndex() == 1;
    if (choice.own) {
        choice.gap = gap->value(), choice.wall = wall->value(), choice.height = height->value(), choice.standoff = standoff->value();
        choice.lid = lid->isChecked();
        return true;
    }
    const core::Footprint* footprint = chosen();
    if (!footprint) return false;
    choice.footprint = footprint->name;
    choice.place = std::max(0, places->currentIndex());
    return true;
}

void editBoards(QWidget* parent, mcp::Session& session, int index, const QString& path, const std::function<void(const QString&)>& open) {
    // Connectors that come and go with a place move the enclosure in the list of footprints: `index` is found again then.
    const auto box = [&]() -> core::Footprint& { return session.board.footprints[static_cast<std::size_t>(index)]; };
    if (index < 0 || index >= static_cast<int>(session.board.footprints.size())) return;
    const QDir folder = QFileInfo(path).absoluteDir();
    QDialog dialog(parent);
    dialog.setObjectName(QStringLiteral("enclosureBoards"));
    dialog.setWindowTitle(tr("Boards in the Enclosure"));
    dialog.resize(760, 420);
    auto* all = new QVBoxLayout(&dialog);
    all->addWidget(new QLabel(QStringLiteral("<b>%1</b>  %2").arg((fieldOf(box(), "mpn").isEmpty() ? QString::fromStdString(box().name) : fieldOf(box(), "mpn")).toHtmlEscaped(),
                                                               fieldOf(box(), "description").toHtmlEscaped()), &dialog));
    auto* note = new QLabel(tr("Each board is in a file of its own. The others are seen in 3D around this one, and Check Collisions looks at them too."), &dialog);
    note->setWordWrap(true);
    all->addWidget(note);
    auto* list = new QTreeWidget(&dialog);
    list->setObjectName(QStringLiteral("boardPlaces"));
    list->setRootIsDecorated(false);
    list->setHeaderLabels({tr("Place"), tr("Largest board"), tr("Where"), tr("Board")});
    all->addWidget(list, 1);
    auto* row = new QHBoxLayout;
    const auto button = [&](const QString& text, const char* name) {
        auto* made = new QPushButton(text, &dialog);
        made->setObjectName(QLatin1String(name));
        made->setAutoDefault(false);
        row->addWidget(made);
        return made;
    };
    auto* here = button(tr("This Board Here"), "boardHere");
    auto* fresh = button(tr("New Board..."), "boardNew");
    auto* file = button(tr("Choose a File..."), "boardFile");
    auto* go = button(tr("Open"), "boardOpen");
    auto* away = button(tr("Remove"), "boardRemove");
    row->addStretch(1);
    auto* close = new QPushButton(tr("Close"), &dialog);
    row->addWidget(close);
    all->addLayout(row);

    const auto fileAt = [&](const std::string& place) -> const core::EnclosureNeighbour* {
        const auto found = std::find_if(box().neighbours.begin(), box().neighbours.end(), [&](const core::EnclosureNeighbour& other) { return other.place == place; });
        return found == box().neighbours.end() ? nullptr : &*found;
    };
    const auto buttons = [&] {
        const int at = list->indexOfTopLevelItem(list->currentItem());
        const bool any = at >= 0, mine = any && at == box().place;
        const bool taken = any && !mine && fileAt(box().places[static_cast<std::size_t>(at)].name);
        here->setEnabled(any && !mine);
        fresh->setEnabled(any && !mine && !taken);
        file->setEnabled(any && !mine);
        go->setEnabled(taken);
        away->setEnabled(taken);
    };
    const auto fill = [&] {
        const int at = std::max(0, list->indexOfTopLevelItem(list->currentItem()));
        list->clear();
        for (std::size_t i = 0; i < box().places.size(); ++i) {
            const core::EnclosurePlace& place = box().places[i];
            const core::EnclosureNeighbour* other = fileAt(place.name);
            const QString board = static_cast<int>(i) == box().place ? tr("this board")
                                  : !other                            ? QStringLiteral("–")
                                  : other->mesh                       ? QString::fromStdString(other->file)
                                                                      : tr("%1 (cannot be read)").arg(QString::fromStdString(other->file));
            auto* item = new QTreeWidgetItem(list, {QString::fromStdString(place.name), sizeOf(place), whereIs(place), board});
            if (static_cast<int>(i) == box().place) {
                QFont bold = item->font(3);
                bold.setBold(true);
                item->setFont(0, bold), item->setFont(3, bold);
            }
        }
        for (int c = 0; c < 3; ++c) list->resizeColumnToContents(c);
        list->setCurrentItem(list->topLevelItem(at));
        buttons();
    };
    const auto changed = [&] {
        (void)io::readNeighbours(session.board, folder.absolutePath().toStdString());
        session.notify();
        fill();
    };
    const auto put = [&](int at, const QString& chosen) {
        const std::string place = box().places[static_cast<std::size_t>(at)].name;
        session.checkpoint();
        std::erase_if(box().neighbours, [&](const core::EnclosureNeighbour& other) { return other.place == place; });
        box().neighbours.push_back({place, folder.relativeFilePath(chosen).toStdString(), nullptr});
        changed();
    };
    QObject::connect(list, &QTreeWidget::currentItemChanged, &dialog, buttons);
    QObject::connect(here, &QPushButton::clicked, &dialog, [&] {
        const int at = list->indexOfTopLevelItem(list->currentItem());
        if (fileAt(box().places[static_cast<std::size_t>(at)].name) &&
            QMessageBox::question(&dialog, dialog.windowTitle(), tr("Another board is there. Put this one there instead?")) != QMessageBox::Yes) return;
        session.checkpoint();
        std::string trouble;
        (void)core::takePlace(session.board, index, at, &trouble);
        const core::FittingsReport fittings = session.putFittings(session.board);
        index = core::enclosureFootprint(session.board);
        if (trouble.empty() && !fittings.missing.empty()) trouble = missingFittings(fittings).toStdString();
        if (!session.board.zones.empty()) core::fillZones(session.board);
        changed();
        if (!trouble.empty()) QMessageBox::information(&dialog, dialog.windowTitle(), findings::inLanguage(trouble));
    });
    QObject::connect(fresh, &QPushButton::clicked, &dialog, [&] {
        const int at = list->indexOfTopLevelItem(list->currentItem());
        const QString place = QString::fromStdString(box().places[static_cast<std::size_t>(at)].name);
        QString suggested = place;
        suggested.replace(QLatin1Char(' '), QLatin1Char('-'));
        QString target = QFileDialog::getSaveFileName(&dialog, tr("New Board"), folder.filePath(QFileInfo(path).completeBaseName() + QLatin1Char('-') + suggested + QStringLiteral(".ctrlboard")),
                                                      tr("ctrlEDA boards (*.ctrlboard)"));
        if (target.isEmpty()) return;
        if (!target.endsWith(QStringLiteral(".ctrlboard"), Qt::CaseInsensitive)) target += QStringLiteral(".ctrlboard");
        if (QFileInfo(target) == QFileInfo(path)) {
            QMessageBox::warning(&dialog, dialog.windowTitle(), tr("That is the file of this board."));
            return;
        }
        try {
            // Its own files are named from the folder it is in.
            const QDir there = QFileInfo(target).absoluteDir();
            core::Board made = core::boardForPlace(session.board, index, at, there.relativeFilePath(path).toStdString());
            made.name = QFileInfo(target).completeBaseName().toStdString();
            (void)session.putFittings(made);
            for (core::Footprint& footprint : made.footprints) {
                for (core::EnclosureNeighbour& other : footprint.neighbours) {
                    if (other.mesh) other.file = there.relativeFilePath(folder.absoluteFilePath(QString::fromStdString(other.file))).toStdString();
                }
            }
            io::saveBoard(made, target.toStdString());
        } catch (const std::exception& error) {
            QMessageBox::warning(&dialog, dialog.windowTitle(), findings::inLanguage(error.what()));
            return;
        }
        put(at, target);
    });
    QObject::connect(file, &QPushButton::clicked, &dialog, [&] {
        const int at = list->indexOfTopLevelItem(list->currentItem());
        const QString chosen = QFileDialog::getOpenFileName(&dialog, tr("Board"), folder.absolutePath(), tr("ctrlEDA boards (*.ctrlboard)"));
        if (chosen.isEmpty()) return;
        if (QFileInfo(chosen) == QFileInfo(path)) {
            QMessageBox::warning(&dialog, dialog.windowTitle(), tr("That is the file of this board."));
            return;
        }
        try {
            const core::Board other = io::loadBoard(chosen.toStdString());
            const core::EnclosurePlace& place = box().places[static_cast<std::size_t>(at)];
            const core::OutlineSize has = core::outlineSize(other.outline), room = core::outlineSize(place.rings.empty() ? std::vector<core::Point>{} : place.rings.front());
            const core::Coord spare = core::fromMm(0.05);
            if ((has.width() > room.width() + spare || has.height() > room.height() + spare) &&
                QMessageBox::question(&dialog, dialog.windowTitle(), tr("That board is %1 × %2 mm, larger than the place for it. Use it all the same?")
                                          .arg(number(core::toMm(has.width())), number(core::toMm(has.height())))) != QMessageBox::Yes) return;
        } catch (const std::exception& error) {
            QMessageBox::warning(&dialog, dialog.windowTitle(), findings::inLanguage(error.what()));
            return;
        }
        put(at, chosen);
    });
    QObject::connect(away, &QPushButton::clicked, &dialog, [&] {
        const std::string place = box().places[static_cast<std::size_t>(list->indexOfTopLevelItem(list->currentItem()))].name;
        session.checkpoint();
        std::erase_if(box().neighbours, [&](const core::EnclosureNeighbour& other) { return other.place == place; });
        changed();
    });
    QString next;
    const auto openOne = [&] {
        const int at = list->indexOfTopLevelItem(list->currentItem());
        if (at < 0 || at == box().place) return;
        const core::EnclosureNeighbour* other = fileAt(box().places[static_cast<std::size_t>(at)].name);
        if (!other) return;
        next = folder.absoluteFilePath(QString::fromStdString(other->file));
        dialog.accept();
    };
    QObject::connect(go, &QPushButton::clicked, &dialog, openOne);
    QObject::connect(list, &QTreeWidget::itemDoubleClicked, &dialog, openOne);
    QObject::connect(close, &QPushButton::clicked, &dialog, &QDialog::reject);
    fill();
    dialog.exec();
    if (!next.isEmpty()) open(next);
}

}  // namespace enclosures
