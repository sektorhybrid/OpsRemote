// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Thanos Athanasopoulos

#include "availabilitynote.h"

#include "formcard.h"
#include "infoicon.h"
#include "workerthreads.h"

#include <QApplication>
#include <QAbstractItemView>
#include <QCheckBox>
#include <QComboBox>
#include <QElapsedTimer>
#include <QEvent>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QPointer>
#include <QStandardItemModel>
#include <QTabWidget>

#include <utility>

AvailabilityNote::AvailabilityNote(QWidget *option, std::function<QString()> problem, std::function<void(bool)> apply, Run run, bool repeatable)
    : QObject(option), m_problem(std::move(problem)), m_apply(std::move(apply)), m_run(run), m_option(option),
      m_icon(new InfoIcon(option->parentWidget(), repeatable ? InfoIcon::Kind::Warning : InfoIcon::Kind::OtherSystem)),
      m_repeatable(repeatable)
{
    m_icon->hide(); // until a problem is known
    connect(option, &QObject::destroyed, m_icon, &QObject::deleteLater);
    if (repeatable)
        connect(m_icon, &QAbstractButton::clicked, this, [this] {
            m_asked = true;
            check();
        });
    option->installEventFilter(this);
    check();
}

AvailabilityNote *AvailabilityNote::beside(QWidget *option, std::function<QString()> problem,
                                           std::function<void(bool)> apply, Run run)
{
    return new AvailabilityNote(option, std::move(problem), std::move(apply), run, true);
}

void AvailabilityNote::otherSystem(QWidget *option, Platform::Feature feature)
{
    const QString reason = Platform::problem(feature);
    if (!reason.isEmpty())
        new AvailabilityNote(option, [reason] { return reason; }, [option](bool) { option->setEnabled(false); }, Run::Here, false);
}

QWidget *AvailabilityNote::formLabel(QRect *field) const
{
    // The option is the row's field, or in a row of its own there (↺, Browse…).
    for (QWidget *part = m_option; part && !part->isWindow(); part = part->parentWidget()) {
        QWidget *parent = part->parentWidget();
        const auto forms = parent ? parent->findChildren<QFormLayout *>() : QList<QFormLayout *>();
        for (auto *form : forms) {
            for (int row = 0; form->parentWidget() == parent && row < form->rowCount(); ++row) {
                auto *item = form->itemAt(row, QFormLayout::FieldRole);
                if (!item || (item->widget() != part && !(item->layout() && item->layout()->indexOf(part) >= 0)))
                    continue;
                const auto *label = form->itemAt(row, QFormLayout::LabelRole);
                *field = item->geometry();
                return label ? label->widget() : nullptr;
            }
        }
    }
    return nullptr;
}

// Room at the end of the label, there from the start: neither the field nor
// the text moves when the icon comes or goes.
void AvailabilityNote::reserve(QWidget *label) const
{
    const int room = m_icon->sizeHint().width() + 4;
    if (label->contentsMargins().right() == room)
        return;
    label->setContentsMargins(0, 0, room, 0);
    // As wide as the labels of the other tabs and cards (alignFormLabels()).
    if (label->minimumWidth() > 0 && label->sizeHint().width() > label->minimumWidth())
        for (auto *page = label->parentWidget(); page; page = page->isWindow() ? nullptr : page->parentWidget())
            if (page->isWindow() || qobject_cast<QTabWidget *>(page))
                alignFormLabels(page);
}

// Rows are often built, wrapped and moved before they are shown.
bool AvailabilityNote::eventFilter(QObject *object, QEvent *event)
{
    if (object == m_option
        && (event->type() == QEvent::Show || event->type() == QEvent::Hide || event->type() == QEvent::Move
            || event->type() == QEvent::Resize || event->type() == QEvent::ParentChange || event->type() == QEvent::FontChange))
        placeIcon();
    return QObject::eventFilter(object, event);
}

