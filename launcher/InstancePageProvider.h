#pragma once
#include <FileSystem.h>
#include "server/ServerInstance.h"
#include "ui/pages/BasePage.h"
#include "ui/pages/BasePageProvider.h"
#include "ui/pages/instance/BackupsPage.h"
#include "ui/pages/instance/ConfigsPage.h"
#include "ui/pages/instance/DataPackPage.h"
#include "ui/pages/instance/InstanceSettingsPage.h"
#include "ui/pages/instance/LogPage.h"
#include "ui/pages/instance/LuckPermsPage.h"
#include "ui/pages/instance/ModFolderPage.h"
#include "ui/pages/instance/NotesPage.h"
#include "ui/pages/instance/OtherLogsPage.h"
#include "ui/pages/instance/OverviewPage.h"
#include "ui/pages/instance/PlayersPage.h"
#include "ui/pages/instance/SchedulePage.h"
#include "ui/pages/instance/ServerPropertiesPage.h"
#include "ui/pages/instance/ServerSoftwarePage.h"
#include "ui/pages/instance/TabPluginPage.h"
#include "ui/pages/instance/WorldListPage.h"

class InstancePageProvider : protected QObject, public BasePageProvider {
    Q_OBJECT
   public:
    explicit InstancePageProvider(ServerInstance* parent) { inst = parent; }

    virtual ~InstancePageProvider() = default;
    virtual QList<BasePage*> getPages() override
    {
        QList<BasePage*> values;
        values.append(new OverviewPage(inst));
        values.append(new LogPage(inst));
        values.append(new ServerSoftwarePage(inst));
        values.append(new ServerPropertiesPage(inst));
        values.append(new PlayersPage(inst));
        values.append(new LuckPermsPage(inst));
        values.append(new TabPluginPage(inst));
        if (auto* content = inst->contentList()) {
            auto* contentPage = new ModFolderPage(inst, content);
            contentPage->setFilter("%1 (*.jar *.zip)");
            values.append(contentPage);
        }
        if (auto* dataPacks = inst->dataPackList()) {
            values.append(new DataPackPage(inst, dataPacks));
        }
        if (auto* worlds = inst->worldList()) {
            values.append(new WorldListPage(inst, worlds));
        }
        values.append(new ConfigsPage(inst));
        values.append(new BackupsPage(inst));
        values.append(new SchedulePage(inst));
        values.append(new InstanceSettingsPage(inst));
        values.append(new NotesPage(inst));
        values.append(new OtherLogsPage("logs", tr("Log Files"), "Other-Logs", inst));
        return values;
    }

    virtual QString dialogTitle() override { return tr("Edit Server (%1)").arg(inst->name()); }

   protected:
    ServerInstance* inst;
};
