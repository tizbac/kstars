/*
    SPDX-FileCopyrightText: 2026 KStars Team

    SPDX-License-Identifier: GPL-2.0-or-later
*/

#pragma once

#include <QList>
#include <QObject>
#include <QPointer>
#include <QPushButton>
#include <QTabWidget>
#include <QWidget>

/**
 * @class MainWindowTabManager
 * @short Helper that turns the KStars central widget into a tabbed container.
 *
 * The manager keeps ordinary top-level tools (Ekos, the INDI Control Panel, FITS
 * Viewer, Live Stacker) embedded as pages. Each detachable page carries a small
 * button that returns the tool to an independent window, exactly as before the
 * tabbed mode was enabled.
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

        int addTab(QWidget *widget, const QString &title, bool detachable = true);
        bool hasTab(QWidget *widget) const;
        bool activateTab(QWidget *widget);
        bool detachTab(QWidget *widget);

        QTabWidget *tabWidget() const
        {
            return m_tabs;
        }

    private:
        struct Page
        {
            QPointer<QWidget> widget;
            QPointer<QWidget> page;
            QPointer<QPushButton> detachButton;
        };

        Page *findPage(QWidget *widget);
        const Page *findPage(QWidget *widget) const;

        QTabWidget *m_tabs { nullptr };
        QList<Page> m_pages;
};
