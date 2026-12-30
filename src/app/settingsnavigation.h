// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Thanos Athanasopoulos

#pragma once

#include <QListWidget>

// The list at the left of Preferences: the categories, and under the one you
// are in, its pages (user, 2026-12-29). A click on a category opens it at its
// first page. While searching, every category with a match is open.
class SettingsNavigation final : public QListWidget
{
    Q_OBJECT

public:
    explicit SettingsNavigation(QWidget *parent);

    // The icon of both is :/icons/settings/<id>.svg.
    void addCategory(const QString &id, const QString &title);
    void addPage(const QString &id, const QString &title);
    void startOver();

    int pageCount() const { return int(m_pages.size()); }
    int currentPage() const { return m_page; }
    QString pageName(int page) const; // "Connections / SSH"
    QStringList cutNames() const; // of those that show (for tests)
    // So wide that no name is cut, also in bold and beside the scroll bar.
    int neededWidth() const;
    void showPage(int page);
    // Whether each page has a match; empty: not searching.
    void setMatches(const QList<bool> &matches);
    // The height of a line, by our values for the look (themes/baseline.yaml).
    void setRowHeight(int height);
    // In the colours of the look.
    void drawIcons();

signals:
    void pageShown(int page);

protected:
    void mousePressEvent(QMouseEvent *event) override;
    void mouseMoveEvent(QMouseEvent *event) override;
    void mouseReleaseEvent(QMouseEvent *event) override;
    void mouseDoubleClickEvent(QMouseEvent *event) override;
    void keyPressEvent(QKeyEvent *event) override;
    void showEvent(QShowEvent *event) override;

private:
    struct Page
    {
        QListWidgetItem *item = nullptr;
        int category = 0;
    };

    bool matches(int page) const { return m_matches.isEmpty() || m_matches.value(page); }
    int categoryOf(const QListWidgetItem *item) const { return int(m_categories.indexOf(item)); }
    int firstPage(int category) const; // -1: none matches
    int lastPageBefore(int page) const;
    void currentChangedTo(QListWidgetItem *item);
    void arrange();
    void showOpenPages();

    QList<QListWidgetItem *> m_categories;
    QList<Page> m_pages;
    QList<bool> m_matches;
    QListWidgetItem *m_pressed = nullptr;
    int m_page = -1;
};
