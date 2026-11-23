// SPDX-License-Identifier: GPL-3.0-only
/*
 *  Prism Server Manager - Minecraft Server Manager
 *  Copyright (C) 2026 Prism Server Manager Contributors
 *
 *  This program is free software: you can redistribute it and/or modify
 *  it under the terms of the GNU General Public License as published by
 *  the Free Software Foundation, version 3.
 *
 *  This program is distributed in the hope that it will be useful,
 *  but WITHOUT ANY WARRANTY; without even the implied warranty of
 *  MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 *  GNU General Public License for more details.
 *
 *  You should have received a copy of the GNU General Public License
 *  along with this program.  If not, see <https://www.gnu.org/licenses/>.
 */

#include "TabPluginSections.h"

#include <QCheckBox>
#include <QComboBox>
#include <QDialog>
#include <QDialogButtonBox>
#include <QFontDatabase>
#include <QFormLayout>
#include <QGridLayout>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QInputDialog>
#include <QLineEdit>
#include <QListWidget>
#include <QMessageBox>
#include <QProgressBar>
#include <QPushButton>
#include <QRegularExpression>
#include <QSet>
#include <QSpinBox>
#include <QSplitter>
#include <QTableWidget>
#include <QTimer>
#include <QTreeWidget>
#include <QVBoxLayout>

#include "server/PlayerHistory.h"
#include "server/ServerInstance.h"
#include "server/ServerType.h"
#include "ui/dialogs/CustomMessageBox.h"
#include "ui/pages/instance/TabPluginTextEditor.h"

