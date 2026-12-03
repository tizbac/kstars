/*
    SPDX-FileCopyrightText: 2026 KStars Team

    SPDX-License-Identifier: GPL-2.0-or-later
*/

#include "mainwindowtabmanager.h"

#include <KLocalizedString>

#include <algorithm>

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

int MainWindowTabManager::addTab(QWidget *widget, const QString &title, bool detachable)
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
    QPushButton *detachButton = nullptr;

    if (detachable)
    {
        detachButton = new QPushButton(i18nc("@action:button", "Detach"));
        detachButton->setToolTip(i18n("Return this tool to an independent window."));
        QPointer<QWidget> target(widget);
        connect(detachButton, &QPushButton::clicked, this, [this, target]()
        {
            detachTab(target);
        });
        layout->addWidget(detachButton);
    }

    layout->addWidget(widget);

    widget->setProperty("embeddedInMainWindow", true);
    widget->show();

    int index = m_tabs->addTab(page, title);
    m_pages.append(Page {widget, page, detachButton});
    m_tabs->setCurrentIndex(index);

    return index;
}

bool MainWindowTabManager::detachTab(QWidget *widget)
{
    Page *page = findPage(widget);

    if (page == nullptr || m_tabs == nullptr)
        return false;

    if (page->page == nullptr || page->detachButton == nullptr)
        return false;

    int index = m_tabs->indexOf(page->page);

    if (index < 0)
        return false;

    if (page->widget != nullptr)
    {
        page->widget->setProperty("embeddedInMainWindow", false);
        page->widget->setParent(nullptr);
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
