/*
    SPDX-FileCopyrightText: 2026 KStars Team

    SPDX-License-Identifier: GPL-2.0-or-later
*/

#include "mainwindowtabmanager.h"

#include <KLocalizedString>

#include <algorithm>

#include <QAction>
#include <QMenu>
#include <QTabBar>
#include <QVBoxLayout>

MainWindowTabManager::MainWindowTabManager(QWidget *parent) : QObject(parent)
{
}

MainWindowTabManager::~MainWindowTabManager()
{
    disable();
}

void MainWindowTabManager::enable()
{
    if (m_tabs != nullptr)
        return;

    m_tabs = new QTabWidget();
    m_tabs->setDocumentMode(true);
    m_tabs->setUsesScrollButtons(true);

    m_tabs->tabBar()->setContextMenuPolicy(Qt::CustomContextMenu);
    connect(m_tabs->tabBar(), &QWidget::customContextMenuRequested, this, [this](const QPoint & pos)
    {
        if (m_tabs == nullptr)
            return;

        int index = m_tabs->tabBar()->tabAt(pos);

        if (index >= 0)
            showTabContextMenu(index, m_tabs->tabBar()->mapToGlobal(pos));
    });
}

void MainWindowTabManager::disable()
{
    if (m_tabs == nullptr)
        return;

    // Detach every embedded tool before the tab pages are deleted. If the tool is
    // still a child of the page container, deleting the page would delete it too.
    for (const Page &page : m_pages)
    {
        if (page.widget != nullptr)
        {
            page.widget->setProperty("embeddedInMainWindow", false);
            page.widget->setParent(nullptr);
            page.widget->setWindowFlags(page.originalFlags);
        }
    }

    for (const Page &page : m_pages)
    {
        if (page.page != nullptr)
        {
            int index = m_tabs->indexOf(page.page);
            if (index >= 0)
                m_tabs->removeTab(index);
        }
    }

    m_pages.clear();
    delete m_tabs;
    m_tabs = nullptr;
}

MainWindowTabManager::Page *MainWindowTabManager::findPage(QWidget *widget)
{
    for (Page &page : m_pages)
    {
        if (page.widget == widget)
            return &page;
    }

    return nullptr;
}

const MainWindowTabManager::Page *MainWindowTabManager::findPage(QWidget *widget) const
{
    for (const Page &page : m_pages)
    {
        if (page.widget == widget)
            return &page;
    }

    return nullptr;
}

const MainWindowTabManager::Page *MainWindowTabManager::findPageByIndex(int index) const
{
    if (m_tabs == nullptr || index < 0)
        return nullptr;

    for (const Page &page : m_pages)
    {
        if (page.page != nullptr && m_tabs->indexOf(page.page) == index)
            return &page;
    }

    return nullptr;
}

void MainWindowTabManager::showTabContextMenu(int index, const QPoint &globalPos)
{
    const Page *page = findPageByIndex(index);

    if (page == nullptr)
        return;

    QMenu menu;
    QPointer<QWidget> target(page->widget);

    if (page->detachable)
    {
        QAction *detachAction = menu.addAction(i18nc("@action:menu", "Detach"));
        connect(detachAction, &QAction::triggered, this, [this, target]()
        {
            detachTab(target);
        });
    }

    if (page->closeable)
    {
        QAction *closeAction = menu.addAction(i18nc("@action:menu", "Close"));
        connect(closeAction, &QAction::triggered, this, [this, target]()
        {
            closeTab(target);
        });
    }

    if (!menu.isEmpty())
        menu.exec(globalPos);
}

bool MainWindowTabManager::hasTab(QWidget *widget) const
{
    return findPage(widget) != nullptr;
}

bool MainWindowTabManager::activateTab(QWidget *widget)
{
    Page *page = findPage(widget);

    if (page == nullptr || page->page == nullptr || m_tabs == nullptr)
        return false;

    int index = m_tabs->indexOf(page->page);

    if (index < 0)
        return false;

    if (page->widget != nullptr)
        page->widget->show();

    m_tabs->setCurrentIndex(index);
    return true;
}

int MainWindowTabManager::addTab(QWidget *widget, const QString &title, bool detachable, bool closeable)
{
    if (m_tabs == nullptr || widget == nullptr)
        return -1;

    if (hasTab(widget))
    {
        activateTab(widget);
        return m_tabs->currentIndex();
    }

    QWidget *page = new QWidget();
    QVBoxLayout *layout = new QVBoxLayout(page);

    // Tools such as the INDI Control Panel are created as top-level windows. Qt pops them
    // out of the page again unless the window flags are cleared, leaving an empty tab.
    // Capture the flags before reparenting, which already strips the window type.
    const Qt::WindowFlags originalFlags = widget->windowFlags();

    layout->addWidget(widget);

    widget->setProperty("embeddedInMainWindow", true);
    widget->setWindowFlags(Qt::Widget);
    widget->show();

    int index = m_tabs->addTab(page, title);
    m_pages.append(Page {widget, page, originalFlags, detachable, closeable});
    m_tabs->setCurrentIndex(index);

    return index;
}

bool MainWindowTabManager::detachTab(QWidget *widget)
{
    Page *page = findPage(widget);

    if (page == nullptr || m_tabs == nullptr)
        return false;

    if (page->page == nullptr || !page->detachable)
        return false;

    int index = m_tabs->indexOf(page->page);

    if (index < 0)
        return false;

    if (page->widget != nullptr)
    {
        page->widget->setProperty("embeddedInMainWindow", false);
        page->widget->setParent(nullptr);
        page->widget->setWindowFlags(page->originalFlags);
        page->widget->show();
    }

    // removeTab() deletes the page and therefore its container. The embedded tool
    // has already been reparented, so it survives as an independent window.
    m_tabs->removeTab(index);
    m_pages.erase(std::find_if(m_pages.begin(), m_pages.end(), [page](const Page & p)
    {
        return &p == page;
    }));

    return true;
}

bool MainWindowTabManager::closeTab(QWidget *widget)
{
    Page *page = findPage(widget);

    if (page == nullptr || m_tabs == nullptr)
        return false;

    if (page->page == nullptr || !page->closeable)
        return false;

    int index = m_tabs->indexOf(page->page);

    if (index < 0)
        return false;

    if (page->widget != nullptr)
    {
        page->widget->setProperty("embeddedInMainWindow", false);
        page->widget->setParent(nullptr);
        page->widget->setWindowFlags(page->originalFlags);
        page->widget->hide();
    }

    m_tabs->removeTab(index);
    m_pages.erase(std::find_if(m_pages.begin(), m_pages.end(), [page](const Page & p)
    {
        return &p == page;
    }));

    return true;
}