namespace TabPluginUi {

using namespace Server::TabPlugin;

namespace {

/// A map at a path of a file (the whole file for an empty path)
Form::Root fileMap(Context* context, File file, const QStringList& path)
{
    return [context, file, path](bool create) -> Yaml::NodePtr {
        auto root = context->root(file);
        if (!root || path.isEmpty()) {
            return root;
        }
        return create ? root->ensure(path) : root->at(path);
    };
}

/// One entry of a map, like a scoreboard of "scoreboards"
Form::Root entryOf(const Form::Root& map, const std::function<QString()>& name)
{
    return [map, name](bool create) -> Yaml::NodePtr {
        const auto key = name();
        auto parent = key.isEmpty() ? nullptr : map(create);
        if (!parent) {
            return nullptr;
        }
        if (create) {
            return parent->child(key);
        }
        return parent->isMap() ? parent->get(key) : nullptr;
    };
}

QFormLayout* addGroup(QVBoxLayout* layout, const QString& title, QWidget* parent)
{
    auto* box = new QGroupBox(title, parent);
    auto* form = new QFormLayout(box);
    form->setFieldGrowthPolicy(QFormLayout::ExpandingFieldsGrow);
    layout->addWidget(box);
    return form;
}

QLabel* hint(const QString& text, QWidget* parent = nullptr)
{
    auto* label = new QLabel(text, parent);
    label->setWordWrap(true);
    label->setForegroundRole(QPalette::PlaceholderText);
    return label;
}

/// A list of entries on the left and what is selected on the right
QSplitter* listAndDetail(EntryList* list, QWidget* detail, QWidget* parent)
{
    auto* splitter = new QSplitter(parent);
    list->setParent(splitter);
    splitter->addWidget(list);
    splitter->addWidget(scrollable(detail, splitter));
    splitter->setStretchFactor(0, 1);
    splitter->setStretchFactor(1, 3);
    splitter->setChildrenCollapsible(false);
    return splitter;
}

/// Shows the selected entry in its form; the form is off while nothing is selected
void follow(EntryList* list, Form* form, QWidget* detail, const std::function<void()>& also = {})
{
    QObject::connect(list, &EntryList::currentChanged, detail, [form, detail, also](const QString& name) {
        detail->setEnabled(!name.isEmpty());
        form->load();
        if (also) {
            also();
        }
    });
}

QString askPlayer(Context* context, QWidget* parent, const QString& title)
{
    const auto players = context->onlinePlayers();
    if (players.isEmpty()) {
        CustomMessageBox::selectable(parent, title, QObject::tr("Nobody is online."), QMessageBox::Information)->exec();
        return {};
    }
    bool ok = false;
    const auto player = QInputDialog::getItem(parent, title, QObject::tr("Player:"), players, 0, true, &ok).trimmed();
    return ok ? player : QString();
}

QString conditionHelp()
{
    return QObject::tr(
        "A condition, either the name of one from Conditions or written out, like %world%=lobby, permission:my.permission or "
        "%player-version-id%>=765. Several joined with ; must all be met, joined with | one of them.");
}

// --- the tab list --------------------------------------------------------------------------------------------------------

Section headerFooterSection(Context* context, QWidget* parent)
{
    auto* widget = new QWidget(parent);
    auto* layout = new QVBoxLayout(widget);
    layout->addWidget(intro(QObject::tr("The text above and below the player list. A player sees the first design from the top whose "
                                        "display condition they meet."),
                            "Feature-guide:-Header-&-Footer", widget));
    auto* top = new QFormLayout();
    layout->addLayout(top);
    auto* form = new Form(context, fileMap(context, File::Config, { "header-footer" }), widget);
    form->addBool(top, QObject::tr("Show a header and footer"), { "enabled" }, true);

    const auto designs = fileMap(context, File::Config, { "header-footer", "designs" });
    EntryList::Options options;
    options.noun = QObject::tr("Design");
    options.ordered = true;
    options.hint = QObject::tr("Players see the first design whose condition they meet.");
    options.initialize = [](const Yaml::NodePtr& design) {
        design->child("header")->setStrings({ "&bWelcome, &f%player%" });
        design->child("footer")->setStrings({ "&7Online: &f%online%" });
    };
    auto* list = new EntryList(context, designs, options);
    auto* detail = new QWidget();
    auto* detailForm = new QFormLayout(detail);
    auto* design = new Form(context, entryOf(designs, [list] { return list->current(); }), detail);
    design->addText(detailForm, QObject::tr("Display condition"), { "display-condition" }, QObject::tr("none, always shown"),
                    conditionHelp(), Form::RemoveWhenEmpty);
    design->addRichLines(detailForm, QObject::tr("Header"), { "header" }, {}, QObject::tr("One line of the header per line"), true);
    design->addRichLines(detailForm, QObject::tr("Footer"), { "footer" }, {}, QObject::tr("One line of the footer per line"), true);
    layout->addWidget(listAndDetail(list, detail, widget), 1);
    follow(list, design, detail);
    return { QObject::tr("Header & Footer"), QObject::tr("Player list"), File::Config, widget, [form, list] {
                form->load();
                list->reload();
            } };
}

Section tablistNamesSection(Context* context, QWidget* parent)
{
    auto* content = new QWidget();
    auto* layout = new QVBoxLayout(content);
    layout->addWidget(
        intro(QObject::tr("The names of players in the player list: a prefix, the name and a suffix, which are set for groups "
                          "and players in Groups and Players."),
              "Feature-guide:-Tablist-name-formatting", content));
    auto* form = new Form(context, fileMap(context, File::Config, { "tablist-name-formatting" }), content);
    auto* fields = addGroup(layout, QObject::tr("Names in the player list"), content);
    form->addBool(fields, QObject::tr("Change the names in the player list"), { "enabled" }, true);
    form->addText(fields, QObject::tr("Disable condition"), { "disable-condition" }, "%world%=disabledworld",
                  conditionHelp() + "\n" + QObject::tr("Players who meet it keep their normal names. Leave it empty to never disable it."));
    layout->addStretch(1);
    return { QObject::tr("Names"), QObject::tr("Player list"), File::Config, scrollable(content, parent), [form] { form->load(); } };
}

Section playerlistObjectiveSection(Context* context, QWidget* parent)
{
    auto* content = new QWidget();
    auto* layout = new QVBoxLayout(content);
    layout->addWidget(intro(QObject::tr("A number or text after each name in the player list, like the ping or health."),
                            "Feature-guide:-Playerlist-Objective", content));
    auto* form = new Form(context, fileMap(context, File::Config, { "playerlist-objective" }), content);
    auto* fields = addGroup(layout, QObject::tr("Value next to names"), content);
    form->addBool(fields, QObject::tr("Show a value next to each name"), { "enabled" }, true);
    form->addText(
        fields, QObject::tr("Value (1.20.2 and older)"), { "value" }, "%ping%",
        QObject::tr("A whole number, or a placeholder that gives one. Players on 1.20.3 and newer see the text below instead, unless "
                    "the values are drawn as hearts."));
    form->addText(fields, QObject::tr("Text (1.20.3 and newer)"), { "fancy-value" }, "&7Ping: %ping%",
                  QObject::tr("Any text with placeholders, shown instead of the number"), Form::WithPreview);
    form->addChoice(fields, QObject::tr("Show as"), { "render-type" }, { "INTEGER", "HEARTS" }, "INTEGER", false,
                    QObject::tr("INTEGER shows the number or text, HEARTS draws the value as hearts"));
    form->addText(fields, QObject::tr("Title (Bedrock only)"), { "title" }, "TAB",
                  QObject::tr("Only Bedrock Edition players see the title"));
    form->addText(fields, QObject::tr("Disable condition"), { "disable-condition" }, "%world%=disabledworld",
                  conditionHelp() + "\n" + QObject::tr("Players who meet it don't see the values. Leave it empty to never disable it."));
    layout->addStretch(1);
    return { QObject::tr("Playerlist Objective"), QObject::tr("Player list"), File::Config, scrollable(content, parent),
             [form] { form->load(); } };
}

/// The player list: where each slot is in the grid of 4 columns of 20
QPoint slotPosition(int slot, bool rows)
{
    const int index = slot - 1;
    return rows ? QPoint(index % 4, index / 4) : QPoint(index / 20, index % 20);
}

QList<int> slotRange(const QString& text)
{
    QList<int> numbers;
    const auto parts = text.trimmed().split('-');
    bool okFrom = false;
    bool okTo = false;
    const int from = parts.value(0).trimmed().toInt(&okFrom);
    const int to = parts.size() > 1 ? parts.value(1).trimmed().toInt(&okTo) : from;
    if (okFrom && (parts.size() == 1 || okTo)) {
        for (int slot = from; slot <= to && slot <= 80; slot++) {
            numbers << slot;
        }
    }
    return numbers;
}

Section layoutSection(Context* context, QWidget* parent)
{
    // the slots of a layout take room, so the whole section scrolls
    auto* widget = new QWidget();
    auto* layout = new QVBoxLayout(widget);
    layout->addWidget(
        intro(QObject::tr("Turns the player list into a fixed grid of 80 slots, with texts in some slots and groups of players "
                          "in others. A player sees the first layout whose condition they meet."),
              "Feature-guide:-Layout", widget));

    // the settings of the feature
    auto* top = new QWidget();
    auto* topLayout = new QVBoxLayout(top);
    topLayout->setContentsMargins(0, 0, 0, 0);
    auto* form = new Form(context, fileMap(context, File::Config, { "layout" }), top);
    auto* fields = addGroup(topLayout, QObject::tr("Layout"), top);
    form->addBool(fields, QObject::tr("Use a layout"), { "enabled" }, false);
    auto* direction =
        form->addChoice(fields, QObject::tr("Slot order"), { "direction" }, { "COLUMNS", "ROWS" }, "COLUMNS", false,
                        QObject::tr("COLUMNS numbers the slots top to bottom, then left to right; ROWS left to right, then top to "
                                    "bottom. Groups fill their slots in this order too."));
    form->addText(fields, QObject::tr("Default skin"), { "default-skin" }, "mineskin:37e93c8e12cd426cb28fce31969e0674",
                  QObject::tr("The skin of slots without one of their own: mineskin:<id>, player:<name> or texture:<texture>"));
    form->addBool(fields, QObject::tr("Show how many players don't fit"), { "enable-remaining-players-text" }, true,
                  QObject::tr("When a group has more players than slots, its last slot says how many more there are"));
    form->addText(fields, QObject::tr("Text for players that don't fit"), { "remaining-players-text" }, "... and %s more",
                  QObject::tr("%s is how many more players there are"), Form::WithPreview);
    form->addInt(fields, QObject::tr("Ping of fixed and empty slots"), { "empty-slot-ping-value" }, 1000, -1, 1000000,
                 QObject::tr("Below 0: a cross; 0-149: 5 bars; 150-299: 4; 300-599: 3; 600-999: 2; 1000 and more: 1 bar"));

    // skins for ranges of slots
    auto* skinsBox = new QGroupBox(QObject::tr("Default skins of slots"), top);
    auto* skinsLayout = new QHBoxLayout(skinsBox);
    const auto skins = fileMap(context, File::Config, { "layout", "default-skins" });
    EntryList::Options skinOptions;
    skinOptions.noun = QObject::tr("Skin");
    skinOptions.initialize = [](const Yaml::NodePtr& skin) {
        skin->child("skin")->setText("mineskin:37e93c8e12cd426cb28fce31969e0674");
        skin->child("slots")->setStrings({ "1-20" });
    };
    auto* skinList = new EntryList(context, skins, skinOptions, skinsBox);
    skinList->setMaximumHeight(170);
    auto* skinDetail = new QWidget(skinsBox);
    auto* skinForm = new QFormLayout(skinDetail);
    auto* skin = new Form(context, entryOf(skins, [skinList] { return skinList->current(); }), skinDetail);
    skin->addText(skinForm, QObject::tr("Skin"), { "skin" }, {}, QObject::tr("mineskin:<id>, player:<name> or texture:<texture>"));
    skin->addLines(skinForm, QObject::tr("Slots"), { "slots" }, {}, QObject::tr("Ranges like 1-20, one per line"));
    skinsLayout->addWidget(skinList, 1);
    skinsLayout->addWidget(skinDetail, 2);
    follow(skinList, skin, skinDetail);
    topLayout->addWidget(skinsBox);
    layout->addWidget(top);

    // the layouts
    const auto layouts = fileMap(context, File::Config, { "layout", "layouts" });
    EntryList::Options options;
    options.noun = QObject::tr("Layout");
    options.ordered = true;
    options.hint = QObject::tr("Players see the first layout whose condition they meet.");
    options.initialize = [](const Yaml::NodePtr& entry) {
        entry->child("fixed-slots")->setStrings({ "1|&3Welcome", "2|&b%player%" });
        auto players = entry->child("groups")->child("players");
        players->child("slots")->setStrings({ "21-80" });
    };
    auto* list = new EntryList(context, layouts, options);
    auto* detail = new QWidget();
    auto* detailLayout = new QVBoxLayout(detail);
    auto* detailForm = new QFormLayout();
    detailLayout->addLayout(detailForm);
    const auto current = entryOf(layouts, [list] { return list->current(); });
    auto* entry = new Form(context, current, detail);
    entry->addText(detailForm, QObject::tr("Display condition"), { "display-condition" }, QObject::tr("none, always shown"),
                   conditionHelp(), Form::RemoveWhenEmpty);
    entry->addText(detailForm, QObject::tr("Default skin"), { "default-skin" }, QObject::tr("the one above"),
                   QObject::tr("The skin of this layout's slots without one of their own"), Form::RemoveWhenEmpty);
    auto* slotCount = new QSpinBox();
    slotCount->setRange(-1, 80);
    slotCount->setSpecialValueText(QObject::tr("Not set (80)"));
    slotCount->setToolTip(QObject::tr("How many slots the player list has, 1.19.3 and newer only"));
    detailForm->addRow(QObject::tr("Slots:"), slotCount);

    auto* fixed = new ListTable(
        { { QObject::tr("Slot"), {}, true, "1" },
          { QObject::tr("Text"), {}, true, "" },
          { QObject::tr("Skin"), {}, true, "" },
          { QObject::tr("Ping"), {}, true, "" } },
        [](const QString& text) { return text.split('|'); },
        [](QStringList cells) {
            while (cells.size() > 2 && cells.last().isEmpty()) {
                cells.removeLast();
            }
            return cells.join('|');
        });
    fixed->setToolTip(QObject::tr("Slots with a fixed text. Skin and ping are optional; the ping can be a placeholder."));
    fixed->setStretchColumn(1);
    fixed->addFormatButton(context, 1, QObject::tr("Text of the Slot"));
    auto* fixedBox = new QGroupBox(QObject::tr("Fixed slots"), detail);
    auto* fixedLayout = new QVBoxLayout(fixedBox);
    fixedLayout->addWidget(fixed);
    detailLayout->addWidget(fixedBox);

    // the groups of players in a layout
    auto* groupsBox = new QGroupBox(QObject::tr("Player groups"), detail);
    auto* groupsLayout = new QHBoxLayout(groupsBox);
    const auto groups = [current](bool create) -> Yaml::NodePtr {
        auto layoutNode = current(create);
        if (!layoutNode) {
            return nullptr;
        }
        return create ? layoutNode->child("groups") : (layoutNode->isMap() ? layoutNode->get("groups") : nullptr);
    };
    EntryList::Options groupOptions;
    groupOptions.noun = QObject::tr("Player group");
    groupOptions.ordered = true;
    groupOptions.hint = QObject::tr("Players go into the first group whose condition they meet.");
    groupOptions.initialize = [](const Yaml::NodePtr& group) { group->child("slots")->setStrings({ "21-40" }); };
    auto* groupList = new EntryList(context, groups, groupOptions, groupsBox);
    groupList->setMinimumHeight(190);
    auto* groupDetail = new QWidget(groupsBox);
    auto* groupForm = new QFormLayout(groupDetail);
    auto* group = new Form(context, entryOf(groups, [groupList] { return groupList->current(); }), groupDetail);
    group->addText(groupForm, QObject::tr("Display condition"), { "display-condition" }, QObject::tr("none, everyone left"),
                   conditionHelp() + "\n" + QObject::tr("Conditions here can also check the viewer, like %viewer:server%=%server%."),
                   Form::RemoveWhenEmpty);
    groupsLayout->addWidget(groupList, 1);
    groupsLayout->addWidget(groupDetail, 2);
    detailLayout->addWidget(groupsBox);

    // what the slots hold
    auto* gridBox = new QGroupBox(QObject::tr("Slots"), detail);
    auto* gridLayout = new QVBoxLayout(gridBox);
    auto* grid = new QTableWidget(20, 4, gridBox);
    grid->setEditTriggers(QAbstractItemView::NoEditTriggers);
    grid->horizontalHeader()->setSectionResizeMode(QHeaderView::Stretch);
    grid->verticalHeader()->setSectionResizeMode(QHeaderView::ResizeToContents);
    grid->setMinimumHeight(420);
    gridLayout->addWidget(grid);
    detailLayout->addWidget(gridBox);

    auto updateGrid = [grid, direction, slotCount, fixed, groups] {
        grid->clearContents();
        const bool rows = direction->currentText() == "ROWS";
        const int count = slotCount->value() < 0 ? 80 : slotCount->value();
        for (int slot = 1; slot <= 80; slot++) {
            const auto position = slotPosition(slot, rows);
            auto* item = new QTableWidgetItem(QString::number(slot));
            item->setForeground(QPalette().color(QPalette::PlaceholderText));
            if (slot > count) {
                item->setBackground(QPalette().color(QPalette::AlternateBase));
                item->setToolTip(QObject::tr("Slot %1 isn't shown: the layout has %2 slots").arg(slot).arg(count));
            }
            grid->setItem(position.y(), position.x(), item);
        }
        // the groups, in their order; a slot belongs to the first group that has it
        auto groupsNode = groups(false);
        QSet<int> taken;
        if (groupsNode && groupsNode->isMap()) {
            int index = 0;
            for (const auto& name : groupsNode->keys()) {
                auto ranges = groupsNode->get(name)->isMap() ? groupsNode->get(name)->get("slots") : nullptr;
                const auto tint = QColor::fromHsv((index++ * 67) % 360, 60, 235);
                for (const auto& range : ranges ? ranges->strings() : QStringList()) {
                    for (const int slot : slotRange(range)) {
                        if (slot < 1 || taken.contains(slot)) {
                            continue;
                        }
                        taken.insert(slot);
                        const auto position = slotPosition(slot, rows);
                        auto* item = grid->item(position.y(), position.x());
                        item->setText(QString("%1 · %2").arg(slot).arg(name));
                        item->setBackground(tint);
                        item->setForeground(Qt::black);
                        item->setToolTip(QObject::tr("Slot %1: players of the group \"%2\"").arg(slot).arg(name));
                    }
                }
            }
        }
        for (const auto& line : fixed->strings()) {
            const auto parts = line.split('|');
            bool ok = false;
            const int slot = parts.value(0).trimmed().toInt(&ok);
            if (!ok || slot < 1 || slot > 80) {
                continue;
            }
            const auto position = slotPosition(slot, rows);
            auto* item = grid->item(position.y(), position.x());
            const auto runs = Server::TabPlugin::format(parts.value(1));
            item->setText(QString("%1 · %2").arg(slot).arg(Server::TabPlugin::plainText(parts.value(1))));
            item->setBackground(QColor(0x1d, 0x1d, 0x20));
            item->setForeground(!runs.isEmpty() && runs.first().color ? *runs.first().color : QColor(Qt::white));
            item->setToolTip(QObject::tr("Slot %1: %2").arg(slot).arg(parts.value(1)));
        }
    };

    entry->addLoader([entry, slotCount] {
        auto value = entry->node({ "slot-count" });
        const auto number = value ? value->toInt() : std::nullopt;
        slotCount->setValue(number ? static_cast<int>(*number) : -1);
    });
    entry->addLoader([entry, fixed] {
        auto value = entry->node({ "fixed-slots" });
        fixed->setStrings(value ? value->strings() : QStringList());
    });
    QObject::connect(slotCount, &QSpinBox::valueChanged, detail, [entry, updateGrid](int value) {
        updateGrid();
        if (entry->isLoading()) {
            return;
        }
        if (value < 0) {
            entry->remove({ "slot-count" });
        } else if (auto node = entry->ensure({ "slot-count" })) {
            node->setInt(value);
        }
        entry->edited();
    });
    QObject::connect(fixed, &ListTable::edited, detail, [entry, fixed, updateGrid] {
        updateGrid();
        if (entry->isLoading()) {
            return;
        }
        if (auto node = entry->ensure({ "fixed-slots" })) {
            node->setStrings(fixed->strings());
            entry->edited();
        }
    });
    group->addLines(groupForm, QObject::tr("Slots"), { "slots" }, {},
                    QObject::tr("Ranges of slots like 24-40, or single slots, one per line"),
                    [updateGrid](const QStringList&) { updateGrid(); });
    QObject::connect(direction, &QComboBox::currentTextChanged, detail, [updateGrid] { updateGrid(); });
    follow(groupList, group, groupDetail, updateGrid);
    follow(list, entry, detail, [groupList, updateGrid] {
        groupList->reload();
        updateGrid();
    });
    auto* layoutsBox = new QGroupBox(QObject::tr("Layouts"), widget);
    auto* layoutsLayout = new QHBoxLayout(layoutsBox);
    list->setParent(layoutsBox);
    list->setMinimumWidth(180);
    layoutsLayout->addWidget(list, 1, Qt::AlignTop);
    layoutsLayout->addWidget(detail, 4);
    list->setMinimumHeight(320);
    layout->addWidget(layoutsBox);

    return { QObject::tr("Layout"), QObject::tr("Player list"), File::Config, scrollable(widget, parent), [form, list, skinList] {
                form->load();
                skinList->reload();
                list->reload();
            } };
}

/// Named lists of worlds or servers, like shared-playerlist-world-groups
QGroupBox* namedLists(Context* context,
                      const Form::Root& map,
                      const QString& title,
                      const QString& noun,
                      const QString& itemsLabel,
                      const QString& help,
                      QWidget* parent,
                      EntryList** listOut)
{
    auto* box = new QGroupBox(title, parent);
    auto* layout = new QHBoxLayout(box);
    EntryList::Options options;
    options.noun = noun;
    options.type = Yaml::Node::Type::List;
    auto* list = new EntryList(context, map, options, box);
    list->setMinimumHeight(180);
    auto* detail = new QWidget(box);
    auto* form = new QFormLayout(detail);
    auto* entry = new Form(context, entryOf(map, [list] { return list->current(); }), detail);
    entry->addLines(form, itemsLabel, {}, {}, help);
    layout->addWidget(list, 1);
    layout->addWidget(detail, 2);
    follow(list, entry, detail);
    *listOut = list;
    return box;
}

Section perWorldSection(Context* context, QWidget* parent)
{
    auto* content = new QWidget();
    auto* layout = new QVBoxLayout(content);
    layout->addWidget(
        intro(QObject::tr("Players only see the players of their own world in the player list, or of the worlds grouped with it."),
              "Feature-guide:-Per-world-playerlist", content));
    auto* form = new Form(context, fileMap(context, File::Config, { "per-world-playerlist" }), content);
    auto* fields = addGroup(layout, QObject::tr("Per-world player list"), content);
    form->addBool(fields, QObject::tr("Only show the players of the same world"), { "enabled" }, false);
    form->addBool(fields, QObject::tr("Players with tab.bypass see everyone"), { "allow-bypass-permission" }, false);
    form->addLines(fields, QObject::tr("Worlds where everyone is seen"), { "ignore-effect-in-worlds" }, { "ignoredworld", "build" },
                   QObject::tr("One world per line"));
    EntryList* list = nullptr;
    layout->addWidget(namedLists(context, fileMap(context, File::Config, { "per-world-playerlist", "shared-playerlist-world-groups" }),
                                 QObject::tr("Worlds that share a player list"), QObject::tr("World group"), QObject::tr("Worlds"),
                                 QObject::tr("One world per line. Players in any of these worlds see each other."), content, &list));
    layout->addStretch(1);
    return { QObject::tr("Per-world Playerlist"), QObject::tr("Player list"), File::Config, scrollable(content, parent), [form, list] {
                form->load();
                list->reload();
            } };
}

Section globalPlayerlistSection(Context* context, QWidget* parent)
{
    auto* content = new QWidget();
    auto* layout = new QVBoxLayout(content);
    layout->addWidget(intro(QObject::tr("On a proxy: players see the players of the other servers in the player list too."),
                            "Feature-guide:-Global-playerlist", content));
    auto* form = new Form(context, fileMap(context, File::Config, { "global-playerlist" }), content);
    auto* fields = addGroup(layout, QObject::tr("Global player list"), content);
    form->addBool(fields, QObject::tr("Show the players of all servers"), { "enabled" }, false);
    form->addBool(fields, QObject::tr("Show players of other servers as spectators"), { "display-others-as-spectators" }, false);
    form->addBool(fields, QObject::tr("Show vanished players as spectators to those who can see them"),
                  { "display-vanished-players-as-spectators" }, true, QObject::tr("For players with tab.seevanished"));
    form->addBool(fields, QObject::tr("Servers in no group only see themselves"), { "isolate-unlisted-servers" }, false);
    form->addBool(fields, QObject::tr("Update the ping of players on other servers"), { "update-latency" }, false);
    form->addLines(fields, QObject::tr("Servers that see everyone"), { "spy-servers" }, { "spyserver1" },
                   QObject::tr("Players on these servers see all players of the network, one server per line"));
    EntryList* list = nullptr;
    layout->addWidget(namedLists(context, fileMap(context, File::Config, { "global-playerlist", "server-groups" }),
                                 QObject::tr("Servers that share a player list"), QObject::tr("Server group"), QObject::tr("Servers"),
                                 QObject::tr("One server per line. Use %playerlist-group_<name>% for how many players a group has."),
                                 content, &list));
    layout->addStretch(1);
    return { QObject::tr("Global Playerlist"), QObject::tr("Player list"), File::Config, scrollable(content, parent), [form, list] {
                form->load();
                list->reload();
            } };
}

Section extrasSection(Context* context, QWidget* parent)
{
    auto* content = new QWidget();
    auto* layout = new QVBoxLayout(content);
    auto* spectatorForm = new Form(context, fileMap(context, File::Config, { "prevent-spectator-effect" }), content);
    layout->addWidget(intro(QObject::tr("Spectators are normally shown in gray at the bottom of the player list."),
                            "Feature-guide:-Spectator-fix", content));
    auto* spectator = addGroup(layout, QObject::tr("Spectators"), content);
    spectatorForm->addBool(spectator, QObject::tr("Show spectators like everyone else"), { "enabled" }, false,
                           QObject::tr("Players with tab.spectatorbypass still see them as spectators"));
    layout->addWidget(intro(QObject::tr("Shows the same connection bars for everyone instead of their real ping."),
                            "Feature-guide:-Ping-Spoof", content));
    auto* pingForm = new Form(context, fileMap(context, File::Config, { "ping-spoof" }), content);
    auto* ping = addGroup(layout, QObject::tr("Ping"), content);
    pingForm->addBool(ping, QObject::tr("Show the same ping for everyone"), { "enabled" }, false);
    pingForm->addInt(ping, QObject::tr("Ping"), { "value" }, 0, -1, 1000000,
                     QObject::tr("Below 0: a cross; 0-149: 5 bars; 150-299: 4; 300-599: 3; 600-999: 2; 1000 and more: 1 bar"), " ms");
    layout->addStretch(1);
    return { QObject::tr("Spectators & Ping"), QObject::tr("Player list"), File::Config, scrollable(content, parent),
             [spectatorForm, pingForm] {
                 spectatorForm->load();
                 pingForm->load();
             } };
}

// --- above players -------------------------------------------------------------------------------------------------------

Section nametagsSection(Context* context, QWidget* parent)
{
    auto* content = new QWidget();
    auto* layout = new QVBoxLayout(content);
    layout->addWidget(
        intro(QObject::tr("Prefixes and suffixes around the names above players' heads, set for groups and players in Groups and "
                          "Players. TAB puts every player in a team for this, which also sorts the player list."),
              "Feature-guide:-Nametags", content));
    auto* form = new Form(context, fileMap(context, File::Config, { "scoreboard-teams" }), content);
    auto* fields = addGroup(layout, QObject::tr("Nametags"), content);
    form->addBool(fields, QObject::tr("Change nametags (and sort the player list)"), { "enabled" }, true);
    form->addBoolOrCondition(fields, QObject::tr("Players push each other"), { "enable-collision" }, true,
                             QObject::tr("true, false, or a condition players must meet to push others"));
    form->addBoolOrCondition(fields, QObject::tr("Hide nametags"), { "invisible-nametags" }, false,
                             QObject::tr("true, false, or a condition: players who meet it have no nametag"));
    form->addBool(fields, QObject::tr("See invisible teammates"), { "can-see-friendly-invisibles" }, false,
                  QObject::tr("Only matters with plugins that make copies of players, like sitting or disguises"));
    form->addText(fields, QObject::tr("Disable condition"), { "disable-condition" }, "%world%=disabledworld",
                  conditionHelp() + "\n" + QObject::tr("Leave it empty to never disable it."));

    auto* sortingForm = addGroup(layout, QObject::tr("Sorting the player list"), content);
    sortingForm->addRow(
        hint(QObject::tr("Players are sorted by the first type, and those that are equal there by the next one."), content));
    static const QStringList s_types{ "GROUPS",
                                      "PERMISSIONS",
                                      "PLACEHOLDER",
                                      "PLACEHOLDER_A_TO_Z",
                                      "PLACEHOLDER_Z_TO_A",
                                      "PLACEHOLDER_LOW_TO_HIGH",
                                      "PLACEHOLDER_HIGH_TO_LOW" };
    auto* sorting = new ListTable(
        { { QObject::tr("Sort by"), s_types, false, "GROUPS" }, { QObject::tr("Value"), {}, true, "" } },
        [](const QString& text) {
            const auto colon = text.indexOf(':');
            return colon < 0 ? QStringList{ text, QString() } : QStringList{ text.left(colon), text.mid(colon + 1) };
        },
        [](const QStringList& cells) { return cells.value(1).isEmpty() ? cells.value(0) : cells.value(0) + ":" + cells.value(1); });
    sorting->setToolTip(
        QObject::tr("GROUPS: groups in order, like owner,admin,default\n"
                    "PERMISSIONS: permissions in order, like tab.sort.owner,tab.sort.admin\n"
                    "PLACEHOLDER: a placeholder and its outputs in order, like %essentials_afk%:no,yes\n"
                    "PLACEHOLDER_A_TO_Z, Z_TO_A, LOW_TO_HIGH, HIGH_TO_LOW: a placeholder, like %player%"));
    sortingForm->addRow(sorting);
    form->addLoader([form, sorting] {
        auto value = form->node({ "sorting-types" });
        sorting->setStrings(value ? value->strings()
                                  : QStringList{ "GROUPS:owner,admin,mod,helper,builder,vip,default", "PLACEHOLDER_A_TO_Z:%player%" });
    });
    QObject::connect(sorting, &ListTable::edited, content, [form, sorting] {
        if (form->isLoading()) {
            return;
        }
        if (auto value = form->ensure({ "sorting-types" })) {
            value->setStrings(sorting->strings());
            form->edited();
        }
    });
    form->addBool(sortingForm, QObject::tr("Sort upper and lower case apart (A-Z, then a-z)"), { "case-sensitive-sorting" }, true);
    layout->addStretch(1);
    return { QObject::tr("Nametags & Sorting"), QObject::tr("Above players"), File::Config, scrollable(content, parent),
             [form] { form->load(); } };
}

Section belownameSection(Context* context, QWidget* parent)
{
    auto* content = new QWidget();
    auto* layout = new QVBoxLayout(content);
    layout->addWidget(
        intro(QObject::tr("A line below the names above players' heads, like their health."), "Feature-guide:-Belowname", content));
    auto* form = new Form(context, fileMap(context, File::Config, { "belowname-objective" }), content);
    auto* fields = addGroup(layout, QObject::tr("Below names"), content);
    form->addBool(fields, QObject::tr("Show a line below names"), { "enabled" }, false);
    form->addText(fields, QObject::tr("Value (1.20.2 and older)"), { "value" }, "%health%",
                  QObject::tr("A whole number, or a placeholder that gives one. Newer players see the text below instead."));
    form->addText(fields, QObject::tr("Text (1.20.3 and newer)"), { "fancy-value" }, "&c%health%",
                  QObject::tr("Any text with placeholders. Since 26.2, an empty text hides the line."), Form::WithPreview);
    form->addText(fields, QObject::tr("Text on NPCs (1.20.3 to 26.1)"), { "fancy-value-default" }, "NPC",
                  QObject::tr("Shown on player entities that aren't real players"), Form::WithPreview);
    form->addText(fields, QObject::tr("Title"), { "title" }, "&cHealth",
                  QObject::tr("The same text after the value on everyone, like Health"), Form::WithPreview);
    form->addInt(fields, QObject::tr("Visible from"), { "view-distance" }, 10, 0, 1000,
                 QObject::tr("How close players must be to see it, 26.1 and newer only"), QObject::tr(" blocks"));
    form->addText(fields, QObject::tr("Disable condition"), { "disable-condition" }, "%world%=disabledworld",
                  conditionHelp() + "\n" + QObject::tr("Leave it empty to never disable it."));
    layout->addStretch(1);
    return { QObject::tr("Belowname"), QObject::tr("Above players"), File::Config, scrollable(content, parent), [form] { form->load(); } };
}

// --- on the screen -------------------------------------------------------------------------------------------------------

Section scoreboardSection(Context* context, QWidget* parent)
{
    auto* widget = new QWidget(parent);
    auto* layout = new QVBoxLayout(widget);
    layout->addWidget(
        intro(QObject::tr("The sidebar on the right of the screen. A player sees the first scoreboard whose condition they meet."),
              "Feature-guide:-Scoreboard", widget));
    auto* form = new Form(context, fileMap(context, File::Config, { "scoreboard" }), widget);
    auto* top = new QGroupBox(QObject::tr("Scoreboard"), widget);
    auto* topLayout = new QHBoxLayout(top);
    auto* left = new QFormLayout();
    auto* right = new QFormLayout();
    topLayout->addLayout(left);
    topLayout->addLayout(right);
    form->addBool(left, QObject::tr("Show a scoreboard"), { "enabled" }, false);
    form->addBool(left, QObject::tr("Remember who turned it off"), { "remember-toggle-choice" }, false,
                  QObject::tr("Keeps it off for players who turned it off, also after restarts"));
    form->addBool(left, QObject::tr("Hidden until turned on"), { "hidden-by-default" }, false);
    form->addText(right, QObject::tr("Command to turn it on and off"), { "toggle-command" }, "/sb",
                  QObject::tr("Players need tab.scoreboard.toggle. Restart the server after changing it."));
    form->addInt(right, QObject::tr("Delay after joining"), { "delay-on-join-milliseconds" }, 0, 0, 600000, {}, QObject::tr(" ms"));
    layout->addWidget(top);

    const auto scoreboards = fileMap(context, File::Config, { "scoreboard", "scoreboards" });
    EntryList::Options options;
    options.noun = QObject::tr("Scoreboard");
    options.ordered = true;
    options.hint = QObject::tr("Players see the first scoreboard whose condition they meet.");
    options.initialize = [](const Yaml::NodePtr& scoreboard) {
        scoreboard->child("title")->setText("&e&lMy Server");
        scoreboard->child("lines")->setStrings({ "&7%date%", "", "&fOnline: &a%online%", "&fPing: &a%ping%ms" });
    };
    auto* list = new EntryList(context, scoreboards, options);
    auto* detail = new QWidget();
    auto* detailLayout = new QHBoxLayout(detail);
    auto* detailForm = new QFormLayout();
    detailLayout->addLayout(detailForm, 3);
    auto* scoreboard = new Form(context, entryOf(scoreboards, [list] { return list->current(); }), detail);
    auto* preview = new Preview(context);
    preview->setAlignment(Qt::AlignTop | Qt::AlignLeft);
    preview->setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Preferred);
    auto* previewColumn = new QVBoxLayout();
    previewColumn->addWidget(preview);
    previewColumn->addStretch(1);
    detailLayout->addLayout(previewColumn, 2);

