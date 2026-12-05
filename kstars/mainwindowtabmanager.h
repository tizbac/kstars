/*
    SPDX-FileCopyrightText: 2026 KStars Team

    SPDX-License-Identifier: GPL-2.0-or-later
*/

#pragma once

#include <QList>
#include <QObject>
#include <QPointer>
#include <QTabWidget>
#include <QWidget>

/**
 * @class MainWindowTabManager
 * @short Helper that turns the KStars central widget into a tabbed container.
 *
 * The manager keeps ordinary top-level tools (Ekos, the INDI Control Panel, FITS
 * Viewer, Live Stacker) embedded as pages. Detachable and closeable tabs expose
 * those actions through a right-click context menu on the tab itself.
 */
class MainWindowTabManager : public QObject
{
        Q_OBJECT

    public:
        explicit MainWindowTabManager(QWidget *parent = nullptr);
        ~MainWindowTabManager() override;

        bool isEnabled() const
        {
            return m_tabs != nullptr;
        }

        void enable();
        void disable();

        int addTab(QWidget *widget, const QString &title, bool detachable = true, bool closeable = true);
        bool hasTab(QWidget *widget) const;
        bool activateTab(QWidget *widget);
        bool detachTab(QWidget *widget);
        bool closeTab(QWidget *widget);

        QTabWidget *tabWidget() const
        {
            return m_tabs;
        }

    private:
        struct Page
        {
            QPointer<QWidget> widget;
            QPointer<QWidget> page;
            Qt::WindowFlags originalFlags { Qt::Widget };
            bool detachable { true };
            bool closeable { true };
        };

        Page *findPage(QWidget *widget);
        const Page *findPage(QWidget *widget) const;
        const Page *findPageByIndex(int index) const;
        void showTabContextMenu(int index, const QPoint &globalPos);

        QTabWidget *m_tabs { nullptr };
        QList<Page> m_pages;
};