void AvailabilityNote::placeIcon()
{
    auto *parent = m_option->parentWidget();
    if (!parent)
        return;
    const auto *box = qobject_cast<QCheckBox *>(m_option);
    auto *row = qobject_cast<QHBoxLayout *>(parent->layout());
    const int place = row ? row->indexOf(m_option) : -1;
    const bool wanted = !m_icon->toolTip().isEmpty() && m_option->isVisibleTo(parent);
    QRect field;
    if (auto *label = box ? nullptr : formLabel(&field)) {
        // At the end of the label, before the field.
        reserve(label);
        if (m_icon->parentWidget() != label->parentWidget())
            m_icon->setParent(label->parentWidget());
        const QSize size = m_icon->sizeHint();
        const QPoint middle = label->parentWidget()->mapFromGlobal(m_option->mapToGlobal(m_option->rect().center()));
        m_icon->setGeometry(QRect(QPoint(label->geometry().right() + 1 - size.width(), middle.y() + 1 - size.height() / 2), size));
        m_icon->raise();
    } else if (box && !box->text().isEmpty()) {
        // After its text, in the free part of its row.
        if (m_icon->parentWidget() != parent)
            m_icon->setParent(parent);
        const QSize size = m_icon->sizeHint();
        const int x = qMin(m_option->x() + m_option->sizeHint().width() + 4, parent->width() - size.width());
        m_icon->setGeometry(QRect(QPoint(x, m_option->y() + (m_option->height() - size.height()) / 2), size));
        m_icon->raise();
    } else if (row && place >= 0 && row->indexOf(m_icon) < 0) {
        row->insertWidget(place, m_icon, 0, Qt::AlignVCenter);
    } else if (!row || place < 0) {
        if (m_icon->parentWidget() != parent)
            m_icon->setParent(parent);
        const QSize size = m_icon->sizeHint();
        m_icon->setGeometry(QRect(QPoint(m_option->x() - size.width() - 8, m_option->y() + (m_option->height() - size.height()) / 2), size));
    }
    m_icon->setVisible(wanted);
}

void AvailabilityNote::check()
{
    const int generation = ++m_generation;
    if (m_run == Run::Here) {
        show(m_problem());
        return;
    }
    // A pooled worker thread (workerthreads.h: an ending thread stalls
    // Windows), given back once the answer is on its way.
    auto *worker = new QObject;
    worker->moveToThread(WorkerThreads::acquire(QStringLiteral("availability check")));
    QMetaObject::invokeMethod(worker, [worker, problem = m_problem, note = QPointer<AvailabilityNote>(this),
                                       generation] {
        QElapsedTimer timer;
        timer.start();
        const QString reason = problem();
        if (timer.elapsed() > 100)
            qInfo("Availability check: %lld ms (%s)", qint64(timer.elapsed()),
                  reason.isEmpty() ? "available" : qUtf8Printable(reason.left(60)));
        QMetaObject::invokeMethod(qApp, [note, reason, generation] {
            if (note && generation == note->m_generation)
                note->show(reason);
        }, Qt::QueuedConnection);
        WorkerThreads::release(worker);
    }, Qt::QueuedConnection);
}

void AvailabilityNote::show(const QString &reason)
{
    if (reason.isEmpty())
        m_icon->setToolTip(QString());
    else
        m_icon->setInfo(reason.toHtmlEscaped() + (m_repeatable ? QStringLiteral("<br><i>Click to check again.</i>") : QString()));
    if (m_apply)
        m_apply(reason.isEmpty());
    placeIcon();
    if (std::exchange(m_asked, false) && !reason.isEmpty())
        m_icon->showInfo();
}

namespace {

// The sign at the right end of an entry, over the list: some themes draw an
// entry's own icon nowhere, others move its text for it.
class EntrySign final : public QObject
{
public:
    EntrySign(QComboBox *box, int entry)
        : QObject(box), m_box(box), m_entry(entry), m_sign(new QLabel(box->view()->viewport()))
    {
        m_sign->setAttribute(Qt::WA_TransparentForMouseEvents); // the entry's own hint shows
        box->view()->viewport()->installEventFilter(this);
    }

protected:
    bool eventFilter(QObject *, QEvent *event) override
    {
        if (event->type() == QEvent::Show || event->type() == QEvent::Paint || event->type() == QEvent::Resize) {
            const QRect row = m_box->view()->visualRect(m_box->model()->index(m_entry, m_box->modelColumn(), m_box->rootModelIndex()));
            const int side = m_box->fontMetrics().height() + 2;
            const QRect place(qMin(row.right() + 1, m_box->view()->viewport()->width()) - side - 6, row.top() + (row.height() - side) / 2, side, side);
            if (event->type() == QEvent::Show || m_sign->pixmap().isNull())
                m_sign->setPixmap(InfoIcon::sign(InfoIcon::Kind::OtherSystem).pixmap(QSize(side, side), m_box->devicePixelRatioF()));
            if (m_sign->geometry() != place)
                m_sign->setGeometry(place);
            m_sign->setVisible(row.isValid());
        }
        return false;
    }

private:
    QComboBox *m_box;
    int m_entry;
    QLabel *m_sign;
};

}

void markOtherSystem(QComboBox *box, int entry, Platform::Feature feature)
{
    const QString reason = Platform::problem(feature);
    auto *entries = qobject_cast<QStandardItemModel *>(box->model());
    auto *item = entries ? entries->item(entry) : nullptr;
    if (reason.isEmpty() || !item)
        return;
    item->setEnabled(false);
    item->setToolTip(reason);
    new EntrySign(box, entry);
}