    scoreboard->addText(detailForm, QObject::tr("Display condition"), { "display-condition" }, QObject::tr("none, always shown"),
                        conditionHelp(), Form::RemoveWhenEmpty);
    auto* title = scoreboard->addText(detailForm, QObject::tr("Title"), { "title" }, {}, QObject::tr("Up to 32 characters before 1.13"),
                                      Form::Formatted);
    auto* lines =
        scoreboard->addRichLines(detailForm, QObject::tr("Lines"), { "lines" }, {},
                                 QObject::tr("Up to 15 lines. Text after || is shown on the right (1.20.3 and newer), and a number after "
                                             "a second || is the red score of older versions. A line that is only a placeholder with an "
                                             "empty value is left out."));
    lines->setMinimumLines(15);
    auto updatePreview = [preview, title, lines] { preview->showScoreboard(title->text(), lines->lines()); };
    QObject::connect(title, &QLineEdit::textChanged, detail, updatePreview);
    QObject::connect(lines, &RichTextEdit::edited, detail, updatePreview);

    auto* actions = new QHBoxLayout();
    auto* announce = new QPushButton(QObject::tr("Announce..."), detail);
    announce->setToolTip(QObject::tr("Shows this scoreboard to everyone for a while"));
    auto* show = new QPushButton(QObject::tr("Show to Player..."), detail);
    actions->addWidget(announce);
    actions->addWidget(show);
    actions->addStretch(1);
    detailForm->addRow(actions);
    QObject::connect(announce, &QPushButton::clicked, detail, [context, list, detail] {
        bool ok = false;
        const int seconds =
            QInputDialog::getInt(detail, QObject::tr("Announce Scoreboard"),
                                 QObject::tr("Show \"%1\" to everyone for how many seconds?").arg(list->current()), 30, 1, 86400, 1, &ok);
        if (ok) {
            context->run({ QString("scoreboard announce %1 %2").arg(list->current()).arg(seconds) }, detail);
        }
    });
    QObject::connect(show, &QPushButton::clicked, detail, [context, list, detail] {
        const auto player = askPlayer(context, detail, QObject::tr("Show Scoreboard"));
        if (!player.isEmpty()) {
            context->run({ QString("scoreboard show %1 %2").arg(list->current(), player) }, detail);
        }
    });
    layout->addWidget(listAndDetail(list, detail, widget), 1);
    follow(list, scoreboard, detail, updatePreview);
    return { QObject::tr("Scoreboards"), QObject::tr("On screen"), File::Config, widget, [form, list] {
                form->load();
                list->reload();
            } };
}

Section bossbarSection(Context* context, QWidget* parent)
{
    auto* widget = new QWidget(parent);
    auto* layout = new QVBoxLayout(widget);
    layout->addWidget(
        intro(QObject::tr("Bars at the top of the screen. Everyone sees the bars whose condition they meet; announcement bars only "
                          "show when announced."),
              "Feature-guide:-Bossbar", widget));
    auto* form = new Form(context, fileMap(context, File::Config, { "bossbar" }), widget);
    auto* top = new QGroupBox(QObject::tr("Boss bars"), widget);
    auto* topLayout = new QHBoxLayout(top);
    auto* left = new QFormLayout();
    auto* right = new QFormLayout();
    topLayout->addLayout(left);
    topLayout->addLayout(right);
    form->addBool(left, QObject::tr("Show boss bars"), { "enabled" }, false);
    form->addBool(left, QObject::tr("Remember who turned them off"), { "remember-toggle-choice" }, false);
    form->addBool(left, QObject::tr("Hidden until turned on"), { "hidden-by-default" }, false);
    form->addText(right, QObject::tr("Command to turn them on and off"), { "toggle-command" }, "/bossbar",
                  QObject::tr("Players need tab.bossbar.toggle. Restart the server after changing it."));
    layout->addWidget(top);

    const auto bars = fileMap(context, File::Config, { "bossbar", "bars" });
    EntryList::Options options;
    options.noun = QObject::tr("Bar");
    options.ordered = true;
    options.initialize = [](const Yaml::NodePtr& bar) {
        bar->child("style")->setText("PROGRESS");
        bar->child("color")->setText("BLUE");
        bar->child("progress")->setText("100");
        bar->child("text")->setText("&fWelcome to &b%server%");
    };
    auto* list = new EntryList(context, bars, options);
    auto* detail = new QWidget();
    auto* detailForm = new QFormLayout(detail);
    auto* bar = new Form(context, entryOf(bars, [list] { return list->current(); }), detail);
    bar->addText(detailForm, QObject::tr("Text"), { "text" }, {}, QObject::tr("The text on the bar, with placeholders"), Form::WithPreview);
    auto* color =
        bar->addChoice(detailForm, QObject::tr("Color"), { "color" }, { "BLUE", "GREEN", "PINK", "PURPLE", "RED", "WHITE", "YELLOW" },
                       "PURPLE", true, QObject::tr("One of the colors, or a placeholder or animation that gives one"));
    bar->addChoice(detailForm, QObject::tr("Style"), { "style" }, { "PROGRESS", "NOTCHED_6", "NOTCHED_10", "NOTCHED_12", "NOTCHED_20" },
                   "PROGRESS", true, QObject::tr("One bar, or a bar in 6, 10, 12 or 20 parts; also a placeholder"));
    auto* progress = bar->addText(detailForm, QObject::tr("Filled (%)"), { "progress" }, "100",
                                  QObject::tr("0 to 100, decimals allowed, or a placeholder that gives a number"));
    auto* meter = new QProgressBar(detail);
    meter->setRange(0, 1000);
    meter->setTextVisible(false);
    meter->setFixedHeight(10);
    detailForm->addRow(QString(), meter);
    auto updateMeter = [meter, color, progress] {
        static const QHash<QString, QString> s_colors{ { "BLUE", "#3fa8ff" },   { "GREEN", "#4ce04c" }, { "PINK", "#ff5ad2" },
                                                       { "PURPLE", "#a35cff" }, { "RED", "#ff4040" },   { "WHITE", "#f0f0f0" },
                                                       { "YELLOW", "#ffe640" } };
        bool ok = false;
        const auto value = progress->text().trimmed().toDouble(&ok);
        meter->setValue(ok ? static_cast<int>(qBound(0.0, value, 100.0) * 10) : 1000);
        meter->setStyleSheet(QString("QProgressBar { background: #333; border: none; } QProgressBar::chunk { background: %1; }")
                                 .arg(s_colors.value(color->currentText().toUpper(), "#a35cff")));
    };
    QObject::connect(color, &QComboBox::currentTextChanged, detail, updateMeter);
    QObject::connect(progress, &QLineEdit::textChanged, detail, updateMeter);
    bar->addBool(detailForm, QObject::tr("Only when announced"), { "announcement-bar" }, false,
                 QObject::tr("The bar only shows while it is announced with the button below or /tab bossbar announce"));
    bar->addText(detailForm, QObject::tr("Display condition"), { "display-condition" }, QObject::tr("none, always shown"), conditionHelp(),
                 Form::RemoveWhenEmpty);

    auto* actions = new QHBoxLayout();
    auto* announce = new QPushButton(QObject::tr("Announce..."), detail);
    announce->setToolTip(QObject::tr("Shows this bar to everyone for a while"));
    auto* send = new QPushButton(QObject::tr("Send to Player..."), detail);
    actions->addWidget(announce);
    actions->addWidget(send);
    actions->addStretch(1);
    detailForm->addRow(actions);
    QObject::connect(announce, &QPushButton::clicked, detail, [context, list, detail] {
        bool ok = false;
        const int seconds =
            QInputDialog::getInt(detail, QObject::tr("Announce Bar"),
                                 QObject::tr("Show \"%1\" to everyone for how many seconds?").arg(list->current()), 30, 1, 86400, 1, &ok);
        if (ok) {
            context->run({ QString("bossbar announce %1 %2").arg(list->current()).arg(seconds) }, detail);
        }
    });
    QObject::connect(send, &QPushButton::clicked, detail, [context, list, detail] {
        const auto player = askPlayer(context, detail, QObject::tr("Send Bar"));
        if (player.isEmpty()) {
            return;
        }
        bool ok = false;
        const int seconds =
            QInputDialog::getInt(detail, QObject::tr("Send Bar"),
                                 QObject::tr("Show \"%1\" to %2 for how many seconds?").arg(list->current(), player), 30, 1, 86400, 1, &ok);
        if (ok) {
            context->run({ QString("bossbar send %1 %2 %3").arg(player, list->current()).arg(seconds) }, detail);
        }
    });
    layout->addWidget(listAndDetail(list, detail, widget), 1);
    follow(list, bar, detail, updateMeter);
    return { QObject::tr("Boss Bars"), QObject::tr("On screen"), File::Config, widget, [form, list] {
                form->load();
                list->reload();
            } };
}

// --- texts ---------------------------------------------------------------------------------------------------------------

Section animationsSection(Context* context, QWidget* parent)
{
    auto* widget = new QWidget(parent);
    auto* layout = new QVBoxLayout(widget);
    layout->addWidget(
        intro(QObject::tr("Texts that change on their own. Use them anywhere with %animation:<name>%."), "Animations", widget));
    const auto animations = fileMap(context, File::Animations, {});
    EntryList::Options options;
    options.noun = QObject::tr("Animation");
    options.initialize = [](const Yaml::NodePtr& animation) {
        animation->child("change-interval")->setInt(500);
        animation->child("texts")->setStrings({ "&aHello", "&bHello", "&dHello" });
    };
    auto* list = new EntryList(context, animations, options);
    auto* detail = new QWidget();
    auto* detailForm = new QFormLayout(detail);
    auto* animation = new Form(context, entryOf(animations, [list] { return list->current(); }), detail);
    auto* usage = new QLineEdit(detail);
    usage->setReadOnly(true);
    usage->setToolTip(QObject::tr("Copy this into a text to use the animation"));
    detailForm->addRow(QObject::tr("Use it as:"), usage);
    auto* interval = animation->addInt(detailForm, QObject::tr("Next text after"), { "change-interval" }, 1000, 50, 3600000,
                                       QObject::tr("How long each text shows, in steps of 50 ms"), QObject::tr(" ms"));
    interval->setSingleStep(50);
    auto* texts = animation->addRichLines(detailForm, QObject::tr("Texts"), { "texts" }, {},
                                          QObject::tr("One text per line, shown one after another"));
    texts->setMinimumLines(14);
    auto* preview = new Preview(context);
    detailForm->addRow(QObject::tr("Preview:"), preview);
    auto* timer = new QTimer(detail);
    auto frame = std::make_shared<int>(0);
    QObject::connect(timer, &QTimer::timeout, detail, [preview, texts, frame] {
        if (!preview->isVisible()) {
            return;
        }
        const auto lines = texts->lines();
        if (lines.isEmpty()) {
            preview->showText({});
            return;
        }
        *frame = (*frame + 1) % lines.size();
        preview->showText(lines[*frame]);
    });
    auto restart = [timer, interval, texts, preview, frame, list, usage] {
        usage->setText(list->current().isEmpty() ? QString() : QString("%animation:%1%").arg(list->current()));
        *frame = 0;
        preview->showText(texts->lines().value(0));
        timer->start(qMax(50, interval->value()));
    };
    QObject::connect(interval, &QSpinBox::valueChanged, detail, restart);
    QObject::connect(texts, &RichTextEdit::edited, detail, restart);
    layout->addWidget(listAndDetail(list, detail, widget), 1);
    follow(list, animation, detail, restart);
    return { QObject::tr("Animations"), QObject::tr("Texts"), File::Animations, widget, [list] { list->reload(); } };
}

Section conditionsSection(Context* context, QWidget* parent)
{
    auto* widget = new QWidget(parent);
    auto* layout = new QVBoxLayout(widget);
    layout->addWidget(intro(QObject::tr("Checks of placeholders and permissions, used by name in display and disable conditions, or as "
                                        "%condition:<name>% for a text that depends on them."),
                            "Feature-guide:-Conditional-placeholders", widget));
    const auto conditions = fileMap(context, File::Config, { "conditions" });
    EntryList::Options options;
    options.noun = QObject::tr("Condition");
    options.initialize = [](const Yaml::NodePtr& condition) {
        condition->child("conditions")->setStrings({ "%world%=world" });
        condition->child("true")->setText("&aIn the overworld");
        condition->child("false")->setText("&7Elsewhere");
    };
    auto* list = new EntryList(context, conditions, options);
    auto* detail = new QWidget();
    auto* detailForm = new QFormLayout(detail);
    auto* condition = new Form(context, entryOf(conditions, [list] { return list->current(); }), detail);
    auto* usage = new QLineEdit(detail);
    usage->setReadOnly(true);
    detailForm->addRow(QObject::tr("Use it as:"), usage);
    condition->addLines(
        detailForm, QObject::tr("Checks"), { "conditions" }, {},
        QObject::tr("One per line. Compare with = != > >= < <=, check text with <- (contains), |- (starts with) or -| (ends "
                    "with) and a ! in front to negate, or check permission:<node>."));
    condition->addChoice(detailForm, QObject::tr("Met when"), { "type" }, { "AND", "OR" }, "AND", false,
                         QObject::tr("AND: all checks pass. OR: at least one passes."));
    condition->addText(detailForm, QObject::tr("Text when met"), { "true" }, QObject::tr("not needed for display conditions"),
                       QObject::tr("What %condition:<name>% shows when the condition is met"), Form::RemoveWhenEmpty | Form::WithPreview);
    condition->addText(detailForm, QObject::tr("Text when not met"), { "false" }, QObject::tr("not needed for display conditions"),
                       QObject::tr("What %condition:<name>% shows when the condition isn't met"),
                       Form::RemoveWhenEmpty | Form::WithPreview);
    layout->addWidget(listAndDetail(list, detail, widget), 1);
    follow(list, condition, detail,
           [list, usage] { usage->setText(list->current().isEmpty() ? QString() : QString("%condition:%1%").arg(list->current())); });
    return { QObject::tr("Conditions"), QObject::tr("Texts"), File::Config, widget, [list] { list->reload(); } };
}

Section placeholdersSection(Context* context, QWidget* parent)
{
    auto* content = new QWidget();
    auto* layout = new QVBoxLayout(content);
    auto* form = new Form(context, fileMap(context, File::Config, { "placeholders" }), content);
    auto* formats = addGroup(layout, QObject::tr("Dates and times"), content);
    form->addText(formats, QObject::tr("Date format (%date%)"), { "date-format" }, "dd.MM.yyyy",
                  QObject::tr("Java's date pattern, like dd.MM.yyyy or MM/dd/yyyy"));
    form->addText(formats, QObject::tr("Time format (%time%)"), { "time-format" }, "[HH:mm:ss / h:mm a]",
                  QObject::tr("Java's time pattern, like HH:mm:ss or h:mm a"));
    form->addDouble(formats, QObject::tr("Time offset"), { "time-offset" }, 0, -24, 24, QObject::tr("Hours added to the server's clock"),
                    QObject::tr(" h"));
    form->addText(formats, QObject::tr("Language"), { "locale" }, "en-US",
                  QObject::tr("For names of days and months, like en-US or de-DE"));
    form->addBool(formats, QObject::tr("Offer TAB's placeholders to PlaceholderAPI (%tab_...%)"), { "register-tab-expansion" }, false);

    auto* refreshForm = new Form(context, fileMap(context, File::Config, { "placeholder-refresh-intervals" }), content);
    auto* refresh = addGroup(layout, QObject::tr("How often placeholders update"), content);
    refresh->addRow(
        hint(QObject::tr("Updating placeholders less often saves CPU. Times are in milliseconds and should be multiples of 50."), content));
    refreshForm->addInt(refresh, QObject::tr("Placeholders not listed"), { "default-refresh-interval" }, 500, 50, 3600000, {},
                        QObject::tr(" ms"));
    auto* intervals = new MapTable(context, QObject::tr("Placeholder"), QObject::tr("Every (ms)"), true, content);
    intervals->setRoot(fileMap(context, File::Config, { "placeholder-refresh-intervals" }), { "default-refresh-interval" });
    intervals->setNewRow("%placeholder%", "1000");
    refresh->addRow(intervals);

    auto* replacementsBox = new QGroupBox(QObject::tr("Replacing what placeholders give"), content);
    auto* replacementsLayout = new QVBoxLayout(replacementsBox);
    replacementsLayout->addWidget(
        intro(QObject::tr("Turns outputs of a placeholder into other text: exact outputs, number ranges like 0-5, or "
                          "else for anything else. %value% is the original output."),
              "Feature-guide:-Placeholder-output-replacements", replacementsBox));
    const auto replacements = fileMap(context, File::Config, { "placeholder-output-replacements" });
    EntryList::Options options;
    options.noun = QObject::tr("Placeholder");
    auto* list = new EntryList(context, replacements, options, replacementsBox);
    list->setMinimumHeight(200);
    auto* table = new MapTable(context, QObject::tr("Output"), QObject::tr("Shown instead"), false, replacementsBox);
    table->setRoot(entryOf(replacements, [list] { return list->current(); }));
    table->setNewRow("output", "");
    table->addFormatButton(QObject::tr("Shown Instead"));
    auto* row = new QHBoxLayout();
    row->addWidget(list, 1);
    row->addWidget(table, 2);
    replacementsLayout->addLayout(row);
    QObject::connect(list, &EntryList::currentChanged, table, [table](const QString& name) {
        table->setEnabled(!name.isEmpty());
        table->load();
    });
    layout->addWidget(replacementsBox);
    layout->addStretch(1);
    return { QObject::tr("Placeholders"), QObject::tr("Texts"), File::Config, scrollable(content, parent),
             [form, refreshForm, intervals, list] {
                 form->load();
                 refreshForm->load();
                 intervals->load();
                 list->reload();
             } };
}

// --- setup ---------------------------------------------------------------------------------------------------------------

Section generalSection(Context* context, QWidget* parent)
{
    const auto type = context->instance()->serverType();
    const bool proxy = context->manager()->isProxy();
    const bool unknown = type == Server::Type::Custom;
    auto* content = new QWidget();
    auto* layout = new QVBoxLayout(content);
    auto* form = new Form(context, fileMap(context, File::Config, {}), content);

    auto* groups = addGroup(layout, QObject::tr("Groups"), content);
    form->addBool(groups, QObject::tr("Find groups by permissions instead of the permission plugin"), { "assign-groups-by-permissions" },
                  false, QObject::tr("A player is in the first group of the list below whose permission group.<name> they have"));
    form->addLines(groups, QObject::tr("Groups by priority"), { "primary-group-finding-list" },
                   { "Owner", "Admin", "Mod", "Helper", "default" },
                   QObject::tr("Only used when groups are found by permissions. This doesn't sort the player list."));
    form->addInt(groups, QObject::tr("Check permissions and groups every"), { "permission-refresh-interval" }, 1000, 50, 3600000,
                 QObject::tr("For conditions with permissions, sorting and the values of groups"), QObject::tr(" ms"));

    auto* text = addGroup(layout, QObject::tr("Text"), content);
    auto* componentForm = new Form(context, fileMap(context, File::Config, { "components" }), content);
    componentForm->addBool(text, QObject::tr("Understand MiniMessage tags like <red> and <gradient>"), { "minimessage-support" }, true);
    componentForm->addBool(text, QObject::tr("No shadow on player heads in texts"), { "disable-shadow-for-heads" }, true);

    if (proxy || unknown) {
        auto* proxyGroup = addGroup(layout, QObject::tr("Proxy"), content);
        form->addBool(proxyGroup, QObject::tr("Take permissions and groups from the backend servers"), { "use-bukkit-permissions-manager" },
                      false, QObject::tr("Needs the TAB-Bridge plugin on the backend servers"));
        form->addBool(
            proxyGroup, QObject::tr("Use online UUIDs in the player list"), { "use-online-uuid-in-tablist" }, true,
            QObject::tr("Turn this the other way if names aren't formatted, e.g. when the proxy doesn't rewrite the player list"));
    }

    auto* advanced = addGroup(layout, QObject::tr("Advanced"), content);
    form->addBool(advanced, QObject::tr("Debug messages in the console"), { "debug" }, false);
    if (!proxy) {
        form->addText(advanced, QObject::tr("Name of this server on the proxy"), { "server-name" }, QObject::tr("not set"),
                      QObject::tr("Needed when proxy support is on, for %server% and the global player list"), Form::RemoveWhenEmpty);
        form->addBool(advanced, QObject::tr("Work around a PacketEvents bug"), { "compensate-for-packetevents-bug" }, false,
                      QObject::tr("Only turn this on if a plugin using PacketEvents breaks the player list"));
        form->addBool(advanced, QObject::tr("Listen to network packets (pipeline injection)"), { "pipeline-injection" }, true,
                      QObject::tr("A hidden option of TAB; some features need it"));
    }
    auto* version = new QLabel(content);
    advanced->addRow(QObject::tr("Config version:"), version);
    form->addLoader([form, version] {
        auto value = form->node({ "config-version" });
        version->setText(value ? value->text() : QObject::tr("unknown"));
        version->setToolTip(QObject::tr("TAB keeps this itself to update old files"));
    });
    layout->addStretch(1);
    return { QObject::tr("General"), QObject::tr("Setup"), File::Config, scrollable(content, parent), [form, componentForm] {
                form->load();
                componentForm->load();
            } };
}

Section storageSection(Context* context, QWidget* parent)
{
    auto* content = new QWidget();
    auto* layout = new QVBoxLayout(content);
    layout->addWidget(
        intro(QObject::tr("With MySQL, the values of groups and players are kept in a database instead of groups.yml and users.yml, "
                          "so several servers share them."),
              "MySQL", content));
    auto* mysqlForm = new Form(context, fileMap(context, File::Config, { "mysql" }), content);
    auto* mysql = addGroup(layout, QObject::tr("MySQL"), content);
    mysqlForm->addBool(mysql, QObject::tr("Keep groups and players in MySQL"), { "enabled" }, false);
    mysqlForm->addText(mysql, QObject::tr("Host"), { "host" }, "127.0.0.1");
    mysqlForm->addInt(mysql, QObject::tr("Port"), { "port" }, 3306, 1, 65535);
    mysqlForm->addText(mysql, QObject::tr("Database"), { "database" }, "tab");
    mysqlForm->addText(mysql, QObject::tr("User"), { "username" }, "user");
    mysqlForm->addText(mysql, QObject::tr("Password"), { "password" }, "password", {}, Form::Password);
    mysqlForm->addBool(mysql, QObject::tr("Use SSL"), { "useSSL" }, true);
    auto* transfer = new QHBoxLayout();
    auto* download = new QPushButton(QObject::tr("Download from MySQL"), content);
    download->setToolTip(QObject::tr("Writes what the database has into groups.yml and users.yml"));
    auto* upload = new QPushButton(QObject::tr("Upload to MySQL"), content);
    upload->setToolTip(QObject::tr("Writes groups.yml and users.yml into the database. Values removed from the files stay in it."));
    transfer->addWidget(download);
    transfer->addWidget(upload);
    transfer->addStretch(1);
    mysql->addRow(transfer);
    QObject::connect(download, &QPushButton::clicked, content, [context, content] { context->run({ "mysql download" }, content); });
    QObject::connect(upload, &QPushButton::clicked, content, [context, content] { context->run({ "mysql upload" }, content); });

    layout->addWidget(
        intro(QObject::tr("With TAB on several servers of a proxy, proxy support shares players and their values between them."),
              "Feature-guide:-Multi-server-support", content));
    auto* proxyForm = new Form(context, fileMap(context, File::Config, { "proxy-support" }), content);
    auto* proxy = addGroup(layout, QObject::tr("Proxy support"), content);
    proxyForm->addBool(proxy, QObject::tr("Share players with the other servers"), { "enabled" }, true);
    proxyForm->addChoice(proxy, QObject::tr("Through"), { "type" }, { "PLUGIN", "REDIS", "RABBITMQ" }, "PLUGIN", false,
                         QObject::tr("PLUGIN uses a plugin like RedisBungee; REDIS and RABBITMQ connect to those servers"));
    proxyForm->addText(proxy, QObject::tr("Channel name suffix"), { "channel-name-suffix" }, "custom",
                       QObject::tr("The same on all servers that belong together"));
    proxyForm->addText(proxy, QObject::tr("Plugin"), { "plugin", "name" }, "RedisBungee");
    proxyForm->addText(proxy, QObject::tr("Redis URL"), { "redis", "url" }, "redis://:password@localhost:6379/0", {}, Form::Password);
    proxyForm->addText(proxy, QObject::tr("RabbitMQ exchange"), { "rabbitmq", "exchange" }, "plugin");
    proxyForm->addText(proxy, QObject::tr("RabbitMQ URL"), { "rabbitmq", "url" }, "amqp://guest:guest@localhost:5672/%2F", {},
                       Form::Password);
    layout->addStretch(1);
    return { QObject::tr("MySQL & Proxy Support"), QObject::tr("Setup"), File::Config, scrollable(content, parent), [mysqlForm, proxyForm] {
                mysqlForm->load();
                proxyForm->load();
            } };
}

}  // namespace

