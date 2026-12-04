/*
    SPDX-FileCopyrightText: 2026 KStars Team

    SPDX-License-Identifier: GPL-2.0-or-later
*/

#include "kstars.h"
#include "mainwindowtabmanager.h"

#include "Options.h"
#include "skymap.h"

#ifdef HAVE_INDI
#include "ekos/manager.h"
#include "indi/guimanager.h"
#endif

#ifdef HAVE_CFITSIO
#include "fitsviewer/fitsviewer.h"
#endif

#include <KActionCollection>
#include <KToggleAction>

void KStars::slotMainWindowTabs()
{
    KToggleAction *a = qobject_cast<KToggleAction *>(sender());

    if (a == nullptr)
        return;

    if (a->isChecked())
    {
        enableMainWindowTabs();
        Options::setMainWindowTabs(true);
    }
    else
    {
        disableMainWindowTabs();
        Options::setMainWindowTabs(false);
    }
}

bool KStars::mainWindowTabsEnabled() const
{
    return m_mainTabs != nullptr && m_mainTabs->isEnabled();
}

void KStars::enableMainWindowTabs()
{
    if (mainWindowTabsEnabled())
        return;

    if (m_mainTabs == nullptr)
        m_mainTabs = new MainWindowTabManager(this);

    m_mainTabs->enable();

    if (m_SkyMap != nullptr)
        m_mainTabs->addTab(m_SkyMap, i18nc("@title:tab", "Sky Map"), false, false);

#ifdef HAVE_INDI
    if (GUIManager::hasInstance() && GUIManager::Instance()->isVisible())
        attachINDIPanelTab();

    if (Ekos::Manager::hasInstance() && Ekos::Manager::Instance()->isVisible())
        attachEkosTab();
#endif

#ifdef HAVE_CFITSIO
    if (Options::mainWindowTabsFITSViewer() && !m_GenericFITSViewer.isNull())
        attachFITSViewerTab(m_GenericFITSViewer);

    if (!Options::liveStackerOwnProcess() && !m_LiveStackerViewer.isNull())
        attachMainWindowTab(m_LiveStackerViewer.get(), i18nc("@title:tab", "Live Stacker"));
#endif

    setCentralWidget(m_mainTabs->tabWidget());

    if (m_SkyMap != nullptr)
        m_SkyMap->QWidget::setFocus();
}

void KStars::disableMainWindowTabs()
{
    if (!mainWindowTabsEnabled())
        return;

    m_mainTabs->disable();
    delete m_mainTabs;
    m_mainTabs = nullptr;

    setCentralWidget(m_SkyMap);

    if (m_SkyMap != nullptr)
        m_SkyMap->QWidget::setFocus();
}

void KStars::attachMainWindowTab(QWidget *widget, const QString &title, bool detachable, bool closeable)
{
    if (!mainWindowTabsEnabled() || widget == nullptr)
        return;

    m_mainTabs->addTab(widget, title, detachable, closeable);
}

void KStars::activateMainWindowTab(QWidget *widget)
{
    if (widget == nullptr)
        return;

    if (mainWindowTabsEnabled() && m_mainTabs->hasTab(widget))
    {
        m_mainTabs->activateTab(widget);
        return;
    }

    widget->show();
}

void KStars::detachMainWindowTab(QWidget *widget)
{
    if (!mainWindowTabsEnabled() || widget == nullptr)
        return;

    m_mainTabs->detachTab(widget);
}

void KStars::closeMainWindowTab(QWidget *widget)
{
    if (!mainWindowTabsEnabled() || widget == nullptr)
        return;

    m_mainTabs->closeTab(widget);

#ifdef HAVE_INDI
    // Closing the INDI Control Panel tab must release the toolbar toggle as well,
    // otherwise it stays pressed with no tab to show.
    if (GUIManager::hasInstance() && widget == GUIManager::Instance())
    {
        QAction *showINDIPanel = actionCollection()->action("show_control_panel");

        if (showINDIPanel != nullptr)
            showINDIPanel->setChecked(false);
    }
#endif
}

#ifdef HAVE_INDI
void KStars::attachEkosTab()
{
    if (!mainWindowTabsEnabled())
        return;

    Ekos::Manager *manager = Ekos::Manager::Instance();

    if (manager != nullptr)
    {
        attachMainWindowTab(manager, i18nc("@title:tab", "Ekos"));
        activateMainWindowTab(manager);
    }
}

void KStars::attachINDIPanelTab()
{
    if (!mainWindowTabsEnabled())
        return;

    GUIManager *panel = GUIManager::Instance();

    if (panel != nullptr)
    {
        attachMainWindowTab(panel, i18nc("@title:tab", "INDI Control Panel"));
        activateMainWindowTab(panel);
    }
}
#endif

#ifdef HAVE_CFITSIO
void KStars::attachFITSViewerTab(const QSharedPointer<FITSViewer> &viewer)
{
    if (!mainWindowTabsEnabled() || !Options::mainWindowTabsFITSViewer() || viewer.isNull())
        return;

    attachMainWindowTab(viewer.get(), i18nc("@title:tab", "FITS Viewer"));
    activateMainWindowTab(viewer.get());
}

void KStars::ensureLiveStackerTab(const QString &directory)
{
    if (!mainWindowTabsEnabled() || Options::liveStackerOwnProcess())
        return;

    if (m_LiveStackerViewer.isNull())
    {
        m_LiveStackerViewer.reset(new FITSViewer(nullptr, FITSViewer::Mode::LiveStacking, directory),
                                  &QObject::deleteLater);
    }
    else
    {
        m_LiveStackerViewer->setStackDirectory(directory);
    }

    attachMainWindowTab(m_LiveStackerViewer.get(), i18nc("@title:tab", "Live Stacker"));
    activateMainWindowTab(m_LiveStackerViewer.get());
}
#endif
