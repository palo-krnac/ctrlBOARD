#include "IconChoice.h"

#include <QButtonGroup>
#include <QHBoxLayout>
#include <QToolButton>

#include "Icons.h"

IconChoice::IconChoice(const std::vector<Option>& options, QWidget* parent) : QWidget(parent) {
    auto* row = new QHBoxLayout(this);
    row->setContentsMargins(0, 0, 0, 0);
    row->setSpacing(2);
    m_group = new QButtonGroup(this);
    m_group->setExclusive(true);
    for (std::size_t i = 0; i < options.size(); ++i) {
        auto* button = new QToolButton(this);
        button->setCheckable(true);
        button->setAutoRaise(false);
        button->setProperty("chip", true);
        if (!options[i].icon.isEmpty()) {
            button->setIcon(Icons::get(options[i].icon));
            button->setIconSize(QSize(18, 18));
        } else {
            button->setText(options[i].text);
        }
        button->setToolTip(options[i].tip);
        button->setAccessibleName(options[i].tip);
        m_group->addButton(button, static_cast<int>(i));
        row->addWidget(button);
    }
    row->addStretch(1);
    if (!options.empty()) m_group->button(0)->setChecked(true);
    connect(m_group, &QButtonGroup::idToggled, this, [this](int id, bool on) {
        if (on) emit currentIndexChanged(id);
    });
}

int IconChoice::currentIndex() const { return m_group->checkedId(); }

void IconChoice::setCurrentIndex(int index) {
    if (QAbstractButton* button = m_group->button(index)) button->setChecked(true);
}

QToolButton* IconChoice::button(int index) const { return qobject_cast<QToolButton*>(m_group->button(index)); }

QToolButton* iconToggle(const QString& icon, const QString& tip, bool checked, QWidget* parent) {
    auto* button = new QToolButton(parent);
    button->setCheckable(true);
    button->setChecked(checked);
    button->setIcon(Icons::get(icon));
    button->setIconSize(QSize(18, 18));
    button->setToolTip(tip);
    button->setAccessibleName(tip);
    button->setProperty("chip", true);
    return button;
}