// --- groups and players --------------------------------------------------------------------------------------------------

HolderEditor::HolderEditor(Context* context, File file, QWidget* parent) : QWidget(parent), m_context(context), m_file(file)
{
    auto* layout = new QVBoxLayout(this);
    layout->addWidget(intro(isPlayers()
                                ? tr("Prefixes, names and suffixes of single players, by name or UUID. They win over the ones of their "
                                     "groups.")
                                : tr("Prefixes, names and suffixes of the groups of your permission plugin. _DEFAULT_ is for everyone "
                                     "whose group has no value of its own."),
                            "Feature-guide:-Tablist-name-formatting", this));
    m_mysqlNote = new QLabel(this);
    m_mysqlNote->setWordWrap(true);
    m_mysqlNote->hide();
    layout->addWidget(m_mysqlNote);

    auto* splitter = new QSplitter(this);
    auto* left = new QWidget(splitter);
    auto* leftLayout = new QVBoxLayout(left);
    leftLayout->setContentsMargins(0, 0, 0, 0);
    m_filter = new QLineEdit(left);
    m_filter->setPlaceholderText(isPlayers() ? tr("Search players") : tr("Search groups"));
    m_filter->setClearButtonEnabled(true);
    leftLayout->addWidget(m_filter);
    m_list = new QListWidget(left);
    leftLayout->addWidget(m_list, 1);
    auto* buttons = new QHBoxLayout();
    auto* add = new QPushButton(tr("Add..."), left);
    m_rename = new QPushButton(tr("Rename..."), left);
    m_remove = new QPushButton(tr("Remove"), left);
    buttons->addWidget(add);
    buttons->addWidget(m_rename);
    buttons->addWidget(m_remove);
    leftLayout->addLayout(buttons);

    auto* right = new QWidget(splitter);
    auto* rightLayout = new QVBoxLayout(right);
    rightLayout->setContentsMargins(0, 0, 0, 0);
    m_title = new QLabel(right);
    auto font = m_title->font();
    font.setBold(true);
    font.setPointSizeF(font.pointSizeF() * 1.2);
    m_title->setFont(font);
    m_title->setTextInteractionFlags(Qt::TextSelectableByMouse);
    rightLayout->addWidget(m_title);
    m_table = new QTableWidget(0, 1 + properties().size(), right);
    m_table->setHorizontalHeaderLabels(
        { tr("Where"), tr("Tab prefix"), tr("Name in tab list"), tr("Tab suffix"), tr("Nametag prefix"), tr("Nametag suffix") });
    const QStringList tips{ tr("Everywhere, or only in some worlds or on some servers. These win over the values for everywhere."),
                            "tabprefix",
                            "customtabname",
                            "tabsuffix",
                            "tagprefix",
                            "tagsuffix" };
    for (int column = 0; column < tips.size(); column++) {
        m_table->horizontalHeaderItem(column)->setToolTip(tips[column]);
    }
    m_table->horizontalHeader()->setSectionResizeMode(QHeaderView::Interactive);
    m_table->horizontalHeader()->setStretchLastSection(true);
    m_table->verticalHeader()->hide();
    m_table->setSelectionMode(QAbstractItemView::SingleSelection);
    rightLayout->addWidget(m_table, 1);
    rightLayout->addWidget(
        hint(tr("Double-click a value to pick its colors and styles, or type & codes into it. Empty cells aren't set, so the value "
                "comes from elsewhere: a group, _DEFAULT_, or the player's own name. Type \"\" to set an empty value."),
             right));
    auto* scopeButtons = new QHBoxLayout();
    m_format = new QPushButton(tr("Colors..."), right);
    m_format->setToolTip(tr("Edits the selected value with colors and styles instead of codes (or double-click it)"));
    scopeButtons->addWidget(m_format);
    m_addWorld = new QPushButton(tr("Add World..."), right);
    m_addWorld->setToolTip(tr("Values that only apply in some worlds"));
    m_addServer = new QPushButton(tr("Add Server..."), right);
    m_addServer->setToolTip(tr("Values that only apply on some servers of a proxy"));
    m_removeScope = new QPushButton(tr("Remove Row"), right);
    scopeButtons->addWidget(m_addWorld);
    scopeButtons->addWidget(m_addServer);
    scopeButtons->addWidget(m_removeScope);
    scopeButtons->addStretch(1);
    rightLayout->addLayout(scopeButtons);
    auto* previews = new QFormLayout();
    m_tabPreview = new Preview(context, right);
    m_tagPreview = new Preview(context, right);
    previews->addRow(tr("In the tab list:"), m_tabPreview);
    previews->addRow(tr("Above the head:"), m_tagPreview);
    rightLayout->addLayout(previews);
    splitter->setStretchFactor(1, 3);
    layout->addWidget(splitter, 1);

    connect(m_filter, &QLineEdit::textChanged, this, &HolderEditor::fillList);
    connect(m_list, &QListWidget::currentRowChanged, this, &HolderEditor::showHolder);
    connect(m_table, &QTableWidget::cellChanged, this, &HolderEditor::cellChanged);
    connect(m_table, &QTableWidget::currentCellChanged, this, [this] {
        updatePreview();
        updateButtons();
    });
    connect(add, &QPushButton::clicked, this, &HolderEditor::addHolder);
    connect(m_rename, &QPushButton::clicked, this, &HolderEditor::renameHolder);
    connect(m_remove, &QPushButton::clicked, this, &HolderEditor::removeHolder);
    connect(m_addWorld, &QPushButton::clicked, this, [this] { addScope(Scope::Kind::World); });
    connect(m_addServer, &QPushButton::clicked, this, [this] { addScope(Scope::Kind::Server); });
    connect(m_removeScope, &QPushButton::clicked, this, &HolderEditor::removeScope);
    connect(m_format, &QPushButton::clicked, this, &HolderEditor::formatCell);
    // double-clicking a value opens the visual editor; typing or F2 still edits the codes in place
    m_table->setEditTriggers(QAbstractItemView::EditKeyPressed | QAbstractItemView::AnyKeyPressed);
    connect(m_table, &QTableWidget::cellDoubleClicked, this, &HolderEditor::formatCell);
}

