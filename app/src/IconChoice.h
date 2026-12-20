#pragma once

#include <QIcon>
#include <QString>
#include <QWidget>
#include <vector>

class QButtonGroup;
class QToolButton;

// A choice of a few as a row of icons, as a text editor offers left, centre and right: one is pressed at a
// time; each says what it is in its tooltip. It takes less room than a list and is seen at once.
class IconChoice : public QWidget {
    Q_OBJECT
public:
    struct Option {
        QString icon;     // name of an icon of the program
        QString tip;      // what it does, shown when the mouse rests on it
        QString text;     // written on the button instead of an icon (a number of degrees), when there is no icon
    };
    IconChoice(const std::vector<Option>& options, QWidget* parent = nullptr);
    int currentIndex() const;
    void setCurrentIndex(int index);
    QToolButton* button(int index) const;

signals:
    void currentIndexChanged(int index);

private:
    QButtonGroup* m_group = nullptr;
};

// One icon that is on or off (mirrored, upright, bold), in place of a check box with a sentence.
QToolButton* iconToggle(const QString& icon, const QString& tip, bool checked, QWidget* parent);