Yaml::NodePtr HolderEditor::root(bool)
{
    return m_context->root(m_file);
}

void HolderEditor::load()
{
    m_known = knownPlayers(m_context->instance()->gameRoot());
    auto config = m_context->root(File::Config);
    auto mysql = config ? config->at({ "mysql", "enabled" }) : nullptr;
    const bool usesMysql = mysql && mysql->toBool().value_or(false);
    m_mysqlNote->setText(
        tr("TAB keeps groups and players in MySQL, so changes here only count after \"Upload to MySQL\" (on the MySQL page; "
           "saving here does it while the server runs). \"Download from MySQL\" brings the database's values into this file."));
    m_mysqlNote->setVisible(usesMysql);
    fillList();
}

QString HolderEditor::selected() const
{
    auto* item = m_list->currentItem();
    return item ? item->data(Qt::UserRole).toString() : QString();
}

QString HolderEditor::displayName(const QString& holder) const
{
    if (!isPlayers()) {
        return holder;
    }
    for (const auto& player : m_known) {
        if (player.uuid.compare(holder, Qt::CaseInsensitive) == 0) {
            return QString("%1 (%2)").arg(player.name, holder);
        }
    }
    return holder;
}

void HolderEditor::fillList()
{
    const auto current = selected();
    const auto filter = m_filter->text().trimmed();
    {
        QSignalBlocker blocker(m_list);
        m_list->clear();
        for (const auto& holder : holders(root())) {
            const auto name = displayName(holder);
            if (!filter.isEmpty() && !name.contains(filter, Qt::CaseInsensitive)) {
                continue;
            }
            auto* item = new QListWidgetItem(name, m_list);
            item->setData(Qt::UserRole, holder);
            if (holder == current) {
                m_list->setCurrentItem(item);
            }
        }
        if (!m_list->currentItem() && m_list->count() > 0) {
            m_list->setCurrentRow(0);
        }
    }
    showHolder();
}

void HolderEditor::showHolder()
{
    const auto holder = selected();
    const int row = qMax(0, m_table->currentRow());
    const int column = m_table->currentColumn();
    m_scopes = holder.isEmpty() ? QList<Scope>() : scopes(root(), holder);
    m_updating = true;
    m_title->setText(holder.isEmpty() ? tr("Nothing selected") : displayName(holder));
    m_table->setRowCount(m_scopes.size());
    for (int i = 0; i < m_scopes.size(); i++) {
        auto* where = new QTableWidgetItem(m_scopes[i].displayName());
        where->setFlags(where->flags() & ~Qt::ItemIsEditable);
        m_table->setItem(i, 0, where);
        for (int p = 0; p < properties().size(); p++) {
            const auto value = Server::TabPlugin::property(root(), holder, m_scopes[i], properties()[p]);
            auto* item = new QTableWidgetItem(value ? (value->isEmpty() ? QString("\"\"") : *value) : QString());
            item->setToolTip(value ? *value : tr("Not set"));
            m_table->setItem(i, p + 1, item);
        }
    }
    m_updating = false;
    m_table->resizeColumnsToContents();
    if (!m_scopes.isEmpty()) {
        m_table->setCurrentCell(qMin(row, static_cast<int>(m_scopes.size()) - 1), column < 0 ? 1 : column);
    }
    updatePreview();
    updateButtons();
}

void HolderEditor::cellChanged(int row, int column)
{
    if (m_updating || column == 0 || row < 0 || row >= m_scopes.size()) {
        return;
    }
    const auto holder = selected();
    auto* item = m_table->item(row, column);
    if (holder.isEmpty() || !item) {
        return;
    }
    const auto text = item->text();
    std::optional<QString> value;
    if (text == "\"\"") {
        value = QString("");
    } else if (!text.isEmpty()) {
        value = text;
    }
    Server::TabPlugin::setProperty(root(), holder, m_scopes[row], properties()[column - 1], value);
    item->setToolTip(value ? *value : tr("Not set"));
    m_context->markEdited();
    updatePreview();
}

void HolderEditor::updatePreview()
{
    const auto holder = selected();
    if (holder.isEmpty()) {
        m_tabPreview->showText({});
        m_tagPreview->showText({});
        return;
    }
    const auto scope = m_scopes.value(qMax(0, m_table->currentRow()));
    // the order TAB looks for values in
    QList<QPair<QString, Scope>> order{ { holder, scope } };
    if (!isPlayers()) {
        order.append({ "_DEFAULT_", scope });
    }
    order.append({ holder, Scope() });
    if (!isPlayers()) {
        order.append({ "_DEFAULT_", Scope() });
    }
    auto effective = [&](const QString& name) -> std::optional<QString> {
        for (const auto& [who, where] : order) {
            if (auto value = Server::TabPlugin::property(root(), who, where, name)) {
                return value;
            }
        }
        return std::nullopt;
    };
    QString player = "Steve";
    if (isPlayers()) {
        player = holder;
        for (const auto& known : m_known) {
            if (known.uuid.compare(holder, Qt::CaseInsensitive) == 0) {
                player = known.name;
            }
        }
    }
    auto tab = effective("tabprefix").value_or(QString()) + effective("customtabname").value_or(player) +
               effective("tabsuffix").value_or(QString());
    auto tag = effective("tagprefix").value_or(QString()) + player + effective("tagsuffix").value_or(QString());
    m_tabPreview->showText(tab.replace("%player%", player));
    m_tagPreview->showText(tag.replace("%player%", player));
}

void HolderEditor::updateButtons()
{
    const bool selectedHolder = !selected().isEmpty();
    m_rename->setEnabled(selectedHolder);
    m_remove->setEnabled(selectedHolder);
    m_addWorld->setEnabled(selectedHolder);
    m_addServer->setEnabled(selectedHolder);
    m_removeScope->setEnabled(selectedHolder && m_table->currentRow() >= 0);
    m_format->setEnabled(selectedHolder && m_table->currentRow() >= 0 && m_table->currentColumn() >= 1);
}

void HolderEditor::addHolder()
{
    const auto existing = holders(root());
    QString name;
    if (isPlayers()) {
        QStringList names;
        for (const auto& player : m_known) {
            names << player.name;
        }
        for (const auto& player : m_context->onlinePlayers()) {
            if (!names.contains(player)) {
                names << player;
            }
        }
        if (auto* history = m_context->instance()->playerHistory()) {
            for (const auto& record : history->records()) {
                if (!names.contains(record.name)) {
                    names << record.name;
                }
            }
        }
        names.sort(Qt::CaseInsensitive);
        QDialog dialog(this);
        dialog.setWindowTitle(tr("Add Player"));
        auto* form = new QFormLayout(&dialog);
        auto* player = new QComboBox(&dialog);
        player->setEditable(true);
        player->addItems(names);
        player->setCurrentText({});
        form->addRow(tr("Player:"), player);
        auto* byUuid = new QCheckBox(tr("Save by UUID, so it stays after a name change"), &dialog);
        byUuid->setEnabled(false);
        form->addRow(byUuid);
        auto* buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, &dialog);
        form->addRow(buttons);
        connect(buttons, &QDialogButtonBox::accepted, &dialog, &QDialog::accept);
        connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
        auto uuidOf = [this](const QString& text) {
            for (const auto& known : m_known) {
                if (known.name.compare(text.trimmed(), Qt::CaseInsensitive) == 0) {
                    return known.uuid;
                }
            }
            return QString();
        };
        connect(player, &QComboBox::currentTextChanged, &dialog, [byUuid, uuidOf](const QString& text) {
            const bool known = !uuidOf(text).isEmpty();
            byUuid->setEnabled(known);
            if (!known) {
                byUuid->setChecked(false);
            }
        });
        if (dialog.exec() != QDialog::Accepted) {
            return;
        }
        name = player->currentText().trimmed();
        if (byUuid->isChecked() && !uuidOf(name).isEmpty()) {
            name = uuidOf(name);
        }
    } else {
        QStringList suggestions;
        for (const auto& group : m_context->groupSuggestions()) {
            if (!existing.contains(group)) {
                suggestions << group;
            }
        }
        bool ok = false;
        name = QInputDialog::getItem(this, tr("Add Group"), tr("Group of the permission plugin:"), suggestions, 0, true, &ok).trimmed();
        if (!ok) {
            return;
        }
    }
    if (name.isEmpty()) {
        return;
    }
    if (existing.contains(name) || name == "per-world" || name == "per-server") {
        CustomMessageBox::selectable(this, tr("Add"), tr("\"%1\" is there already.").arg(name), QMessageBox::Information)->exec();
        return;
    }
    Server::TabPlugin::addHolder(root(), name);
    m_context->markEdited();
    fillList();
    for (int i = 0; i < m_list->count(); i++) {
        if (m_list->item(i)->data(Qt::UserRole).toString() == name) {
            m_list->setCurrentRow(i);
        }
    }
}

void HolderEditor::renameHolder()
{
    const auto old = selected();
    if (old.isEmpty()) {
        return;
    }
    bool ok = false;
    const auto name = QInputDialog::getText(this, tr("Rename"), tr("New name:"), QLineEdit::Normal, old, &ok).trimmed();
    if (!ok || name.isEmpty() || name == old) {
        return;
    }
    if (!Server::TabPlugin::renameHolder(root(), old, name)) {
        CustomMessageBox::selectable(this, tr("Rename"), tr("\"%1\" is there already.").arg(name), QMessageBox::Information)->exec();
        return;
    }
    m_context->markEdited();
    fillList();
    for (int i = 0; i < m_list->count(); i++) {
        if (m_list->item(i)->data(Qt::UserRole).toString() == name) {
            m_list->setCurrentRow(i);
        }
    }
}

void HolderEditor::removeHolder()
{
    const auto holder = selected();
    if (holder.isEmpty()) {
        return;
    }
    const auto answer =
        CustomMessageBox::selectable(this, tr("Remove"),
                                     tr("Remove all values of %1, also those for single worlds and servers?").arg(displayName(holder)),
                                     QMessageBox::Question, QMessageBox::Yes | QMessageBox::No, QMessageBox::No)
            ->exec();
    if (answer != QMessageBox::Yes) {
        return;
    }
    Server::TabPlugin::removeHolder(root(), holder);
    m_context->markEdited();
    fillList();
}

void HolderEditor::addScope(Scope::Kind kind)
{
    const auto holder = selected();
    if (holder.isEmpty()) {
        return;
    }
    auto choices = scopeNames(root(), kind);
    if (kind == Scope::Kind::World) {
        for (const auto& world : { "world", "world_nether", "world_the_end" }) {
            if (!choices.contains(world)) {
                choices << world;
            }
        }
    }
    bool ok = false;
    const auto title = kind == Scope::Kind::World ? tr("Add World") : tr("Add Server");
    const auto name = QInputDialog::getItem(
                          this, title,
                          tr("%1, or several separated by ; like lobby1;lobby2. A * at the start or end matches names that end or start "
                             "the same, like lobby-*.")
                              .arg(kind == Scope::Kind::World ? tr("A world") : tr("A server of the proxy")),
                          choices, 0, true, &ok)
                          .trimmed();
    if (!ok || name.isEmpty()) {
        return;
    }
    const Scope scope{ kind, name };
    Server::TabPlugin::addScope(root(), holder, scope);
    m_context->markEdited();
    showHolder();
    const int row = m_scopes.indexOf(scope);
    if (row >= 0) {
        m_table->setCurrentCell(row, 1);
    }
}

void HolderEditor::formatCell()
{
    const int row = m_table->currentRow();
    const int column = m_table->currentColumn();
    if (selected().isEmpty() || row < 0 || row >= m_scopes.size() || column < 1) {
        return;
    }
    auto* item = m_table->item(row, column);
    if (!item) {
        return;
    }
    // "" stands for a value that is set but empty
    const auto text = item->text() == "\"\"" ? QString() : item->text();
    const auto title = QString("%1 - %2").arg(m_table->horizontalHeaderItem(column)->text(), displayName(selected()));
    const auto result = TextFormatDialog::edit(m_context, window(), title, text);
    if (result && *result != text) {
        item->setText(*result);
    }
}

void HolderEditor::removeScope()
{
    const auto holder = selected();
    const int row = m_table->currentRow();
    if (holder.isEmpty() || row < 0 || row >= m_scopes.size()) {
        return;
    }
    const auto& scope = m_scopes[row];
    const auto question = scope.kind == Scope::Kind::Global
                              ? tr("Remove the values of %1 for everywhere?").arg(displayName(holder))
                              : tr("Remove the values of %1 for %2?").arg(displayName(holder), scope.displayName());
    const auto answer = CustomMessageBox::selectable(this, tr("Remove Row"), question, QMessageBox::Question,
                                                     QMessageBox::Yes | QMessageBox::No, QMessageBox::No)
                            ->exec();
    if (answer != QMessageBox::Yes) {
        return;
    }
    Server::TabPlugin::removeScope(root(), holder, scope);
    m_context->markEdited();
    // a group or player without any values left disappears from the list
    fillList();
}

// --- messages ------------------------------------------------------------------------------------------------------------

MessagesEditor::MessagesEditor(Context* context, QWidget* parent) : QWidget(parent), m_context(context)
{
    auto* layout = new QVBoxLayout(this);
    layout->addWidget(
        intro(tr("What TAB says: answers to commands, toggles and help. & codes and placeholders like %player% work."), {}, this));
    auto* splitter = new QSplitter(this);
    auto* left = new QWidget(splitter);
    auto* leftLayout = new QVBoxLayout(left);
    leftLayout->setContentsMargins(0, 0, 0, 0);
    m_filter = new QLineEdit(left);
    m_filter->setPlaceholderText(tr("Search messages"));
    m_filter->setClearButtonEnabled(true);
    leftLayout->addWidget(m_filter);
    m_tree = new QTreeWidget(left);
    m_tree->setHeaderLabels({ tr("Message"), tr("Text") });
    m_tree->header()->setSectionResizeMode(0, QHeaderView::ResizeToContents);
    leftLayout->addWidget(m_tree, 1);

    auto* right = new QWidget(splitter);
    auto* rightLayout = new QVBoxLayout(right);
    rightLayout->setContentsMargins(0, 0, 0, 0);
    m_kind = new QLabel(right);
    m_kind->setWordWrap(true);
    rightLayout->addWidget(m_kind);
    m_text = new RichTextEdit(context, true, right);
    rightLayout->addWidget(m_text, 1);
    splitter->setStretchFactor(0, 3);
    splitter->setStretchFactor(1, 2);
    layout->addWidget(splitter, 1);

    connect(m_filter, &QLineEdit::textChanged, this, [this](const QString& text) {
        // a group shows while one of its messages matches
        std::function<bool(QTreeWidgetItem*)> apply = [&](QTreeWidgetItem* item) {
            bool visible =
                text.isEmpty() || item->text(0).contains(text, Qt::CaseInsensitive) || item->text(1).contains(text, Qt::CaseInsensitive);
            bool child = false;
            for (int i = 0; i < item->childCount(); i++) {
                child |= apply(item->child(i));
            }
            item->setHidden(!(visible || child));
            return visible || child;
        };
        for (int i = 0; i < m_tree->topLevelItemCount(); i++) {
            apply(m_tree->topLevelItem(i));
        }
    });
    connect(m_tree, &QTreeWidget::currentItemChanged, this, &MessagesEditor::showMessage);
    connect(m_text, &RichTextEdit::edited, this, [this] {
        auto* item = m_tree->currentItem();
        auto root = m_context->root(File::Messages);
        if (m_updating || !item || !root) {
            return;
        }
        auto node = root->at(item->data(0, Qt::UserRole).toStringList());
        if (!node) {
            return;
        }
        const auto lines = m_text->lines();
        if (node->isList()) {
            node->setStrings(lines);
        } else {
            node->setText(lines.join('\n'));
        }
        item->setText(1, lines.join(" / "));
        m_context->markEdited();
    });
}

void MessagesEditor::load()
{
    QStringList selected;
    if (auto* item = m_tree->currentItem()) {
        selected = item->data(0, Qt::UserRole).toStringList();
    }
    m_tree->clear();
    auto root = m_context->root(File::Messages);
    QTreeWidgetItem* current = nullptr;
    std::function<void(const Yaml::NodePtr&, const QStringList&, QTreeWidgetItem*)> add =
        [&](const Yaml::NodePtr& map, const QStringList& path, QTreeWidgetItem* parent) {
            for (const auto& key : map->keys()) {
                auto value = map->get(key);
                const auto itemPath = path + QStringList{ key };
                auto* item = parent ? new QTreeWidgetItem(parent) : new QTreeWidgetItem(m_tree);
                item->setText(0, key);
                if (value->isMap()) {
                    add(value, itemPath, item);
                    item->setExpanded(true);
                    item->setFlags(item->flags() & ~Qt::ItemIsSelectable);
                    continue;
                }
                item->setData(0, Qt::UserRole, itemPath);
                item->setText(1, value->isList() ? value->strings().join(" / ") : QString(value->text()).replace('\n', " / "));
                item->setToolTip(1, value->isList() ? value->strings().join('\n') : value->text());
                if (itemPath == selected) {
                    current = item;
                }
            }
        };
    if (root) {
        add(root, {}, nullptr);
    }
    if (current) {
        m_tree->setCurrentItem(current);
    } else if (m_tree->topLevelItemCount() > 0) {
        m_tree->setCurrentItem(m_tree->topLevelItem(0));
    }
    emit m_filter->textChanged(m_filter->text());
    showMessage();
}

void MessagesEditor::showMessage()
{
    auto* item = m_tree->currentItem();
    auto root = m_context->root(File::Messages);
    auto node = item && root ? root->at(item->data(0, Qt::UserRole).toStringList()) : nullptr;
    m_updating = true;
    if (!node || node->isMap() || item->data(0, Qt::UserRole).toStringList().isEmpty()) {
        m_kind->setText(tr("Choose a message."));
        m_text->setLines({});
        m_text->setEnabled(false);
        m_updating = false;
        return;
    }
    m_text->setEnabled(true);
    const auto lines = node->isList() ? node->strings() : node->text().split('\n');
    m_kind->setText(node->isList()
                        ? tr("<b>%1</b> is a list: one line per line of the message.").arg(item->text(0).toHtmlEscaped())
                        : tr("<b>%1</b> is a text; new lines in it start new lines of the message.").arg(item->text(0).toHtmlEscaped()));
    m_text->setLines(lines);
    m_updating = false;
}

// --- commands ------------------------------------------------------------------------------------------------------------

CommandsPanel::CommandsPanel(Context* context, QWidget* parent) : QWidget(parent), m_context(context)
{
    auto* layout = new QVBoxLayout(this);
    m_state = new QLabel(this);
    m_state->setWordWrap(true);
    layout->addWidget(m_state);

    auto* top = new QHBoxLayout();
    auto* reload = new QPushButton(tr("Reload TAB"), this);
    reload->setToolTip(tr("Reads TAB's files again. Saving on this page does it too."));
    top->addWidget(reload);
    top->addStretch(1);
    layout->addLayout(top);
    connect(reload, &QPushButton::clicked, this, [this] { run("reload", false); });
    m_liveOnly << reload;

    auto* playerBox = new QGroupBox(tr("Players"), this);
    auto* playerForm = new QFormLayout(playerBox);
    m_player = new QComboBox(playerBox);
    m_player->setEditable(true);
    playerForm->addRow(tr("Player:"), m_player);
    m_viewer = new QComboBox(playerBox);
    m_viewer->setEditable(true);
    m_viewer->setToolTip(tr("Only for nametags: who stops (or starts) seeing the player's nametag. Leave it empty for everyone."));
    playerForm->addRow(tr("Seen by (nametags):"), m_viewer);
    auto* silent = new QCheckBox(tr("Don't tell the player"), playerBox);
    m_silent = silent;
    playerForm->addRow(silent);
    auto addButtons = [this, playerForm, playerBox](const QString& label, const QList<QPair<QString, QString>>& buttons) {
        auto* row = new QHBoxLayout();
        for (const auto& [text, command] : buttons) {
            auto* button = new QPushButton(text, playerBox);
            row->addWidget(button);
            m_liveOnly << button;
            connect(button, &QPushButton::clicked, this, [this, command] { run(command, true); });
        }
        row->addStretch(1);
        playerForm->addRow(label, row);
    };
    addButtons(tr("Scoreboard:"),
               { { tr("On"), "scoreboard on" }, { tr("Off"), "scoreboard off" }, { tr("Toggle"), "scoreboard toggle" } });
    addButtons(tr("Boss bars:"), { { tr("On"), "bossbar on" }, { tr("Off"), "bossbar off" }, { tr("Toggle"), "bossbar toggle" } });
    addButtons(tr("Their nametag:"), { { tr("Show"), "nametag show" },
                                       { tr("Hide"), "nametag hide" },
                                       { tr("Toggle"), "nametag toggle" },
                                       { tr("Not Through Walls"), "nametag opaque" } });
    addButtons(tr("Nametags they see:"), { { tr("Show All"), "nametag showview" },
                                           { tr("Hide All"), "nametag hideview" },
                                           { tr("Toggle"), "nametag toggleview" },
                                           { tr("Not Through Walls"), "nametag opaqueview" } });
    addButtons(tr("Pushing others:"), { { tr("On"), "setcollision true" }, { tr("Off"), "setcollision false" } });
    layout->addWidget(playerBox);

    auto* parseBox = new QGroupBox(tr("Placeholders"), this);
    auto* parseLayout = new QHBoxLayout(parseBox);
    m_parse = new QLineEdit(parseBox);
    m_parse->setPlaceholderText("%player_health% or any text with placeholders");
    auto* parse = new QPushButton(tr("Show for Player"), parseBox);
    parse->setToolTip(tr("Shows what the text becomes for the player above, with and without colors"));
    parseLayout->addWidget(m_parse, 1);
    parseLayout->addWidget(parse);
    m_liveOnly << parse;
    connect(parse, &QPushButton::clicked, this, [this] {
        if (!m_parse->text().trimmed().isEmpty()) {
            run("parse", true);
        }
    });
    connect(m_parse, &QLineEdit::returnPressed, parse, &QPushButton::click);
    layout->addWidget(parseBox);

    auto* infoBox = new QGroupBox(tr("Information"), this);
    auto* infoLayout = new QGridLayout(infoBox);
    auto* cpu = new QPushButton(tr("CPU Usage"), infoBox);
    cpu->setToolTip(tr("How much CPU TAB's features used in the last 10 seconds"));
    auto* groups = new QPushButton(tr("Groups with Values"), infoBox);
    m_group = new QComboBox(infoBox);
    m_group->setEditable(true);
    m_group->setMinimumContentsLength(18);
    auto* group = new QPushButton(tr("Show Group"), infoBox);
    group->setToolTip(tr("All values TAB has for the group, also from MySQL"));
    auto* debug = new QPushButton(tr("Debug Player"), infoBox);
    debug->setToolTip(tr("Where the player's group, sorting and values come from"));
    auto* dump = new QPushButton(tr("Dump Player"), infoBox);
    dump->setToolTip(tr("Uploads everything about the player to a paste site and answers with the link, for help with problems"));
    infoLayout->addWidget(cpu, 0, 0);
    infoLayout->addWidget(groups, 0, 1);
    infoLayout->addWidget(m_group, 1, 0);
    infoLayout->addWidget(group, 1, 1);
    infoLayout->addWidget(debug, 2, 0);
    infoLayout->addWidget(dump, 2, 1);
    infoLayout->setColumnStretch(2, 1);
    m_liveOnly << cpu << groups << group << debug << dump;
    connect(cpu, &QPushButton::clicked, this, [this] { run("cpu", false); });
    connect(groups, &QPushButton::clicked, this, [this] { run("groups", false); });
    connect(group, &QPushButton::clicked, this, [this] {
        if (!m_group->currentText().trimmed().isEmpty()) {
            run("group " + m_group->currentText().trimmed(), false);
        }
    });
    connect(debug, &QPushButton::clicked, this, [this] { run("debug", true); });
    connect(dump, &QPushButton::clicked, this, [this] { run("dump", true); });
    layout->addWidget(infoBox);

    auto* repliesBox = new QGroupBox(tr("TAB's answers"), this);
    auto* repliesLayout = new QVBoxLayout(repliesBox);
    m_replies = new QPlainTextEdit(repliesBox);
    m_replies->setReadOnly(true);
    m_replies->setFont(QFontDatabase::systemFont(QFontDatabase::FixedFont));
    m_replies->setPlaceholderText(tr("The answers to the commands show up here."));
    repliesLayout->addWidget(m_replies);
    layout->addWidget(repliesBox, 1);

    connect(context->manager(), &Manager::repliesChanged, this, &CommandsPanel::showReplies);
    connect(context->instance(), &ServerInstance::serverStateChanged, this, &CommandsPanel::load);
    connect(context->instance(), &ServerInstance::onlinePlayersChanged, this, &CommandsPanel::load);
}

QString CommandsPanel::player() const
{
    return m_player->currentText().trimmed();
}

void CommandsPanel::run(const QString& command, bool needsPlayer)
{
    if (needsPlayer && player().isEmpty()) {
        CustomMessageBox::selectable(this, tr("TAB"), tr("Choose a player first."), QMessageBox::Information)->exec();
        return;
    }
    QString text = command;
    const bool silent = static_cast<QCheckBox*>(m_silent)->isChecked();
    if (command == "parse") {
        text = QString("parse %1 %2").arg(player(), m_parse->text().trimmed());
    } else if (command.startsWith("setcollision ")) {
        text = QString("setcollision %1 %2").arg(player(), command.section(' ', 1));
    } else if (command.startsWith("nametag ") && !command.endsWith("view")) {
        text = QString("%1 %2").arg(command, player());
        if (!m_viewer->currentText().trimmed().isEmpty()) {
            text += " " + m_viewer->currentText().trimmed();
        }
        text += silent ? " -s" : "";
    } else if (needsPlayer) {
        text = QString("%1 %2").arg(command, player());
        if (command.startsWith("scoreboard ") || command.startsWith("bossbar ") || command.startsWith("nametag ")) {
            text += silent ? " -s" : "";
        }
    }
    m_context->run({ text }, this);
}

void CommandsPanel::showReplies()
{
    m_replies->setPlainText(m_context->manager()->replies().join('\n'));
}

void CommandsPanel::load()
{
    const bool live = m_context->manager()->isLive();
    m_state->setText(live ? tr("The server is running. Commands go to TAB right away; its answers show at the bottom.")
                          : tr("Start the server to use TAB's commands."));
    for (auto* widget : m_liveOnly) {
        widget->setEnabled(live);
    }
    const auto keepPlayer = m_player->currentText();
    const auto keepViewer = m_viewer->currentText();
    const auto keepGroup = m_group->currentText();
    m_player->clear();
    m_player->addItems(m_context->onlinePlayers());
    m_player->setCurrentText(keepPlayer);
    m_viewer->clear();
    m_viewer->addItem({});
    m_viewer->addItems(m_context->onlinePlayers());
    m_viewer->setCurrentText(keepViewer);
    m_group->clear();
    m_group->addItems(m_context->groupSuggestions());
    m_group->setCurrentText(keepGroup);
    showReplies();
}

// --- files ---------------------------------------------------------------------------------------------------------------

FilesEditor::FilesEditor(Context* context, QWidget* parent) : QWidget(parent), m_context(context)
{
    auto* layout = new QVBoxLayout(this);
    layout->addWidget(intro(
        tr("TAB's files the way they will be saved. Changes here show up in the other sections and the other way around."), {}, this));
    auto* row = new QHBoxLayout();
    m_file = new QComboBox(this);
    for (const auto file : allFiles()) {
        m_file->addItem(fileName(file), static_cast<int>(file));
    }
    row->addWidget(new QLabel(tr("File:"), this));
    row->addWidget(m_file);
    auto* defaults = new QPushButton(tr("Show TAB's Default..."), this);
    defaults->setToolTip(tr("The file as TAB comes with it, for comparing"));
    row->addWidget(defaults);
    row->addStretch(1);
    layout->addLayout(row);
    m_text = new QPlainTextEdit(this);
    m_text->setFont(QFontDatabase::systemFont(QFontDatabase::FixedFont));
    m_text->setLineWrapMode(QPlainTextEdit::NoWrap);
    layout->addWidget(m_text, 1);
    m_error = new QLabel(this);
    m_error->setWordWrap(true);
    m_error->setStyleSheet("QLabel { color: #d03b3b; }");
    layout->addWidget(m_error);
    m_parse = new QTimer(this);
    m_parse->setSingleShot(true);
    m_parse->setInterval(400);

    connect(m_parse, &QTimer::timeout, this, &FilesEditor::apply);
    connect(m_text, &QPlainTextEdit::textChanged, this, [this] {
        if (!m_updating) {
            m_parse->start();
        }
    });
    connect(m_file, &QComboBox::currentIndexChanged, this, [this] { showFile(static_cast<File>(m_file->currentData().toInt())); });
    connect(defaults, &QPushButton::clicked, this, [this] {
        const auto file = static_cast<File>(m_file->currentData().toInt());
        const auto text = m_context->manager()->defaultFile(file);
        QDialog dialog(this);
        dialog.setWindowTitle(tr("TAB's %1").arg(fileName(file)));
        auto* dialogLayout = new QVBoxLayout(&dialog);
        auto* view = new QPlainTextEdit(&dialog);
        view->setReadOnly(true);
        view->setFont(QFontDatabase::systemFont(QFontDatabase::FixedFont));
        view->setLineWrapMode(QPlainTextEdit::NoWrap);
        view->setPlainText(text.isEmpty() ? tr("The installed TAB has no default %1.").arg(fileName(file))
                                          : QString(text).replace("\r\n", "\n"));
        dialogLayout->addWidget(view);
        auto* buttons = new QDialogButtonBox(QDialogButtonBox::Close, &dialog);
        connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
        dialogLayout->addWidget(buttons);
        dialog.resize(760, 640);
        dialog.exec();
    });
}

void FilesEditor::load()
{
    showFile(m_shown);
}

void FilesEditor::showFile(File file)
{
    // text typed for the file shown until now belongs to it
    flush();
    m_shown = file;
    const int index = m_file->findData(static_cast<int>(file));
    if (index != m_file->currentIndex()) {
        QSignalBlocker blocker(m_file);
        m_file->setCurrentIndex(index);
    }
    auto text = m_context->files().text(file);
    text.replace("\r\n", "\n");
    m_updating = true;
    if (m_text->toPlainText() != text) {
        m_text->setPlainText(text);
    }
    m_updating = false;
    m_error->setText(m_context->files().error(file));
}

void FilesEditor::flush()
{
    if (m_parse->isActive()) {
        m_parse->stop();
        apply();
    }
}

void FilesEditor::hideEvent(QHideEvent* event)
{
    flush();
    QWidget::hideEvent(event);
}

void FilesEditor::apply()
{
    const auto file = m_shown;
    auto current = m_context->files().text(file);
    current.replace("\r\n", "\n");
    if (current == m_text->toPlainText()) {
        return;
    }
    m_context->files().setText(file, m_text->toPlainText());
    m_error->setText(m_context->files().error(file));
    m_context->markEdited();
}

// --- all of it -----------------------------------------------------------------------------------------------------------

QList<Section> makeSections(Context* context, QWidget* parent)
{
    const auto type = context->instance()->serverType();
    const bool proxy = context->manager()->isProxy();
    const bool unknown = type == Server::Type::Custom;

    QList<Section> sections;
    sections << headerFooterSection(context, parent);
    sections << tablistNamesSection(context, parent);
    sections << playerlistObjectiveSection(context, parent);
    sections << layoutSection(context, parent);
    if (!proxy) {
        sections << perWorldSection(context, parent);
    }
    if (proxy || unknown) {
        sections << globalPlayerlistSection(context, parent);
    }
    sections << extrasSection(context, parent);
    sections << nametagsSection(context, parent);
    sections << belownameSection(context, parent);
    sections << scoreboardSection(context, parent);
    sections << bossbarSection(context, parent);

    auto* groups = new HolderEditor(context, File::Groups, parent);
    sections << Section{ QObject::tr("Groups"), QObject::tr("Groups & players"), File::Groups, groups, [groups] { groups->load(); } };
    auto* players = new HolderEditor(context, File::Users, parent);
    sections << Section{ QObject::tr("Players"), QObject::tr("Groups & players"), File::Users, players, [players] { players->load(); } };
    sections << animationsSection(context, parent);
    sections << conditionsSection(context, parent);
    sections << placeholdersSection(context, parent);
    auto* messages = new MessagesEditor(context, parent);
    sections << Section{ QObject::tr("Messages"), QObject::tr("Texts"), File::Messages, messages, [messages] { messages->load(); } };

    sections << generalSection(context, parent);
    sections << storageSection(context, parent);

    auto* commands = new CommandsPanel(context, parent);
    sections << Section{ QObject::tr("Commands"), QObject::tr("Tools"), File::Config, commands, [commands] { commands->load(); }, false };
    auto* files = new FilesEditor(context, parent);
    sections << Section{ QObject::tr("Files"), QObject::tr("Tools"), File::Config, files, [files] { files->load(); }, false };
    return sections;
}

}  // namespace TabPluginUi
